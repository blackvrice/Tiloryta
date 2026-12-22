#include <algorithm>
#include <cmath>

#include <tiloryta/editing/Editing.hpp>
#include <tiloryta/query/MapQuery.hpp>

#include "core/Internal.hpp"

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {
namespace {
constexpr usize kMaxStampCells = usize{1} << 26;

template <class F>
void forEachTile(const TileRegion& r, F&& fn) {
    for (i64 y = r.y; y < r.bottom(); ++y) {
        for (i64 x = r.x; x < r.right(); ++x) {
            fn(TileCoord{static_cast<i32>(x), static_cast<i32>(y)});
        }
    }
}
template <class T>
BasicChunkStorage<T>* storageOf(Tilemap& map, LayerId id) noexcept {
    Layer* l = map.layer(id);
    if (l == nullptr) {
        return nullptr;
    }
    if constexpr (std::is_same_v<T, TileInstance>) {
        return l->tiles() == nullptr ? nullptr : &l->tiles()->storage();
    } else {
        return l->values() == nullptr ? nullptr : &l->values()->storage();
    }
}
TileCoord cellOf(ChunkCoord chunk, u32 index, u32 size) noexcept {
    const TileCoord o = chunkToTile(chunk, size);
    return {o.x + static_cast<i32>(index % size), o.y + static_cast<i32>(index / size)};
}
TileRegion wholeRegion(const Tilemap& map) noexcept {
    return map.bounds().region.value_or(
        TileRegion::fromBounds(-i64{kMaxTileCoord}, -i64{kMaxTileCoord}, i64{kMaxTileCoord} + 1, i64{kMaxTileCoord} + 1));
}
} // namespace

// --- TileSelection -------------------------------------------------------------------------
void TileSelection::add(const TileRegion& region) {
    if (region.empty()) {
        return;
    }
    if (const TileRegion all = m_bits.region().united(region); all != m_bits.region()) {
        // 한 칸씩 늘릴 때마다 다시 잡지 않게 여유를 둔다
        BitGrid next(m_bits.region().empty() ? all : all.expanded(std::max(all.width, all.height) / 4 + 8));
        forEach([&](TileCoord c) { next.set(c, true); });
        m_bits = std::move(next);
    }
    forEachTile(region, [&](TileCoord c) { m_bits.set(c, true); });
}
void TileSelection::remove(const TileRegion& region) noexcept {
    forEachTile(region.intersected(m_bits.region()), [&](TileCoord c) { m_bits.set(c, false); });
}
void TileSelection::intersect(const TileSelection& other) noexcept {
    forEachTile(m_bits.region(), [&](TileCoord c) {
        if (!other.contains(c)) {
            m_bits.set(c, false);
        }
    });
}
TileRegion TileSelection::bounds() const noexcept {
    TileRegion r;
    forEach([&](TileCoord c) { r = r.united({c.x, c.y, 1, 1}); });
    return r;
}

// --- TileStamp -----------------------------------------------------------------------------
Result<TileStamp> TileStamp::copy(const Tilemap& map, LayerId layer, const TileSelection& selection) {
    return detail::guarded([&]() -> Result<TileStamp> {
        const Layer* l = map.layer(layer);
        if (l == nullptr || l->tiles() == nullptr) {
            return makeError(ErrorCode::NotFound, "tile layer does not exist: " + std::to_string(layer.value), map.name());
        }
        TileRegion r = selection.bounds();
        r = r.intersected(wholeRegion(map));
        if (r.empty()) {
            return makeError(ErrorCode::InvalidArgument, "nothing is selected inside the map", map.name());
        }
        TileStamp s;
        s.m_size = {r.width, r.height};
        s.m_grid = map.layout().type;
        s.m_hex = map.layout().hexOrientation;
        s.m_origin = TileCoord{r.x, r.y};
        s.m_tiles.resize(r.cellCount());
        s.m_used.resize(r.cellCount());
        const ChunkStorage& storage = l->tiles()->storage();
        usize i = 0;
        forEachTile(r, [&](TileCoord c) {
            if (selection.contains(c)) {
                s.m_used[i] = 1;
                s.m_tiles[i] = storage.get(c);
                if (const TileOverride* o = storage.findOverride(c)) {
                    s.m_overrides.push_back({i, *o});
                }
            }
            ++i;
        });
        return s;
    });
}
Result<TileStamp> TileStamp::fromTiles(SizeU size, std::span<const TileInstance> tiles, GridType grid) {
    return detail::guarded([&]() -> Result<TileStamp> {
        if (size.empty() || u64{size.width} * size.height > kMaxStampCells || tiles.size() != usize{size.width} * size.height) {
            return makeError(ErrorCode::InvalidArgument, "stamp size does not match its tiles");
        }
        TileStamp s;
        s.m_size = size;
        s.m_grid = grid;
        s.m_tiles.assign(tiles.begin(), tiles.end());
        s.m_used.assign(tiles.size(), 1);
        return s;
    });
}
const TileOverride* TileStamp::overrideAt(u32 x, u32 y) const noexcept {
    if (!has(x, y)) {
        return nullptr;
    }
    const auto it = std::lower_bound(m_overrides.begin(), m_overrides.end(), index(x, y), [](const OverrideEntry& e, usize i) { return e.index < i; });
    return it != m_overrides.end() && it->index == index(x, y) ? &it->value : nullptr;
}
template <class Map, class Turn>
Result<TileStamp> TileStamp::mapped(SizeU size, Map&& to, Turn&& turn) const {
    return detail::guarded([&]() -> Result<TileStamp> {
        if (m_grid == GridType::Hexagonal) {
            return makeError(ErrorCode::Unsupported, "a hexagonal stamp cannot be rotated or flipped");
        }
        TileStamp s;
        s.m_size = size;
        s.m_grid = m_grid;
        s.m_tiles.resize(m_tiles.size());
        s.m_used.resize(m_used.size());
        const auto target = [&](usize i) {
            const SizeU p = to(static_cast<u32>(i % m_size.width), static_cast<u32>(i / m_size.width));
            return s.index(p.width, p.height);
        };
        for (usize i = 0; i < m_tiles.size(); ++i) {
            const usize k = target(i);
            s.m_used[k] = m_used[i];
            s.m_tiles[k] = m_tiles[i];
            if (m_grid == GridType::Orthogonal && !m_tiles[i].isEmpty()) {
                s.m_tiles[k].transform = turn(m_tiles[i].transform);
            }
        }
        for (const OverrideEntry& e : m_overrides) {
            s.m_overrides.push_back({target(e.index), e.value});
        }
        std::sort(s.m_overrides.begin(), s.m_overrides.end(), [](const OverrideEntry& a, const OverrideEntry& b) { return a.index < b.index; });
        return s;
    });
}
Result<TileStamp> TileStamp::rotated(u32 turns) const {
    turns &= 3u;
    const u32 w = m_size.width;
    const u32 h = m_size.height;
    const SizeU size = turns % 2 == 1 ? SizeU{h, w} : m_size;
    return mapped(
        size,
        [=](u32 x, u32 y) {
            switch (turns) {
            case 1: return SizeU{h - 1 - y, x};
            case 2: return SizeU{w - 1 - x, h - 1 - y};
            case 3: return SizeU{y, w - 1 - x};
            default: return SizeU{x, y};
            }
        },
        [=](TileTransform t) { return turns == 0 ? t : t.rotatedCw(turns); });
}
Result<TileStamp> TileStamp::flippedX() const {
    const u32 w = m_size.width;
    return mapped(m_size, [=](u32 x, u32 y) { return SizeU{w - 1 - x, y}; }, [](TileTransform t) { return t.flippedX(); });
}
Result<TileStamp> TileStamp::flippedY() const {
    const u32 h = m_size.height;
    return mapped(m_size, [=](u32 x, u32 y) { return SizeU{x, h - 1 - y}; }, [](TileTransform t) { return t.flippedY(); });
}

// --- TileBrush -----------------------------------------------------------------------------
TileBrush TileBrush::single(const TileInstance& tile, u32 size, BrushShape shape) {
    TileBrush b;
    b.shape = shape;
    b.size = size;
    b.palette.add({tile, 1, {}});
    return b;
}
bool TileBrush::covers(i32 dx, i32 dy) const noexcept {
    const i64 lo = -(i64{size} - 1) / 2;
    const i64 hi = i64{size} / 2;
    if (dx < lo || dy < lo || dx > hi || dy > hi) {
        return false;
    }
    if (shape == BrushShape::Square) {
        return true;
    }
    const f64 c = (static_cast<f64>(size) - 1.0) / 2.0;
    const f64 x = static_cast<f64>(dx - lo) - c;
    const f64 y = static_cast<f64>(dy - lo) - c;
    return x * x + y * y <= static_cast<f64>(size) * size / 4.0;
}

// --- MapEditCommand ------------------------------------------------------------------------
u64 MapEditCommand::changedCells() const noexcept {
    u64 n = m_overrides.size();
    for (const auto& d : m_tiles) {
        n += d.cells.size();
    }
    for (const auto& d : m_values) {
        n += d.cells.size();
    }
    return n;
}
TileRegion MapEditCommand::changedRegion(LayerId layer) const noexcept {
    TileRegion r;
    const auto each = [&](const auto& deltas) {
        for (const auto& d : deltas) {
            for (usize i = 0; d.layer == layer && i < d.cells.size(); ++i) {
                const TileCoord c = cellOf(d.chunk, d.cells[i], m_chunkSize);
                r = r.united({c.x, c.y, 1, 1});
            }
        }
    };
    each(m_tiles);
    each(m_values);
    for (const OverrideDelta& d : m_overrides) {
        if (d.layer == layer) {
            r = r.united({d.coord.x, d.coord.y, 1, 1});
        }
    }
    return r;
}
usize MapEditCommand::memoryBytes() const noexcept {
    usize n = sizeof(*this) + m_label.capacity() + m_tiles.capacity() * sizeof(m_tiles[0]) + m_values.capacity() * sizeof(m_values[0]) +
              m_overrides.capacity() * sizeof(OverrideDelta);
    const auto each = [&](const auto& deltas) {
        for (const auto& d : deltas) {
            n += d.cells.capacity() * sizeof(u16) + (d.before.capacity() + d.after.capacity()) * sizeof(d.before[0]);
        }
    };
    each(m_tiles);
    each(m_values);
    for (const OverrideDelta& d : m_overrides) {
        n += d.before.properties.memoryBytes() + d.after.properties.memoryBytes();
    }
    return n;
}
Result<void> MapEditCommand::apply(Tilemap& map, bool undo) const {
    return detail::guarded([&]() -> Result<void> {
        const auto changed = [&] {
            return makeError(ErrorCode::ValidationFailed, "the map was changed outside the history", m_label);
        };
        // 먼저 모두 확인한다
        const auto check = [&]<class T>(const std::vector<Delta<T>>& deltas) -> Result<void> {
            for (const Delta<T>& d : deltas) {
                const BasicChunkStorage<T>* s = storageOf<T>(map, d.layer);
                if (s == nullptr || s->chunkSize() != m_chunkSize) {
                    return changed();
                }
                if (map.isLayerLocked(d.layer)) {
                    return makeError(ErrorCode::PermissionDenied, "layer is locked", m_label);
                }
                const std::vector<T>& now = undo ? d.after : d.before;
                for (usize i = 0; i < d.cells.size(); ++i) {
                    const TileCoord c = cellOf(d.chunk, d.cells[i], m_chunkSize);
                    if (!s->contains(c) || !(s->get(c) == now[i])) {
                        return changed();
                    }
                }
            }
            return {};
        };
        if (auto r = check(m_tiles); !r) {
            return r;
        }
        if (auto r = check(m_values); !r) {
            return r;
        }
        for (const OverrideDelta& d : m_overrides) {
            const ChunkStorage* s = storageOf<TileInstance>(map, d.layer);
            if (s == nullptr || !s->contains(d.coord)) {
                return changed();
            }
            if (map.isLayerLocked(d.layer)) {
                return makeError(ErrorCode::PermissionDenied, "layer is locked", m_label);
            }
            const TileOverride* o = s->findOverride(d.coord);
            const TileOverride& now = undo ? d.after : d.before;
            if (o == nullptr ? !now.empty() : *o != now) {
                return changed();
            }
        }
        const auto write = [&]<class T>(const std::vector<Delta<T>>& deltas) {
            for (const Delta<T>& d : deltas) {
                BasicChunkStorage<T>* s = storageOf<T>(map, d.layer);
                const std::vector<T>& next = undo ? d.before : d.after;
                for (usize i = 0; i < d.cells.size(); ++i) {
                    s->set(cellOf(d.chunk, d.cells[i], m_chunkSize), next[i]);
                }
            }
        };
        write(m_tiles);
        write(m_values);
        for (const OverrideDelta& d : m_overrides) {
            storageOf<TileInstance>(map, d.layer)->setOverride(d.coord, undo ? d.before : d.after);
        }
        return {};
    });
}

// --- MapEditTransaction --------------------------------------------------------------------
template <class F>
auto MapEditTransaction::step(F&& body) -> decltype(body()) {
    if (m_failure) {
        return Failure{*m_failure};
    }
    auto r = detail::guarded(body);
    if (!r) {
        m_failure = r.error();
    }
    return r;
}
Result<const TileLayer*> MapEditTransaction::tiles(LayerId layer) const {
    const Layer* l = std::as_const(*m_map).layer(layer);
    if (l == nullptr || l->tiles() == nullptr) {
        return makeError(ErrorCode::NotFound, "tile layer does not exist: " + std::to_string(layer.value), m_map->name());
    }
    if (m_map->isLayerLocked(layer)) {
        return makeError(ErrorCode::PermissionDenied, "layer is locked", l->name());
    }
    return l->tiles();
}
void MapEditTransaction::remember(LayerId layer, const TileRegion& region) {
    const TileRegion r = region.intersected(wholeRegion(*m_map));
    const Layer* l = std::as_const(*m_map).layer(layer);
    if (r.empty() || l == nullptr) {
        return;
    }
    const u32 n = m_map->chunkSize();
    const ChunkCoord lo = tileToChunk({r.x, r.y}, n);
    const ChunkCoord hi = tileToChunk({static_cast<i32>(r.right() - 1), static_cast<i32>(r.bottom() - 1)}, n);
    const auto save = [&](auto& list, const auto& storage) {
        for (i32 y = lo.y; y <= hi.y; ++y) {
            for (i32 x = lo.x; x <= hi.x; ++x) {
                const SnapshotKey key{layer.value, {x, y}};
                if (m_known.contains(key)) {
                    continue;
                }
                list.emplace_back();
                auto& s = list.back();
                s.layer = layer;
                s.chunk = {x, y};
                if (const auto* k = storage.find({x, y})) {
                    s.existed = true;
                    s.cells.assign(k->cells().begin(), k->cells().end());
                }
                m_known.emplace(key, list.size() - 1);
            }
        }
    };
    if (l->tiles() != nullptr) {
        save(m_tiles, l->tiles()->storage());
    } else if (l->values() != nullptr) {
        save(m_values, l->values()->storage());
    }
}
void MapEditTransaction::rememberOverride(LayerId layer, TileCoord c) {
    remember(layer, {c.x, c.y, 1, 1}); // 되돌릴 때 새로 만들어진 청크를 지우려면 청크도 알아야 한다
    const TileOverride* o = std::as_const(*m_map).layer(layer)->tiles()->findOverride(c);
    // 같은 셀을 여러 번 바꾸면 여러 번 기록하고, 되돌릴 때 거꾸로 적용한다
    m_overrides.push_back({layer, c, o == nullptr ? TileOverride{} : *o});
}
Result<void> MapEditTransaction::eraseOverride(LayerId layer, TileCoord c) {
    if (std::as_const(*m_map).layer(layer)->tiles()->findOverride(c) == nullptr) {
        return {};
    }
    rememberOverride(layer, c);
    return m_map->setOverride(layer, c, {});
}
Result<u64> MapEditTransaction::writeAll(LayerId layer, std::span<const TileWrite> writes) {
    auto t = tiles(layer);
    if (!t) {
        return t.failure();
    }
    const u32 n = m_map->chunkSize();
    std::optional<ChunkCoord> last;
    u64 changed = 0;
    for (const TileWrite& w : writes) {
        if (!m_map->bounds().contains(w.coord)) {
            continue;
        }
        if (const ChunkCoord k = tileToChunk(w.coord, n); k != last) {
            remember(layer, {w.coord.x, w.coord.y, 1, 1});
            last = k;
        }
        const TileInstance before = (*t)->get(w.coord);
        if (auto r = m_map->setTile(layer, w.coord, w.tile); !r) {
            return r.failure();
        }
        changed += (*t)->get(w.coord) != before ? 1u : 0u;
    }
    return changed;
}

Result<void> MapEditTransaction::setTile(LayerId layer, TileCoord c, const TileInstance& tile) {
    return step([&]() -> Result<void> {
        remember(layer, {c.x, c.y, 1, 1});
        return m_map->setTile(layer, c, tile);
    });
}
Result<void> MapEditTransaction::setOverride(LayerId layer, TileCoord c, const TileOverride& value) {
    return step([&]() -> Result<void> {
        if (auto t = tiles(layer); !t) {
            return t.failure();
        }
        rememberOverride(layer, c);
        return m_map->setOverride(layer, c, value);
    });
}
Result<void> MapEditTransaction::setValue(LayerId layer, TileCoord c, i32 value) {
    return step([&]() -> Result<void> {
        remember(layer, {c.x, c.y, 1, 1});
        return m_map->setValue(layer, c, value);
    });
}
Result<u64> MapEditTransaction::fillValues(LayerId layer, const TileRegion& region, i32 value) {
    return step([&]() -> Result<u64> {
        remember(layer, region);
        return m_map->fillValues(layer, region, value);
    });
}

Result<u64> MapEditTransaction::erase(LayerId layer, const TileRegion& region) {
    return step([&]() -> Result<u64> {
        auto t = tiles(layer);
        if (!t) {
            return t.failure();
        }
        // 있는 청크만 본다 (넓은 영역을 지워도 빈 곳은 기록하지 않는다)
        std::vector<TileCoord> overrides;
        std::vector<TileRegion> parts;
        const u32 n = m_map->chunkSize();
        (*t)->storage().forEachChunkIn(region, [&](const TileChunk& k) {
            parts.push_back(k.region().intersected(region));
            for (const auto& e : k.overrides()) {
                if (const TileCoord c = cellOf(k.coord(), e.index, n); region.contains(c)) {
                    overrides.push_back(c);
                }
            }
        });
        u64 changed = 0;
        for (const TileRegion& p : parts) {
            remember(layer, p);
            auto r = m_map->fillRegion(layer, p, {});
            if (!r) {
                return r;
            }
            changed += *r;
        }
        for (const TileCoord c : overrides) {
            if (auto r = eraseOverride(layer, c); !r) {
                return r.failure();
            }
        }
        return changed;
    });
}
Result<u64> MapEditTransaction::erase(LayerId layer, const TileSelection& selection) {
    return step([&]() -> Result<u64> {
        std::vector<TileWrite> w;
        selection.forEach([&](TileCoord c) { w.push_back({c, {}}); });
        auto changed = writeAll(layer, w);
        if (!changed) {
            return changed;
        }
        for (const TileWrite& c : w) {
            if (auto r = eraseOverride(layer, c.coord); !r) {
                return r.failure();
            }
        }
        return changed;
    });
}
Result<u64> MapEditTransaction::fillRect(LayerId layer, const TileRegion& region, const TileInstance& tile) {
    if (tile.isEmpty()) {
        return erase(layer, region);
    }
    return step([&]() -> Result<u64> {
        if (auto t = tiles(layer); !t) {
            return t.failure();
        }
        remember(layer, region);
        return m_map->fillRegion(layer, region, tile);
    });
}
Result<u64> MapEditTransaction::fillSelection(LayerId layer, const TileSelection& selection, const TileInstance& tile) {
    return step([&]() -> Result<u64> {
        std::vector<TileWrite> w;
        selection.forEach([&](TileCoord c) { w.push_back({c, tile}); });
        return writeAll(layer, w);
    });
}
Result<u64> MapEditTransaction::fillCircle(LayerId layer, TileCoord center, f64 radius, const TileInstance& tile) {
    return step([&]() -> Result<u64> {
        if (!(radius >= 0.0) || radius > 4096.0) {
            return makeError(ErrorCode::InvalidArgument, "radius must be between 0 and 4096", m_label);
        }
        const CoordinateConverter conv = m_map->converter();
        const bool hex = m_map->layout().type == GridType::Hexagonal;
        const u32 reach = static_cast<u32>(radius);
        std::vector<TileWrite> w;
        forEachTile(TileRegion{center.x, center.y, 1, 1}.expanded(reach + (hex ? 1u : 0u)).intersected(wholeRegion(*m_map)), [&](TileCoord c) {
            const f64 dx = static_cast<f64>(c.x) - center.x;
            const f64 dy = static_cast<f64>(c.y) - center.y;
            if (hex ? conv.gridDistance(center, c) <= reach : dx * dx + dy * dy <= radius * radius) {
                w.push_back({c, tile});
            }
        });
        return writeAll(layer, w);
    });
}
Result<u64> MapEditTransaction::drawLine(LayerId layer, TileCoord from, TileCoord to, const TileInstance& tile) {
    return stroke(layer, from, to, TileBrush::single(tile));
}
Result<u64> MapEditTransaction::paint(LayerId layer, TileCoord at, const TileBrush& brush) { return stroke(layer, at, at, brush); }
Result<u64> MapEditTransaction::stroke(LayerId layer, TileCoord from, TileCoord to, const TileBrush& brush) {
    return step([&]() -> Result<u64> {
        if (brush.size == 0 || brush.size > 1024 || brush.palette.entries().empty()) {
            return makeError(ErrorCode::InvalidArgument, "brush needs a size between 1 and 1024 and at least one tile", m_label);
        }
        if (!isSupported(from) || !isSupported(to)) {
            return makeError(ErrorCode::OutOfRange, "stroke is outside the supported range", m_label);
        }
        const i32 lo = -static_cast<i32>((brush.size - 1) / 2);
        const i32 hi = static_cast<i32>(brush.size / 2);
        std::vector<TileWrite> w;
        forEachTileOnLine(m_map->converter(), from, to, [&](TileCoord p) {
            for (i32 dy = lo; dy <= hi; ++dy) {
                for (i32 dx = lo; dx <= hi; ++dx) {
                    if (brush.covers(dx, dy)) {
                        const TileCoord c{p.x + dx, p.y + dy};
                        w.push_back({c, brush.palette.pick(c, brush.seed)});
                    }
                }
            }
        });
        if (brush.size > 1) { // 겹치는 자리는 한 번만 쓴다 (같은 좌표는 언제나 같은 타일이다)
            std::sort(w.begin(), w.end(), [](const TileWrite& a, const TileWrite& b) { return a.coord < b.coord; });
            w.erase(std::unique(w.begin(), w.end(), [](const TileWrite& a, const TileWrite& b) { return a.coord == b.coord; }), w.end());
        }
        return writeAll(layer, w);
    });
}

Result<u64> MapEditTransaction::floodFill(LayerId layer, TileCoord start, const TileInstance& tile, const FloodFillOptions& options) {
    return step([&]() -> Result<u64> {
        auto t = tiles(layer);
        if (!t) {
            return t.failure();
        }
        if (m_map->bounds().isInfinite() && !options.region && options.maxCells == 0) {
            return makeError(ErrorCode::InvalidArgument, "flood fill on an infinite map needs a region or a cell limit", m_label);
        }
        const TileRegion area = options.region ? options.region->intersected(wholeRegion(*m_map)) : wholeRegion(*m_map);
        if (!area.contains(start)) {
            return makeError(ErrorCode::OutOfRange, "flood fill starts outside the area: " + detail::coordText(start.x, start.y), m_label);
        }
        const ChunkStorage& storage = (*t)->storage();
        const TileId target = storage.get(start).id;
        const CoordinateConverter conv = m_map->converter();
        // 방문 표도 청크로 나눠 지나간 곳만 잡는다
        BasicChunkStorage<u8> seen(m_map->chunkSize(), m_map->bounds().region);
        std::vector<TileCoord> open{start};
        seen.set(start, 1);
        u64 count = 1;
        while (!open.empty()) {
            const TileCoord c = open.back();
            open.pop_back();
            for (const TileCoord k : conv.neighbors(c)) {
                if (!area.contains(k) || seen.get(k) != 0 || storage.get(k).id != target) {
                    continue;
                }
                if (++count > options.maxCells && options.maxCells != 0) {
                    return makeError(ErrorCode::OutOfRange, "flood fill is larger than " + std::to_string(options.maxCells) + " cells", m_label);
                }
                seen.set(k, 1);
                open.push_back(k);
            }
        }
        std::vector<TileWrite> w;
        w.reserve(static_cast<usize>(count));
        seen.forEachChunk([&](const BasicChunk<u8>& k) { seen.forEachCell(k.region(), [&](TileCoord c, u8) { w.push_back({c, tile}); }); });
        return writeAll(layer, w);
    });
}
Result<u64> MapEditTransaction::replaceTile(LayerId layer, TileId from, TileId to, std::optional<TileRegion> region) {
    return step([&]() -> Result<u64> {
        auto t = tiles(layer);
        if (!t) {
            return t.failure();
        }
        if (!from.isValid() || (!to.isValid() && !to.isEmpty())) {
            return makeError(ErrorCode::InvalidArgument, "replace needs valid tiles", m_label);
        }
        std::vector<TileWrite> w;
        const auto collect = [&](TileCoord c, TileInstance i) {
            if (i.id == from) {
                i.id = to;
                w.push_back({c, i});
            }
        };
        const ChunkStorage& s = (*t)->storage();
        if (region) {
            s.forEachCell(*region, collect);
        } else {
            s.forEachChunk([&](const TileChunk& k) { s.forEachCell(k.region(), collect); });
        }
        return writeAll(layer, w);
    });
}
Result<TileStamp> MapEditTransaction::cut(LayerId layer, const TileSelection& selection) {
    auto stamp = step([&] { return TileStamp::copy(*m_map, layer, selection); });
    if (stamp) {
        if (auto r = erase(layer, selection); !r) {
            return r.failure();
        }
    }
    return stamp;
}
Result<u64> MapEditTransaction::paste(LayerId layer, TileCoord at, const TileStamp& stamp, const PasteOptions& options) {
    return step([&]() -> Result<u64> {
        const GridLayout& g = m_map->layout();
        if ((g.type == GridType::Hexagonal) != (stamp.grid() == GridType::Hexagonal)) {
            return makeError(ErrorCode::Unsupported, "stamp and map use different grids", m_label);
        }
        if (g.type == GridType::Hexagonal && stamp.m_origin) {
            const i64 d = g.hexOrientation == HexOrientation::PointyTop ? i64{at.y} - stamp.m_origin->y : i64{at.x} - stamp.m_origin->x;
            if (g.hexOrientation != stamp.m_hex || d % 2 != 0) {
                return makeError(ErrorCode::Unsupported, "a hexagonal stamp must move an even number of staggered rows or columns", m_label);
            }
        }
        std::vector<TileWrite> w;
        for (u32 y = 0; y < stamp.size().height; ++y) {
            for (u32 x = 0; x < stamp.size().width; ++x) {
                const TileRegion one = TileRegion::fromBounds(i64{at.x} + x, i64{at.y} + y, i64{at.x} + x + 1, i64{at.y} + y + 1);
                if (stamp.has(x, y) && !one.empty() && (options.overwriteWithEmpty || !stamp.at(x, y).isEmpty())) {
                    w.push_back({{one.x, one.y}, stamp.at(x, y)});
                }
            }
        }
        auto changed = writeAll(layer, w);
        if (!changed) {
            return changed;
        }
        for (const TileWrite& c : w) {
            if (!m_map->bounds().contains(c.coord)) {
                continue;
            }
            const TileOverride* o = stamp.overrideAt(static_cast<u32>(i64{c.coord.x} - at.x), static_cast<u32>(i64{c.coord.y} - at.y));
            if (o == nullptr) {
                if (auto r = eraseOverride(layer, c.coord); !r) {
                    return r.failure();
                }
            } else {
                rememberOverride(layer, c.coord);
                if (auto r = m_map->setOverride(layer, c.coord, *o); !r) {
                    return r.failure();
                }
            }
        }
        return changed;
    });
}
Result<u64> MapEditTransaction::autoTile(LayerId layer, const AutoTileResolver& resolver) {
    return step([&]() -> Result<u64> {
        auto t = tiles(layer);
        if (!t) {
            return t.failure();
        }
        // 실제로 달라진 셀의 청크별 영역만 다시 계산한다
        const u32 n = m_map->chunkSize();
        std::vector<TileRegion> regions;
        for (const Snapshot<TileInstance>& s : m_tiles) {
            const TileChunk* k = s.layer == layer ? (*t)->storage().find(s.chunk) : nullptr;
            TileRegion r;
            for (u32 i = 0; k != nullptr && i < n * n; ++i) {
                if (k->cells()[i] != (s.existed ? s.cells[i] : TileInstance{})) {
                    const TileCoord c = cellOf(s.chunk, i, n);
                    r = r.united({c.x, c.y, 1, 1});
                }
            }
            if (!r.empty()) {
                regions.push_back(AutoTileResolver::affected(r));
            }
        }
        for (const OverrideSnapshot& o : m_overrides) {
            if (o.layer == layer) {
                regions.push_back(AutoTileResolver::affected({o.coord.x, o.coord.y, 1, 1}));
            }
        }
        std::vector<TileWrite> w;
        for (const TileRegion& r : regions) {
            if (auto ok = resolver.resolve(*m_map, layer, r, w); !ok) {
                return ok.failure();
            }
        }
        return writeAll(layer, w); // 영역이 겹쳐 같은 셀이 두 번 나와도 값이 같다
    });
}

void MapEditTransaction::rollback() noexcept {
    const auto restore = [&]<class T>(const std::vector<Snapshot<T>>& list) {
        for (const Snapshot<T>& s : list) {
            BasicChunkStorage<T>* storage = storageOf<T>(*m_map, s.layer);
            if (storage == nullptr) {
                continue;
            }
            if (!s.existed) {
                storage->eraseChunk(s.chunk);
            } else {
                const u32 n = storage->chunkSize();
                const TileCoord o = chunkToTile(s.chunk, n);
                storage->write({o.x, o.y, n, n}, s.cells);
            }
        }
    };
    for (usize i = m_overrides.size(); i-- > 0;) {
        if (ChunkStorage* s = storageOf<TileInstance>(*m_map, m_overrides[i].layer)) {
            s->setOverride(m_overrides[i].coord, m_overrides[i].before);
        }
    }
    restore(m_tiles);
    restore(m_values);
    m_tiles.clear();
    m_values.clear();
    m_overrides.clear();
    m_known.clear();
    m_failure.reset();
}

Result<MapEditCommand> MapEditTransaction::commit() {
    if (m_failure) {
        Failure f{*m_failure};
        rollback();
        return f;
    }
    auto result = detail::guarded([&]() -> Result<MapEditCommand> {
        MapEditCommand out;
        out.m_label = m_label;
        out.m_chunkSize = m_map->chunkSize();
        const auto diff = [&]<class T>(const std::vector<Snapshot<T>>& list, std::vector<MapEditCommand::Delta<T>>& to) {
            for (const Snapshot<T>& s : list) {
                const BasicChunkStorage<T>* storage = storageOf<T>(*m_map, s.layer);
                const BasicChunk<T>* k = storage == nullptr ? nullptr : storage->find(s.chunk);
                if (k == nullptr) {
                    continue;
                }
                const auto now = k->cells();
                const auto was = [&](usize i) { return s.existed ? s.cells[i] : T{}; };
                usize count = 0;
                for (usize i = 0; i < now.size(); ++i) {
                    count += now[i] == was(i) ? 0u : 1u;
                }
                if (count == 0) {
                    continue;
                }
                MapEditCommand::Delta<T> d;
                d.layer = s.layer;
                d.chunk = s.chunk;
                d.cells.reserve(count);
                d.before.reserve(count);
                d.after.reserve(count);
                for (usize i = 0; i < now.size(); ++i) {
                    if (const T before = was(i); !(now[i] == before)) {
                        d.cells.push_back(static_cast<u16>(i));
                        d.before.push_back(before);
                        d.after.push_back(now[i]);
                    }
                }
                to.push_back(std::move(d));
            }
        };
        diff(m_tiles, out.m_tiles);
        diff(m_values, out.m_values);
        // 셀마다 처음 값과 마지막 값만 남긴다
        std::stable_sort(m_overrides.begin(), m_overrides.end(), [](const OverrideSnapshot& a, const OverrideSnapshot& b) {
            return a.layer != b.layer ? a.layer < b.layer : a.coord < b.coord;
        });
        for (usize i = 0; i < m_overrides.size(); ++i) {
            const OverrideSnapshot& s = m_overrides[i];
            if (i > 0 && m_overrides[i - 1].layer == s.layer && m_overrides[i - 1].coord == s.coord) {
                continue;
            }
            const ChunkStorage* storage = storageOf<TileInstance>(*m_map, s.layer);
            const TileOverride* o = storage == nullptr ? nullptr : storage->findOverride(s.coord);
            const TileOverride after = o == nullptr ? TileOverride{} : *o;
            if (after != s.before) {
                out.m_overrides.push_back({s.layer, s.coord, s.before, after});
            }
        }
        out.m_tiles.shrink_to_fit();
        out.m_values.shrink_to_fit();
        out.m_overrides.shrink_to_fit();
        return out;
    });
    if (!result) {
        rollback();
        return result;
    }
    m_tiles.clear();
    m_values.clear();
    m_overrides.clear();
    m_known.clear();
    return result;
}

// --- MapEditHistory ------------------------------------------------------------------------
void MapEditHistory::trim() {
    while (!m_commands.empty() && (m_bytes > m_limits.maxBytes || m_commands.size() > m_limits.maxCommands)) {
        // 되돌릴 것이 있으면 가장 오래된 것, 없으면 가장 나중에 다시 할 것부터 버린다
        const bool front = m_position > 0;
        m_bytes -= front ? m_commands.front().memoryBytes() : m_commands.back().memoryBytes();
        if (front) {
            m_commands.pop_front();
            --m_position;
        } else {
            m_commands.pop_back();
        }
    }
}
bool MapEditHistory::push(MapEditCommand command) {
    if (command.empty()) {
        return true;
    }
    while (m_commands.size() > m_position) {
        m_bytes -= m_commands.back().memoryBytes();
        m_commands.pop_back();
    }
    if (command.memoryBytes() > m_limits.maxBytes || m_limits.maxCommands == 0) {
        clear(); // 이 편집 앞의 기록은 이제 맞지 않는다
        return false;
    }
    m_commands.push_back(std::move(command));
    m_bytes += m_commands.back().memoryBytes();
    ++m_position;
    trim();
    return true;
}
Result<void> MapEditHistory::undo(Tilemap& map) {
    if (!canUndo()) {
        return makeError(ErrorCode::NotFound, "nothing to undo");
    }
    auto r = m_commands[m_position - 1].undo(map);
    if (r) {
        --m_position;
    }
    return r;
}
Result<void> MapEditHistory::redo(Tilemap& map) {
    if (!canRedo()) {
        return makeError(ErrorCode::NotFound, "nothing to redo");
    }
    auto r = m_commands[m_position].redo(map);
    if (r) {
        ++m_position;
    }
    return r;
}
void MapEditHistory::setLimits(MapEditHistoryLimits limits) {
    m_limits = limits;
    trim();
}
void MapEditHistory::clear() noexcept {
    m_commands.clear();
    m_position = 0;
    m_bytes = 0;
}

} // namespace tiloryta
