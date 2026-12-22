// 여러 종류의 레이어: 묶기, 숨기기, 순서 바꾸기, 합치기, 렌더 데이터에 미치는 영향.
#include "Sample.hpp"
using namespace sample;

int main() {
    TilesetRegistry tilesets;
    TilesetBuilder b({.id = {1}, .name = "t", .tileSize = {32, 32}});
    must(b.setGridTexture({"t.png", {128, 128}}));
    must(tilesets.add(must(b.build())));
    const auto tile = [](u32 local) { return TileInstance{TileId::make({1}, local), {}, {}, 0}; };

    Tilemap map = must(TilemapBuilder("layers").size(16, 16).build());
    must(map.addImageLayer("Sky", {"sky.png", {512, 256}, true, false}));
    const LayerId world = must(map.addGroupLayer("World"));
    const LayerId ground = must(map.addTileLayer("Ground", world));
    const LayerId decor = must(map.addTileLayer("Decoration", world));
    const LayerId zones = must(map.addPropertyLayer("Zones"));    // 셀마다 정수 하나
    const LayerId objects = must(map.addObjectLayer("Objects")); // 타일에 맞추지 않는 위치
    must(map.fillRegion(ground, {0, 0, 16, 16}, tile(0)));
    must(map.fillRegion(decor, {2, 2, 3, 3}, tile(5)));
    must(map.fillValues(zones, {8, 8, 8, 8}, 7));
    must(map.addObject(objects, {.name = "start", .type = "spawn", .position = {100, 60}}));

    const auto show = [&](const char* title) {
        std::printf("%s\n", title);
        for (const Layer& l : map.layers()) {
            std::printf("  %-12s %-9s %s\n", l.name().c_str(), std::string(layerTypeName(l.type())).c_str(), map.isLayerVisible(l.id()) ? "visible" : "hidden");
        }
    };
    show("bottom to top:");

    TileRenderData render;
    const auto drawn = [&] {
        must(buildRenderData(map, tilesets, {0, 0, 512, 512}, {}, render));
        return render.instances().size();
    };
    SAMPLE_CHECK(drawn() == 256 + 9);
    must(map.setLayerVisible(world, false)); // 묶음을 숨기면 안의 레이어도 보이지 않는다
    SAMPLE_CHECK(drawn() == 0);
    must(map.setLayerVisible(world, true));

    SAMPLE_CHECK(render.batches().empty() || drawn() == 265);
    must(map.moveLayer(decor, *map.layerIndex(ground))); // 장식을 바닥 아래로
    (void)drawn();
    SAMPLE_CHECK(render.batches().front().layer == decor);
    show("after moving Decoration below Ground:");

    must(map.setLayerLocked(ground, true)); // 잠근 레이어에는 쓸 수 없다
    SAMPLE_CHECK(map.setTile(ground, {0, 0}, tile(1)).error().code == ErrorCode::PermissionDenied);
    must(map.setLayerLocked(ground, false));

    // 합치기: 기본 정책은 부딪히면 아무것도 바꾸지 않는다
    SAMPLE_CHECK(!map.mergeLayers(ground, decor));
    SAMPLE_CHECK(map.layer(decor) != nullptr);
    const MergeReport r = must(map.mergeLayers(ground, decor, MergePolicy::Overwrite));
    std::printf("merged Decoration into Ground: %llu cells, %llu conflicts\n", static_cast<unsigned long long>(r.cellsWritten), static_cast<unsigned long long>(r.conflicts));
    SAMPLE_CHECK(r.conflicts == 9);
    SAMPLE_CHECK(map.getTile(ground, {3, 3}) == tile(5));

    const auto onlyData = map.filterLayers([](const Layer& l) { return l.type() == LayerType::Property || l.type() == LayerType::Object; });
    SAMPLE_CHECK(onlyData.size() == 2);
    SAMPLE_CHECK(map.getValue(zones, {9, 9}) == 7);
}
