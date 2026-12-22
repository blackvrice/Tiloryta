#include <algorithm>
#include <cmath>

#include <tiloryta/rendering/RenderData.hpp>

#include "core/Internal.hpp"

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {
namespace {
// 등록된 그림이 칸을 벗어나는 만큼 (월드 단위)
struct Overflow {
    f64 x = 0.0;
    f64 y = 0.0;
};
Overflow overflowOf(const GridLayout& l, const TilesetRegistry& tilesets, f64 unitsPerPixel) noexcept {
    Overflow o;
    for (u16 id = 1; id <= TilesetId::kMax; ++id) {
        const Tileset* t = tilesets.find(TilesetId{id});
        if (t == nullptr) {
            continue;
        }
        const f64 side = std::max(t->maxTileSize().width, t->maxTileSize().height) * unitsPerPixel; // 90도 돌면 가로세로가 바뀐다
        o.x = std::max(o.x, side - l.tileWidth);
        o.y = std::max(o.y, side - l.tileHeight);
    }
    return o;
}
u64 orderOf(GridType type, TileCoord c) noexcept {
    // 좌표 절댓값 ≤ 2^30 이므로 합은 2^31 이하
    const i64 major = type == GridType::Isometric ? i64{c.x} + c.y : i64{c.y};
    return (static_cast<u64>(major + (i64{1} << 32)) << 31) | static_cast<u64>(i64{c.x} + kMaxTileCoord);
}
WorldRect placed(const CoordinateConverter& conv, TileCoord c, const TileInstance& t, SizeU size, const RenderOptions& o) noexcept {
    const GridLayout& l = conv.layout();
    const WorldCoord at = conv.tileToWorld(c);
    f64 w = size.width * o.unitsPerPixel;
    f64 h = size.height * o.unitsPerPixel;
    if (t.transform.rotation() % 2 == 1) {
        std::swap(w, h);
    }
    return {at.x, at.y + l.tileHeight - h - t.height * o.heightOffset, w, h};
}
struct Resolved {
    const Tileset* set = nullptr;
    const TileDefinition* drawn = nullptr; // 애니메이션을 적용한 정의
    bool animated = false;
};
Resolved resolve(const TilesetRegistry& tilesets, TileId id, u64 timeMs) noexcept {
    Resolved r;
    r.set = tilesets.find(id.tileset());
    const TileDefinition* d = r.set == nullptr ? nullptr : r.set->find(id.local());
    r.drawn = d;
    if (d != nullptr && !d->animation.empty()) {
        r.animated = true;
        if (const auto local = d->animation.localAt(timeMs)) {
            r.drawn = r.set->find(*local);
        }
    }
    return r;
}
bool drawable(const Tilemap& map, const Layer& l, const RenderOptions& o) noexcept {
    return l.tiles() != nullptr && (o.includeHidden || map.isLayerVisible(l.id())) &&
           (o.layers.empty() || std::find(o.layers.begin(), o.layers.end(), l.id()) != o.layers.end());
}
Result<void> check(const WorldRect& v, const RenderOptions& o) {
    if (!(v.width > 0.0) || !(v.height > 0.0) || !std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.width) || !std::isfinite(v.height)) {
        return makeError(ErrorCode::InvalidArgument, "viewport must be finite and not empty");
    }
    if (!(o.unitsPerPixel > 0.0) || !std::isfinite(o.unitsPerPixel) || !std::isfinite(o.heightOffset) || o.maxHeight < 0) {
        return makeError(ErrorCode::InvalidArgument, "render options are not valid");
    }
    return {};
}
} // namespace

