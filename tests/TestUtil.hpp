#pragma once
#include <doctest/doctest.h>

#include <tiloryta/autotile/AutoTile.hpp>
#include <tiloryta/editing/Editing.hpp>
#include <tiloryta/map/Tilemap.hpp>
#include <tiloryta/navigation/NavigationData.hpp>
#include <tiloryta/query/MapQuery.hpp>
#include <tiloryta/rendering/RenderData.hpp>
#include <tiloryta/terrain/SubGrid.hpp>
#include <tiloryta/validation/Validation.hpp>

namespace testutil {
using namespace tiloryta;

// 재현 가능한 난수 (xorshift64*)
class Rng {
public:
    explicit Rng(u64 seed) : m_s(seed * 0x9E37'79B9'7F4A'7C15ull + 1) {}
    u64 next() {
        m_s ^= m_s >> 12;
        m_s ^= m_s << 25;
        m_s ^= m_s >> 27;
        return m_s * 0x2545'F491'4F6C'DD1Dull;
    }
    // [lo, hi]
    i32 range(i32 lo, i32 hi) { return lo + static_cast<i32>(next() % static_cast<u64>(i64{hi} - lo + 1)); }
    bool chance(i32 percent) { return range(0, 99) < percent; }

private:
    u64 m_s;
};

// 시험용 세계: 타일셋 1 (8×8 칸), 지형 몇 가지, 이동 유형 셋
struct World {
    TerrainRegistry terrains;
    TilesetRegistry tilesets;
    MovementTypeId ground{}, water{}, air{};
    TerrainId grass{}, sea{}, rock{}, bridge{}, forest{};
    // 타일 번호
    static constexpr u32 kGrass = 0, kSea = 1, kRock = 2, kBridge = 3, kForest = 4, kWall = 5, kHalf = 6, kDecor = 7, kTriangle = 8;
    [[nodiscard]] static TileId id(u32 local) { return TileId::make({1}, local); }

    World() {
        ground = *terrains.addMovementType("Ground");
        water = *terrains.addMovementType("Naval");
        air = *terrains.addMovementType("Air");
        const auto add = [&](const char* name, TerrainMask pass, u16 cost, bool build, i16 height = 0) {
            TerrainDefinition d;
            d.name = name;
            d.properties.passable = pass;
            d.properties.cost.base = cost;
            d.properties.buildable = build;
            d.properties.height = height;
            return *terrains.add(d);
        };
        const TerrainMask g = TerrainMask::of(ground);
        const TerrainMask a = TerrainMask::of(air);
        grass = add("Grass", g | a, 10, true);
        sea = add("Sea", TerrainMask::of(water) | a, 10, false);
        rock = add("Rock", a, 10, false, 3);
        bridge = add("Bridge", g | a, 5, false);
        forest = add("Forest", g | a, 25, false);
        TilesetDescriptor d;
        d.id = {1};
        d.name = "basic";
        d.tileSize = {32, 32};
        TilesetBuilder b(d);
        REQUIRE(b.setGridTexture({"basic.png", {256, 256}}));
        const auto describe = [&](u32 local, const char* name, TerrainId t, TileCollision c = {}) {
            TileDescriptor td;
            td.metadata = {name, "test"};
            td.properties.terrain = t;
            td.properties.collision = std::move(c);
            REQUIRE(b.describeTile(local, td));
        };
        describe(kGrass, "grass", grass);
        describe(kSea, "sea", sea);
        describe(kRock, "rock", rock);
        describe(kBridge, "bridge", bridge);
        describe(kForest, "forest", forest);
        describe(kWall, "wall", {}, TileCollision::full());
        describe(kHalf, "half", {}, TileCollision::fromRects({{0.0f, 0.0f, 0.5f, 1.0f}}));
        describe(kDecor, "decor", {});
        describe(kTriangle, "triangle", {}, TileCollision::fromPolygon({{0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}}));
        auto t = b.build();
        REQUIRE(t);
        REQUIRE(tilesets.add(*t));
    }
};

inline Tilemap makeMap(u32 w, u32 h, u32 chunk = 32) {
    auto m = TilemapBuilder("test").size(w, h).chunkSize(chunk).build();
    REQUIRE(m);
    return std::move(*m);
}
inline Tilemap infiniteMap(u32 chunk = 32) {
    auto m = TilemapBuilder("infinite").infinite().chunkSize(chunk).build();
    REQUIRE(m);
    return std::move(*m);
}
} // namespace testutil
