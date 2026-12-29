#include <cmath>

#include <tiloryta/core/VersionInfo.hpp>

#include "TestUtil.hpp"
using namespace testutil;

TEST_CASE("version: 헤더와 라이브러리가 같다") {
    CHECK(libraryVersion() == Version{TILORYTA_VERSION_MAJOR, TILORYTA_VERSION_MINOR, TILORYTA_VERSION_PATCH});
    CHECK(libraryVersionString() == "0.2.0");
}
TEST_CASE("properties: 넣고 바꾸고 지운다") {
    Properties p;
    CHECK(p.set("b", 3));
    CHECK(p.set("a", "text"));
    CHECK(p.set("c", true));
    CHECK(p.set("b", 1.5));
    CHECK(p.size() == 3);
    CHECK(p.entries()[0].key == "a");
    CHECK(*p.get<std::string>("a") == "text");
    CHECK(*p.get<f64>("b") == 1.5);
    CHECK(p.get<i64>("b") == nullptr);
    CHECK(*p.get<bool>("c"));
    CHECK_FALSE(p.set("", 1));
    CHECK_FALSE(p.set("nan", PropertyValue(std::nan(""))));
    CHECK(p.erase("a"));
    CHECK_FALSE(p.erase("a"));
}
TEST_CASE("error: 설명 문자열") {
    CHECK(Error{ErrorCode::ParseError, "bad", "file"}.describe() == "ParseError: bad [file]");
}
TEST_CASE("tile id: 빈 타일과 유효하지 않은 타일을 구분한다") {
    CHECK(TileId::empty().isEmpty());
    CHECK_FALSE(TileId::empty().isValid());
    CHECK_FALSE(TileId::invalid().isEmpty());
    CHECK_FALSE(TileId::invalid().isValid());
    CHECK(TileId::make({1}, 0).isValid());
    CHECK_FALSE(TileId::make({1}, 0).isEmpty());
    CHECK(TileId::make({4095}, 0) == TileId::invalid());
    CHECK(TileId::make({1}, TileId::kMaxLocal + 1) == TileId::invalid());
    const TileId t = TileId::make({4094}, TileId::kMaxLocal);
    CHECK(t.isValid());
    CHECK(t.tileset().value == 4094);
    CHECK(t.local() == TileId::kMaxLocal);
}
TEST_CASE("tile transform: 합성이 점을 옮긴 결과와 같다") {
    const Vec2 p{0.2f, 0.7f};
    const auto near = [](Vec2 a, Vec2 b) { return std::fabs(a.x - b.x) < 1e-5f && std::fabs(a.y - b.y) < 1e-5f; };
    for (u32 i = 0; i < 16; ++i) {
        const TileTransform t{static_cast<u8>(i)};
        const Vec2 q = t.apply(p);
        CHECK(near(t.normalized().apply(p), q));
        CHECK(near(t.rotatedCw().apply(p), {1.0f - q.y, q.x}));
        CHECK(near(t.flippedX().apply(p), {1.0f - q.x, q.y}));
        CHECK(near(t.flippedY().apply(p), {q.x, 1.0f - q.y}));
        CHECK(t.rotatedCw(4) == t.normalized());
    }
}
TEST_CASE("terrain registry: 등록 · 교체 · 제거 · 이동 유형") {
    TerrainRegistry r;
    const auto walk = r.addMovementType("Walk");
    const auto hover = r.addMovementType("Hover");
    REQUIRE((walk && hover));
    CHECK_FALSE(r.addMovementType("Walk"));
    CHECK_FALSE(r.addMovementType(""));
    TerrainDefinition d;
    d.name = "Swamp";
    d.properties.passable = TerrainMask::of(*hover);
    d.properties.cost.overrides[hover->value] = 7;
    const auto id = r.add(d);
    REQUIRE(id);
    CHECK(id->value == 1);
    CHECK(r.movementCost(*id, *walk) == 0);
    CHECK(r.movementCost(*id, *hover) == 7);
    CHECK_FALSE(r.add(d)); // 이름 중복
    d.id = *id;
    d.properties.passable = TerrainMask::all();
    CHECK(r.replace(d));
    CHECK(r.movementCost(*id, *walk) == 1);
    CHECK(r.remove(*id));
    CHECK(r.find(*id) == nullptr);
    CHECK_FALSE(r.remove(*id));
    for (u32 i = 2; i < kMaxMovementTypes; ++i) {
        CHECK(r.addMovementType("m" + std::to_string(i)));
    }
    CHECK_FALSE(r.addMovementType("too many"));
}
