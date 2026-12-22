// RTS 맵: 256×256 타일 (32 px), 8 px 이동 격자, 지형 · 절벽 · 다리 · 자원 · 시작 위치 · 건물 배치.
// 레이어 이름과 뜻은 모두 이 샘플이 정한다. SDK 는 어떤 이름도 특별히 다루지 않는다.
#include <cmath>

#include "Sample.hpp"
#if defined(SAMPLE_HAS_IO)
#include <tiloryta/io/Files.hpp>
#endif
using namespace sample;

namespace {
constexpr u32 kSize = 256;

struct Rts {
    TerrainRegistry terrains;
    TilesetRegistry tilesets;
    MovementTypeId ground{}, air{}, naval{};
    LayerId groundLayer{}, terrain{}, decoration{}, collision{}, navigation{}, resource{}, buildingPlacement{}, spawnPoint{};
    [[nodiscard]] TileInstance tile(const char* name) const { return {tilesets.find(TilesetId{1})->find(name)->id, {}, {}, 0}; }

    Rts() {
        ground = must(terrains.addMovementType("Ground"));
        air = must(terrains.addMovementType("Air"));
        naval = must(terrains.addMovementType("Naval"));
        const TerrainMask g = TerrainMask::of(ground);
        const TerrainMask a = TerrainMask::of(air);
        const TerrainMask n = TerrainMask::of(naval);
        struct Row {
            const char* name;
            TerrainMask passable;
            u16 cost;
            bool build;
            bool vision; // 시야를 막는가
            i16 height;
        };
        TilesetBuilder tiles({.id = {1}, .name = "terrain", .tileSize = {32, 32}});
        must(tiles.setGridTexture({"terrain.png", {512, 32}}));
        u32 local = 0;
        for (const Row& r : {Row{"Grass", g | a, 10, true, false, 0}, {"Dirt", g | a, 11, true, false, 0}, {"Sand", g | a, 14, true, false, 0}, {"Water", n | a, 12, false, false, 0},
                             {"DeepWater", n | a, 10, false, false, 0}, {"Rock", a, 10, false, true, 2}, {"Road", g | a, 7, false, false, 0}, {"Forest", g | a, 25, false, true, 0},
                             {"Snow", g | a, 16, true, false, 0}, {"Cliff", a, 10, false, true, 3}, {"Bridge", g | a, 7, false, false, 0}}) {
            const TerrainId id = must(terrains.add({.name = r.name,
                                                    .properties = {.passable = r.passable, .cost = {.base = r.cost}, .buildable = r.build, .blocksVision = r.vision, .height = r.height}}));
            must(tiles.describeTile(local++, {.metadata = {r.name, "terrain"}, .properties = {.terrain = id}}));
        }
        must(tiles.describeTile(local, {.metadata = {"flowers", "decoration"}}));
        must(tilesets.add(must(tiles.build())));
    }

