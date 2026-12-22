// 플랫폼 · 컴파일러 · 최적화가 달라도 같은 바이트가 나와야 한다. 값이 바뀌면 파일 형식이나 결과가 바뀐 것이다 —
// 의도한 변경이면 CHANGELOG 에 적고 (형식이면 kBinaryFormatVersion 도 올리고) 값을 갱신한다.
#include "Fixture.hpp"
using namespace testutil;

namespace {
class Hash {
public:
    void add(std::span<const u8> bytes) {
        for (const u8 b : bytes) {
            m_h = (m_h ^ b) * 1099511628211ull;
        }
    }
    void add(u64 v) {
        for (int i = 0; i < 8; ++i) {
            m_h = (m_h ^ ((v >> (8 * i)) & 255)) * 1099511628211ull;
        }
    }
    [[nodiscard]] u64 value() const { return m_h; }

private:
    u64 m_h = 14695981039346656037ull;
};
} // namespace

TEST_CASE("golden: 파일 바이트") {
    Hash h;
    for (const u64 seed : {u64{1}, u64{2}, u64{3}}) {
        h.add(*encodeMap(richMap(seed)));
        h.add(*encodeMap(richMap(seed, true)));
    }
    h.add(*encodeTileset(*atlasTileset()));
    const World w;
    h.add(*encodeTerrain(w.terrains));
    h.add(*encodeRules(someRules()));
    CHECK(h.value() == 1523067053465176909ull);
}
TEST_CASE("golden: 자동 타일의 변형과 붓의 무작위") {
    World w;
    std::vector<TileInstance> tiles;
    for (u32 i = 0; i < 16; ++i) {
        tiles.push_back({World::id(World::kGrass), {static_cast<u8>(i % 8)}, {}, 0});
    }
    auto rules = AutoTileRuleSet::edge16("g", w.grass, tiles);
    REQUIRE(rules);
    for (AutoTileRule& r : rules->rules) {
        r.variants.push_back({{World::id(World::kGrass), {8}, {}, 0}, 2});
        r.variants.push_back({{World::id(World::kGrass), {9}, {}, 0}, 3});
    }
    const auto resolver = AutoTileResolver::create({*rules}, w.tilesets, 77);
    REQUIRE(resolver);
    Tilemap m = infiniteMap();
    const LayerId l = *m.addTileLayer("a");
    Rng rng(5);
    for (int i = 0; i < 2500; ++i) {
        REQUIRE(m.setTile(l, {rng.range(-40, 40), rng.range(-40, 40)}, World::id(0)));
    }
    REQUIRE(resolver->apply(m, l, {-41, -41, 83, 83}));
    Hash h;
    for (i32 y = -41; y < 42; ++y) {
        for (i32 x = -41; x < 42; ++x) {
            h.add(u64{m.getTile(l, {x, y}).transform.bits});
        }
    }
    CHECK(h.value() == 10890822876908249325ull);
}
TEST_CASE("golden: 좌표 · 영역 · 사각형 병합의 결과") {
    Hash h;
    Rng rng(9);
    for (const GridType type : {GridType::Orthogonal, GridType::Isometric, GridType::Hexagonal}) {
        GridLayout g;
        g.type = type;
        g.tileWidth = 64;
        g.tileHeight = 32;
        const CoordinateConverter c(g, 32);
        for (int i = 0; i < 20000; ++i) {
            const auto t = c.worldToTile(WorldCoord{rng.range(-40000, 40000) * 0.25, rng.range(-40000, 40000) * 0.25});
            REQUIRE(t);
            h.add(static_cast<u64>(static_cast<u32>(t->x)) << 32 | static_cast<u32>(t->y));
        }
    }
    World w;
    Tilemap m = makeMap(96, 96);
    const LayerId l = *m.addTileLayer("a");
    for (int i = 0; i < 9000; ++i) {
        const TileCoord at{rng.range(0, 95), rng.range(0, 95)}; // 인자의 평가 순서에 기대지 않는다
        REQUIRE(m.setTile(l, at, World::id(static_cast<u32>(rng.range(0, 8)))));
    }
    const MapQuery q(m, w.tilesets, w.terrains);
    for (const CollisionRect& r : CollisionGrid::build(q)->shapes(q).rects) {
        h.add(static_cast<u64>(r.tiles.x) << 48 | static_cast<u64>(r.tiles.y) << 32 | u64{r.tiles.width} << 16 | r.tiles.height);
    }
    const auto regions = findNavigationRegions(*NavigationGrid::build(*SubGrid::create(q), {w.ground, 2, true}));
    for (const NavigationRegion& r : regions.regions) {
        h.add(r.cellCount);
    }
    CHECK(h.value() == 16565665383651167375ull);
}
