// 육각 맵: 이웃, 거리, 범위, 선. Pointy Top 과 Flat Top.
#include "Sample.hpp"
using namespace sample;

int main() {
    for (const HexOrientation orientation : {HexOrientation::PointyTop, HexOrientation::FlatTop}) {
        const bool pointy = orientation == HexOrientation::PointyTop;
        Tilemap map = must(TilemapBuilder("hex").size(11, 9).hexagonal(orientation).tileSize(pointy ? 28 : 32, pointy ? 32 : 28).layer("Ground").build());
        const LayerId ground = map.layers()[0].id();
        const CoordinateConverter grid = map.converter();
        const TileCoord center{5, 4};

        std::printf("%s: neighbors of (5, 4):", pointy ? "pointy top" : "flat top");
        const NeighborList neighbors = grid.neighbors(center);
        SAMPLE_CHECK(neighbors.count == 6);
        for (const TileCoord n : neighbors) {
            std::printf(" (%d, %d)", n.x, n.y);
            SAMPLE_CHECK(grid.gridDistance(center, n) == 1);
            must(map.setTile(ground, n, TileId::make({1}, 1)));
        }
        std::printf("\n");
        print({0, 0, 11, 9}, [&](TileCoord c) { return c == center ? '*' : static_cast<char>('0' + grid.gridDistance(center, c)); });

        // 반지름 2 안의 칸은 1 + 6 + 12 = 19개다
        int inRange = 0;
        for (i32 y = 0; y < 9; ++y) {
            for (i32 x = 0; x < 11; ++x) {
                inRange += grid.gridDistance(center, {x, y}) <= 2 ? 1 : 0;
                SAMPLE_CHECK(*grid.worldToTile(grid.tileCenter({x, y})) == (TileCoord{x, y}));
                SAMPLE_CHECK(grid.fromAxial(grid.toAxial({x, y})) == (TileCoord{x, y}));
            }
        }
        SAMPLE_CHECK(inRange == 19);
        int steps = 0;
        forEachTileOnLine(grid, {0, 0}, {10, 8}, [&](TileCoord) { ++steps; });
        SAMPLE_CHECK(steps == static_cast<int>(grid.gridDistance({0, 0}, {10, 8})) + 1);
    }
}