struct RenderBuilder {
    using Item = TileRenderData::Item;
    static void begin(TileRenderData& d) noexcept { d.m_items.clear(); }
    static usize pending(const TileRenderData& d) noexcept { return d.m_items.size(); }
    // origin: 결과 좌표의 원점. 겹칠 수 있으면 overlaps 를 켠다
    static void add(TileRenderData& d, const CoordinateConverter& conv, const Resolved& r, TileCoord c, const WorldRect& at, const TileInstance& t,
                    WorldCoord origin, u8 alpha, bool& overlaps) {
        const GridLayout& l = conv.layout();
        const WorldCoord cell = conv.tileToWorld(c);
        overlaps = overlaps || at.width > l.tileWidth || at.y < cell.y || at.y + at.height > cell.y + l.tileHeight;
        Item i;
        i.order = orderOf(l.type, c);
        i.data.position = {static_cast<f32>(at.x - origin.x), static_cast<f32>(at.y - origin.y)};
        i.data.size = {static_cast<f32>(at.width), static_cast<f32>(at.height)};
        i.data.uv = r.set->uv(r.drawn->sprite);
        i.data.color.a = alpha;
        i.data.transform = t.transform.bits;
        i.tileset = r.set->id().value;
        i.texture = r.drawn->sprite.texture;
        d.m_items.push_back(i);
    }
    // 모은 타일을 정렬하고 묶는다
    static void finish(TileRenderData& d, LayerId layer, bool ordered) {
        const auto key = [](const Item& i) { return (u64{i.tileset} << 32) | i.texture; };
        const auto byOrder = [](const Item& a, const Item& b) { return a.order < b.order; };
        const auto byTexture = [&](const Item& a, const Item& b) { return key(a) != key(b) ? key(a) < key(b) : a.order < b.order; };
        if (ordered) {
            std::sort(d.m_items.begin(), d.m_items.end(), byOrder); // order 는 타일마다 다르다
        } else {
            const bool one = std::all_of(d.m_items.begin(), d.m_items.end(), [&](const Item& i) { return key(i) == key(d.m_items.front()); });
            if (!one) {
                std::sort(d.m_items.begin(), d.m_items.end(), byTexture);
            }
        }
        for (usize k = 0; k < d.m_items.size(); ++k) {
            const Item& i = d.m_items[k];
            if (k == 0 || key(d.m_items[k - 1]) != key(i)) {
                d.m_batches.push_back({layer, {static_cast<u16>(i.tileset)}, i.texture, static_cast<u32>(d.m_instances.size()), 0});
            }
            d.m_instances.push_back(i.data);
            ++d.m_batches.back().count;
        }
        d.m_items.clear();
    }
};

usize writeVertices(std::span<const TileInstanceData> in, std::span<TileVertex> out) noexcept {
    const usize n = std::min(in.size(), out.size() / 4);
    for (usize i = 0; i < n; ++i) {
        const TileInstanceData& t = in[i];
        const TileTransform transform{static_cast<u8>(t.transform)};
        constexpr std::array<Vec2, 4> corners{{{0, 0}, {1, 0}, {1, 1}, {0, 1}}};
        for (const Vec2 p : corners) { // p: 그림 안의 꼭짓점, q: 화면의 꼭짓점
            const Vec2 q = transform.apply(p);
            const usize slot = q.y < 0.5f ? (q.x < 0.5f ? 0u : 1u) : (q.x < 0.5f ? 3u : 2u);
            out[i * 4 + slot] = {{t.position.x + q.x * t.size.x, t.position.y + q.y * t.size.y},
                                 {p.x < 0.5f ? t.uv.u0 : t.uv.u1, p.y < 0.5f ? t.uv.v0 : t.uv.v1},
                                 t.color};
        }
    }
    return n * 4;
}
usize writeIndices(usize tileCount, std::span<u32> out, u32 first) noexcept {
    const usize n = std::min(tileCount, out.size() / 6);
    for (usize i = 0; i < n; ++i) {
        const u32 v = first + static_cast<u32>(i * 4);
        const std::array<u32, 6> quad{v, v + 1, v + 2, v, v + 2, v + 3};
        std::copy(quad.begin(), quad.end(), out.begin() + static_cast<std::ptrdiff_t>(i * 6));
    }
    return n * 6;
}

