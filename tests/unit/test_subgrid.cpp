#include "TestUtil.hpp"
using namespace testutil;

namespace {
struct Field {
    World w;
    Tilemap map = makeMap(32, 32);
    LayerId ground = *map.addTileLayer("ground");
    LayerId top = *map.addTileLayer("top");
    Field() { REQUIRE(map.fillRegion(ground, {0, 0, 32, 32}, {World::id(World::kGrass), {}, {}, 0})); }
    [[nodiscard]] MapQuery query() const { return {map, w.tilesets, w.terrains}; }
    [[nodiscard]] SubGrid grid(u32 div = 4) const {
        auto g = SubGrid::create(query(), {{}, div, u64{1} << 26});
        REQUIRE(g);
        return std::move(*g);
    }
};
} // namespace

TEST_CASE("subgrid: 32 픽셀 타일은 8 픽셀 셀 4×4 개다") {
    Field f;
    const SubGrid g = f.grid();
    CHECK(g.region() == GridRegion{0, 0, 128, 128});
    CHECK(g.worldToCell({8, 0}) == GridCoord{1, 0});
    CHECK(g.worldToCell({7.99, 31.9}) == GridCoord{0, 3});
    CHECK_FALSE(g.worldToCell({-0.1, 0}));
    CHECK_FALSE(g.worldToCell({1024, 0}));
    CHECK(g.cellCenter({1, 0}) == WorldCoord{12, 4});
    CHECK(g.cellToTile({5, 127}) == TileCoord{1, 31});
    CHECK(g.dirtyRegion().empty());
}
TEST_CASE("subgrid: 음수 좌표의 맵") {
    World w;
    auto m = TilemapBuilder("neg").bounds({-8, -8, 16, 16}).layer("g").build();
    REQUIRE(m);
    REQUIRE(m->fillRegion(m->layers()[0].id(), {-8, -8, 16, 16}, {World::id(0), {}, {}, 0}));
    const auto g = SubGrid::create(MapQuery(*m, w.tilesets, w.terrains));
    REQUIRE(g);
    CHECK(g->region() == GridRegion{-32, -32, 64, 64});
    CHECK(g->worldToCell({-0.5, -8.5}) == GridCoord{-1, -2});
    CHECK(g->cellToTile({-1, -5}) == TileCoord{-1, -2});
    for (i32 v = -32; v < 32; ++v) {
        CHECK(g->worldToCell(g->cellCenter({v, -v - 1})) == GridCoord{v, -v - 1});
    }
}
TEST_CASE("subgrid: 일부만 막는 타일은 셀 단위로 막는다") {
    Field f;
    REQUIRE(f.map.setTile(f.top, {1, 1}, World::id(World::kHalf)));
    REQUIRE(f.map.setTile(f.top, {3, 1}, {World::id(World::kHalf), TileTransform::make(0, true), {}, 0}));
    const SubGrid g = f.grid();
    CHECK_FALSE(g.isWalkable({4, 4}, f.w.ground));
    CHECK_FALSE(g.isWalkable({5, 7}, f.w.ground));
    CHECK(g.isWalkable({6, 4}, f.w.ground));
    CHECK(g.isWalkable({12, 4}, f.w.ground));
    CHECK_FALSE(g.isWalkable({15, 4}, f.w.ground));
    CHECK(f.query().isWalkable({1, 1}, f.w.ground) == false); // 타일 단위로는 막힌 것으로 본다
}
TEST_CASE("subgrid: 장애물을 지우면 원래 지형이 드러난다") {
    Field f;
    REQUIRE(f.map.setTile(f.ground, {2, 2}, World::id(World::kForest)));
    REQUIRE(f.map.setTile(f.ground, {3, 2}, World::id(World::kSea)));
    SubGrid g = f.grid();
    const auto costs = g.movementCosts(f.w.ground);
    const auto build = g.buildability();
    const auto id = g.addBlocker({{6, 6, 12, 8}, TerrainMask::all(), true, 42});
    REQUIRE(id);
    CHECK(g.isOccupied({6, 6}));
    CHECK_FALSE(g.isWalkable({9, 9}, f.w.ground));
    CHECK(g.staticCost({9, 9}, f.w.ground) == 25);
    CHECK_FALSE(g.isBuildable({7, 7}));
    CHECK(g.isTileOccupied({1, 1}));
    CHECK(g.blocker(*id)->userData == 42);
    REQUIRE(g.removeBlocker(*id));
    CHECK(g.movementCosts(f.w.ground) == costs);
    CHECK(g.buildability() == build);
    CHECK(g.occupancyMask().count() == 0);
    CHECK_FALSE(g.removeBlocker(*id));
}
TEST_CASE("subgrid: 겹친 장애물은 하나를 지워도 남는다") {
    Field f;
    SubGrid g = f.grid();
    DynamicBlocker onlyGround{{0, 0, 10, 10}, TerrainMask::of(f.w.ground), false, 0};
    const auto a = g.addBlocker(onlyGround);
    const auto b = g.addBlocker({{5, 5, 10, 10}, TerrainMask::all(), true, 0});
    REQUIRE((a && b));
    CHECK(g.occupancy({7, 7}) == 2);
    CHECK(g.isWalkable({2, 2}, f.w.air));
    CHECK(g.isBuildable({2, 2}));
    REQUIRE(g.removeBlocker(*b));
    CHECK(g.occupancy({7, 7}) == 1);
    CHECK_FALSE(g.isWalkable({7, 7}, f.w.ground));
    CHECK(g.isWalkable({7, 7}, f.w.air));
    CHECK(g.isBuildable({7, 7}));
    CHECK(g.isWalkable({12, 12}, f.w.ground));
    const auto c = g.addBlocker({{0, 0, 1, 1}, TerrainMask::all(), true, 0});
    REQUIRE(c);
    CHECK(c->index == b->index);
    CHECK(g.blocker(*b) == nullptr); // 옛 id 는 새 장애물을 가리키지 않는다
}
TEST_CASE("subgrid: 무작위 장애물이 단순 모형과 같다") {
    Field f;
    Rng rng(77);
    for (int i = 0; i < 150; ++i) {
        REQUIRE(f.map.setTile(f.ground, {rng.range(0, 31), rng.range(0, 31)}, World::id(static_cast<u32>(rng.range(0, 6)))));
    }
    SubGrid g = f.grid(2);
    const SubGrid clean = g;
    std::vector<std::pair<BlockerId, DynamicBlocker>> live;
    const auto randomRegion = [&] { return GridRegion{rng.range(-3, 62), rng.range(-3, 62), static_cast<u32>(rng.range(0, 9)), static_cast<u32>(rng.range(1, 9))}; };
    for (int step = 0; step < 1500; ++step) {
        const int op = rng.range(0, 9);
        if (op < 5) {
            const DynamicBlocker b{randomRegion(), {static_cast<u32>(rng.range(0, 7))}, rng.chance(50), 0};
            const auto id = g.addBlocker(b);
            CHECK(id.has_value() == (!b.region.empty() && g.region().contains(b.region)));
            if (id) {
                live.emplace_back(*id, b);
            }
        } else if (!live.empty()) {
            const auto k = static_cast<usize>(rng.range(0, static_cast<i32>(live.size()) - 1));
            if (op < 8) {
                REQUIRE(g.removeBlocker(live[k].first));
                live.erase(live.begin() + static_cast<std::ptrdiff_t>(k));
            } else {
                const GridRegion r = randomRegion();
                if (g.moveBlocker(live[k].first, r)) {
                    live[k].second.region = r;
                }
            }
        }
        if (step % 50 != 0) {
            continue;
        }
        for (i32 y = 0; y < 64; ++y) {
            for (i32 x = 0; x < 64; ++x) {
                u32 mask = 0;
                u16 count = 0;
                bool build = true;
                for (const auto& [id, b] : live) {
                    if (b.region.contains(x, y)) {
                        mask |= b.blocks.bits;
                        ++count;
                        build = build && !b.blocksBuilding;
                    }
                }
                const GridCoord c{x, y};
                bool same = g.occupancy(c) == count && g.isBuildable(c) == (clean.isBuildable(c) && build);
                for (const MovementTypeId t : {f.w.ground, f.w.water, f.w.air}) {
                    same = same && g.movementCost(c, t) == ((mask >> t.value & 1u) != 0 ? 0 : clean.movementCost(c, t));
                }
                if (!same) {
                    FAIL("blocker model mismatch");
                }
            }
        }
    }
    for (const auto& [id, b] : live) {
        REQUIRE(g.removeBlocker(id));
    }
    CHECK(g.movementCosts(f.w.ground) == clean.movementCosts(f.w.ground));
    CHECK(g.blockerCount() == 0);
}
TEST_CASE("subgrid: 큰 유닛과 좁은 통로") {
    Field f;
    // x = 10 에 세로 벽, y = 5 한 칸만 비운다 → 폭 4 셀
    for (i32 y = 0; y < 32; ++y) {
        if (y != 5) {
            REQUIRE(f.map.setTile(f.top, {10, y}, World::id(World::kWall)));
        }
    }
    const SubGrid g = f.grid();
    CHECK(g.canFit({40, 20}, 4, 4, f.w.ground));
    CHECK_FALSE(g.canFit({40, 20}, 4, 5, f.w.ground));
    CHECK_FALSE(g.canFit({40, 19}, 4, 4, f.w.ground));
    CHECK_FALSE(g.canFit({126, 0}, 4, 4, f.w.ground));
    const ClearanceGrid c = g.clearance(f.w.ground);
    CHECK(c.at({40, 20}) == 4);
    Rng rng(6);
    for (int i = 0; i < 500; ++i) {
        const GridCoord p{rng.range(0, 127), rng.range(0, 127)};
        const u16 side = c.at(p);
        CHECK(g.canFit(p, side + 1u, side + 1u, f.w.ground) == false);
        if (side > 0) {
            CHECK(g.canFit(p, side, side, f.w.ground));
        }
    }
}
TEST_CASE("subgrid: 건물 배치는 까닭을 알려 준다") {
    Field f;
    REQUIRE(f.map.setTile(f.ground, {5, 5}, World::id(World::kForest)));
    REQUIRE(f.map.setTile(f.ground, {8, 8}, {World::id(World::kGrass), {}, {}, 2}));
    SubGrid g = f.grid();
    const auto at = [&](i32 x, i32 y, u32 w, u32 h) { return g.tilesToCells({x, y, w, h}); };
    CHECK(g.canPlace(at(0, 0, 3, 3)));
    CHECK(g.canPlace(at(30, 30, 3, 3)).status == PlacementStatus::OutOfBounds);
    CHECK(g.canPlace(at(4, 4, 2, 2)).status == PlacementStatus::NotBuildable);
    CHECK(g.canPlace(at(4, 4, 2, 2)).cell == GridCoord{20, 20});
    CHECK(g.canPlace(at(7, 7, 2, 2)));
    CHECK(g.canPlace(at(7, 7, 2, 2), {u16{1}}).status == PlacementStatus::HeightDifference);
    REQUIRE(g.addBlocker({at(1, 1, 1, 1), TerrainMask::all(), true, 0}));
    CHECK(g.canPlace(at(0, 0, 3, 3)).status == PlacementStatus::Occupied);
    CHECK(g.canPlace(at(0, 0, 1, 1)));
}
TEST_CASE("subgrid: 맵이 바뀐 영역만 다시 읽고 장애물은 남긴다") {
    Field f;
    SubGrid g = f.grid();
    REQUIRE(g.addBlocker({{0, 0, 8, 8}, TerrainMask::all(), true, 0}));
    g.clearDirty();
    REQUIRE(f.map.setTile(f.ground, {1, 1}, World::id(World::kSea)));
    REQUIRE(f.map.setTile(f.ground, {9, 9}, World::id(World::kSea)));
    REQUIRE(g.refresh(f.query(), {1, 1, 1, 1}));
    CHECK(g.dirtyRegion() == GridRegion{4, 4, 4, 4});
    CHECK(g.terrain({5, 5}) == f.w.sea);
    CHECK(g.terrain({37, 37}) == f.w.grass); // 부르지 않은 영역은 그대로
    CHECK_FALSE(g.isWalkable({5, 5}, f.w.air));
    CHECK(g.staticCost({5, 5}, f.w.air) == 10);
    g.setSolid({40, 40, 2, 2}, true);
    CHECK_FALSE(g.isWalkable({41, 41}, f.w.air));
    CHECK(g.isWalkable({42, 42}, f.w.air));
}
TEST_CASE("subgrid: 잘못된 설정") {
    Field f;
    CHECK_FALSE(SubGrid::create(f.query(), {{}, 0, 1000}));
    CHECK_FALSE(SubGrid::create(f.query(), {{}, 4, 1000}));
    CHECK_FALSE(SubGrid::create(f.query(), {TileRegion{100, 100, 4, 4}, 4, 1000}));
    Tilemap inf = infiniteMap();
    CHECK_FALSE(SubGrid::create(MapQuery(inf, f.w.tilesets, f.w.terrains)));
    auto hex = TilemapBuilder("h").size(4, 4).grid(GridType::Hexagonal).build();
    CHECK(SubGrid::create(MapQuery(*hex, f.w.tilesets, f.w.terrains)).error().code == ErrorCode::Unsupported);
    CHECK(SubGrid::create(MapQuery(*hex, f.w.tilesets, f.w.terrains), {{}, 1, 1000}));
}
