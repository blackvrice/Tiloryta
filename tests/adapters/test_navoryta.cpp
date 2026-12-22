#include <navoryta/query/NavQuery.hpp>

#include <tiloryta/adapters/NavorytaAdapter.hpp>

#include "TestUtil.hpp"
using namespace testutil;

TEST_CASE("Navoryta: 비용이 그대로 옮겨지고 바뀐 영역만 갱신된다") {
    World w;
    Tilemap m = makeMap(16, 16);
    const LayerId l = *m.addTileLayer("g");
    Rng rng(1);
    for (i32 i = 0; i < 256; ++i) {
        REQUIRE(m.setTile(l, {i % 16, i / 16}, World::id(static_cast<u32>(rng.range(0, 6)))));
    }
    auto sub = SubGrid::create(MapQuery(m, w.tilesets, w.terrains));
    REQUIRE(sub);
    auto nav = NavigationGrid::build(*sub, {w.ground, 1, true});
    REQUIRE(nav);
    auto grid = toNavoryta(nav->view());
    REQUIRE(grid);
    const auto same = [&] {
        for (i32 y = 0; y < 64; ++y) {
            for (i32 x = 0; x < 64; ++x) {
                if (grid->effectiveCost(x, y) != nav->cell({x, y}).cost) {
                    return false;
                }
            }
        }
        return true;
    };
    CHECK(same());
    CHECK(grid->cellSize() == 8.0f);
    const auto c = grid->cellOf({20.0f, 9.0f, 0.0f}); // 월드 좌표가 같은 셀을 가리킨다
    CHECK(c.x == 2);
    CHECK(c.y == 1);
    const auto id = sub->addBlocker({{10, 10, 6, 6}, TerrainMask::all(), true, 0});
    REQUIRE(id);
    TileRegion changed = nav->update(*sub, sub->dirtyRegion());
    REQUIRE(updateNavoryta(*grid, nav->view(), changed));
    CHECK(same());
    REQUIRE(sub->removeBlocker(*id));
    changed = nav->update(*sub, sub->dirtyRegion());
    REQUIRE(updateNavoryta(*grid, nav->view(), changed));
    CHECK(same());
}
TEST_CASE("Navoryta: 표현할 수 없는 격자") {
    World w;
    TerrainDefinition d = *w.terrains.find(w.grass);
    d.properties.cost.base = 1000;
    REQUIRE(w.terrains.replace(d));
    Tilemap m = makeMap(4, 4);
    REQUIRE(m.fillRegion(*m.addTileLayer("g"), {0, 0, 4, 4}, {World::id(0), {}, {}, 0}));
    const auto sub = SubGrid::create(MapQuery(m, w.tilesets, w.terrains));
    const auto nav = NavigationGrid::build(*sub, {w.ground, 1, true});
    CHECK(toNavoryta(nav->view()).error().code == ErrorCode::OutOfRange);
    CHECK(toNavoryta(nav->view(), {.costDivisor = 10})->effectiveCost(0, 0) == 100);
    NavigationGridView iso = nav->view();
    iso.axisX.y = 4;
    CHECK(toNavoryta(iso).error().code == ErrorCode::Unsupported);
}
TEST_CASE("Navoryta: 다리를 놓고 부수면 실제 경로가 바뀐다") {
    World w;
    Tilemap m = makeMap(16, 16);
    const LayerId base = *m.addTileLayer("base");
    const LayerId top = *m.addTileLayer("top");
    REQUIRE(m.fillRegion(base, {0, 0, 16, 16}, {World::id(World::kGrass), {}, {}, 0}));
    REQUIRE(m.fillRegion(base, {7, 0, 2, 16}, {World::id(World::kSea), {}, {}, 0}));
    const auto query = [&] { return MapQuery(m, w.tilesets, w.terrains); };
    auto sub = SubGrid::create(query());
    REQUIRE(sub);
    auto nav = NavigationGrid::build(*sub, {w.ground, 1, true});
    REQUIRE(nav);
    navoryta::NavWorld world({.up = navoryta::UpAxis::Z});
    const auto layer = addNavorytaLayer(world, nav->view());
    REQUIRE(layer);
    const auto path = [&] {
        navoryta::PathRequest r;
        r.layer = *layer;
        r.start = {20, 20, 0};
        r.goal = {490, 20, 0};
        return navoryta::NavQuery(world.snapshot()).findPath(r);
    };
    CHECK_FALSE(path().found());
    const TileRegion bridge{7, 9, 2, 1};
    const auto rebuild = [&] {
        REQUIRE(sub->refresh(query(), bridge));
        REQUIRE(updateNavoryta(world, *layer, nav->view(), nav->update(*sub, sub->dirtyRegion())));
        sub->clearDirty();
    };
    REQUIRE(m.fillRegion(top, bridge, {World::id(World::kBridge), {}, {}, 0}));
    rebuild();
    const auto found = path();
    REQUIRE(found.found());
    bool crossed = false;
    for (const auto node : found.nodes) { // 강을 건너는 셀은 모두 다리 위다
        const i32 x = static_cast<i32>(node % 64);
        const i32 y = static_cast<i32>(node / 64);
        if (x >= 28 && x < 36) {
            crossed = true;
            CHECK(y >= 36);
            CHECK(y < 40);
        }
    }
    CHECK(crossed);
    REQUIRE(m.fillRegion(top, bridge, {}));
    rebuild();
    CHECK_FALSE(path().found());
}