TileRenderRegion layerRenderRegion(const Tilemap& map, const TilesetRegistry& tilesets, LayerId layer, const WorldRect& v, const RenderOptions& o) noexcept {
    TileRenderRegion r;
    r.layer = layer;
    const Vec2 offset = map.layerOffset(layer);
    const Vec2 parallax = map.layerParallax(layer);
    r.displacement = {offset.x + (v.x + v.width / 2 - o.parallaxOrigin.x) * (1.0 - f64{parallax.x}),
                      offset.y + (v.y + v.height / 2 - o.parallaxOrigin.y) * (1.0 - f64{parallax.y})};
    r.area = {v.x - r.displacement.x, v.y - r.displacement.y, v.width, v.height};
    const GridLayout& l = map.layout();
    const Overflow over = overflowOf(l, tilesets, o.unitsPerPixel);
    const f64 lift = std::fabs(o.heightOffset) * o.maxHeight;
    // 그림은 오른쪽과 위로 넘친다 → 왼쪽과 아래의 칸을 더 본다. 마름모 · 육각형은 칸의 사각형이 겹치는 이웃도 본다
    const f64 px = l.type == GridType::Orthogonal ? 0.0 : l.tileWidth / 2;
    const f64 py = l.type == GridType::Orthogonal ? 0.0 : l.tileHeight / 2;
    const WorldRect wide{r.area.x - over.x - px, r.area.y - lift - py, r.area.width + over.x + 2 * px, r.area.height + over.y + 2 * lift + 2 * py};
    r.tiles = map.converter().tilesInWorldRect(wide);
    return r;
}

void collectVisibleChunks(const Tilemap& map, const TilesetRegistry& tilesets, const WorldRect& viewport, const RenderOptions& options,
                          std::vector<VisibleChunkList>& out) {
    out.clear();
    for (const Layer& l : map.layers()) {
        if (!drawable(map, l, options)) {
            continue;
        }
        VisibleChunkList list{l.id(), {}};
        l.tiles()->storage().forEachChunkIn(layerRenderRegion(map, tilesets, l.id(), viewport, options).tiles, [&](const TileChunk& k) {
            if (k.nonEmptyCount() != 0) {
                list.chunks.push_back(k.coord());
            }
        });
        out.push_back(std::move(list));
    }
}

std::optional<TileDrawData> makeTileDrawData(const CoordinateConverter& conv, const TilesetRegistry& tilesets, TileCoord c, const TileInstance& tile,
                                             const RenderOptions& options) noexcept {
    const Resolved r = resolve(tilesets, tile.id, options.timeMs);
    if (r.drawn == nullptr) {
        return std::nullopt;
    }
    return TileDrawData{r.drawn->id, r.drawn->sprite, placed(conv, c, tile, r.drawn->size, options), r.set->uv(r.drawn->sprite), tile.transform};
}

Result<void> buildRenderData(const Tilemap& map, const TilesetRegistry& tilesets, const WorldRect& viewport, const RenderOptions& options, TileRenderData& out) {
    return detail::guarded([&]() -> Result<void> {
        if (auto r = check(viewport, options); !r) {
            return r;
        }
        out.clear();
        const CoordinateConverter conv = map.converter();
        for (const Layer& l : map.layers()) {
            if (!drawable(map, l, options)) {
                continue;
            }
            const TileRenderRegion region = layerRenderRegion(map, tilesets, l.id(), viewport, options);
            const u8 alpha = static_cast<u8>(std::lround(map.layerOpacity(l.id()) * 255.0f));
            const WorldCoord origin{region.area.x, region.area.y};
            bool overlaps = false;
            TileId last{};
            Resolved r;
            RenderBuilder::begin(out);
            l.tiles()->storage().forEachCell(region.tiles, [&](TileCoord c, const TileInstance& t) {
                if (t.id != last) {
                    last = t.id;
                    r = resolve(tilesets, t.id, options.timeMs);
                }
                if (r.drawn == nullptr) {
                    return;
                }
                const WorldRect at = placed(conv, c, t, r.drawn->size, options);
                if (at.intersects(region.area)) {
                    RenderBuilder::add(out, conv, r, c, at, t, origin, alpha, overlaps);
                }
            });
            RenderBuilder::finish(out, l.id(), overlaps || map.layout().type != GridType::Orthogonal);
        }
        return {};
    });
}

