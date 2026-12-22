// 여러 모듈을 게임처럼 이어서 쓴다. 조금씩 갱신해 온 결과가 언제나 처음부터 다시 만든 결과와 같아야 한다.
#include "Fixture.hpp"
using namespace testutil;

namespace {
// 렌더 캐시가 그릴 것을 화면 좌표로 펼친다
std::vector<std::array<f64, 3>> flatten(const TileRenderCache& c) {
    std::vector<std::array<f64, 3>> out;
    for (const auto& v : c.visible()) {
        for (const TileInstanceData& i : v.chunk->instances) {
            out.push_back({static_cast<f64>(i.position.x) + v.translation.x, static_cast<f64>(i.position.y) + v.translation.y, static_cast<f64>(i.uv.u0) * 1024 + i.uv.v0});
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}
AutoTileResolver edgeResolver(const World& w, TerrainId terrain, u32 local) {
    // 그림은 하나뿐이지만 이웃에 따라 뒤집기가 달라지는 규칙
    std::vector<TileInstance> tiles;
    for (u32 i = 0; i < 16; ++i) {
        tiles.push_back({World::id(local), {static_cast<u8>(i % 8)}, {}, 0});
    }
    auto set = AutoTileRuleSet::edge16("set", terrain, tiles);
    REQUIRE(set);
    auto r = AutoTileResolver::create({*set}, w.tilesets);
    REQUIRE(r);
    return std::move(*r);
}
} // namespace

TEST_CASE("world: 편집 · 자동 타일 · 이동 격자 · 렌더 · 저장을 이어서 쓴다") {
    for (const u64 seed : {u64{1}, u64{2}, u64{3}, u64{4}}) {
        CAPTURE(seed);
        Rng rng(seed);
        World w;
        Tilemap m = makeMap(64, 64, seed % 2 == 0 ? 8 : 32);
        const LayerId base = *m.addTileLayer("base");
        const LayerId top = *m.addTileLayer("top");
        REQUIRE(m.fillRegion(base, {0, 0, 64, 64}, {World::id(World::kGrass), {}, {}, 0}));
        const Tilemap start = m;
        const AutoTileResolver resolver = edgeResolver(w, w.sea, World::kSea);
        const auto query = [&](const Tilemap& map) { return MapQuery(map, w.tilesets, w.terrains, {.layers = {base, top}}); };
        auto sub = SubGrid::create(query(m));
        REQUIRE(sub);
        auto nav = NavigationGrid::build(*sub, {w.ground, 2, true});
        auto col = CollisionGrid::build(query(m));
        REQUIRE(nav);
        REQUIRE(col);
        MapEditHistory history;
        TileRenderCache cache;
        std::vector<std::pair<BlockerId, DynamicBlocker>> buildings;
        const auto refresh = [&](const TileRegion& changed) {
            REQUIRE(sub->refresh(query(m), changed));
            col->update(query(m), changed);
        };
        for (int step = 0; step < 60; ++step) {
            const i32 kind = rng.range(0, 9);
            if (kind < 5) {
                MapEditTransaction e(m, "edit");
                const LayerId layer = rng.chance(60) ? base : top;
                const TileInstance t{World::id(static_cast<u32>(rng.range(0, 8))), {}, {}, 0};
                const TileCoord c{rng.range(0, 63), rng.range(0, 63)};
                switch (rng.range(0, 3)) {
                case 0: REQUIRE(e.fillCircle(layer, c, rng.range(0, 6), t)); break;
                case 1: REQUIRE(e.drawLine(layer, c, {rng.range(0, 63), rng.range(0, 63)}, t)); break;
                case 2: REQUIRE(e.floodFill(layer, c, t)); break;
                default: REQUIRE(e.erase(top, TileRegion{c.x, c.y, 8, 8})); break;
                }
                REQUIRE(e.autoTile(base, resolver));
                auto done = e.commit();
                REQUIRE(done);
                refresh(done->changedRegion(base).united(done->changedRegion(top)));
                history.push(std::move(*done));
            } else if (kind < 7 && (kind == 5 ? history.canUndo() : history.canRedo())) {
                const MapEditCommand* c = kind == 5 ? history.nextUndo() : history.nextRedo();
                const TileRegion changed = c->changedRegion(base).united(c->changedRegion(top));
                REQUIRE((kind == 5 ? history.undo(m) : history.redo(m)));
                refresh(changed);
            } else if (kind < 9) {
                const DynamicBlocker b{sub->tilesToCells({rng.range(0, 60), rng.range(0, 60), 3, 2}), TerrainMask::of(w.ground), true, 0};
                if (sub->canPlace(b.region)) {
                    const auto id = sub->addBlocker(b);
                    REQUIRE(id);
                    buildings.emplace_back(*id, b);
                }
            } else if (!buildings.empty()) {
                REQUIRE(sub->removeBlocker(buildings.back().first));
                buildings.pop_back();
            }
            nav->update(*sub, sub->dirtyRegion());
            sub->clearDirty();

            // 처음부터 다시 만든 것과 견준다
            auto freshSub = SubGrid::create(query(m));
            REQUIRE(freshSub);
            for (const auto& [id, b] : buildings) {
                REQUIRE(freshSub->addBlocker(b));
            }
            REQUIRE(sub->movementCosts(w.ground) == freshSub->movementCosts(w.ground));
            REQUIRE(sub->buildability() == freshSub->buildability());
            const auto freshNav = NavigationGrid::build(*freshSub, {w.ground, 2, true});
            REQUIRE(std::ranges::equal(nav->view().cells, freshNav->view().cells));
            const auto freshCol = CollisionGrid::build(query(m));
            REQUIRE(col->full() == freshCol->full());
            REQUIRE(col->partial() == freshCol->partial());
            const WorldRect camera{rng.range(0, 1200) * 1.0, rng.range(0, 1200) * 1.0, 640, 480};
            REQUIRE(cache.update(m, w.tilesets, camera));
            TileRenderCache freshCache;
            REQUIRE(freshCache.update(m, w.tilesets, camera));
            REQUIRE(flatten(cache) == flatten(freshCache));
            if (step % 10 == 9) {
                const auto loaded = decodeMap(*encodeMap(m));
                REQUIRE(loaded);
                REQUIRE(loaded->sameContent(m));
                REQUIRE(SubGrid::create(query(*loaded))->movementCosts(w.ground) == SubGrid::create(query(m))->movementCosts(w.ground));
            }
        }
        while (history.canUndo()) {
            REQUIRE(history.undo(m));
        }
        CHECK(m.sameContent(start));
    }
}

TEST_CASE("world: 저장해도 레이어와 충돌 속성이 남는다") {
    World w;
    Tilemap m = makeMap(32, 32);
    const LayerId base = *m.addTileLayer("base");
    const LayerId block = *m.addPropertyLayer("block");
    REQUIRE(m.fillRegion(base, {0, 0, 32, 32}, {World::id(World::kGrass), {}, {}, 0}));
    REQUIRE(m.setTile(base, {3, 3}, World::id(World::kHalf)));
    REQUIRE(m.setTile(base, {5, 5}, World::id(World::kTriangle)));
    TileOverride solid;
    solid.solid = true;
    REQUIRE(m.setOverride(base, {9, 9}, solid));
    REQUIRE(m.fillValues(block, {20, 0, 2, 32}, 1));
    const auto map = decodeMap(*encodeMap(m));
    const auto set = decodeTileset(*encodeTileset(*w.tilesets.find(TilesetId{1})));
    const auto terrains = decodeTerrain(*encodeTerrain(w.terrains));
    REQUIRE(map);
    REQUIRE(set);
    REQUIRE(terrains);
    TilesetRegistry sets;
    REQUIRE(sets.add(*set));
    const MapQueryOptions o{.movementBlockLayers = {block}};
    const MapQuery before(m, w.tilesets, w.terrains, o);
    const MapQuery after(*map, sets, *terrains, o);
    const CollisionShapes a = CollisionGrid::build(before)->shapes(before);
    const CollisionShapes b = CollisionGrid::build(after)->shapes(after);
    CHECK_FALSE(a.rects.empty());
    CHECK(a.polygons.size() == 1);
    CHECK(a.rects == b.rects);
    CHECK(a.polygons == b.polygons);
    CHECK(SubGrid::create(before)->movementCosts(w.ground) == SubGrid::create(after)->movementCosts(w.ground));
}