    Tilemap makeMap() {
        Tilemap m = must(TilemapBuilder("two rivers").size(kSize, kSize).tileSize(32, 32).tileset(*tilesets.find(TilesetId{1})).build());
        groundLayer = must(m.addTileLayer("Ground"));
        terrain = must(m.addTileLayer("Terrain"));
        decoration = must(m.addTileLayer("Decoration"));
        collision = must(m.addPropertyLayer("Collision"));          // 0 이 아니면 지나가지 못한다
        navigation = must(m.addPropertyLayer("Navigation"));        // 지역 번호 (AI 가 쓴다)
        resource = must(m.addPropertyLayer("Resource"));            // 남은 자원량
        buildingPlacement = must(m.addPropertyLayer("BuildingPlacement")); // 0 이 아니면 건설할 수 없다
        spawnPoint = must(m.addObjectLayer("SpawnPoint"));

        must(m.fillRegion(groundLayer, {0, 0, kSize, kSize}, tile("Grass")));
        must(m.fillRegion(groundLayer, {0, 0, kSize, 40}, tile("Snow")));
        MapEditTransaction e(m, "terrain");
        for (i32 x = 0; x < static_cast<i32>(kSize); ++x) { // 구불구불한 강
            const i32 y = 128 + static_cast<i32>(std::lround(std::sin(x * 0.05) * 12));
            must(e.fillRect(terrain, {x, y - 4, 1, 9}, tile("Water")));
            must(e.fillRect(terrain, {x, y - 2, 1, 5}, tile("DeepWater")));
        }
        for (const i32 x : {60, 190}) { // 다리 둘 (폭 4) 과 길
            must(e.fillRect(terrain, {x, 90, 4, 80}, tile("Road")));
            for (i32 dx = 0; dx < 4; ++dx) {
                const i32 y = 128 + static_cast<i32>(std::lround(std::sin((x + dx) * 0.05) * 12));
                must(e.fillRect(terrain, {x + dx, y - 5, 1, 11}, tile("Bridge")));
            }
        }
        must(e.drawLine(terrain, {100, 60}, {150, 60}, tile("Cliff"))); // 절벽과 그 사이의 좁은 통로 (타일 1칸 = 이동 셀 4칸)
        must(e.erase(terrain, TileRegion{125, 60, 1, 1}));
        must(e.fillCircle(terrain, {40, 60}, 9, tile("Forest")));
        must(e.fillCircle(terrain, {220, 200}, 6, tile("Rock")));
        for (const TileCoord c : {TileCoord{30, 30}, TileCoord{226, 226}}) {
            must(e.fillValues(resource, {c.x - 12, c.y - 2, 2, 5}, 1500)); // 광물
            must(e.fillValues(buildingPlacement, {c.x - 15, c.y - 5, 8, 11}, 1)); // 자원 곁에는 짓지 못한다
        }
        must(e.fillValues(collision, {0, 0, kSize, 1}, 1)); // 북쪽 벽
        must(e.fillValues(navigation, {0, 0, kSize, 128}, 1));
        must(e.fillValues(navigation, {0, 128, kSize, 128}, 2));
        for (i32 i = 0; i < 200; ++i) {
            must(e.setTile(decoration, {(i * 37) % 256, 170 + (i * 53) % 80}, tile("flowers")));
        }
        must(e.commit());
        for (const auto& [team, c] : {std::pair{1, TileCoord{30, 30}}, {2, TileCoord{226, 226}}}) {
            MapObject o{.name = "Player " + std::to_string(team), .type = "start", .position = m.converter().tileCenter(c)};
            must(o.properties.set("team", team));
            must(m.addObject(spawnPoint, o));
        }
        return m;
    }
    [[nodiscard]] MapQuery query(const Tilemap& m) const {
        return MapQuery(m, tilesets, terrains, {.layers = {groundLayer, terrain}, .movementBlockLayers = {collision, resource}, .buildingBlockLayers = {resource, buildingPlacement}});
    }
};
} // namespace

