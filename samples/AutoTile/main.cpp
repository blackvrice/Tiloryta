// 자동 타일: 주변에 맞춰 길과 땅의 그림을 고른다. 바뀐 자리 주변만 다시 계산한다.
#include "Sample.hpp"
using namespace sample;

int main() {
    TerrainRegistry terrains;
    const TerrainId road = must(terrains.add({.name = "Road"}));
    const TerrainId land = must(terrains.add({.name = "Land"}));
    TilesetRegistry tilesets;
    TilesetBuilder b({.id = {1}, .name = "auto", .tileSize = {16, 16}});
    must(b.setGridTexture({"auto.png", {256, 64}}));
    std::vector<TileInstance> roads;
    std::vector<TileInstance> lands;
    for (u32 i = 0; i < 16; ++i) { // 0-15: 길 (이웃 마스크 순서), 16-62: 땅 (47개 Blob 순서)
        must(b.describeTile(i, {.properties = {.terrain = road}}));
        roads.push_back({TileId::make({1}, i), {}, {}, 0});
    }
    for (u32 i = 0; i < 47; ++i) {
        must(b.describeTile(16 + i, {.properties = {.terrain = land}}));
        lands.push_back({TileId::make({1}, 16 + i), {}, {}, 0});
    }
    must(tilesets.add(must(b.build())));
    AutoTileRuleSet roadRules = must(AutoTileRuleSet::edge16("road", road, roads));
    AutoTileRuleSet landRules = must(AutoTileRuleSet::blob47("land", land, lands));
    roadRules.connectsOutside = landRules.connectsOutside = false;
    const AutoTileResolver resolver = must(AutoTileResolver::create({roadRules, landRules}, tilesets, 1234));

    // 청크를 작게 잡아 경계를 여러 번 지난다
    Tilemap map = must(TilemapBuilder("auto").size(24, 10).chunkSize(8).layer("Ground").layer("Road").build());
    const LayerId ground = map.layers()[0].id();
    const LayerId roadLayer = map.layers()[1].id();
    MapEditHistory history;
    {
        MapEditTransaction edit(map, "island and road");
        must(edit.fillRect(ground, {2, 1, 20, 8}, lands[0]));
        must(edit.erase(ground, TileRegion{10, 1, 2, 3}));
        must(edit.drawLine(roadLayer, {3, 6}, {20, 6}, roads[0])); // 아무 길 타일이나 놓으면
        must(edit.drawLine(roadLayer, {15, 2}, {15, 8}, roads[0]));
        must(edit.autoTile(ground, resolver)); // 바뀐 곳과 그 이웃의 그림을 고른다
        must(edit.autoTile(roadLayer, resolver));
        history.push(must(edit.commit()));
    }
    const auto draw = [&] {
        // 길의 이웃 마스크 (N=1 E=2 S=4 W=8) 를 선 모양으로
        print({0, 0, 24, 10}, [&](TileCoord c) -> std::string {
            static const char* const kShape[] = {"o", "'", "-", "L", ",", "|", "r", "E", "-", "J", "-", "^", "7", "3", "v", "+"};
            if (const TileInstance t = map.getTile(roadLayer, c); !t.isEmpty()) {
                return kShape[t.id.local()];
            }
            const TileInstance g = map.getTile(ground, c);
            return g.isEmpty() ? " " : g.id.local() == 16 + 46 ? "." : "#"; // 가장자리는 #
        });
    };
    draw();
    SAMPLE_CHECK(map.getTile(roadLayer, {15, 6}).id == roads[15].id); // 네거리
    SAMPLE_CHECK(map.getTile(roadLayer, {3, 6}).id == roads[2].id);   // 서쪽 끝: 동쪽만 이어진다

    must(map.eraseTile(roadLayer, {15, 6}));
    std::vector<TileWrite> changes;
    must(resolver.resolve(map, roadLayer, AutoTileResolver::affected({15, 6, 1, 1}), changes));
    std::printf("removing the crossing changes %zu neighbours\n", changes.size());
    SAMPLE_CHECK(changes.size() == 4);
    must(resolver.apply(map, roadLayer, AutoTileResolver::affected({15, 6, 1, 1})));

    // 부분 계산을 이어 온 결과가 전체를 다시 계산한 것과 같다
    changes.clear();
    must(resolver.resolve(map, roadLayer, {0, 0, 24, 10}, changes));
    must(resolver.resolve(map, ground, {0, 0, 24, 10}, changes));
    SAMPLE_CHECK(changes.empty());
}
