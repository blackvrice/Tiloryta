#include <tiloryta/adapters/DynamorytaAdapter.hpp>

#include "TestUtil.hpp"
using namespace testutil;

TEST_CASE("Dynamoryta: 벽이 실제로 물체를 막는다") {
    World w;
    Tilemap m = makeMap(16, 16);
    const LayerId l = *m.addTileLayer("g");
    REQUIRE(m.fillRegion(l, {0, 10, 16, 2}, {World::id(World::kWall), {}, {}, 0}));
    REQUIRE(m.setTile(l, {3, 3}, World::id(World::kTriangle)));
    const MapQuery q(m, w.tilesets, w.terrains);
    const CollisionShapes shapes = CollisionGrid::build(q)->shapes(q);
    dynamoryta::PhysicsWorld2D world;
    world.setGravity({0, 10}); // 화면 아래가 +y
    const auto body = createStaticBody(world, shapes, {.unitsPerMeter = 32});
    REQUIRE(body);
    std::array<dynamoryta::OverlapHit2D, 4> hits{};
    CHECK(world.overlapCircle({8, 10.5f}, 0.1f, hits) == 1);
    CHECK(world.overlapCircle({8, 5}, 0.1f, hits) == 0);
    CHECK(world.overlapCircle({3.2f, 3.2f}, 0.05f, hits) == 1);
    CHECK(world.overlapCircle({3.9f, 3.9f}, 0.05f, hits) == 0);
    dynamoryta::BodyDesc2D bd;
    bd.position = {8, 5};
    const auto ball = world.createBody(bd);
    REQUIRE(ball);
    dynamoryta::ColliderDesc2D cd;
    cd.shape = dynamoryta::CircleShape(0.5f);
    REQUIRE(world.addCollider(*ball, cd));
    for (int i = 0; i < 300; ++i) {
        REQUIRE(world.stepFixed(1.0f / 60.0f));
    }
    CHECK(world.overlapCircle({8, 9.5f}, 0.1f, hits) == 1); // 벽 (y = 10) 위에 멈춰 있다
}
TEST_CASE("Dynamoryta: 오목한 모양은 거절하고 세계를 바꾸지 않는다") {
    dynamoryta::PhysicsWorld2D world;
    CollisionShapes s;
    s.polygons.push_back({{{0, 0}, {10, 0}, {2, 2}, {0, 10}}, {0, 0, 1, 1}});
    CHECK(createStaticBody(world, s).error().code == ErrorCode::Unsupported);
    CHECK(world.bodyCount() == 0);
    CHECK_FALSE(createStaticBody(world, {}, {.unitsPerMeter = 0}));
}
