// 패키지 소비자: 설치된 헤더와 라이브러리만으로 맵을 만들고 조회 · 편집 · 저장한다
#include <cstdio>

#include <tiloryta/Tiloryta.hpp>
#if defined(CONSUMER_USE_IO)
#include <filesystem>

#include <tiloryta/interop/Csv.hpp>
#include <tiloryta/interop/TiledJson.hpp>
#include <tiloryta/io/Files.hpp>
#endif

using namespace tiloryta;
#define CHECK(c)                                                       \
    do {                                                               \
        if (!(c)) {                                                    \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #c);       \
            return 1;                                                  \
        }                                                              \
    } while (false)

int main() {
    CHECK(libraryVersionString() == TILORYTA_VERSION_STRING);
    TerrainRegistry terrains;
    const auto ground = terrains.addMovementType("Ground");
    const auto grass = terrains.add({.name = "Grass", .properties = {.cost = {.base = 10}}});
    CHECK(ground && grass);
    TilesetBuilder b({.id = {1}, .name = "t"});
    CHECK(b.setGridTexture({"t.png", {128, 32}}));
    CHECK(b.describeTile(0, {.properties = {.terrain = *grass}}));
    CHECK(b.describeTile(1, {.metadata = {"wall", ""}, .properties = {.collision = TileCollision::full()}}));
    const auto set = b.build();
    TilesetRegistry tilesets;
    CHECK(set && tilesets.add(*set));
    auto map = TilemapBuilder("game").size(64, 64).tileset(**set).layer("Ground").build();
    CHECK(map);
    const LayerId layer = map->findLayer("Ground")->id();
    CHECK(map->fillRegion(layer, {0, 0, 64, 64}, {TileId::make({1}, 0), {}, {}, 0}));

    MapEditHistory history;
    MapEditTransaction edit(*map, "wall");
    CHECK(edit.drawLine(layer, {10, 10}, {20, 10}, {(*set)->find("wall")->id, {}, {}, 0}));
    auto command = edit.commit();
    CHECK(command);
    history.push(std::move(*command));

    auto grid = SubGrid::create(MapQuery(*map, tilesets, terrains));
    CHECK(grid);
    CHECK(!grid->isWalkable({15 * 4, 10 * 4}, *ground));
    CHECK(grid->movementCost({0, 0}, *ground) == 10);
    const auto blocker = grid->addBlocker({.region = {0, 0, 8, 8}});
    CHECK(blocker && !grid->isWalkable({0, 0}, *ground));
    CHECK(grid->removeBlocker(*blocker));
    CHECK(grid->movementCost({0, 0}, *ground) == 10);
    TileRenderData render;
    CHECK(buildRenderData(*map, tilesets, {0, 0, 640, 480}, {}, render));
    CHECK(render.instances().size() == 300);
    const auto bytes = encodeMap(*map);
    CHECK(bytes && decodeMap(*bytes)->sameContent(*map));
    CHECK(history.undo(*map));
    CHECK(map->getTile(layer, {15, 10}).id.local() == 0);

#if defined(CONSUMER_USE_IO)
    CHECK(saveMap("consumer.tlmap", *map));
    CHECK(saveMap("consumer.json", *map, {FileEncoding::Json}));
    CHECK(loadMap("consumer.tlmap")->sameContent(*map));
    CHECK(loadMap("consumer.json")->sameContent(*map));
    CHECK(exportLayerCsv(*map, layer)->region.width == 64);
    CHECK(!importTiledMap("{}"));
    CHECK(std::filesystem::remove("consumer.tlmap") && std::filesystem::remove("consumer.json"));
#endif
    std::printf("Tiloryta %s consumer OK\n", TILORYTA_VERSION_STRING);
}
