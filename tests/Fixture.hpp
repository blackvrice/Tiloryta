#pragma once
// 직렬화 시험이 함께 쓰는, 모든 기능을 담은 맵 · 타일셋 · 규칙
#include <tiloryta/serialization/Binary.hpp>

#include "TestUtil.hpp"

namespace testutil {

inline Tilemap richMap(u64 seed = 1, bool finite = false) {
    TilemapBuilder b("월드");
    b.chunkSize(16).tileSize(32, 24);
    finite ? b.bounds({-20, -20, 70, 50}) : b.infinite();
    auto built = b.build();
    REQUIRE(built);
    Tilemap m = std::move(*built);
    m.setId({0xFFEE'DDCC'BBAA'9988ull});
    REQUIRE(m.properties().set("music", "theme"));
    REQUIRE(m.properties().set("gravity", 3.0));
    REQUIRE(m.properties().set("players", 4));
    REQUIRE(m.properties().set("pvp", true));
    REQUIRE(m.addTilesetReference({{1}, "basic", "basic.tlset"}));
    REQUIRE(m.addTilesetReference({{7}, "extra", ""}));
    const LayerId group = *m.addGroupLayer("묶음");
    const LayerId ground = *m.addTileLayer("ground", group);
    const LayerId decor = *m.addTileLayer("decor", group);
    const LayerId amount = *m.addPropertyLayer("amount");
    const LayerId objects = *m.addObjectLayer("objects");
    REQUIRE(m.addImageLayer("sky", {"sky.png", {640, 480}, true, false}));
    Rng rng(seed);
    for (int i = 0; i < 900; ++i) {
        const TileCoord c{rng.range(-20, 49), rng.range(-20, 29)};
        // 함수 인자의 평가 순서는 컴파일러마다 다르다. 난수는 한 문장에 하나씩 꺼낸다 (골든 값이 같아야 한다)
        const TilesetId set{static_cast<u16>(rng.chance(80) ? 1 : 7)};
        TileInstance tile;
        tile.id = TileId::make(set, static_cast<u32>(rng.range(0, 40)));
        tile.transform.bits = static_cast<u8>(rng.range(0, 15));
        tile.flags = static_cast<TileFlags>(rng.range(0, 255));
        tile.height = static_cast<i16>(rng.range(-9, 9));
        REQUIRE(m.setTile(ground, c, tile));
        if (rng.chance(10)) {
            TileOverride o;
            o.terrain = rng.chance(50) ? std::optional(TerrainId{3}) : std::nullopt;
            o.movementCost = rng.chance(50) ? std::optional<u16>(0) : std::nullopt;
            o.buildable = rng.chance(50) ? std::optional(false) : std::nullopt;
            o.solid = true;
            if (rng.chance(30)) {
                REQUIRE(o.properties.set("owner", rng.range(0, 9)));
            }
            REQUIRE(m.setOverride(ground, c, o));
        }
        const TileCoord at{rng.range(0, 40), rng.range(0, 20)};
        REQUIRE(m.setValue(amount, at, rng.range(-1000, 1000)));
    }
    REQUIRE(m.fillRegion(decor, {0, 0, 16, 16}, {TileId::make({1}, 7), {}, {}, 0}));
    MapObject o;
    o.name = "start";
    o.type = "spawn";
    o.position = {12.5, -3.25};
    REQUIRE(o.properties.set("team", 1));
    REQUIRE(m.addObject(objects, o));
    o.shape = MapObjectShape::Polygon;
    o.points = {{0, 0}, {50, 0}, {0.1, 40}};
    o.rotation = 30;
    REQUIRE(m.addObject(objects, o));
    o = {};
    o.shape = MapObjectShape::Tile;
    o.width = 32;
    o.height = 48;
    o.tile = {TileId::make({1}, 3), {5}, {}, 2};
    o.visible = false;
    const MapObjectId gone = *m.addObject(objects, o);
    REQUIRE(m.addObject(objects, o));
    REQUIRE(m.removeObject(objects, gone)); // id 는 다시 쓰이지 않는다
    LayerInfo info = m.layer(decor)->info();
    info.opacity = 0.1f;
    info.offset = {1.5f, -2};
    info.parallax = {0.5f, 0.25f};
    info.visible = false;
    REQUIRE(info.properties.set("z", 2.5));
    REQUIRE(m.updateLayer(info));
    REQUIRE(m.setLayerLocked(objects, true));
    m.clearDirty();
    return m;
}
inline void checkSame(const Tilemap& a, const Tilemap& b) {
    CHECK(a.sameContent(b));
    CHECK(a.descriptor() == b.descriptor());
    CHECK(a.nextLayerId() == b.nextLayerId());
    CHECK(a.nextObjectId() == b.nextObjectId());
    CHECK(std::equal(a.tilesets().begin(), a.tilesets().end(), b.tilesets().begin(), b.tilesets().end()));
}
inline std::shared_ptr<const Tileset> atlasTileset() {
    TilesetDescriptor d;
    d.id = {9};
    d.name = "atlas";
    d.kind = TilesetKind::Atlas;
    REQUIRE(d.properties.set("author", "me"));
    TilesetBuilder b(d);
    REQUIRE(b.addTexture({"a.png", {64, 64}}));
    REQUIRE(b.addTexture({"b.png", {}}));
    TileDescriptor t;
    t.metadata = {"one", "cat"};
    t.properties.buildable = false;
    t.properties.movementCost = 7;
    t.animation.frames = {{3, 100}, {900000, 50}};
    REQUIRE(t.properties.custom.set("hp", 10));
    REQUIRE(b.addAtlasTile({0, {1, 2, 30, 40}, 0xFFFF'0000'1111'2222ull}, t, 3u));
    REQUIRE(b.addAtlasTile({1, {5, 5, 8, 8}, 0}, {}, 900000u));
    auto s = b.build();
    REQUIRE(s);
    return *s;
}
inline void checkSame(const Tileset& a, const Tileset& b) {
    CHECK(a.descriptor() == b.descriptor());
    CHECK(std::equal(a.textures().begin(), a.textures().end(), b.textures().begin(), b.textures().end()));
    CHECK(std::equal(a.tiles().begin(), a.tiles().end(), b.tiles().begin(), b.tiles().end()));
}
inline std::vector<AutoTileRuleSet> someRules() {
    std::vector<TileInstance> t;
    for (u32 i = 0; i < 16; ++i) {
        t.push_back({TileId::make({1}, i), {static_cast<u8>(i)}, {}, 0});
    }
    std::vector<AutoTileRuleSet> out{*AutoTileRuleSet::edge16("road", {4}, t)};
    out[0].connects = {{2}, {5}};
    out[0].rules[3].priority = -2;
    out[0].rules[3].variants.push_back({t[1], 5});
    out[0].transitions.push_back({{2}, 7, {out[0].rules[0]}});
    return out;
}
} // namespace testutil
