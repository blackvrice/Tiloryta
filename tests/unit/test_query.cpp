#include <cmath>

#include "TestUtil.hpp"
using namespace testutil;

TEST_CASE("query: 무작위 맵의 조회가 전수 탐색과 같다") {
    World w;
    for (const auto type : {GridType::Orthogonal, GridType::Isometric, GridType::Hexagonal}) {
        auto built = TilemapBuilder("q").bounds({-40, -30, 90, 70}).chunkSize(16).grid(type).tileSize(32, 16).layer("g").build();
        REQUIRE(built);
        Tilemap& m = *built;
        const LayerId l = m.layers()[0].id();
        Rng rng(static_cast<u64>(type) + 1);
        for (int i = 0; i < 2500; ++i) {
            REQUIRE(m.setTile(l, {rng.range(-40, 49), rng.range(-30, 39)}, World::id(static_cast<u32>(rng.range(0, 8)))));
        }
        const MapQuery q(m, w.tilesets, w.terrains);
        const CoordinateConverter conv = m.converter();
        const auto brute = [&](auto&& pred) {
            std::vector<TileCoord> v;
            for (i32 y = -30; y < 40; ++y) {
                for (i32 x = -40; x < 50; ++x) {
                    if (const TileInstance t = m.getTile(l, {x, y}); !t.isEmpty() && pred(TileCoord{x, y}, t)) {
                        v.push_back({x, y});
                    }
                }
            }
            return v;
        };
        const auto sorted = [](std::span<const TileHit> hits) {
            std::vector<TileCoord> v;
            for (const TileHit& h : hits) {
                v.push_back(h.coord);
            }
            std::sort(v.begin(), v.end(), [](TileCoord a, TileCoord b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
            return v;
        };
        std::vector<TileHit> buffer(8000);
        for (int i = 0; i < 40; ++i) {
            const TileRegion r{rng.range(-60, 50), rng.range(-50, 40), static_cast<u32>(rng.range(0, 60)), static_cast<u32>(rng.range(0, 60))};
            auto n = q.getTilesInRect(l, r, buffer);
            CHECK(n.written == n.total);
            CHECK(sorted({buffer.data(), n.written}) == brute([&](TileCoord c, const TileInstance&) { return r.contains(c); }));

            const TileCoord center{rng.range(-45, 55), rng.range(-35, 45)};
            const f64 radius = rng.range(0, 150) / 10.0;
            n = q.getTilesInCircle(l, center, radius, buffer);
            CHECK(sorted({buffer.data(), n.written}) == brute([&](TileCoord c, const TileInstance&) {
                      return type == GridType::Hexagonal ? conv.gridDistance(center, c) <= static_cast<u32>(radius)
                                                         : std::hypot(c.x - center.x, c.y - center.y) <= radius;
                  }));

            const WorldRect view{rng.range(-1500, 1500) + 0.5, rng.range(-900, 900) + 0.5, static_cast<f64>(rng.range(1, 900)), static_cast<f64>(rng.range(1, 600))};
            n = q.getVisibleTiles(l, view, buffer);
            const auto visible = brute([&](TileCoord c, const TileInstance&) { return conv.tileBounds(c).intersects(view); });
            CHECK(sorted({buffer.data(), n.written}) == visible);
            std::vector<ChunkCoord> chunks;
            q.getVisibleChunks(l, view, chunks);
            for (const TileCoord c : visible) {
                CHECK(std::find(chunks.begin(), chunks.end(), conv.tileToChunk(c)) != chunks.end());
            }
        }
        const auto n = q.findTilesById(l, World::id(3), buffer);
        CHECK(sorted({buffer.data(), n.written}) == brute([&](TileCoord, const TileInstance& t) { return t.id == World::id(3); }));
        const auto small = q.findTilesById(l, World::id(3), std::span(buffer).first(2));
        CHECK(small.written == 2);
        CHECK(small.total == n.total);
    }
}
TEST_CASE("query: 선은 이웃한 타일로 이어지고 양 끝을 포함한다") {
    for (const auto type : {GridType::Orthogonal, GridType::Isometric, GridType::Hexagonal}) {
        GridLayout layout;
        layout.type = type;
        const CoordinateConverter c(layout);
        Rng rng(4);
        for (int i = 0; i < 300; ++i) {
            const TileCoord a{rng.range(-30, 30), rng.range(-30, 30)};
            const TileCoord b{rng.range(-30, 30), rng.range(-30, 30)};
            std::vector<TileCoord> line;
            forEachTileOnLine(c, a, b, [&](TileCoord t) { line.push_back(t); });
            CHECK(line.front() == a);
            CHECK(line.back() == b);
            CHECK(line.size() == c.gridDistance(a, b, Neighborhood::EdgeAndCorner) + 1);
            for (usize k = 1; k < line.size(); ++k) {
                CHECK(c.gridDistance(line[k - 1], line[k], Neighborhood::EdgeAndCorner) == 1);
            }
        }
    }
}
TEST_CASE("query: 이웃은 맵 안의 것만") {
    World w;
    Tilemap m = makeMap(4, 4);
    const MapQuery q(m, w.tilesets, w.terrains);
    CHECK(q.getNeighbors({0, 0}).count == 2);
    CHECK(q.getNeighbors({0, 0}, Neighborhood::EdgeAndCorner).count == 3);
    CHECK(q.getNeighbors({1, 1}, Neighborhood::EdgeAndCorner).count == 8);
}
TEST_CASE("query: 게임 속성은 레이어를 위에서부터 합친다") {
    World w;
    Tilemap m = makeMap(16, 16);
    const LayerId base = *m.addTileLayer("base");
    const LayerId top = *m.addTileLayer("top");
    const LayerId deny = *m.addPropertyLayer("deny");
    REQUIRE(m.fillRegion(base, {0, 0, 16, 16}, {World::id(World::kGrass), {}, {}, 2}));
    REQUIRE(m.setTile(base, {1, 0}, World::id(World::kSea)));
    REQUIRE(m.setTile(base, {2, 0}, World::id(World::kSea)));
    REQUIRE(m.setTile(top, {2, 0}, World::id(World::kBridge)));
    REQUIRE(m.setTile(top, {3, 0}, World::id(World::kWall)));
    REQUIRE(m.setTile(top, {4, 0}, World::id(World::kDecor)));
    REQUIRE(m.setTile(top, {5, 0}, {World::id(World::kDecor), {}, TileFlags::BlocksBuilding, 0}));
    REQUIRE(m.setTile(base, {6, 0}, World::id(World::kRock)));
    REQUIRE(m.setValue(deny, {7, 0}, 1));
    REQUIRE(m.eraseTile(base, {8, 0}));
    MapQueryOptions o;
    o.buildingBlockLayers = {deny};
    const MapQuery q(m, w.tilesets, w.terrains, o);
    CHECK(q.getTerrain({0, 0}) == w.grass);
    CHECK(q.getMovementCost({0, 0}, w.ground) == 10);
    CHECK(q.isBuildable({0, 0}));
    CHECK(q.getCell({0, 0}).height == 2);
    CHECK_FALSE(q.isWalkable({1, 0}, w.ground));
    CHECK(q.isWalkable({1, 0}, w.water));
    CHECK(q.getMovementCost({2, 0}, w.ground) == 5); // 다리
    CHECK_FALSE(q.isBuildable({2, 0}));
    CHECK_FALSE(q.isWalkable({3, 0}, w.air)); // 단단한 벽
    CHECK(q.getTerrain({4, 0}) == w.grass);   // 장식은 지형을 가리지 않는다
    CHECK(q.isBuildable({4, 0}));
    CHECK_FALSE(q.isBuildable({5, 0}));
    CHECK(q.isWalkable({5, 0}, w.ground));
    CHECK(q.getCell({6, 0}).height == 3);
    CHECK_FALSE(q.isBuildable({7, 0}));
    CHECK(q.isWalkable({7, 0}, w.ground));
    CHECK_FALSE(q.isWalkable({8, 0}, w.ground));
    CHECK_FALSE(q.isWalkable({-1, 0}, w.ground));
    CHECK_FALSE(q.tryGetTile(base, {-1, 0}));
    CHECK(q.getTile(top, {2, 0}).definition->metadata.name == "bridge");

    TileOverride ov;
    ov.movementCost = u16{99};
    ov.buildable = false;
    REQUIRE(ov.properties.set("ore", 5));
    REQUIRE(m.setOverride(base, {0, 0}, ov));
    CHECK(q.getMovementCost({0, 0}, w.ground) == 99);
    CHECK_FALSE(q.isBuildable({0, 0}));
    std::vector<TileHit> hits(4);
    CHECK(q.findTilesByProperty(base, "ore", PropertyValue(i64{5}), hits).total == 1);
    CHECK(hits[0].coord == TileCoord{0, 0});
    ov = {};
    ov.movementCost = u16{0};
    REQUIRE(m.setOverride(base, {0, 0}, ov));
    CHECK_FALSE(q.isWalkable({0, 0}, w.air));
}
