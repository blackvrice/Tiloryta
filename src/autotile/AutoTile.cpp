#include <algorithm>
#include <bit>

#include <tiloryta/autotile/AutoTile.hpp>

#include "core/Internal.hpp"

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {
namespace {
struct BlobTable {
    std::array<u8, 256> index{};
    std::array<NeighborMask, kBlobPatternCount> mask{};
};
constexpr BlobTable makeBlobTable() {
    BlobTable t;
    u32 n = 0;
    for (u32 m = 0; m < 256; ++m) {
        if (reduceCorners(static_cast<NeighborMask>(m)) == m) {
            t.index[m] = static_cast<u8>(n);
            t.mask[n++] = static_cast<NeighborMask>(m);
        }
    }
    for (u32 m = 0; m < 256; ++m) {
        t.index[m] = t.index[reduceCorners(static_cast<NeighborMask>(m))];
    }
    return t;
}
constexpr BlobTable kBlob = makeBlobTable();
static_assert(kBlob.mask[46] == 255 && kBlob.mask[0] == 0);

struct Offset {
    i32 x, y;
    NeighborMask bit;
};
constexpr std::array<Offset, 8> kOffsets{{{0, -1, neighbor::N}, {1, 0, neighbor::E}, {0, 1, neighbor::S}, {-1, 0, neighbor::W},
                                          {1, -1, neighbor::NE}, {1, 1, neighbor::SE}, {-1, 1, neighbor::SW}, {-1, -1, neighbor::NW}}};
constexpr TerrainId kOutside{0xFFFF};

bool connected(const AutoTileRuleSet& s, TerrainId t) noexcept {
    return t == s.terrain || (t == kOutside && s.connectsOutside) || (t.valid() && std::find(s.connects.begin(), s.connects.end(), t) != s.connects.end());
}
// at(dx, dy) → 이웃의 지형
template <class At>
NeighborMask maskOf(const AutoTileRuleSet& s, At&& at) noexcept {
    const usize n = s.mode == NeighborMode::Edges ? 4 : 8;
    u32 m = 0;
    for (usize i = 0; i < n; ++i) {
        m |= connected(s, at(kOffsets[i].x, kOffsets[i].y)) ? kOffsets[i].bit : 0u;
    }
    return reduceCorners(static_cast<NeighborMask>(m));
}
const AutoTileRule* match(const std::vector<AutoTileRule>& rules, NeighborMask m) noexcept {
    for (const AutoTileRule& r : rules) {
        if ((m & r.required) == r.required && (m & r.forbidden) == 0) {
            return &r;
        }
    }
    return nullptr;
}
template <class At>
const AutoTileRule* choose(const AutoTileRuleSet& s, At&& at) noexcept {
    const NeighborMask m = maskOf(s, at);
    const usize n = s.mode == NeighborMode::Edges ? 4 : 8;
    for (const TerrainTransition& t : s.transitions) {
        for (usize i = 0; i < n; ++i) {
            if (at(kOffsets[i].x, kOffsets[i].y) == t.to) {
                if (const AutoTileRule* r = match(t.rules, m)) {
                    return r;
                }
                break;
            }
        }
    }
    return match(s.rules, m);
}
const TileInstance& pick(const AutoTileRule& r, TileCoord c, u64 seed) noexcept {
    if (r.variants.size() == 1) {
        return r.variants[0].tile;
    }
    u64 total = 0;
    for (const AutoTileVariant& v : r.variants) {
        total += v.weight;
    }
    const u64 at = (u64{static_cast<u32>(c.y)} << 32) | static_cast<u32>(c.x);
    u64 k = detail::mix64(detail::mix64(at) ^ seed) % total;
    for (const AutoTileVariant& v : r.variants) {
        if (k < v.weight) {
            return v.tile;
        }
        k -= v.weight;
    }
    return r.variants.back().tile;
}
void sortRules(std::vector<AutoTileRule>& rules) {
    std::stable_sort(rules.begin(), rules.end(), [](const AutoTileRule& a, const AutoTileRule& b) {
        const auto bits = [](const AutoTileRule& r) { return std::popcount(static_cast<u32>(r.required | r.forbidden)); };
        return a.priority != b.priority ? a.priority > b.priority : bits(a) > bits(b);
    });
}
Result<AutoTileRuleSet> fromMasks(std::string name, TerrainId terrain, std::span<const TileInstance> tiles, NeighborMode mode, usize count) {
    if (tiles.size() != count) {
        return makeError(ErrorCode::InvalidArgument, "expected " + std::to_string(count) + " tiles, got " + std::to_string(tiles.size()), name);
    }
    AutoTileRuleSet s;
    s.name = std::move(name);
    s.terrain = terrain;
    s.mode = mode;
    for (usize i = 0; i < count; ++i) {
        const NeighborMask m = mode == NeighborMode::Edges ? static_cast<NeighborMask>(i) : blobMask(static_cast<u32>(i));
        s.rules.push_back(AutoTileRule::exact(m, mode, {{tiles[i], 1}}));
    }
    return s;
}
} // namespace

u32 blobIndex(NeighborMask mask) noexcept { return kBlob.index[mask]; }
NeighborMask blobMask(u32 index) noexcept { return kBlob.mask[std::min(index, kBlobPatternCount - 1)]; }

AutoTileRule AutoTileRule::exact(NeighborMask mask, NeighborMode mode, std::vector<AutoTileVariant> variants) {
    using namespace neighbor;
    AutoTileRule r;
    r.required = mask;
    r.variants = std::move(variants);
    // 양옆의 변이 없는 대각선은 언제나 0 이므로 조건에 넣지 않아도 된다. 넣어도 결과는 같다
    r.forbidden = static_cast<NeighborMask>((mode == NeighborMode::Edges ? Edges : 0xFF) & ~mask);
    return r;
}

Result<AutoTileRuleSet> AutoTileRuleSet::edge16(std::string name, TerrainId terrain, std::span<const TileInstance> tiles) {
    return detail::guarded([&] { return fromMasks(std::move(name), terrain, tiles, NeighborMode::Edges, 16); });
}
Result<AutoTileRuleSet> AutoTileRuleSet::blob47(std::string name, TerrainId terrain, std::span<const TileInstance> tiles) {
    return detail::guarded([&] { return fromMasks(std::move(name), terrain, tiles, NeighborMode::EdgesAndCorners, kBlobPatternCount); });
}

Result<void> AutoTileRuleSet::validate(const TilesetRegistry& tilesets) const {
    if (!terrain.valid() || terrain == kOutside) {
        return makeError(ErrorCode::ValidationFailed, "rule set needs a terrain", name);
    }
    const auto check = [&](const std::vector<AutoTileRule>& list) -> Result<void> {
        for (usize i = 0; i < list.size(); ++i) {
            const AutoTileRule& r = list[i];
            const std::string where = name + " rule " + std::to_string(i);
            if ((r.required & r.forbidden) != 0) {
                return makeError(ErrorCode::ValidationFailed, "a neighbor is both required and forbidden", where);
            }
            u64 total = 0;
            for (const AutoTileVariant& v : r.variants) {
                total += v.weight;
                const TileDefinition* d = tilesets.find(v.tile.id);
                if (d == nullptr) {
                    return makeError(ErrorCode::ValidationFailed, "rule uses a tile that is not registered", where);
                }
                if (d->properties.terrain != terrain) {
                    return makeError(ErrorCode::ValidationFailed, "rule uses a tile of another terrain", where);
                }
            }
            if (total == 0) {
                return makeError(ErrorCode::ValidationFailed, "rule has no tile to choose", where);
            }
        }
        return {};
    };
    if (auto r = check(rules); !r) {
        return r;
    }
    for (const TerrainTransition& t : transitions) {
        if (!t.to.valid() || t.to == terrain) {
            return makeError(ErrorCode::ValidationFailed, "transition needs another terrain", name);
        }
        if (auto r = check(t.rules); !r) {
            return r;
        }
    }
    return {};
}

Result<AutoTileResolver> AutoTileResolver::create(std::vector<AutoTileRuleSet> sets, const TilesetRegistry& tilesets, u64 seed) {
    return detail::guarded([&]() -> Result<AutoTileResolver> {
        AutoTileResolver r;
        for (AutoTileRuleSet& s : sets) {
            if (auto ok = s.validate(tilesets); !ok) {
                return ok.failure();
            }
            if (r.setFor(s.terrain) != nullptr) {
                return makeError(ErrorCode::AlreadyExists, "two rule sets use the same terrain", s.name);
            }
            sortRules(s.rules);
            std::stable_sort(s.transitions.begin(), s.transitions.end(),
                             [](const TerrainTransition& a, const TerrainTransition& b) { return a.priority > b.priority; });
            for (TerrainTransition& t : s.transitions) {
                sortRules(t.rules);
            }
            r.m_slots.resize(std::max(r.m_slots.size(), usize{s.terrain.value} + 1));
            r.m_sets.push_back(std::move(s));
            r.m_slots[r.m_sets.back().terrain.value] = static_cast<u32>(r.m_sets.size());
        }
        r.m_tilesets = &tilesets;
        r.m_seed = seed;
        return r;
    });
}

NeighborMask AutoTileResolver::maskAt(const Tilemap& map, LayerId layer, TileCoord c) const noexcept {
    const Layer* l = map.layer(layer);
    if (l == nullptr || l->tiles() == nullptr || !isSupported(c)) {
        return 0;
    }
    const auto at = [&](i32 dx, i32 dy) -> TerrainId {
        const TileCoord n{c.x + dx, c.y + dy};
        if (!map.bounds().contains(n)) {
            return kOutside;
        }
        if (const TileOverride* o = l->tiles()->findOverride(n); o != nullptr && o->terrain) {
            return *o->terrain;
        }
        const TileDefinition* d = m_tilesets->find(l->tiles()->get(n).id);
        return d == nullptr ? TerrainId{} : d->properties.terrain;
    };
    const AutoTileRuleSet* s = setFor(at(0, 0));
    return s == nullptr ? NeighborMask{0} : maskOf(*s, at);
}

Result<void> AutoTileResolver::resolve(const Tilemap& map, LayerId layer, const TileRegion& region, std::vector<TileWrite>& out) const {
    return detail::guarded([&]() -> Result<void> {
        const Layer* l = map.layer(layer);
        if (l == nullptr || l->tiles() == nullptr) {
            return makeError(ErrorCode::NotFound, "tile layer does not exist: " + std::to_string(layer.value), map.name());
        }
        if (map.layout().type == GridType::Hexagonal) {
            return makeError(ErrorCode::Unsupported, "auto-tiling does not support hexagonal maps", map.name());
        }
        const ChunkStorage& storage = l->tiles()->storage();
        // 청크마다 한 칸 넓은 지형 표를 만들어 계산한다
        const u32 n = storage.chunkSize();
        std::vector<TileInstance> cells(usize{n + 2} * (n + 2));
        std::vector<TerrainId> terrain(cells.size());
        TileId lastId{};
        TerrainId lastTerrain{};
        storage.forEachChunkIn(region, [&](const TileChunk& k) {
            const TileRegion inner = k.region().intersected(region);
            if (inner.empty() || k.nonEmptyCount() == 0) {
                return;
            }
            const i32 x0 = inner.x - 1;
            const i32 y0 = inner.y - 1;
            const u32 w = inner.width + 2;
            const u32 h = inner.height + 2;
            const TileRegion outer{x0, y0, w, h};
            storage.read(outer, std::span(cells).first(outer.cellCount()));
            const bool edge = map.bounds().region && !map.bounds().region->contains(outer);
            for (u32 i = 0; i < w * h; ++i) {
                const TileId id = cells[i].id;
                if (id != lastId) {
                    lastId = id;
                    const TileDefinition* d = m_tilesets->find(id);
                    lastTerrain = d == nullptr ? TerrainId{} : d->properties.terrain;
                }
                terrain[i] = lastTerrain;
                if (edge && !map.bounds().region->contains(i64{x0} + i % w, i64{y0} + i / w)) {
                    terrain[i] = kOutside;
                }
            }
            storage.forEachChunkIn(outer, [&](const TileChunk& o) {
                const TileCoord origin = o.origin();
                for (const auto& e : o.overrides()) {
                    const TileCoord c{origin.x + static_cast<i32>(e.index % n), origin.y + static_cast<i32>(e.index / n)};
                    if (e.value.terrain && outer.contains(c)) {
                        terrain[static_cast<usize>(c.y - y0) * w + static_cast<usize>(c.x - x0)] = *e.value.terrain;
                    }
                }
            });
            for (u32 y = 1; y + 1 < h; ++y) {
                for (u32 x = 1; x + 1 < w; ++x) {
                    const usize i = usize{y} * w + x;
                    const AutoTileRuleSet* s = cells[i].isEmpty() ? nullptr : setFor(terrain[i]);
                    if (s == nullptr) {
                        continue;
                    }
                    const AutoTileRule* rule = choose(*s, [&](i32 dx, i32 dy) {
                        return terrain[static_cast<usize>(static_cast<i64>(i) + i64{dy} * w + dx)];
                    });
                    if (rule == nullptr) {
                        continue;
                    }
                    const TileCoord c{x0 + static_cast<i32>(x), y0 + static_cast<i32>(y)};
                    TileInstance t = cells[i];
                    const TileInstance& v = pick(*rule, c, m_seed);
                    t.id = v.id;
                    t.transform = v.transform;
                    if (t != cells[i]) {
                        out.push_back({c, t});
                    }
                }
            }
        });
        return {};
    });
}

Result<u64> AutoTileResolver::apply(Tilemap& map, LayerId layer, const TileRegion& region) const {
    std::vector<TileWrite> writes;
    if (auto r = resolve(map, layer, region, writes); !r) {
        return r.failure();
    }
    if (auto r = map.setTiles(layer, writes); !r) {
        return r.failure();
    }
    return u64{writes.size()};
}

} // namespace tiloryta