// --- TileRenderCache -----------------------------------------------------------------------
Result<TileRenderCache::UpdateStatistics> TileRenderCache::update(const Tilemap& map, const TilesetRegistry& tilesets, const WorldRect& viewport,
                                                                  const RenderOptions& options) {
    return detail::guarded([&]() -> Result<UpdateStatistics> {
        if (auto r = check(viewport, options); !r) {
            return r.failure();
        }
        if (m_tilesetRevision != tilesets.revision() || m_unitsPerPixel != options.unitsPerPixel || m_heightOffset != options.heightOffset ||
            m_layout != map.layout()) {
            clear();
            m_tilesetRevision = tilesets.revision();
            m_unitsPerPixel = options.unitsPerPixel;
            m_heightOffset = options.heightOffset;
            m_layout = map.layout();
        }
        UpdateStatistics stats;
        m_visible.clear();
        ++m_frame;
        m_orderExact = true;
        const CoordinateConverter conv = map.converter();
        for (const Layer& l : map.layers()) {
            if (!drawable(map, l, options)) {
                continue;
            }
            const TileRenderRegion region = layerRenderRegion(map, tilesets, l.id(), viewport, options);
            const f32 opacity = map.layerOpacity(l.id());
            l.tiles()->storage().forEachChunkIn(region.tiles, [&](const TileChunk& k) {
                if (k.nonEmptyCount() == 0) {
                    return;
                }
                const TileCoord first = k.origin();
                const WorldCoord origin = conv.tileToWorld(first);
                std::unique_ptr<Entry>& e = m_chunks[Key{l.id().value, k.coord()}];
                const bool stale = e == nullptr || e->version != k.version() || std::any_of(e->animated.begin(), e->animated.end(), [&](const auto& a) {
                                       const TileDefinition* d = tilesets.find(a.first);
                                       return d == nullptr || d->animation.localAt(options.timeMs) != a.second;
                                   });
                if (stale) {
                    if (e == nullptr) {
                        e = std::make_unique<Entry>();
                    }
                    e->animated.clear();
                    m_scratch.clear();
                    RenderBuilder::begin(m_scratch);
                    bool overlaps = false;
                    TileId last{};
                    Resolved r;
                    l.tiles()->storage().forEachCell(k.region(), [&](TileCoord c, const TileInstance& t) {
                        if (t.id != last) {
                            last = t.id;
                            r = resolve(tilesets, t.id, options.timeMs);
                            if (r.animated && std::none_of(e->animated.begin(), e->animated.end(), [&](const auto& a) { return a.first == t.id; })) {
                                e->animated.emplace_back(t.id, r.drawn->id.local());
                            }
                        }
                        if (r.drawn != nullptr) {
                            RenderBuilder::add(m_scratch, conv, r, c, placed(conv, c, t, r.drawn->size, options), t, origin, 255, overlaps);
                        }
                    });
                    RenderBuilder::finish(m_scratch, l.id(), overlaps || m_layout.type != GridType::Orthogonal);
                    e->chunk.layer = l.id();
                    e->chunk.coord = k.coord();
                    e->chunk.revision = ++m_counter;
                    e->chunk.instances.assign(m_scratch.instances().begin(), m_scratch.instances().end());
                    e->chunk.batches.assign(m_scratch.batches().begin(), m_scratch.batches().end());
                    e->crossesChunks = std::any_of(e->chunk.instances.begin(), e->chunk.instances.end(), [&](const TileInstanceData& d) {
                        return f64{d.size.x} > m_layout.tileWidth || (m_layout.type == GridType::Hexagonal && f64{d.size.y} > m_layout.tileHeight);
                    });
                    e->version = k.version();
                    ++stats.rebuilt;
                } else {
                    ++stats.reused;
                }
                e->lastUsed = m_frame;
                m_orderExact = m_orderExact && !e->crossesChunks;
                m_visible.push_back({&e->chunk, {static_cast<f32>(origin.x - region.area.x), static_cast<f32>(origin.y - region.area.y)}, opacity});
            });
        }
        return stats;
    });
}
usize TileRenderCache::evictInvisible() {
    return std::erase_if(m_chunks, [&](const auto& e) { return e.second->lastUsed != m_frame; });
}
void TileRenderCache::clear() noexcept {
    m_visible.clear();
    m_chunks.clear();
}
usize TileRenderCache::memoryBytes() const noexcept {
    usize n = sizeof(*this) + m_visible.capacity() * sizeof(Visible);
    for (const auto& [key, e] : m_chunks) {
        n += sizeof(Entry) + sizeof(key) + e->chunk.instances.capacity() * sizeof(TileInstanceData) + e->chunk.batches.capacity() * sizeof(TileRenderBatch);
    }
    return n;
}

} // namespace tiloryta
