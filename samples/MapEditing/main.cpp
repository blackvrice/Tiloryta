// 맵 편집기의 도구: 붓, 채우기, 복사 · 붙여넣기, 되돌리기.
#include "Sample.hpp"
using namespace sample;

int main() {
    Tilemap map = must(TilemapBuilder("canvas").size(32, 12).layer("Paint").build());
    const LayerId paint = map.layers()[0].id();
    const auto tile = [](u32 local) { return TileInstance{TileId::make({1}, local), {}, {}, 0}; };
    const auto draw = [&](const char* title) {
        std::printf("%s\n", title);
        print({0, 0, 32, 12}, [&](TileCoord c) {
            const TileInstance t = map.getTile(paint, c);
            return t.isEmpty() ? '.' : static_cast<char>('a' + t.id.local());
        });
    };
    MapEditHistory history({.maxBytes = usize{4} << 20, .maxCommands = 100});
    // 사용자의 동작 하나 = Transaction 하나 = 되돌리기 한 번
    const auto action = [&](const char* label, auto&& body) {
        MapEditTransaction edit(map, label);
        body(edit);
        history.push(must(edit.commit()));
    };
    const Tilemap blank = map;

    action("rectangle", [&](MapEditTransaction& e) { must(e.fillRect(paint, {2, 2, 8, 6}, tile(0))); });
    action("circle", [&](MapEditTransaction& e) { must(e.fillCircle(paint, {17, 5}, 3.5, tile(1))); });
    action("line", [&](MapEditTransaction& e) { must(e.drawLine(paint, {24, 1}, {30, 10}, tile(2))); });
    action("brush stroke", [&](MapEditTransaction& e) {
        const TileBrush brush = TileBrush::single(tile(3), 2);
        must(e.stroke(paint, {0, 10}, {20, 10}, brush));
    });
    action("flood fill", [&](MapEditTransaction& e) { must(e.floodFill(paint, {3, 3}, tile(4))); });
    action("copy, rotate, paste", [&](MapEditTransaction& e) {
        const TileStamp stamp = must(TileStamp::copy(map, paint, TileSelection(TileRegion{24, 1, 7, 10})));
        must(e.paste(paint, {21, 0}, must(stamp.rotated())));
    });
    draw("after six actions:");
    const Tilemap finished = map;

    // 실패한 작업은 아무 흔적도 남기지 않는다
    {
        MapEditTransaction edit(map, "broken");
        must(edit.fillRect(paint, {0, 0, 32, 12}, tile(9)));
        SAMPLE_CHECK(!edit.setTile(paint, {99, 0}, tile(9)));
        SAMPLE_CHECK(!edit.commit());
    }
    SAMPLE_CHECK(map.sameContent(finished));

    while (history.canUndo()) {
        std::printf("undo %s\n", history.nextUndo()->label().c_str());
        must(history.undo(map));
    }
    SAMPLE_CHECK(map.sameContent(blank));
    while (history.canRedo()) {
        must(history.redo(map));
    }
    SAMPLE_CHECK(map.sameContent(finished));
    std::printf("history: %zu commands, %zu bytes\n", history.size(), history.memoryBytes());

    // 끝이 없는 맵의 채우기는 범위나 최대 셀 수가 있어야 한다
    Tilemap endless = must(TilemapBuilder("endless").infinite().layer("a").build());
    MapEditTransaction edit(endless);
    SAMPLE_CHECK(!edit.floodFill(endless.layers()[0].id(), {0, 0}, tile(1)));
}