int main(int argc, char** argv) {
    Rts rts;
    Tilemap map = rts.makeMap();
    SubGrid grid = must(SubGrid::create(rts.query(map), {.subdivisions = 4})); // 32 px 타일 → 8 px 이동 셀
    std::printf("map %u x %u tiles, movement grid %u x %u cells, %.1f MB\n", kSize, kSize, grid.region().width, grid.region().height, static_cast<f64>(grid.memoryBytes()) / 1048576.0);
    SAMPLE_CHECK(grid.region().width == 1024);
    print({88, 52, 74, 14}, [&](TileCoord c) {
        const u16 cost = grid.movementCost({c.x * 4, c.y * 4}, rts.ground);
        return cost == 0 ? '#' : cost > 20 ? 'f' : cost < 10 ? '=' : '.';
    });

    // 이동 유형마다 갈 수 있는 곳이 다르다
    const GridCoord river{20 * 4, 137 * 4};
    SAMPLE_CHECK(!grid.isWalkable(river, rts.ground) && grid.isWalkable(river, rts.naval) && grid.isWalkable(river, rts.air));
    // 좁은 통로: 4셀 유닛은 지나가고 5셀 유닛은 못 지나간다
    SAMPLE_CHECK(grid.canFit({125 * 4, 60 * 4}, 4, 4, rts.ground));
    SAMPLE_CHECK(!grid.canFit({125 * 4, 60 * 4}, 5, 5, rts.ground));

    // 두 시작 위치가 다리로 이어져 있는가 (경로 탐색은 Navoryta 가 한다. 여기서는 이어진 영역만 본다)
    const auto cellOf = [&](const char* name) { return *grid.worldToCell(map.layer(rts.spawnPoint)->objects()->find(name)->position); };
    const auto connected = [&](u32 unit) {
        const NavigationGrid nav = must(NavigationGrid::build(grid, {.type = rts.ground, .unitSize = unit}));
        return findNavigationRegions(nav).connected(cellOf("Player 1"), cellOf("Player 2"));
    };
    SAMPLE_CHECK(connected(1));
    SAMPLE_CHECK(connected(16));  // 다리의 폭은 16셀이다
    SAMPLE_CHECK(!connected(17));

    // 건물 배치
    const auto footprint = [&](TileCoord c, u32 w, u32 h) { return grid.tilesToCells({c.x, c.y, w, h}); };
    const PlacementRules flat{.maxHeightDifference = u16{0}};
    SAMPLE_CHECK(grid.canPlace(footprint({34, 28}, 4, 3), flat));
    SAMPLE_CHECK(grid.canPlace(footprint({17, 28}, 4, 3)).status == PlacementStatus::NotBuildable); // 자원 옆
    SAMPLE_CHECK(grid.canPlace(footprint({60, 126}, 2, 2)).status == PlacementStatus::NotBuildable); // 다리 위
    SAMPLE_CHECK(grid.canPlace(footprint({254, 254}, 4, 3)).status == PlacementStatus::OutOfBounds);
    const u16 before = grid.movementCost({35 * 4, 29 * 4}, rts.ground);
    const BlockerId hall = must(grid.addBlocker({.region = footprint({34, 28}, 4, 3), .blocks = TerrainMask::of(rts.ground) | TerrainMask::of(rts.naval)}));
    SAMPLE_CHECK(grid.canPlace(footprint({36, 29}, 2, 2)).status == PlacementStatus::Occupied);
    SAMPLE_CHECK(!grid.isWalkable({35 * 4, 29 * 4}, rts.ground) && grid.isWalkable({35 * 4, 29 * 4}, rts.air));

    // 두 다리를 건물로 막으면 끊기고, 하나를 부수면 다시 이어진다
    const BlockerId west = must(grid.addBlocker({.region = footprint({59, 110}, 6, 2)}));
    must(grid.addBlocker({.region = footprint({60, 130}, 4, 2)}));
    const BlockerId east = must(grid.addBlocker({.region = footprint({190, 124}, 4, 2)}));
    SAMPLE_CHECK(!connected(1));
    must(grid.removeBlocker(west)); // 서쪽에는 하나가 더 남아 있다
    SAMPLE_CHECK(!connected(1));
    must(grid.removeBlocker(east));
    SAMPLE_CHECK(connected(1));
    must(grid.removeBlocker(hall));
    SAMPLE_CHECK(grid.movementCost({35 * 4, 29 * 4}, rts.ground) == before);

    // 화면 하나의 렌더 데이터
    TileRenderCache cache;
    const WorldRect camera{25 * 32.0, 100 * 32.0, 1920, 1080};
    const auto first = must(cache.update(map, rts.tilesets, camera));
    must(map.setTile(rts.terrain, {40, 110}, rts.tile("Road")));
    const auto second = must(cache.update(map, rts.tilesets, camera));
    std::printf("render: %zu chunks built, then %zu rebuilt after one edit\n", first.rebuilt, second.rebuilt);
    SAMPLE_CHECK(second.rebuilt == 1);

    // 저장하면 레이어 · 자원 · 충돌 정보가 모두 남는다
    const std::vector<u8> bytes = must(encodeMap(map));
    const Tilemap loaded = must(decodeMap(bytes));
    SAMPLE_CHECK(loaded.sameContent(map));
    SAMPLE_CHECK(loaded.getValue(rts.resource, {18, 28}) == 1500);
    SAMPLE_CHECK(must(validateMap(loaded, &rts.tilesets, &rts.terrains)).ok());
#if defined(SAMPLE_HAS_IO)
    if (argc > 1) {
        const std::filesystem::path folder(argv[1]);
        std::filesystem::create_directories(folder);
        must(saveMap(folder / "two_rivers.tlmap", map));
        must(saveTileset(folder / "terrain.tlset", *rts.tilesets.find(TilesetId{1})));
        must(saveTerrain(folder / "terrain.tlterrain", rts.terrains, FileEncoding::Json));
        std::printf("wrote two_rivers.tlmap (%llu bytes)\n", static_cast<unsigned long long>(std::filesystem::file_size(folder / "two_rivers.tlmap")));
    }
#else
    (void)argc;
    (void)argv;
#endif
}
