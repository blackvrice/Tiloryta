// 등각 (마름모) 맵: 타일 ↔ 월드 좌표, 마우스로 타일 고르기, 뒤에서 앞으로 그리는 순서.
#include "Sample.hpp"
using namespace sample;

int main() {
    TilesetRegistry tilesets;
    TilesetBuilder b({.id = {1}, .name = "iso", .kind = TilesetKind::Images});
    must(b.addImageTile({"floor.png", {64, 32}}));
    must(b.addImageTile({"tower.png", {64, 96}})); // 칸보다 키가 큰 그림은 위로 넘친다
    must(tilesets.add(must(b.build())));

    Tilemap map = must(TilemapBuilder("iso").size(8, 8).grid(GridType::Isometric).tileSize(64, 32).layer("Ground").layer("Buildings").build());
    const LayerId ground = map.layers()[0].id();
    const LayerId buildings = map.layers()[1].id();
    must(map.fillRegion(ground, {0, 0, 8, 8}, {TileId::make({1}, 0), {}, {}, 0}));
    must(map.setTile(buildings, {3, 3}, TileId::make({1}, 1)));
    must(map.setTile(buildings, {4, 4}, TileId::make({1}, 1)));

    const CoordinateConverter grid = map.converter();
    for (const TileCoord c : {TileCoord{0, 0}, TileCoord{7, 0}, TileCoord{0, 7}, TileCoord{7, 7}}) {
        const WorldCoord p = grid.tileCenter(c);
        std::printf("tile (%d, %d) center -> world (%.0f, %.0f)\n", c.x, c.y, p.x, p.y);
        SAMPLE_CHECK(*grid.worldToTile(p) == c);
    }
    // Picking: 화면의 점 → 월드 → 타일. 마름모의 사각형이 아니라 마름모 자체로 판정한다
    const WorldCoord mouse{40, 100};
    const TileCoord picked = *grid.worldToTile(mouse);
    std::printf("mouse (%.0f, %.0f) -> tile (%d, %d)\n", mouse.x, mouse.y, picked.x, picked.y);
    SAMPLE_CHECK((picked == TileCoord{3, 2}));

    TileRenderData render;
    must(buildRenderData(map, tilesets, {-300, -100, 600, 500}, {}, render));
    SAMPLE_CHECK(render.instances().size() == 66);
    // 두 탑 가운데 앞 (아래) 에 있는 것이 나중에 그려진다
    const auto towers = render.instances().last(2);
    SAMPLE_CHECK(towers[0].position.y < towers[1].position.y);
    std::printf("%zu tiles in %zu batches, back to front\n", render.instances().size(), render.batches().size());
}
