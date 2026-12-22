#include <set>

#include "TestUtil.hpp"
using namespace testutil;

namespace {
// 지형 둘, 타일셋 하나: 0~46 풀 (blob), 47~62 길 (edge16), 63 변형, 64 물
struct Setup {
    TerrainRegistry terrains;
    TilesetRegistry tilesets;
    TerrainId grass{}, road{}, sea{};
    static TileInstance t(u32 local) { return {TileId::make({1}, local), {}, {}, 0}; }
    std::vector<TileInstance> blob, edge;
    Setup() {
        for (auto [name, id] : {std::pair{"grass", &grass}, {"road", &road}, {"sea", &sea}}) {
            TerrainDefinition d;
            d.name = name;
            *id = *terrains.add(d);
        }
        TilesetDescriptor d;
        d.id = {1};
        d.name = "auto";
        d.tileSize = {16, 16};
        TilesetBuilder b(d);
        REQUIRE(b.setGridTexture({"auto.png", {160, 160}}));
        for (u32 i = 0; i < 65; ++i) {
            TileDescriptor td;
            td.properties.terrain = i < 47 || i == 63 ? grass : i < 63 ? road : sea;
            REQUIRE(b.describeTile(i, td));
            if (i < 47) {
                blob.push_back(t(i));
            } else if (i < 63) {
                edge.push_back(t(i));
            }
        }
        REQUIRE(tilesets.add(*b.build()));
    }
};
} // namespace

