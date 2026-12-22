#include <algorithm>

#include <tiloryta/terrain/SubGrid.hpp>

#include "core/Internal.hpp"

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {
namespace {
template <class F>
void forEachIn(const GridRegion& r, F&& fn) {
    for (i64 y = r.y; y < r.bottom(); ++y) {
        for (i64 x = r.x; x < r.right(); ++x) {
            fn(GridCoord{static_cast<i32>(x), static_cast<i32>(y)});
        }
    }
}
} // namespace

Result<SubGrid> SubGrid::create(const MapQuery& query, const SubGridDescriptor& d) {
    return detail::guarded([&]() -> Result<SubGrid> {
        const Tilemap& map = query.map();
        if (d.subdivisions == 0 || d.subdivisions > 64) {
            return makeError(ErrorCode::InvalidArgument, "subdivisions must be between 1 and 64", map.name());
        }
        if (map.layout().type == GridType::Hexagonal && d.subdivisions != 1) {
            return makeError(ErrorCode::Unsupported, "hexagonal tiles cannot be subdivided", map.name());
        }
        if (!d.region && map.bounds().isInfinite()) {
            return makeError(ErrorCode::InvalidArgument, "an infinite map needs an explicit region", map.name());
        }
        TileRegion tiles = d.region.value_or(map.bounds().region.value_or(TileRegion{}));
        if (map.bounds().region) {
            tiles = tiles.intersected(*map.bounds().region);
        }
        if (tiles.empty()) {
            return makeError(ErrorCode::OutOfRange, "the region is outside the map", map.name());
        }
        const u64 perTile = u64{d.subdivisions} * d.subdivisions;
        const i64 n = d.subdivisions;
        if (tiles.cellCount() > d.maxCells / perTile || tiles.x * n < -i64{kMaxTileCoord} || tiles.y * n < -i64{kMaxTileCoord} ||
            tiles.right() * n > kMaxTileCoord || tiles.bottom() * n > kMaxTileCoord) {
            return makeError(ErrorCode::OutOfRange, "the grid would have too many cells", map.name());
        }
        SubGrid g;
        g.m_tiles = tiles;
        g.m_div = d.subdivisions;
        g.m_layout = map.layout();
        g.m_cells = g.tilesToCells(tiles);
        g.m_static.resize(g.m_cells.cellCount());
        g.m_count.resize(g.m_cells.cellCount());
        g.m_blocked.resize(g.m_cells.cellCount());
        if (auto r = g.refresh(query, tiles); !r) {
            return r.failure();
        }
        g.m_dirty = {};
        return g;
    });
}

GridRegion SubGrid::tilesToCells(const TileRegion& t) const noexcept {
    return GridRegion::fromBounds(i64{t.x} * m_div, i64{t.y} * m_div, t.right() * m_div, t.bottom() * m_div);
}

std::optional<GridCoord> SubGrid::worldToCell(WorldCoord p) const noexcept {
    const CoordinateConverter conv(m_layout);
    if (m_layout.type == GridType::Hexagonal) {
        const auto t = conv.worldToTile(p);
        return t && m_cells.contains(*t) ? std::optional<GridCoord>({t->x, t->y}) : std::nullopt;
    }
    const auto t = conv.worldToTileSpace(p);
    const f64 x = t->x * m_div;
    const f64 y = t->y * m_div;
    if (!(x >= m_cells.x && y >= m_cells.y && x < static_cast<f64>(m_cells.right()) && y < static_cast<f64>(m_cells.bottom()))) {
        return std::nullopt;
    }
    // 범위를 확인했으므로 음수도 내림으로 바꿀 수 있다
    return GridCoord{m_cells.x + static_cast<i32>(x - m_cells.x), m_cells.y + static_cast<i32>(y - m_cells.y)};
}
WorldCoord SubGrid::cellCenter(GridCoord c) const noexcept {
    const CoordinateConverter conv(m_layout);
    if (m_layout.type == GridType::Hexagonal) {
        return conv.tileCenter({c.x, c.y});
    }
    return *conv.tileSpaceToWorld({(c.x + 0.5) / m_div, (c.y + 0.5) / m_div});
}

void SubGrid::markDirty(const GridRegion& r) noexcept {
    if (!r.empty()) {
        m_dirty = m_dirty.united(r);
        ++m_revision;
    }
}

// --- 고정 정보 -----------------------------------------------------------------------------
void SubGrid::copyRules(const TerrainRegistry& terrains) {
    m_rules.clear();
    for (const TerrainDefinition& t : terrains.definitions()) {
        m_rules.resize(usize{t.id.value} + 1);
        m_rules[t.id.value] = {t.properties.passable, t.properties.cost};
    }
}

void SubGrid::readTile(const MapQuery& query, TileCoord t) {
    const CellProperties p = query.getCell(t);
    Cell cell;
    cell.terrain = p.terrain.value;
    cell.cost = p.movementCost;
    cell.height = p.height;
    cell.flags = p.buildable ? kBuildable : u8{0};
    const GridRegion cells = tilesToCells({t.x, t.y, 1, 1});
    if (!p.solid || m_div == 1) {
        cell.flags = static_cast<u8>(cell.flags | (p.solid ? kSolid : 0));
        forEachIn(cells, [&](GridCoord c) { m_static[index(c)] = cell; });
        return;
    }
    // 막힌 까닭이 충돌 모양의 일부뿐이면 셀마다 따진다
    const CellCollision k = query.getCollision(t);
    const bool whole = k.full || !k.any();
    const f32 step = 1.0f / static_cast<f32>(m_div);
    forEachIn(cells, [&](GridCoord c) {
        const f32 x = static_cast<f32>(c.x - cells.x) * step;
        const f32 y = static_cast<f32>(c.y - cells.y) * step;
        bool solid = whole;
        for (u32 i = 0; i < k.count && !solid; ++i) {
            solid = k.shapes[i].collision->blocks(k.shapes[i].transform, x, y, x + step, y + step);
        }
        Cell out = cell;
        out.flags = static_cast<u8>(out.flags | (solid ? kSolid : 0));
        m_static[index(c)] = out;
    });
}

Result<void> SubGrid::refresh(const MapQuery& query, const TileRegion& tiles) {
    return detail::guarded([&]() -> Result<void> {
        if (query.map().layout() != m_layout) {
            return makeError(ErrorCode::InvalidArgument, "the map uses a different grid", query.map().name());
        }
        copyRules(query.terrains());
        const TileRegion r = tiles.intersected(m_tiles);
        for (i64 y = r.y; y < r.bottom(); ++y) {
            for (i64 x = r.x; x < r.right(); ++x) {
                readTile(query, {static_cast<i32>(x), static_cast<i32>(y)});
            }
        }
        markDirty(tilesToCells(r));
        return {};
    });
}

template <class F>
void SubGrid::editStatic(const GridRegion& cells, F&& fn) {
    const GridRegion r = cells.intersected(m_cells);
    forEachIn(r, [&](GridCoord c) { fn(m_static[index(c)]); });
    markDirty(r);
}
void SubGrid::setSolid(const GridRegion& cells, bool v) {
    editStatic(cells, [&](Cell& c) { c.flags = static_cast<u8>(v ? c.flags | kSolid : c.flags & ~kSolid); });
}
void SubGrid::setBuildable(const GridRegion& cells, bool v) {
    editStatic(cells, [&](Cell& c) { c.flags = static_cast<u8>(v ? c.flags | kBuildable : c.flags & ~kBuildable); });
}
void SubGrid::setTerrain(const GridRegion& cells, TerrainId terrain, u16 cost) {
    editStatic(cells, [&](Cell& c) {
        c.terrain = terrain.value;
        c.cost = cost;
    });
}
void SubGrid::setHeight(const GridRegion& cells, i16 height) {
    editStatic(cells, [&](Cell& c) { c.height = height; });
}
TerrainId SubGrid::terrain(GridCoord c) const noexcept {
    return m_cells.contains(c.x, c.y) ? TerrainId{m_static[index(c)].terrain} : TerrainId{};
}
i16 SubGrid::height(GridCoord c) const noexcept { return m_cells.contains(c.x, c.y) ? m_static[index(c)].height : i16{0}; }

// --- 동적 장애물 ---------------------------------------------------------------------------
bool SubGrid::canCount(const GridRegion& r) const noexcept {
    bool ok = true;
    forEachIn(r, [&](GridCoord c) { ok = ok && m_count[index(c)] != 0xFFFF; });
    return ok;
}
void SubGrid::applyBlocker(const DynamicBlocker& b) noexcept {
    const u32 bits = (b.blocks.bits & TerrainMask::all().bits) | (b.blocksBuilding ? kBuildingBit : 0u);
    forEachIn(b.region, [&](GridCoord c) {
        const usize i = index(c);
        ++m_count[i];
        m_blocked[i] |= bits;
    });
    markDirty(b.region);
}
// 막힘 비트는 겹친 장애물의 합집합이라 남은 장애물로 다시 만든다
void SubGrid::withdrawBlocker(u32 slot) noexcept {
    const GridRegion r = m_blockers[slot].blocker.region;
    bool shared = false;
    forEachIn(r, [&](GridCoord c) {
        const usize i = index(c);
        --m_count[i];
        shared = shared || m_count[i] != 0;
        m_blocked[i] = 0;
    });
    m_blockers[slot].used = false;
    if (shared) {
        for (const BlockerSlot& s : m_blockers) {
            if (s.used) {
                const u32 bits = (s.blocker.blocks.bits & TerrainMask::all().bits) | (s.blocker.blocksBuilding ? kBuildingBit : 0u);
                forEachIn(s.blocker.region.intersected(r), [&](GridCoord c) { m_blocked[index(c)] |= bits; });
            }
        }
    }
    markDirty(r);
}

Result<BlockerId> SubGrid::addBlocker(const DynamicBlocker& b) {
    return detail::guarded([&]() -> Result<BlockerId> {
        if (b.region.empty()) {
            return makeError(ErrorCode::InvalidArgument, "blocker region is empty");
        }
        if (!m_cells.contains(b.region)) {
            return makeError(ErrorCode::OutOfRange, "blocker is outside the grid: " + detail::coordText(b.region.x, b.region.y));
        }
        if (!canCount(b.region)) {
            return makeError(ErrorCode::OutOfRange, "too many overlapping blockers");
        }
        if (m_freeBlockers.empty()) {
            m_freeBlockers.reserve(m_blockers.size() + 1); // 지울 때 할당하지 않게
            m_blockers.emplace_back();
            m_freeBlockers.push_back(static_cast<u32>(m_blockers.size() - 1));
        }
        const u32 slot = m_freeBlockers.back();
        m_freeBlockers.pop_back();
        BlockerSlot& s = m_blockers[slot];
        s.blocker = b;
        s.used = true;
        ++s.generation;
        ++m_blockerCount;
        applyBlocker(b);
        return BlockerId{slot, s.generation};
    });
}
const DynamicBlocker* SubGrid::blocker(BlockerId id) const noexcept {
    return id.index < m_blockers.size() && m_blockers[id.index].used && m_blockers[id.index].generation == id.generation
               ? &m_blockers[id.index].blocker
               : nullptr;
}
Result<void> SubGrid::removeBlocker(BlockerId id) {
    if (blocker(id) == nullptr) {
        return makeError(ErrorCode::NotFound, "blocker does not exist");
    }
    withdrawBlocker(id.index);
    m_freeBlockers.push_back(id.index);
    --m_blockerCount;
    return {};
}
Result<void> SubGrid::moveBlocker(BlockerId id, const GridRegion& region) {
    if (blocker(id) == nullptr) {
        return makeError(ErrorCode::NotFound, "blocker does not exist");
    }
    if (region.empty() || !m_cells.contains(region)) {
        return makeError(ErrorCode::OutOfRange, "blocker is outside the grid: " + detail::coordText(region.x, region.y));
    }
    BlockerSlot& s = m_blockers[id.index];
    withdrawBlocker(id.index);
    const bool ok = canCount(region);
    if (ok) {
        s.blocker.region = region;
    }
    s.used = true;
    applyBlocker(s.blocker);
    return ok ? Result<void>() : makeError(ErrorCode::OutOfRange, "too many overlapping blockers");
}

// --- 조회 ----------------------------------------------------------------------------------
bool SubGrid::isTileOccupied(TileCoord t) const noexcept {
    bool any = false;
    forEachIn(tilesToCells({t.x, t.y, 1, 1}).intersected(m_cells), [&](GridCoord c) { any = any || m_count[index(c)] != 0; });
    return any;
}
bool SubGrid::isBuildable(GridCoord c) const noexcept {
    return m_cells.contains(c.x, c.y) && (m_static[index(c)].flags & (kBuildable | kSolid)) == kBuildable && (m_blocked[index(c)] & kBuildingBit) == 0;
}
bool SubGrid::canFit(GridCoord c, u32 width, u32 height, MovementTypeId type) const noexcept {
    const GridRegion r = GridRegion::fromBounds(c.x, c.y, i64{c.x} + width, i64{c.y} + height);
    if (r.empty() || !m_cells.contains(r)) {
        return false;
    }
    for (i64 y = r.y; y < r.bottom(); ++y) {
        for (i64 x = r.x; x < r.right(); ++x) {
            if (!isWalkable({static_cast<i32>(x), static_cast<i32>(y)}, type)) {
                return false;
            }
        }
    }
    return true;
}
PlacementResult SubGrid::canPlace(const GridRegion& f, const PlacementRules& rules) const noexcept {
    if (f.empty() || !m_cells.contains(f)) {
        return {PlacementStatus::OutOfBounds, {f.x, f.y}};
    }
    const i32 base = m_static[index({f.x, f.y})].height;
    i32 lo = base;
    i32 hi = base;
    for (i64 y = f.y; y < f.bottom(); ++y) {
        for (i64 x = f.x; x < f.right(); ++x) {
            const GridCoord c{static_cast<i32>(x), static_cast<i32>(y)};
            const usize i = index(c);
            if ((m_static[i].flags & (kBuildable | kSolid)) != kBuildable) {
                return {PlacementStatus::NotBuildable, c};
            }
            if ((m_blocked[i] & kBuildingBit) != 0) {
                return {PlacementStatus::Occupied, c};
            }
            lo = std::min<i32>(lo, m_static[i].height);
            hi = std::max<i32>(hi, m_static[i].height);
            if (rules.maxHeightDifference && hi - lo > *rules.maxHeightDifference) {
                return {PlacementStatus::HeightDifference, c};
            }
        }
    }
    return {};
}

WalkabilityMask SubGrid::walkability(MovementTypeId type) const {
    BitGrid g(m_cells);
    forEachIn(m_cells, [&](GridCoord c) {
        if (isWalkable(c, type)) {
            g.set(c, true);
        }
    });
    return g;
}
BuildabilityMask SubGrid::buildability() const {
    BitGrid g(m_cells);
    forEachIn(m_cells, [&](GridCoord c) {
        if (isBuildable(c)) {
            g.set(c, true);
        }
    });
    return g;
}
OccupancyMask SubGrid::occupancyMask() const {
    BitGrid g(m_cells);
    forEachIn(m_cells, [&](GridCoord c) {
        if (m_count[index(c)] != 0) {
            g.set(c, true);
        }
    });
    return g;
}
MovementCostGrid SubGrid::movementCosts(MovementTypeId type) const {
    MovementCostGrid g{m_cells, std::vector<u16>(m_static.size())};
    const u32 bit = TerrainMask::of(type).bits;
    for (usize i = 0; i < m_static.size(); ++i) {
        g.values[i] = (m_blocked[i] & bit) != 0 ? u16{0} : costAt(i, type);
    }
    return g;
}
HeightGrid SubGrid::heights() const {
    HeightGrid g{m_cells, std::vector<i16>(m_static.size())};
    std::transform(m_static.begin(), m_static.end(), g.values.begin(), [](const Cell& c) { return c.height; });
    return g;
}
ClearanceGrid SubGrid::clearance(MovementTypeId type) const {
    MovementCostGrid costs = movementCosts(type);
    const usize w = m_cells.width;
    // 오른쪽 아래에서 거꾸로: 한 변 = 1 + min(오른쪽, 아래, 대각선)
    for (usize i = costs.values.size(); i-- > 0;) {
        u16& v = costs.values[i];
        if (v == 0) {
            continue;
        }
        const bool right = i % w + 1 < w;
        const bool down = i + w < costs.values.size();
        const u32 side = right && down ? std::min({costs.values[i + 1], costs.values[i + w], costs.values[i + w + 1]}) : 0u;
        v = static_cast<u16>(std::min<u32>(side + 1, 0xFFFF));
    }
    return {costs.region, std::move(costs.values)};
}

usize SubGrid::memoryBytes() const noexcept {
    return sizeof(*this) + m_static.capacity() * sizeof(Cell) + m_count.capacity() * sizeof(u16) + m_blocked.capacity() * sizeof(u32) +
           m_rules.capacity() * sizeof(TerrainRule) + m_blockers.capacity() * sizeof(BlockerSlot) + m_freeBlockers.capacity() * sizeof(u32);
}

} // namespace tiloryta
