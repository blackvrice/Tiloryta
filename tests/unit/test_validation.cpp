#include "TestUtil.hpp"
using namespace testutil;

TEST_CASE("validation: 문제를 종류별로 모은다") {
    World w;
    Tilemap m = makeMap(32, 32);
    const LayerId l = *m.addTileLayer("g");
    REQUIRE(m.addTilesetReference({{1}, "basic", ""}));
    REQUIRE(m.fillRegion(l, {0, 0, 4, 4}, {World::id(0), {}, {}, 0}));
    auto r = validateMap(m, &w.tilesets, &w.terrains);
    REQUIRE(r);
    CHECK(r->issues.empty());

    REQUIRE(m.addTilesetReference({{3}, "gone", ""}));
    REQUIRE(m.fillRegion(l, {5, 0, 3, 1}, {TileId::make({1}, 5000), {}, {}, 0}));
    REQUIRE(m.setTile(l, {9, 0}, TileId::make({2}, 0)));
    TileOverride o;
    o.terrain = TerrainId{99};
    REQUIRE(m.setOverride(l, {20, 20}, o));
    const LayerId dup = *m.addObjectLayer("g");
    MapObject p;
    p.position = {-500, 0};
    REQUIRE(m.addObject(dup, p));
    r = validateMap(m, &w.tilesets, &w.terrains);
    const auto find = [&](ValidationCode c) -> const ValidationIssue* {
        for (const ValidationIssue& i : r->issues) {
            if (i.code == c && i.layer.valid()) {
                return &i;
            }
        }
        return nullptr;
    };
    CHECK_FALSE(r->ok());
    REQUIRE(find(ValidationCode::UnknownTile));
    CHECK(find(ValidationCode::UnknownTile)->count == 3);
    CHECK(find(ValidationCode::UnknownTile)->coord == TileCoord{5, 0});
    CHECK(find(ValidationCode::UnknownTileset));
    CHECK(find(ValidationCode::UndeclaredTileset));
    CHECK(find(ValidationCode::UnknownTerrain));
    CHECK(find(ValidationCode::OverrideOnEmptyCell));
    CHECK(find(ValidationCode::DuplicateLayerName));
    CHECK(find(ValidationCode::ObjectOutsideMap));
    CHECK(validateMap(m)->ok()); // 레지스트리 없이는 구조만 본다
}
