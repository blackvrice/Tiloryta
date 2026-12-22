#include "TestUtil.hpp"
using namespace testutil;

namespace {
TileInstance tile(u32 local) { return {World::id(local), {}, {}, 0}; }
} // namespace

TEST_CASE("tilemap: 만들 때 설정을 확인한다") {
    CHECK_FALSE(TilemapBuilder("x").size(0, 10).build());
    CHECK_FALSE(TilemapBuilder("x").size(10, 10).chunkSize(33).build());
    CHECK_FALSE(TilemapBuilder("x").size(10, 10).tileSize(-1, 32).build());
    CHECK_FALSE(TilemapBuilder("x").bounds({kMaxTileCoord, 0, 0xFFFFFFFFu, 1}).build());
    CHECK(TilemapBuilder("x").size(0xFFFF, 0xFFFF).build()); // 청크는 쓸 때 만든다
    for (const u32 n : {64u, 128u, 256u, 512u, 1024u, 4096u}) {
        Tilemap m = makeMap(n, n);
        const LayerId l = *m.addTileLayer("g");
        const i32 last = static_cast<i32>(n) - 1;
        CHECK(m.setTile(l, {last, last}, World::id(1)));
        CHECK(m.getTile(l, {last, last}).id == World::id(1));
        CHECK_FALSE(m.setTile(l, {last + 1, last}, World::id(1)));
        CHECK(m.statistics().chunks.chunkCount == 1);
    }
}
TEST_CASE("tilemap: 범위 밖과 만들어지지 않은 영역을 구분한다") {
    Tilemap m = makeMap(64, 64);
    const LayerId l = *m.addTileLayer("g");
    const LayerId o = *m.addObjectLayer("o");
    REQUIRE(m.setTile(l, {0, 0}, World::id(1)));
    CHECK(m.lookupTile(l, {0, 0}).status == CellStatus::Present);
    CHECK(m.lookupTile(l, {1, 1}).status == CellStatus::Present);
    CHECK(m.lookupTile(l, {63, 63}).status == CellStatus::NotCreated);
    CHECK(m.lookupTile(l, {-1, 0}).status == CellStatus::OutOfBounds);
    CHECK(m.lookupTile(o, {0, 0}).status == CellStatus::NoLayer);
    CHECK(m.lookupTile({99}, {0, 0}).status == CellStatus::NoLayer);
    Tilemap inf = infiniteMap();
    const LayerId k = *inf.addTileLayer("g");
    CHECK(inf.lookupTile(k, {-99999, 5}).status == CellStatus::NotCreated);
    CHECK(inf.lookupTile(k, {kMaxTileCoord + 1, 5}).status == CellStatus::OutOfBounds);
}
TEST_CASE("tilemap: 실패한 쓰기는 아무것도 바꾸지 않는다") {
    Tilemap m = makeMap(16, 16);
    const LayerId l = *m.addTileLayer("g");
    const Tilemap before = m;
    const std::vector<TileWrite> w{{{1, 1}, tile(1)}, {{16, 0}, tile(1)}};
    CHECK_FALSE(m.setTiles(l, w));
    CHECK(m.sameContent(before));
    std::vector<TileInstance> v(16, tile(2));
    CHECK_FALSE(m.writeRegion(l, {14, 14, 4, 4}, v));
    CHECK_FALSE(m.setTile(l, {0, 0}, TileId::invalid()));
    CHECK(m.sameContent(before));
    REQUIRE(m.setLayerLocked(l, true));
    CHECK(m.setTile(l, {0, 0}, World::id(1)).error().code == ErrorCode::PermissionDenied);
    REQUIRE(m.setLayerLocked(l, false));
    CHECK(*m.fillRegion(l, {-5, -5, 10, 10}, tile(3)) == 25);
    CHECK(*m.writeRegion(l, {2, 2, 4, 4}, v) == 16);
    std::vector<TileInstance> out(9);
    CHECK(m.readRegion(l, {-1, 1, 3, 3}, out));
    CHECK(out[0].isEmpty());
    CHECK(out[1] == tile(3));
}
TEST_CASE("layer: 추가 · 순서 · 묶음 · 표시 · 잠금") {
    Tilemap m = makeMap(8, 8);
    const LayerId a = *m.addTileLayer("a");
    const LayerId g = *m.addGroupLayer("group");
    const LayerId b = *m.addTileLayer("b", g);
    const LayerId inner = *m.addGroupLayer("inner", g);
    const LayerId c = *m.addPropertyLayer("c", inner);
    CHECK_FALSE(m.addTileLayer("bad", a)); // 묶음이 아니다
    CHECK(m.layerIndex(a) == usize{0});
    CHECK(m.moveLayer(a, 2));
    CHECK(m.layerIndex(a) == usize{2});
    CHECK(m.setLayerVisible(g, false));
    CHECK_FALSE(m.isLayerVisible(c));
    CHECK(m.isLayerVisible(a));
    CHECK(m.setLayerOpacity(g, 0.5f));
    CHECK(m.setLayerOpacity(b, 0.5f));
    CHECK(m.layerOpacity(b) == 0.25f);
    CHECK_FALSE(m.setLayerOpacity(b, 1.5f));
    CHECK(m.setLayerLocked(g, true));
    CHECK(m.isLayerLocked(c));
    CHECK_FALSE(m.setValue(c, {0, 0}, 1));
    CHECK(m.setLayerLocked(g, false));
    CHECK_FALSE(m.setLayerParent(g, inner)); // 순환
    CHECK_FALSE(m.setLayerParent(g, g));
    CHECK(m.filterLayers([](const Layer& l) { return l.type() == LayerType::Tile; }).size() == 2);
    CHECK(m.findLayer("inner")->id() == inner);
    REQUIRE(m.setTile(b, {1, 1}, World::id(1)));
    const auto copy = m.duplicateLayer(b, "b2");
    REQUIRE(copy);
    CHECK(m.getTile(*copy, {1, 1}).id == World::id(1));
    CHECK(*m.layerIndex(*copy) == *m.layerIndex(b) + 1);
    CHECK(m.removeLayer(g));
    CHECK(m.layers().size() == 1);
    CHECK(m.layer(c) == nullptr);
    CHECK((*m.addTileLayer("new")).value > copy->value); // id 를 다시 쓰지 않는다
}
TEST_CASE("layer: 병합은 충돌 정책을 따른다") {
    const auto build = [] {
        Tilemap m = makeMap(8, 8);
        const LayerId a = *m.addTileLayer("a");
        const LayerId b = *m.addTileLayer("b");
        REQUIRE(m.setTile(a, {0, 0}, World::id(1)));
        REQUIRE(m.setTile(a, {1, 0}, World::id(1)));
        REQUIRE(m.setTile(b, {1, 0}, World::id(2)));
        REQUIRE(m.setTile(b, {2, 0}, World::id(2)));
        TileOverride o;
        o.solid = true;
        REQUIRE(m.setOverride(b, {2, 0}, o));
        return m;
    };
    Tilemap m = build();
    const LayerId a = m.layers()[0].id();
    const LayerId b = m.layers()[1].id();
    const Tilemap before = m;
    CHECK(m.mergeLayers(a, b).error().code == ErrorCode::ValidationFailed);
    CHECK(m.sameContent(before));
    auto r = m.mergeLayers(a, b, MergePolicy::KeepExisting);
    REQUIRE(r);
    CHECK(r->conflicts == 1);
    CHECK(m.layers().size() == 1);
    CHECK(m.getTile(a, {1, 0}).id == World::id(1));
    CHECK(m.getTile(a, {2, 0}).id == World::id(2));
    CHECK(m.layer(a)->tiles()->findOverride({2, 0})->solid == true);
    m = build();
    r = m.mergeLayers(a, b, MergePolicy::Overwrite);
    REQUIRE(r);
    CHECK(m.getTile(a, {1, 0}).id == World::id(2));
    m = build();
    REQUIRE(m.setLayerOpacity(b, 0.5f));
    CHECK_FALSE(m.mergeLayers(a, b, MergePolicy::Overwrite)); // 모습이 달라진다
    CHECK_FALSE(m.mergeLayers(a, *m.addObjectLayer("o"), MergePolicy::Overwrite));
    CHECK_FALSE(m.mergeLayers(a, a));
}
TEST_CASE("tilemap: 크기와 원점을 바꾼다") {
    Tilemap m = makeMap(40, 40, 16);
    const LayerId l = *m.addTileLayer("g");
    const LayerId v = *m.addPropertyLayer("v");
    REQUIRE(m.fillRegion(l, {0, 0, 40, 40}, tile(1)));
    REQUIRE(m.fillValues(v, {0, 0, 40, 40}, 7));
    REQUIRE(m.resize(20, 50));
    CHECK(m.statistics().chunks.nonEmptyCells == 2 * 20 * 40);
    CHECK_FALSE(m.setTile(l, {20, 0}, World::id(1)));
    CHECK(m.setTile(l, {19, 49}, World::id(2)));
    REQUIRE(m.setOrigin({-10, -5}));
    CHECK(m.bounds().region == TileRegion{-10, -5, 20, 50});
    CHECK(m.getTile(l, {9, 44}).id == World::id(2));
    CHECK(m.getValue(v, {-10, -5}) == 7);
    CHECK(m.getValue(v, {9, 44}) == 0);
    REQUIRE(m.resize(TilemapBounds::infinite()));
    CHECK(m.setTile(l, {5000, -5000}, World::id(2)));
    CHECK_FALSE(m.resize(0, 5));
    m.clear();
    CHECK(m.statistics().chunks.nonEmptyCells == 0);
    CHECK(m.layers().size() == 2);
}
TEST_CASE("tilemap: 이동은 객체도 옮긴다") {
    Tilemap m = infiniteMap();
    const LayerId o = *m.addObjectLayer("o");
    MapObject p;
    p.position = {16, 16};
    const auto id = m.addObject(o, p);
    REQUIRE(id);
    REQUIRE(m.translate(-2, 3));
    CHECK(m.layer(o)->objects()->find(*id)->position == WorldCoord{16 - 64, 16 + 96});
    const LayerId l = *m.addTileLayer("g");
    REQUIRE(m.setTile(l, {kMaxTileCoord, 0}, World::id(1)));
    const Tilemap before = m;
    CHECK_FALSE(m.translate(1, 0)); // 지원 범위를 벗어난다
    CHECK(m.sameContent(before));
}
TEST_CASE("tilemap: 잘라 내기와 합치기") {
    Tilemap m = makeMap(64, 64);
    const LayerId l = *m.addTileLayer("g");
    Rng rng(8);
    for (int i = 0; i < 500; ++i) {
        REQUIRE(m.setTile(l, {rng.range(0, 63), rng.range(0, 63)}, World::id(static_cast<u32>(rng.range(0, 5)))));
    }
    const auto part = m.extract({10, 20, 30, 25});
    REQUIRE(part);
    CHECK(part->bounds().region == TileRegion{10, 20, 30, 25});
    for (i32 y = 20; y < 45; ++y) {
        for (i32 x = 10; x < 40; ++x) {
            CHECK(part->getTile(l, {x, y}) == m.getTile(l, {x, y}));
        }
    }
    Tilemap other = makeMap(64, 64);
    const auto r = other.merge(*part, {5, 5});
    REQUIRE(r);
    CHECK(r->layersAdded == 1);
    CHECK(other.getTile(other.findLayer("g")->id(), {15, 25}) == m.getTile(l, {10, 20}));
    const Tilemap before = other;
    CHECK_FALSE(other.merge(*part, {40, 40}, MergePolicy::Overwrite)); // 밖으로 나간다
    CHECK(other.sameContent(before));
}
TEST_CASE("object layer: 모양 확인과 조회") {
    Tilemap m = makeMap(16, 16);
    const LayerId o = *m.addObjectLayer("spawn");
    MapObject r;
    r.name = "zone";
    r.type = "trigger";
    r.shape = MapObjectShape::Rectangle;
    r.position = {10, 10};
    r.width = 20;
    r.height = 10;
    const auto id = m.addObject(o, r);
    REQUIRE(id);
    const ObjectLayer& layer = *m.layer(o)->objects();
    CHECK(layer.find("zone")->contains({29, 19}));
    CHECK_FALSE(layer.find("zone")->contains({31, 19}));
    r.id = *id;
    r.rotation = 90;
    REQUIRE(m.updateObject(o, r));
    CHECK(layer.find(*id)->contains({5, 25}));
    CHECK_FALSE(layer.find(*id)->contains({25, 15}));
    MapObject e = r;
    e.id = {};
    e.rotation = 0;
    e.shape = MapObjectShape::Ellipse;
    const auto eid = m.addObject(o, e);
    REQUIRE(eid);
    CHECK(layer.find(*eid)->contains({20, 15}));
    CHECK_FALSE(layer.find(*eid)->contains({10.5, 10.5}));
    MapObject bad;
    bad.shape = MapObjectShape::Polygon;
    bad.points = {{0, 0}, {1, 0}};
    CHECK_FALSE(m.addObject(o, bad));
    bad.points.push_back({0, 1});
    CHECK(m.addObject(o, bad));
    bad.shape = MapObjectShape::Polyline;
    bad.points.resize(1);
    CHECK_FALSE(m.addObject(o, bad));
    int found = 0;
    layer.forEachOfType("trigger", [&](const MapObject&) { ++found; });
    CHECK(found == 2);
    CHECK(m.removeObject(o, *id));
    CHECK_FALSE(m.removeObject(o, *id));
}
TEST_CASE("tilemap: 타일셋 참조") {
    Tilemap m = makeMap(4, 4);
    CHECK(m.addTilesetReference({{2}, "b", ""}));
    CHECK(m.addTilesetReference({{1}, "a", "a.tlset"}));
    CHECK(m.addTilesetReference({{1}, "a", "a.tlset"}));
    CHECK_FALSE(m.addTilesetReference({{1}, "other", ""}));
    CHECK(m.tilesets().size() == 2);
    CHECK(m.tilesets()[0].id.value == 1);
    CHECK(m.removeTilesetReference({2}));
}