TEST_CASE("autotile: 47 패턴은 대각선 규칙을 지키는 마스크 전부다") {
    std::set<u32> masks;
    for (u32 m = 0; m < 256; ++m) {
        const auto r = reduceCorners(static_cast<NeighborMask>(m));
        CHECK(reduceCorners(r) == r);
        masks.insert(r);
        CHECK(blobMask(blobIndex(static_cast<NeighborMask>(m))) == r);
    }
    CHECK(masks.size() == 47);
    CHECK(reduceCorners(neighbor::NE | neighbor::N) == neighbor::N);
    CHECK(reduceCorners(neighbor::NE | neighbor::N | neighbor::E) == (neighbor::NE | neighbor::N | neighbor::E));
}
TEST_CASE("autotile: 정의한 마스크대로 타일을 고른다") {
    Setup s;
    Tilemap m = makeMap(8, 8);
    const LayerId l = *m.addTileLayer("g");
    REQUIRE(m.fillRegion(l, {2, 2, 3, 3}, Setup::t(0)));
    const auto r = AutoTileResolver::create({*AutoTileRuleSet::blob47("grass", s.grass, s.blob)}, s.tilesets);
    REQUIRE(r);
    CHECK(*r->apply(m, l, {0, 0, 8, 8}) == 9);
    CHECK(m.getTile(l, {3, 3}).id.local() == 46);
    using namespace neighbor;
    CHECK(m.getTile(l, {2, 2}).id.local() == blobIndex(E | S | SE));
    CHECK(m.getTile(l, {3, 2}).id.local() == blobIndex(E | S | W | SE | SW));
    CHECK(*r->apply(m, l, {0, 0, 8, 8}) == 0); // 다시 해도 같다
    REQUIRE(m.eraseTile(l, {2, 2}));
    CHECK(r->maskAt(m, l, {3, 3}) == (255 & ~NW));
}
TEST_CASE("autotile: 일부만 다시 계산해도 전체 계산과 같고 청크 크기와 무관하다") {
    Setup s;
    const auto resolver = AutoTileResolver::create({*AutoTileRuleSet::blob47("grass", s.grass, s.blob), *AutoTileRuleSet::edge16("road", s.road, s.edge)}, s.tilesets, 5);
    REQUIRE(resolver);
    std::vector<Tilemap> maps;
    for (const u32 chunk : {8u, 16u, 64u}) {
        auto m = TilemapBuilder("a").bounds({-20, -20, 40, 40}).chunkSize(chunk).layer("g").build();
        REQUIRE(m);
        maps.push_back(std::move(*m));
    }
    const LayerId l = maps[0].layers()[0].id();
    Rng rng(21);
    for (int i = 0; i < 1500; ++i) {
        const TileCoord c{rng.range(-20, 19), rng.range(-20, 19)};
        const std::array<TileInstance, 4> choice{TileInstance{}, Setup::t(0), Setup::t(47), Setup::t(64)};
        const TileInstance t = choice[static_cast<usize>(rng.range(0, 3))];
        for (Tilemap& m : maps) {
            REQUIRE(m.setTile(l, c, t));
            REQUIRE(resolver->apply(m, l, AutoTileResolver::affected({c.x, c.y, 1, 1})));
        }
    }
    Tilemap full = maps[0];
    CHECK(*resolver->apply(full, l, {-20, -20, 40, 40}) == 0);
    for (i32 y = -20; y < 20; ++y) {
        for (i32 x = -20; x < 20; ++x) {
            CHECK(maps[1].getTile(l, {x, y}) == maps[0].getTile(l, {x, y}));
            CHECK(maps[2].getTile(l, {x, y}) == maps[0].getTile(l, {x, y}));
        }
    }
}
TEST_CASE("autotile: 우선순위 · 전이 · 변형 · 이어지는 지형") {
    Setup s;
    AutoTileRuleSet g;
    g.name = "grass";
    g.terrain = s.grass;
    g.rules = {{0, 0, 0, {{Setup::t(1), 1}}}, {neighbor::N, 0, 0, {{Setup::t(2), 1}}}, {neighbor::N, 0, 5, {{Setup::t(3), 3}, {Setup::t(63), 1}}}};
    g.transitions = {{s.sea, 0, {{0, neighbor::E, 0, {{Setup::t(4), 1}}}}}};
    g.connects = {s.road};
    g.connectsOutside = false;
    const auto r = AutoTileResolver::create({g}, s.tilesets, 99);
    REQUIRE(r);
    Tilemap m = makeMap(64, 64);
    const LayerId l = *m.addTileLayer("g");
    REQUIRE(m.fillRegion(l, {0, 0, 64, 64}, Setup::t(0)));
    REQUIRE(m.setTile(l, {11, 10}, Setup::t(64)));
    REQUIRE(m.setTile(l, {20, 9}, Setup::t(50)));
    REQUIRE(r->apply(m, l, {0, 0, 64, 64}));
    CHECK(m.getTile(l, {5, 0}).id.local() == 1);   // 맵 밖은 끊긴 것
    CHECK(m.getTile(l, {10, 10}).id.local() == 4); // 바다와 맞닿은 동쪽 변
    const u32 k = m.getTile(l, {20, 10}).id.local();
    CHECK((k == 3 || k == 63)); // 길과 이어진다
    u32 rare = 0;
    m.layer(l)->tiles()->storage().forEachCell({0, 0, 64, 64}, [&](TileCoord, const TileInstance& t) { rare += t.id.local() == 63 ? 1u : 0u; });
    CHECK(rare > 800);
    CHECK(rare < 1200);
}
TEST_CASE("autotile: 셀의 높이와 상태는 남긴다") {
    Setup s;
    Tilemap m = makeMap(4, 4);
    const LayerId l = *m.addTileLayer("g");
    REQUIRE(m.setTile(l, {1, 1}, {TileId::make({1}, 46), {}, TileFlags::User0, 7}));
    const auto r = AutoTileResolver::create({*AutoTileRuleSet::blob47("grass", s.grass, s.blob)}, s.tilesets);
    REQUIRE(r->apply(m, l, {0, 0, 4, 4}));
    CHECK(m.getTile(l, {1, 1}) == TileInstance{TileId::make({1}, 0), {}, TileFlags::User0, 7});
}
TEST_CASE("autotile: 잘못된 규칙과 지원하지 않는 맵") {
    Setup s;
    CHECK_FALSE(AutoTileRuleSet::edge16("x", s.road, s.blob));
    auto other = *AutoTileRuleSet::edge16("x", s.grass, s.edge); // 지형이 다르다
    CHECK_FALSE(AutoTileResolver::create({other}, s.tilesets));
    const auto ok = *AutoTileRuleSet::edge16("x", s.road, s.edge);
    CHECK_FALSE(AutoTileResolver::create({ok, ok}, s.tilesets));
    AutoTileRuleSet bad = ok;
    bad.rules[0].required = bad.rules[0].forbidden = 1;
    CHECK_FALSE(bad.validate(s.tilesets));
    bad = ok;
    bad.rules[0].variants.clear();
    CHECK_FALSE(bad.validate(s.tilesets));
    auto hex = TilemapBuilder("h").size(4, 4).grid(GridType::Hexagonal).layer("g").build();
    CHECK(AutoTileResolver::create({ok}, s.tilesets)->apply(*hex, hex->layers()[0].id(), {0, 0, 4, 4}).error().code == ErrorCode::Unsupported);
}
