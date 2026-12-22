// 맵을 만들고, 타일을 놓고, 저장했다가 다시 읽는다.
#include "Sample.hpp"
#if defined(SAMPLE_HAS_IO)
#include <tiloryta/io/Files.hpp>
#endif
using namespace sample;

int main(int argc, char** argv) {
    // 1. 타일셋: 128×32 그림을 32×32 타일 네 개로 나눈다
    TilesetBuilder tiles({.id = {1}, .name = "basic", .tileSize = {32, 32}});
    must(tiles.setGridTexture({"basic.png", {128, 32}}));
    must(tiles.describeTile(1, {.metadata = {"flower", "decoration"}}));
    must(tiles.describeTile(3, {.metadata = {"wall", "building"}, .properties = {.collision = TileCollision::full()}}));
    TilesetRegistry tilesets;
    must(tilesets.add(must(tiles.build())));
    const Tileset& basic = *tilesets.find(TilesetId{1});

    // 2. 맵: 12×6 타일, 레이어 하나
    Tilemap map = must(TilemapBuilder("meadow").size(12, 6).tileSize(32, 32).tileset(basic, "basic.tlset").layer("Ground").build());
    const LayerId ground = map.findLayer("Ground")->id();
    const TileInstance grass{TileId::make({1}, 0), {}, {}, 0};
    must(map.fillRegion(ground, {0, 0, 12, 6}, grass));
    must(map.setTile(ground, {4, 2}, basic.find("flower")->id));
    for (i32 x = 7; x < 11; ++x) {
        must(map.setTile(ground, {x, 4}, basic.find("wall")->id));
    }
    print({0, 0, 12, 6}, [&](TileCoord c) { return ".f?#"[map.getTile(ground, c).id.local()]; });

    // 3. 조회: 월드 좌표의 타일, 맵 밖
    const TileCoord picked = *map.converter().worldToTile({4 * 32.0 + 10, 2 * 32.0 + 10});
    const TileDefinition* def = tilesets.find(map.getTile(ground, picked).id);
    std::printf("picked (%d, %d): %s\n", picked.x, picked.y, def->metadata.name.c_str());
    SAMPLE_CHECK(def->metadata.name == "flower");
    SAMPLE_CHECK(map.lookupTile(ground, {12, 0}).status == CellStatus::OutOfBounds);
    SAMPLE_CHECK(!map.setTile(ground, {12, 0}, grass)); // 조용히 넘기지 않고 오류를 돌려준다

    // 4. 저장과 불러오기 (코어만으로 메모리에, IO 가 있으면 파일로도)
    const std::vector<u8> bytes = must(encodeMap(map));
    const Tilemap loaded = must(decodeMap(bytes));
    SAMPLE_CHECK(loaded.sameContent(map));
    std::printf("saved %zu bytes and loaded the same map\n", bytes.size());
#if defined(SAMPLE_HAS_IO)
    if (argc > 1) {
        const std::filesystem::path folder(argv[1]);
        std::filesystem::create_directories(folder);
        must(saveMap(folder / "meadow.tlmap", map));
        must(saveMap(folder / "meadow.json", map, {FileEncoding::Json}));
        must(saveTileset(folder / "basic.tlset", basic));
        SAMPLE_CHECK(must(loadMap(folder / "meadow.tlmap")).sameContent(map));
        SAMPLE_CHECK(must(loadMap(folder / "meadow.json")).sameContent(map));
        std::printf("wrote meadow.tlmap, meadow.json and basic.tlset\n");
    }
#else
    (void)argc;
    (void)argv;
#endif
}
