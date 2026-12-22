#include <cmath>

#include <tiloryta/query/MapQuery.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {
namespace {
struct Collector {
    std::span<TileHit> out;
    QueryCount count{};
    void operator()(TileCoord c, const TileInstance& t) {
        if (count.written < out.size()) {
            out[count.written++] = {c, t};
        }
        ++count.total;
    }
};
} // namespace

TileCoord hexLinePoint(const CoordinateConverter& converter, TileCoord from, TileCoord to, u32 step, u32 steps) noexcept {
    if (step == 0 || steps == 0) {
        return from;
    }
    if (step >= steps) {
        return to;
    }
    const AxialCoord a = converter.toAxial(from);
    const AxialCoord b = converter.toAxial(to);
    const f64 t = static_cast<f64>(step) / steps;
    // 정확히 가운데를 지나는 선이 한쪽으로 정해지도록 아주 조금 민다
    const f64 q = a.q + (static_cast<f64>(b.q) - a.q) * t + 1e-6;
    const f64 r = a.r + (static_cast<f64>(b.r) - a.r) * t + 2e-6;
    const f64 s = -q - r;
    f64 rq = std::floor(q + 0.5);
    f64 rr = std::floor(r + 0.5);
    const f64 rs = std::floor(s + 0.5);
    const f64 dq = std::fabs(rq - q);
    const f64 dr = std::fabs(rr - r);
    const f64 ds = std::fabs(rs - s);
    if (dq > dr && dq > ds) {
        rq = -rr - rs;
    } else if (dr > ds) {
        rr = -rq - rs;
    }
    return converter.fromAxial({static_cast<i32>(rq), static_cast<i32>(rr)});
}

MapQuery::MapQuery(const Tilemap& map, const TilesetRegistry& tilesets, const TerrainRegistry& terrains, MapQueryOptions options)
    : m_map(&map), m_tilesets(&tilesets), m_terrains(&terrains), m_options(std::move(options)), m_converter(map.converter()) {}

Tile MapQuery::getTile(LayerId layer, TileCoord c) const noexcept {
    const TileLayer* t = tiles(layer);
    if (t == nullptr) {
        return {};
    }
    const TileInstance i = t->get(c);
    return {i, m_tilesets->find(i.id), t->findOverride(c)};
}
std::optional<Tile> MapQuery::tryGetTile(LayerId layer, TileCoord c) const noexcept {
    return tiles(layer) == nullptr || !m_map->bounds().contains(c) ? std::nullopt : std::optional<Tile>(getTile(layer, c));
}

QueryCount MapQuery::getTilesInRect(LayerId layer, const TileRegion& region, std::span<TileHit> out) const {
    Collector k{out};
    forEachTileInRect(layer, region, k);
    return k.count;
}
QueryCount MapQuery::getTilesInCircle(LayerId layer, TileCoord center, f64 radius, std::span<TileHit> out) const {
    Collector k{out};
    forEachTileInCircle(layer, center, radius, k);
    return k.count;
}
QueryCount MapQuery::getTilesAlongLine(LayerId layer, TileCoord from, TileCoord to, std::span<TileHit> out) const {
    Collector k{out};
    forEachTileAlongLine(layer, from, to, k);
    return k.count;
}
QueryCount MapQuery::getVisibleTiles(LayerId layer, const WorldRect& area, std::span<TileHit> out) const {
    Collector k{out};
    forEachVisibleTile(layer, area, k);
    return k.count;
}

NeighborList MapQuery::getNeighbors(TileCoord c, Neighborhood mode) const noexcept {
    NeighborList in;
    for (const TileCoord n : m_converter.neighbors(c, mode)) {
        if (m_map->bounds().contains(n)) {
            in.coords[in.count++] = n;
        }
    }
    return in;
}

QueryCount MapQuery::findTilesById(LayerId layer, TileId id, std::span<TileHit> out) const {
    Collector k{out};
    if (const TileLayer* t = tiles(layer); t != nullptr && !id.isEmpty()) {
        t->storage().forEachChunk([&](const TileChunk& chunk) {
            t->storage().forEachCell(chunk.region(), [&](TileCoord c, const TileInstance& i) {
                if (i.id == id) {
                    k(c, i);
                }
            });
        });
    }
    return k.count;
}

QueryCount MapQuery::findTilesByProperty(LayerId layer, std::string_view key, const PropertyValue& value, std::span<TileHit> out) const {
    Collector k{out};
    const TileLayer* t = tiles(layer);
    if (t == nullptr) {
        return k.count;
    }
    TileId last{}; // 같은 타일이 이어지는 일이 많다
    bool lastMatches = false;
    t->storage().forEachChunk([&](const TileChunk& chunk) {
        t->storage().forEachCell(chunk.region(), [&](TileCoord c, const TileInstance& i) {
            if (!chunk.overrides().empty()) {
                if (const TileOverride* o = t->findOverride(c)) {
                    if (const PropertyValue* v = o->properties.find(key)) {
                        if (*v == value) {
                            k(c, i);
                        }
                        return;
                    }
                }
            }
            if (i.id != last) {
                last = i.id;
                const TileDefinition* d = m_tilesets->find(i.id);
                const PropertyValue* v = d == nullptr ? nullptr : d->properties.custom.find(key);
                lastMatches = v != nullptr && *v == value;
            }
            if (lastMatches) {
                k(c, i);
            }
        });
    });
    return k.count;
}

