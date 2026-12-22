#pragma once
// 맵 조회. 정의가 필요한 질문 (지형 · 비용 · 건설) 은 맵 + 레지스트리를 함께 본다.
//
// - 결과는 콜백 (forEach…) 이나 호출자의 버퍼로 준다. 버퍼 함수는 넘친 만큼도 total 에 센다.
// - 이 객체는 참조만 가진다. 맵 · 레지스트리보다 오래 살면 안 된다. 만드는 비용은 작다.
// - 타일의 순서는 청크 (y, x) 순, 청크 안에서는 행 우선이다.
//
// 셀의 게임 속성 (docs/TERRAIN_SYSTEM.md):
//   지형    지형이 있는 타일 가운데 맨 위의 것 (물 위의 다리는 다리가 된다). 표시 여부는 보지 않는다
//   비용    그 타일의 movementCost, 0 이면 지형의 비용, 지형도 없으면 1
//   막힘    어느 레이어든 충돌 모양이 있거나 (타일 단위에서는 일부만 막아도 막힘) BlocksMovement · solid
//   건설    모든 타일과 지형이 허락해야 한다

#include <tiloryta/map/Tilemap.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

struct MapQueryOptions {
    std::vector<LayerId> layers;               // 게임 속성을 읽을 타일 레이어. 비어 있으면 모든 타일 레이어
    std::vector<LayerId> movementBlockLayers;  // 속성 레이어: 0 이 아닌 셀은 막힌다
    std::vector<LayerId> buildingBlockLayers;  // 속성 레이어: 0 이 아닌 셀은 건설할 수 없다
    bool emptyIsWalkable = false;              // 타일이 하나도 없는 셀
    bool emptyIsBuildable = false;
};

struct CellProperties {
    bool hasTile = false;
    TerrainId terrain{};
    u16 movementCost = 0; // 0 = 지형의 비용
    bool solid = false;
    bool buildable = false;
    i16 height = 0; // 맨 위 지형 타일의 높이 + 지형 높이 (i16 로 자른다)
    friend bool operator==(const CellProperties&, const CellProperties&) = default;
};

// 셀을 막는 것. 타일이 없는 셀은 막는 것이 없다 (비어 있는 셀을 막힌 것으로 볼지는 emptyIsWalkable 이 정한다)
struct CellCollision {
    struct Shape {
        const TileCollision* collision = nullptr; // Rects 또는 Polygon. 타일셋이 가진 데이터를 가리킨다
        TileTransform transform{};
    };
    bool full = false; // 칸 전체. 참이면 shapes 는 뜻이 없다
    u32 count = 0;
    std::array<Shape, 16> shapes{}; // 더 많이 겹치면 full 로 본다
    [[nodiscard]] bool any() const noexcept { return full || count != 0; }
};

struct TileHit {
    TileCoord coord{};
    TileInstance tile{};
    friend bool operator==(const TileHit&, const TileHit&) = default;
};
struct QueryCount {
    usize written = 0;
    usize total = 0; // 버퍼가 모자라면 written 보다 크다
};

// 두 타일을 잇는 선 위의 타일 (양 끝 포함). Orthogonal · Isometric 은 Bresenham, Hexagonal 은 cube 보간. fn(TileCoord)
template <class F>
void forEachTileOnLine(const CoordinateConverter& converter, TileCoord from, TileCoord to, F&& fn);
[[nodiscard]] TileCoord hexLinePoint(const CoordinateConverter& converter, TileCoord from, TileCoord to, u32 step, u32 steps) noexcept;

class MapQuery {
public:
    MapQuery(const Tilemap& map, const TilesetRegistry& tilesets, const TerrainRegistry& terrains, MapQueryOptions options = {});

    [[nodiscard]] const Tilemap& map() const noexcept { return *m_map; }
    [[nodiscard]] const TilesetRegistry& tilesets() const noexcept { return *m_tilesets; }
    [[nodiscard]] const TerrainRegistry& terrains() const noexcept { return *m_terrains; }
    [[nodiscard]] const MapQueryOptions& options() const noexcept { return m_options; }

    // --- 타일 ---
    // 없으면 빈 타일
    [[nodiscard]] Tile getTile(LayerId layer, TileCoord c) const noexcept;
    // 타일 레이어가 아니거나 맵 밖이면 nullopt. 만들어지지 않은 영역은 빈 타일이다 (구분은 Tilemap::lookupTile)
    [[nodiscard]] std::optional<Tile> tryGetTile(LayerId layer, TileCoord c) const noexcept;

