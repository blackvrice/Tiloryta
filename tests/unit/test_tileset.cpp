#include "TestUtil.hpp"
using namespace testutil;

namespace {
TilesetDescriptor desc(u16 id, const char* name, TilesetKind kind = TilesetKind::Grid) {
    TilesetDescriptor d;
    d.id = {id};
    d.name = name;
    d.kind = kind;
    d.tileSize = {16, 16};
    return d;
}
} // namespace

TEST_CASE("tileset: Grid 는 여백과 간격을 지킨다") {
    TilesetDescriptor d = desc(1, "g");
    d.margin = 2;
    d.spacing = 1;
    TilesetBuilder b(d);
    const auto n = b.setGridTexture({"a.png", {2 + 16 * 3 + 2 + 2, 2 + 16 * 2 + 1 + 2}});
    REQUIRE(n);
    CHECK(*n == 6);
    const auto t = b.build();
    REQUIRE(t);
    CHECK((*t)->find(4)->sprite.rect == RectU{2 + 17, 2 + 17, 16, 16});
    CHECK((*t)->find(6) == nullptr);
    const UvRect uv = (*t)->uv((*t)->find(0)->sprite);
    CHECK(uv.u0 == doctest::Approx(2.0f / 54.0f));
    CHECK_FALSE(b.setGridTexture({"b.png", {64, 64}}));
}
TEST_CASE("tileset: 개별 이미지와 사용자 번호") {
    TilesetBuilder b(desc(2, "i", TilesetKind::Images));
    CHECK(*b.addImageTile({"a.png", {10, 20}}, {}, 500) == 500);
    CHECK(*b.addImageTile({"b.png", {8, 8}}) != 500);
    CHECK_FALSE(b.addImageTile({"c.png", {8, 8}}, {}, 500)); // 중복
    CHECK_FALSE(b.addImageTile({"c.png", {8, 8}}, {}, TileId::kMaxLocal + 1));
    const auto t = b.build();
    REQUIRE(t);
    CHECK((*t)->find(500)->size == SizeU{10, 20});
    CHECK((*t)->maxTileSize() == SizeU{10, 20});
}
TEST_CASE("tileset: Atlas 는 텍스처 밖의 사각형을 거절한다") {
    const auto build = [](const SpriteRef& s) {
        TilesetBuilder b(desc(3, "a", TilesetKind::Atlas));
        REQUIRE(b.addTexture({"page.png", {64, 64}}));
        return b.addAtlasTile(s) && b.build();
    };
    CHECK(build({0, {48, 48, 16, 16}, 77}));
    CHECK_FALSE(build({0, {60, 0, 16, 16}, 0}));
    CHECK_FALSE(build({1, {0, 0, 16, 16}, 0}));
}
TEST_CASE("tileset: 잘못된 정의를 만들 때 거절한다") {
    TilesetBuilder b(desc(1, "x"));
    REQUIRE(b.setGridTexture({"a.png", {64, 64}}));
    TileDescriptor d;
    d.animation.frames = {{0, 100}, {99, 100}}; // 없는 타일
    REQUIRE(b.describeTile(0, d));
    CHECK_FALSE(b.build());
    d.animation.frames = {{0, 100}, {1, 0}}; // 0 ms
    REQUIRE(b.describeTile(0, d));
    CHECK_FALSE(b.build());
    d.animation.frames = {{0, 100}, {1, 50}};
    d.metadata.name = "same";
    REQUIRE(b.describeTile(0, d));
    REQUIRE(b.describeTile(1, d));
    CHECK_FALSE(b.build()); // 이름 중복
    CHECK_FALSE(TilesetBuilder(desc(0, "no id")).build());
}
TEST_CASE("animation: 시간으로 프레임을 고른다") {
    const TileAnimation a{{{3, 100}, {4, 50}}};
    CHECK(a.totalMs() == 150);
    CHECK(a.localAt(0) == 3u);
    CHECK(a.localAt(99) == 3u);
    CHECK(a.localAt(100) == 4u);
    CHECK(a.localAt(150) == 3u);
    CHECK(a.localAt(~u64{0}).has_value());
    CHECK_FALSE(TileAnimation{}.localAt(5));
}
TEST_CASE("registry: 핸들은 교체 · 해제 뒤 무효가 되고 참조는 밀리지 않는다") {
    const auto make = [](u32 side) {
        TilesetBuilder b(desc(5, "r"));
        REQUIRE(b.setGridTexture({"r.png", {side, side}}));
        return *b.build();
    };
    TilesetRegistry r;
    REQUIRE(r.add(make(64)));
    CHECK_FALSE(r.add(make(64)));
    CHECK_FALSE(r.add(nullptr));
    const TileId last = TileId::make({5}, 15);
    const auto h = r.handle(last);
    REQUIRE(h);
    CHECK(r.resolve(*h) != nullptr);
    CHECK_FALSE(r.replace(make(32))); // 타일이 없어진다
    CHECK(r.resolve(*h) != nullptr);
    CHECK(r.replace(make(128)));
    CHECK(r.resolve(*h) == nullptr);
    CHECK(r.find(last)->id == last);
    CHECK(r.replace(make(32), {true}));
    CHECK(r.find(last) == nullptr);
    CHECK(r.remove({5}));
    CHECK_FALSE(r.remove({5}));
    CHECK(r.find(TilesetId{5}) == nullptr);
}
TEST_CASE("palette: 같은 seed 와 좌표면 같은 타일") {
    World w;
    TilePalette p = TilePalette::fromTileset(*w.tilesets.find(TilesetId{1}), "test");
    CHECK(p.entries().size() == 9);
    CHECK(p.pick({3, 4}, 1) == p.pick({3, 4}, 1));
    TilePalette q;
    q.add({{World::id(1), {}, {}, 0}, 3, ""});
    q.add({{World::id(2), {}, {}, 0}, 1, ""});
    int first = 0;
    for (i32 i = 0; i < 4000; ++i) {
        first += q.pick({i, -i}, 9).id == World::id(1) ? 1 : 0;
    }
    CHECK(first > 2800);
    CHECK(first < 3200);
    CHECK(TilePalette{}.pick({0, 0}, 0).isEmpty());
}
TEST_CASE("collision: 변환한 모양이 셀을 막는다") {
    const TileCollision left = TileCollision::fromRects({{0, 0, 0.5f, 1}});
    CHECK(left.blocks({}, 0, 0, 0.5f, 1));
    CHECK_FALSE(left.blocks({}, 0.5f, 0, 1, 1));
    CHECK(left.blocks(TileTransform::make(0, true), 0.5f, 0, 1, 1));
    CHECK(left.blocks(TileTransform::make(1), 0, 0, 1, 0.5f)); // 시계 방향 90도: 왼쪽 → 위
    CHECK_FALSE(left.blocks(TileTransform::make(1), 0, 0.5f, 1, 1));
    CHECK_FALSE(TileCollision::fromPolygon({{0, 0}, {1, 0}}).validate());
    CHECK_FALSE(TileCollision::fromRects({{0, 0, 2, 1}}).validate());
}