bool MapQuery::blockedByValue(const std::vector<LayerId>& layers, TileCoord c) const noexcept {
    return std::any_of(layers.begin(), layers.end(), [&](LayerId id) { return m_map->getValue(id, c) != 0; });
}

CellProperties MapQuery::getCell(TileCoord c) const noexcept {
    CellProperties p;
    if (!m_map->bounds().contains(c)) {
        return p;
    }
    bool tilesAllowBuilding = true;
    bool haveCost = false; // 지형이 정해지면 비용 · 높이도 그 타일의 것으로 굳는다
    i32 height = 0;
    forEachGameplayLayer([&](const TileLayer& layer) {
        const TileInstance t = layer.get(c);
        if (t.isEmpty()) {
            return true;
        }
        const TileDefinition* d = m_tilesets->find(t.id);
        const TileOverride* o = layer.findOverride(c);
        TerrainId terrain = d != nullptr ? d->properties.terrain : TerrainId{};
        u16 cost = d != nullptr ? d->properties.movementCost : u16{0};
        bool solid = d == nullptr || d->properties.collision.kind != TileCollision::Kind::None; // 모르는 타일은 막는다
        bool buildable = d != nullptr && d->properties.buildable;
        if (o != nullptr) {
            terrain = o->terrain.value_or(terrain);
            solid = o->solid.value_or(solid);
            buildable = o->buildable.value_or(buildable);
            if (o->movementCost) {
                cost = *o->movementCost;
                solid = solid || cost == 0;
            }
        }
        p.solid = p.solid || solid || hasFlag(t.flags, TileFlags::BlocksMovement);
        tilesAllowBuilding = tilesAllowBuilding && buildable && !hasFlag(t.flags, TileFlags::BlocksBuilding);
        if (!p.terrain.valid() && (terrain.valid() || !haveCost)) {
            p.terrain = terrain;
            p.movementCost = cost;
            height = t.height;
            haveCost = true;
        }
        p.hasTile = true;
        return true;
    });
    const TerrainDefinition* terrain = m_terrains->find(p.terrain);
    if (terrain != nullptr) {
        height += terrain->properties.height;
    }
    p.height = static_cast<i16>(std::clamp(height, -32768, 32767));
    p.buildable = p.hasTile ? tilesAllowBuilding && (terrain != nullptr ? terrain->properties.buildable : !p.terrain.valid()) : m_options.emptyIsBuildable;
    p.solid = p.solid || (!p.hasTile && !m_options.emptyIsWalkable) || blockedByValue(m_options.movementBlockLayers, c);
    p.buildable = p.buildable && !blockedByValue(m_options.buildingBlockLayers, c);
    return p;
}

CellCollision MapQuery::getCollision(TileCoord c) const noexcept {
    CellCollision out;
    if (!m_map->bounds().contains(c)) {
        return out;
    }
    out.full = blockedByValue(m_options.movementBlockLayers, c);
    forEachGameplayLayer([&](const TileLayer& layer) {
        const TileInstance i = layer.get(c);
        if (i.isEmpty()) {
            return true;
        }
        const TileDefinition* d = m_tilesets->find(i.id);
        const TileOverride* o = layer.findOverride(c);
        if (d == nullptr || hasFlag(i.flags, TileFlags::BlocksMovement) ||
            (o != nullptr && (o->movementCost == std::optional<u16>(u16{0}) || o->solid == std::optional<bool>(true)))) {
            out.full = true;
        } else if (const TileCollision& k = d->properties.collision;
                   k.kind != TileCollision::Kind::None && !(o != nullptr && o->solid == std::optional<bool>(false))) {
            if (k.kind == TileCollision::Kind::Full || out.count == out.shapes.size()) {
                out.full = true;
            } else {
                out.shapes[out.count++] = {&k, i.transform};
            }
        }
        return !out.full;
    });
    return out;
}

u16 MapQuery::getMovementCost(TileCoord c, MovementTypeId type) const noexcept {
    const CellProperties p = getCell(c);
    if (p.solid || !m_map->bounds().contains(c)) {
        return 0;
    }
    if (!p.terrain.valid()) {
        return p.movementCost != 0 ? p.movementCost : u16{1};
    }
    const u16 terrain = m_terrains->movementCost(p.terrain, type);
    return terrain != 0 && p.movementCost != 0 ? p.movementCost : terrain;
}
bool MapQuery::blocksVision(TileCoord c) const noexcept {
    const TerrainDefinition* t = m_terrains->find(getTerrain(c));
    return t != nullptr && t->properties.blocksVision;
}
bool MapQuery::blocksProjectiles(TileCoord c) const noexcept {
    const TerrainDefinition* t = m_terrains->find(getTerrain(c));
    return t != nullptr && t->properties.blocksProjectiles;
}

TileRegion MapQuery::visibleRegion(const WorldRect& a) const noexcept {
    const GridLayout& l = m_map->layout();
    return m_converter.tilesInWorldRect(
        l.type == GridType::Orthogonal ? a : WorldRect{a.x - l.tileWidth / 2, a.y - l.tileHeight / 2, a.width + l.tileWidth, a.height + l.tileHeight});
}
void MapQuery::getVisibleChunks(LayerId layer, const WorldRect& area, std::vector<ChunkCoord>& out) const {
    out.clear();
    if (const TileLayer* t = tiles(layer)) {
        t->storage().forEachChunkIn(visibleRegion(area), [&](const TileChunk& k) {
            if (m_converter.regionBounds(k.region()).intersects(area)) {
                out.push_back(k.coord());
            }
        });
    }
}

} // namespace tiloryta