    // fn(TileCoord, const TileInstance&). 비어 있지 않은 타일만
    template <class F>
    void forEachTileInRect(LayerId layer, const TileRegion& region, F&& fn) const {
        if (const TileLayer* t = tiles(layer)) {
            t->storage().forEachCell(region, fn);
        }
    }
    // Orthogonal · Isometric: 타일 중심 거리 (타일 단위) ≤ radius. Hexagonal: Hex 거리 ≤ radius
    template <class F>
    void forEachTileInCircle(LayerId layer, TileCoord center, f64 radius, F&& fn) const {
        if (!(radius >= 0.0)) {
            return;
        }
        const u32 reach = static_cast<u32>(std::min(radius, f64{kMaxTileCoord}));
        const bool hex = m_map->layout().type == GridType::Hexagonal;
        forEachTileInRect(layer, TileRegion{center.x, center.y, 1, 1}.expanded(reach + (hex ? 1u : 0u)), [&](TileCoord c, const TileInstance& t) {
            const f64 dx = static_cast<f64>(c.x) - center.x;
            const f64 dy = static_cast<f64>(c.y) - center.y;
            if (hex ? m_converter.gridDistance(center, c) <= reach : dx * dx + dy * dy <= radius * radius) {
                fn(c, t);
            }
        });
    }
    template <class F>
    void forEachTileAlongLine(LayerId layer, TileCoord from, TileCoord to, F&& fn) const {
        if (const TileLayer* t = tiles(layer)) {
            forEachTileOnLine(m_converter, from, to, [&](TileCoord c) {
                if (const TileInstance i = t->get(c); !i.isEmpty()) {
                    fn(c, i);
                }
            });
        }
    }
    QueryCount getTilesInRect(LayerId layer, const TileRegion& region, std::span<TileHit> out) const;
    QueryCount getTilesInCircle(LayerId layer, TileCoord center, f64 radius, std::span<TileHit> out) const;
    QueryCount getTilesAlongLine(LayerId layer, TileCoord from, TileCoord to, std::span<TileHit> out) const;
    // 맵 안의 이웃 좌표
    [[nodiscard]] NeighborList getNeighbors(TileCoord c, Neighborhood mode = Neighborhood::Edge) const noexcept;
    QueryCount findTilesById(LayerId layer, TileId id, std::span<TileHit> out) const;
    // Override 의 속성이 먼저고, 없으면 정의의 속성을 본다
    QueryCount findTilesByProperty(LayerId layer, std::string_view key, const PropertyValue& value, std::span<TileHit> out) const;

    // --- 게임 속성 ---
    [[nodiscard]] CellProperties getCell(TileCoord c) const noexcept;
    [[nodiscard]] CellCollision getCollision(TileCoord c) const noexcept;
    [[nodiscard]] TerrainId getTerrain(TileCoord c) const noexcept { return getCell(c).terrain; }
    // 0 = 통과할 수 없음
    [[nodiscard]] u16 getMovementCost(TileCoord c, MovementTypeId type) const noexcept;
    [[nodiscard]] bool isWalkable(TileCoord c, MovementTypeId type) const noexcept { return getMovementCost(c, type) != 0; }
    [[nodiscard]] bool isBuildable(TileCoord c) const noexcept { return getCell(c).buildable; }
    [[nodiscard]] bool blocksVision(TileCoord c) const noexcept;
    [[nodiscard]] bool blocksProjectiles(TileCoord c) const noexcept;

    // --- 보이는 영역 ---
    // area: 레이어 좌표의 월드 사각형 (Offset · Parallax 를 뺀 값. rendering/RenderData.hpp 의 layerViewport)
    // out 을 비우고 채운다. 만들어진 청크만, (y, x) 순
    void getVisibleChunks(LayerId layer, const WorldRect& area, std::vector<ChunkCoord>& out) const;
    // 칸의 사각형이 area 와 겹치는 비어 있지 않은 타일
    template <class F>
    void forEachVisibleTile(LayerId layer, const WorldRect& area, F&& fn) const {
        const bool exact = m_map->layout().type == GridType::Orthogonal;
        forEachTileInRect(layer, visibleRegion(area), [&](TileCoord c, const TileInstance& t) {
            if (exact || m_converter.tileBounds(c).intersects(area)) {
                fn(c, t);
            }
        });
    }
    QueryCount getVisibleTiles(LayerId layer, const WorldRect& area, std::span<TileHit> out) const;

private:
    // tileBounds 가 area 와 겹치는 모든 타일을 담는다. 마름모 · 육각형은 사각형보다 작아 반 칸 넓혀 찾는다
    [[nodiscard]] TileRegion visibleRegion(const WorldRect& area) const noexcept;
    [[nodiscard]] const TileLayer* tiles(LayerId layer) const noexcept {
        const Layer* l = m_map->layer(layer);
        return l == nullptr ? nullptr : l->tiles();
    }
    template <class F>
    void forEachGameplayLayer(F&& fn) const { // 위 → 아래. fn 이 false 를 돌려주면 멈춘다
        const auto layers = m_map->layers();
        for (usize i = layers.size(); i-- > 0;) {
            const TileLayer* t = layers[i].tiles();
            if (t != nullptr &&
                (m_options.layers.empty() || std::find(m_options.layers.begin(), m_options.layers.end(), layers[i].id()) != m_options.layers.end()) &&
                !fn(*t)) {
                return;
            }
        }
    }
    [[nodiscard]] bool blockedByValue(const std::vector<LayerId>& layers, TileCoord c) const noexcept;

    const Tilemap* m_map;
    const TilesetRegistry* m_tilesets;
    const TerrainRegistry* m_terrains;
    MapQueryOptions m_options;
    CoordinateConverter m_converter;
};

template <class F>
void forEachTileOnLine(const CoordinateConverter& converter, TileCoord from, TileCoord to, F&& fn) {
    if (converter.layout().type == GridType::Hexagonal) {
        const u32 steps = converter.gridDistance(from, to);
        for (u32 i = 0; i <= steps; ++i) {
            fn(hexLinePoint(converter, from, to, i, steps));
        }
        return;
    }
    const i64 dx = to.x >= from.x ? i64{to.x} - from.x : i64{from.x} - to.x;
    const i64 dy = to.y >= from.y ? i64{to.y} - from.y : i64{from.y} - to.y;
    const i32 sx = to.x >= from.x ? 1 : -1;
    const i32 sy = to.y >= from.y ? 1 : -1;
    i64 error = dx - dy;
    TileCoord c = from;
    while (true) {
        fn(c);
        if (c == to) {
            return;
        }
        const i64 e2 = error * 2;
        if (e2 > -dy) {
            error -= dy;
            c.x += sx;
        }
        if (e2 < dx) {
            error += dx;
            c.y += sy;
        }
    }
}

} // namespace tiloryta
