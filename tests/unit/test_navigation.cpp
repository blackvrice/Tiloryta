#include "TestUtil.hpp"
using namespace testutil;

TEST_CASE("navigation: 합친 사각형이 켜진 셀을 정확히 한 번씩 덮는다") {
    Rng rng(31);
    for (int round = 0; round < 40; ++round) {
        BitGrid bits({rng.range(-50, 50), rng.range(-50, 50), static_cast<u32>(rng.range(1, 90)), static_cast<u32>(rng.range(1, 40))});
        const TileRegion r = bits.region();
        const int density = rng.range(5, 95);
        for (i64 y = r.y; y < r.bottom(); ++y) {
            for (i64 x = r.x; x < r.right(); ++x) {
                bits.set(GridCoord{static_cast<i32>(x), static_cast<i32>(y)}, rng.chance(density));
            }
        }
        std::vector<TileRegion> rects;
        mergeRegions(bits, rects);
        BitGrid seen(r);
        u64 area = 0;
        for (const TileRegion& k : rects) {
            area += k.cellCount();
            for (i64 y = k.y; y < k.bottom(); ++y) {
                for (i64 x = k.x; x < k.right(); ++x) {
                    seen.set(GridCoord{static_cast<i32>(x), static_cast<i32>(y)}, true);
                }
            }
        }
        CHECK(seen == bits);
        CHECK(area == bits.count());
    }
}
TEST_CASE("navigation: 충돌 모양") {
    World w;
    Tilemap m = makeMap(16, 16);
    const LayerId l = *m.addTileLayer("g");
    REQUIRE(m.fillRegion(l, {2, 2, 4, 3}, {World::id(World::kWall), {}, {}, 0}));
    REQUIRE(m.setTile(l, {8, 8}, {World::id(World::kHalf), TileTransform::make(1), {}, 0}));
    REQUIRE(m.setTile(l, {9, 9}, World::id(World::kTriangle)));
    REQUIRE(m.setTile(l, {0, 0}, World::id(World::kSea))); // 지형은 충돌이 아니다
    const MapQuery q(m, w.tilesets, w.terrains);
    auto g = CollisionGrid::build(q);
    REQUIRE(g);
    CHECK(g->full().count() == 12);
    CHECK(g->partial().count() == 2);
    CHECK_FALSE(g->isSolid({0, 0}));
    CollisionShapes s = g->shapes(q);
    REQUIRE(s.rects.size() == 2);
    CHECK(s.rects[0].bounds == WorldRect{64, 64, 128, 96});
    CHECK(s.rects[0].tiles == TileRegion{2, 2, 4, 3});
    CHECK(s.rects[1].bounds == WorldRect{256, 256, 32, 16}); // 왼쪽 반 → 시계 방향 90도 → 위쪽 반
    REQUIRE(s.polygons.size() == 1);
    CHECK(s.polygons[0].points[1] == WorldCoord{320, 288});
    REQUIRE(m.eraseTile(l, {3, 3}));
    CHECK(g->update(q, {0, 0, 16, 16}) == TileRegion{3, 3, 1, 1});
    CHECK(g->full().count() == 11);

    auto iso = TilemapBuilder("i").size(8, 8).grid(GridType::Isometric).tileSize(64, 32).layer("g").build();
    REQUIRE(iso->fillRegion(iso->layers()[0].id(), {1, 1, 2, 2}, {World::id(World::kWall), {}, {}, 0}));
    const MapQuery iq(*iso, w.tilesets, w.terrains);
    s = CollisionGrid::build(iq)->shapes(iq);
    REQUIRE(s.polygons.size() == 1);
    CHECK(s.polygons[0].points == std::vector<WorldCoord>{{0, 32}, {64, 64}, {0, 96}, {-64, 64}});
    auto hex = TilemapBuilder("h").size(8, 8).grid(GridType::Hexagonal).layer("g").build();
    REQUIRE(hex->fillRegion(hex->layers()[0].id(), {1, 1, 2, 2}, {World::id(World::kWall), {}, {}, 0}));
    const MapQuery hq(*hex, w.tilesets, w.terrains);
    s = CollisionGrid::build(hq)->shapes(hq);
    CHECK(s.polygons.size() == 4);
    CHECK(s.polygons[0].points.size() == 6);
    Tilemap inf = infiniteMap();
    CHECK_FALSE(CollisionGrid::build(MapQuery(inf, w.tilesets, w.terrains)));
}
TEST_CASE("navigation: 비용 표의 부분 갱신이 전체 계산과 같다") {
    World w;
    Tilemap m = makeMap(24, 24);
    const LayerId l = *m.addTileLayer("g");
    REQUIRE(m.fillRegion(l, {0, 0, 24, 24}, {World::id(World::kGrass), {}, {}, 0}));
    const auto query = [&] { return MapQuery(m, w.tilesets, w.terrains); };
    auto sub = SubGrid::create(query());
    REQUIRE(sub);
    std::vector<NavigationGrid> grids;
    for (const u32 size : {1u, 3u}) {
        for (const MovementTypeId t : {w.ground, w.water}) {
            grids.push_back(*NavigationGrid::build(*sub, {t, size, true}));
        }
    }
    CHECK(grids[0].cell({5, 5}).cost == 10);
    CHECK(grids[0].cell({-1, 0}).cost == 0);
    CHECK(grids[2].cell({94, 0}).cost == 0); // 폭 3 유닛이 밖으로 나간다
    CHECK(grids[2].cell({93, 0}).cost == 10);
    Rng rng(9);
    std::vector<BlockerId> live;
    for (int i = 0; i < 80; ++i) {
        if (rng.chance(40)) {
            const TileCoord c{rng.range(0, 23), rng.range(0, 23)};
            REQUIRE(m.setTile(l, c, World::id(static_cast<u32>(rng.range(0, 6)))));
            REQUIRE(sub->refresh(query(), {c.x, c.y, 1, 1}));
        } else if (rng.chance(70) || live.empty()) {
            const auto id = sub->addBlocker({{rng.range(0, 80), rng.range(0, 80), 7, 5}, TerrainMask::of(w.ground), true, 0});
            REQUIRE(id);
            live.push_back(*id);
        } else {
            REQUIRE(sub->removeBlocker(live.back()));
            live.pop_back();
        }
        for (NavigationGrid& g : grids) {
            g.update(*sub, sub->dirtyRegion());
            const auto full = NavigationGrid::build(*sub, g.options());
            CHECK(std::equal(g.view().cells.begin(), g.view().cells.end(), full->view().cells.begin()));
        }
        sub->clearDirty();
    }
    for (NavigationGrid& g : grids) {
        CHECK(g.update(*sub, g.region()).empty());
    }
}
TEST_CASE("navigation: 이어진 영역과 다리") {
    World w;
    Tilemap m = makeMap(16, 16);
    const LayerId base = *m.addTileLayer("base");
    const LayerId top = *m.addTileLayer("top");
    REQUIRE(m.fillRegion(base, {0, 0, 16, 16}, {World::id(World::kGrass), {}, {}, 0}));
    REQUIRE(m.fillRegion(base, {7, 0, 2, 16}, {World::id(World::kSea), {}, {}, 0})); // 강
    const auto regions = [&](MovementTypeId t) {
        const auto sub = SubGrid::create(MapQuery(m, w.tilesets, w.terrains));
        return findNavigationRegions(*NavigationGrid::build(*sub, {t, 1, true}));
    };
    auto r = regions(w.ground);
    CHECK(r.regions.size() == 2);
    CHECK_FALSE(r.connected({0, 0}, {63, 63}));
    CHECK(r.regions[0].cellCount == 28 * 64);
    CHECK(r.regions[1].bounds == GridRegion{36, 0, 28, 64});
    CHECK(regions(w.water).regions.size() == 1);
    REQUIRE(m.fillRegion(top, {7, 5, 2, 1}, {World::id(World::kBridge), {}, {}, 0}));
    r = regions(w.ground);
    CHECK(r.regions.size() == 1);
    CHECK(r.connected({0, 0}, {63, 63}));
}
TEST_CASE("navigation: 보기의 축과 장애물 모양") {
    World w;
    Tilemap m = makeMap(8, 8);
    const LayerId l = *m.addTileLayer("g");
    REQUIRE(m.fillRegion(l, {0, 0, 8, 8}, {World::id(World::kGrass), {}, {}, 0}));
    auto sub = SubGrid::create(MapQuery(m, w.tilesets, w.terrains));
    REQUIRE(sub->addBlocker({{4, 8, 2, 3}, TerrainMask::all(), true, 5}));
    const auto g = NavigationGrid::build(*sub, {});
    const NavigationGridView v = g->view();
    CHECK(v.axisX == WorldCoord{8, 0});
    CHECK(v.axisY == WorldCoord{0, 8});
    CHECK(v.cells.size() == 32 * 32);
    std::vector<ObstacleData> o;
    collectObstacles(*sub, o);
    REQUIRE(o.size() == 1);
    CHECK(o[0].corners[0] == WorldCoord{32, 64});
    CHECK(o[0].corners[2] == WorldCoord{48, 88});
    CHECK(o[0].userData == 5);
    CHECK_FALSE(NavigationGrid::build(*sub, {{31}, 1, true}));
    CHECK_FALSE(NavigationGrid::build(*sub, {{0}, 0, true}));
}
TEST_CASE("navigation: 큰 유닛의 비용은 밟는 셀을 모두 훑은 최댓값이다") {
    World w;
    Rng rng(31);
    Tilemap m = makeMap(9, 7);
    const LayerId l = *m.addTileLayer("a");
    REQUIRE(m.fillRegion(l, {0, 0, 9, 7}, {World::id(World::kGrass), {}, {}, 0}));
    for (int i = 0; i < 12; ++i) {
        const TileCoord at{rng.range(0, 8), rng.range(0, 6)};
        REQUIRE(m.setTile(l, at, World::id(static_cast<u32>(rng.range(0, 5)))));
    }
    auto sub = SubGrid::create(MapQuery(m, w.tilesets, w.terrains));
    REQUIRE(sub);
    for (u32 k = 1; k <= 30; ++k) {
        CAPTURE(k);
        auto nav = NavigationGrid::build(*sub, {w.ground, k, true});
        REQUIRE(nav);
        for (int step = 0; step < 3; ++step) {
            const GridRegion& r = sub->region();
            u32 wrong = 0;
            for (i32 y = 0; y < static_cast<i32>(r.height); ++y) {
                for (i32 x = 0; x < static_cast<i32>(r.width); ++x) {
                    u16 expected = 1;
                    for (i32 dy = 0; dy < static_cast<i32>(k); ++dy) {
                        for (i32 dx = 0; dx < static_cast<i32>(k); ++dx) {
                            const u16 c = sub->movementCost({x + dx, y + dy}, w.ground);
                            expected = c == 0 || expected == 0 ? u16{0} : std::max(expected, c);
                        }
                    }
                    wrong += nav->cell({x, y}).cost != expected ? 1u : 0u;
                }
            }
            REQUIRE(wrong == 0);
            const GridCoord at{rng.range(0, 30), rng.range(0, 20)};
            REQUIRE(sub->addBlocker({{at.x, at.y, 3, 2}, TerrainMask::all(), true, 0}));
            nav->update(*sub, {at.x, at.y, 3, 2});
        }
    }
}
