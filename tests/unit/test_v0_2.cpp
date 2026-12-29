#include <doctest/doctest.h>

#include <tiloryta/query/PathQuery.hpp>

using namespace tiloryta;

TEST_CASE("Tiloryta v0.2: Bresenham Line-of-Sight and A* Tile Pathfinding") {
    // 8x8 격자, x=3 열의 y=0..5 에 벽 배치
    auto walkable = [](TileCoord c) -> bool {
        if (c.x < 0 || c.y < 0 || c.x >= 8 || c.y >= 8) return false;
        if (c.x == 3 && c.y <= 5) return false;
        return true;
    };

    CHECK(hasLineOfSight({0, 0}, {2, 2}, walkable));
    CHECK_FALSE(hasLineOfSight({0, 2}, {6, 2}, walkable));

    auto path = findTilePath({1, 2}, {6, 2}, walkable);
    REQUIRE(path.has_value());
    CHECK(path->front() == TileCoord{1, 2});
    CHECK(path->back() == TileCoord{6, 2});
    // 벽(x=3, y<=5)을 피해 y=6 이상을 통과해야 함
    bool passedAroundWall = false;
    for (const auto& c : *path) {
        CHECK(walkable(c));
        if (c.x == 3 && c.y >= 6) passedAroundWall = true;
    }
    CHECK(passedAroundWall);
}
