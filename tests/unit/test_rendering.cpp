#include <cmath>
#include <tuple>

#include "TestUtil.hpp"
using namespace testutil;

namespace {
// 타일셋 1: 32×32 Grid (타일 9 는 애니메이션), 타일셋 2: 큰 그림
struct Art {
    TilesetRegistry sets;
    Art(SizeU big = {32, 64}) {
        TilesetDescriptor d;
        d.id = {1};
        d.name = "grid";
        TilesetBuilder g(d);
        REQUIRE(g.setGridTexture({"g.png", {128, 128}}));
        TileDescriptor a;
        a.animation.frames = {{9, 100}, {10, 100}};
        REQUIRE(g.describeTile(9, a));
        REQUIRE(sets.add(*g.build()));
        d.id = {2};
        d.name = "images";
        d.kind = TilesetKind::Images;
        TilesetBuilder i(d);
        REQUIRE(i.addImageTile({"small.png", {32, 32}}));
        REQUIRE(i.addImageTile({"small2.png", {32, 32}}));
        REQUIRE(i.addImageTile({"big.png", big}));
        REQUIRE(sets.add(*i.build()));
    }
};
TileInstance tile(u16 set, u32 local, u8 transform = 0) { return {TileId::make({set}, local), {transform}, {}, 0}; }
Tilemap grid(GridType type, u32 w = 96, u32 h = 96) {
    auto m = TilemapBuilder("r").bounds({-40, -40, w, h}).chunkSize(16).grid(type).tileSize(32, type == GridType::Isometric ? 16 : 32).layer("a").layer("b").build();
    REQUIRE(m);
    return std::move(*m);
}
} // namespace

TEST_CASE("render: 보이는 타일이 전수 탐색과 같다") {
    Art art;
    for (const auto type : {GridType::Orthogonal, GridType::Isometric, GridType::Hexagonal}) {
        Tilemap m = grid(type);
        Rng rng(static_cast<u64>(type) + 40);
        const LayerId a = m.layers()[0].id();
        const LayerId b = m.layers()[1].id();
        for (int i = 0; i < 4000; ++i) {
            const TileCoord c{rng.range(-40, 55), rng.range(-40, 55)};
            REQUIRE(m.setTile(rng.chance(50) ? a : b, c, rng.chance(70) ? tile(1, static_cast<u32>(rng.range(0, 8))) : tile(2, static_cast<u32>(rng.range(0, 2)), static_cast<u8>(rng.range(0, 15)))));
        }
        TileRenderData out;
        for (int i = 0; i < 20; ++i) {
            const WorldRect view{rng.range(-1800, 1800) + 0.25, rng.range(-1200, 1800) + 0.25, 640, 360};
            REQUIRE(buildRenderData(m, art.sets, view, {}, out));
            usize expected = 0;
            for (const LayerId l : {a, b}) {
                m.layer(l)->tiles()->storage().forEachCell({-40, -40, 96, 96}, [&](TileCoord c, const TileInstance& t) {
                    expected += makeTileDrawData(m.converter(), art.sets, c, t)->bounds.intersects(view) ? 1u : 0u;
                });
            }
            CHECK(out.instances().size() == expected);
            usize counted = 0;
            for (const TileRenderBatch& k : out.batches()) {
                CHECK(k.first == counted);
                counted += k.count;
            }
            CHECK(counted == expected);
        }
    }
}
TEST_CASE("render: 묶기와 순서") {
    Art art;
    Tilemap m = grid(GridType::Orthogonal);
    const LayerId a = m.layers()[0].id();
    const LayerId b = m.layers()[1].id();
    for (i32 x = 0; x < 10; ++x) {
        REQUIRE(m.setTile(a, {x, 0}, tile(2, static_cast<u32>(x % 2))));
        REQUIRE(m.setTile(b, {x, 0}, tile(2, 0)));
    }
    TileRenderData out;
    const WorldRect view{0, 0, 640, 320};
    REQUIRE(buildRenderData(m, art.sets, view, {}, out));
    REQUIRE(out.batches().size() == 3); // 겹치지 않으므로 텍스처별로 모인다. 레이어는 섞지 않는다
    CHECK(out.batches()[0].layer == a);
    CHECK(out.batches()[2].layer == b);
    CHECK(out.batches()[2].count == 10);
    REQUIRE(m.setTile(a, {3, 1}, tile(2, 2))); // 칸보다 큰 그림
    REQUIRE(buildRenderData(m, art.sets, view, {}, out));
    CHECK(out.batches().size() == 12);
    CHECK(out.instances()[10].position == Vec2{96, 0}); // 아래 줄이 나중에 그려지고, 그림은 위로 넘친다
    CHECK(out.instances()[10].size == Vec2{32, 64});

    Tilemap iso = grid(GridType::Isometric);
    const LayerId l = iso.layers()[0].id();
    for (i32 y = 0; y < 6; ++y) {
        for (i32 x = 0; x < 6; ++x) {
            REQUIRE(iso.setTile(l, {x, y}, tile(1, 0)));
        }
    }
    REQUIRE(buildRenderData(iso, art.sets, {-400, -100, 800, 400}, {}, out));
    CHECK(out.batches().size() == 1);
    for (usize i = 1; i < out.instances().size(); ++i) {
        CHECK(out.instances()[i].position.y >= out.instances()[i - 1].position.y); // 뒤 (위) 에서 앞 (아래) 으로
    }
}
TEST_CASE("render: 레이어의 표시 · 투명도 · Offset · Parallax") {
    Art art;
    Tilemap m = grid(GridType::Orthogonal);
    const LayerId a = m.layers()[0].id();
    const LayerId b = m.layers()[1].id();
    REQUIRE(m.setTile(a, {0, 0}, tile(1, 0)));
    REQUIRE(m.setTile(b, {0, 0}, tile(1, 5)));
    REQUIRE(m.setLayerVisible(b, false));
    LayerInfo info = m.layer(a)->info();
    info.opacity = 0.5f;
    info.offset = {10, 0};
    info.parallax = {0.5f, 1.0f};
    REQUIRE(m.updateLayer(info));
    TileRenderData out;
    REQUIRE(buildRenderData(m, art.sets, {0, 0, 200, 100}, {}, out));
    REQUIRE(out.instances().size() == 1);
    CHECK(out.instances()[0].position == Vec2{60, 0}); // 10 + 가운데 100 × 0.5
    CHECK(out.instances()[0].color.a == 128);
    CHECK(out.instances()[0].uv == UvRect{0, 0, 0.25f, 0.25f});
    RenderOptions all;
    all.includeHidden = true;
    REQUIRE(buildRenderData(m, art.sets, {0, 0, 200, 100}, all, out));
    CHECK(out.instances().size() == 2);
    all.layers = {b};
    REQUIRE(buildRenderData(m, art.sets, {0, 0, 200, 100}, all, out));
    CHECK(out.instances().size() == 1);
    CHECK_FALSE(buildRenderData(m, art.sets, {0, 0, 0, 100}, {}, out));
    CHECK_FALSE(buildRenderData(m, art.sets, {std::nan(""), 0, 10, 100}, {}, out));
    std::vector<VisibleChunkList> chunks;
    collectVisibleChunks(m, art.sets, {0, 0, 200, 100}, {}, chunks);
    REQUIRE(chunks.size() == 1);
    CHECK(chunks[0].chunks == std::vector<ChunkCoord>{{0, 0}});
}
TEST_CASE("render: 애니메이션 프레임") {
    Art art;
    Tilemap m = grid(GridType::Orthogonal);
    REQUIRE(m.setTile(m.layers()[0].id(), {0, 0}, tile(1, 9)));
    RenderOptions o;
    TileRenderData out;
    REQUIRE(buildRenderData(m, art.sets, {0, 0, 100, 100}, o, out));
    const UvRect first = out.instances()[0].uv;
    o.timeMs = 150;
    REQUIRE(buildRenderData(m, art.sets, {0, 0, 100, 100}, o, out));
    CHECK(out.instances()[0].uv != first);
    CHECK(makeTileDrawData(m.converter(), art.sets, {0, 0}, tile(1, 9), o)->id.local() == 10);
    CHECK_FALSE(makeTileDrawData(m.converter(), art.sets, {0, 0}, tile(7, 0)));
}
TEST_CASE("render: 꼭짓점의 텍스처 좌표가 변환을 따른다") {
    TileInstanceData d;
    d.position = {10, 20};
    d.size = {4, 8};
    d.uv = {0, 0, 1, 1};
    for (u32 bits = 0; bits < 16; ++bits) {
        d.transform = bits;
        std::array<TileVertex, 4> v{};
        CHECK(writeVertices({&d, 1}, v) == 4);
        CHECK(v[0].position == Vec2{10, 20});
        CHECK(v[1].position == Vec2{14, 20});
        CHECK(v[2].position == Vec2{14, 28});
        CHECK(v[3].position == Vec2{10, 28});
        for (const TileVertex& k : v) { // 그림의 점을 변환하면 화면의 그 자리다
            const Vec2 q = TileTransform{static_cast<u8>(bits)}.apply(k.uv);
            CHECK(q == Vec2{(k.position.x - 10) / 4, (k.position.y - 20) / 8});
        }
    }
    std::array<u32, 12> i{};
    CHECK(writeIndices(5, i, 100) == 12);
    CHECK(i[6] == 104);
    CHECK(i[11] == 107);
}
TEST_CASE("render cache: 바뀐 청크만 다시 만들고 결과는 바로 만든 것과 같다") {
    Art art;
    for (const auto type : {GridType::Orthogonal, GridType::Isometric}) {
        Tilemap m = grid(type);
        const LayerId a = m.layers()[0].id();
        REQUIRE(m.fillRegion(a, {-40, -40, 96, 96}, tile(1, 1)));
        TileRenderCache cache;
        const WorldRect view{-100, 100, 700, 500};
        auto s = cache.update(m, art.sets, view);
        REQUIRE(s);
        CHECK(s->rebuilt > 0);
        CHECK(cache.orderExact());
        s = cache.update(m, art.sets, view);
        CHECK(s->rebuilt == 0);
        CHECK(s->reused == cache.visible().size());
        REQUIRE(m.setTile(a, *m.converter().worldToTile({200, 300}), tile(1, 9)));
        s = cache.update(m, art.sets, view);
        CHECK(s->rebuilt == 1);
        RenderOptions later;
        later.timeMs = 100;
        CHECK(cache.update(m, art.sets, view, later)->rebuilt == 1); // 애니메이션이 있는 청크만
        CHECK(cache.update(m, art.sets, view, later)->rebuilt == 0);

        TileRenderData direct;
        REQUIRE(buildRenderData(m, art.sets, view, later, direct));
        const auto key = [](Vec2 p, const TileInstanceData& d) { return std::tuple(std::lround(p.y * 4), std::lround(p.x * 4), d.uv.u0, d.uv.v0); };
        std::vector<std::tuple<long, long, f32, f32>> x, y;
        for (const TileInstanceData& d : direct.instances()) {
            x.push_back(key(d.position, d));
        }
        for (const auto& v : cache.visible()) {
            for (const TileInstanceData& d : v.chunk->instances) {
                const Vec2 p = d.position + v.translation;
                if (WorldRect{p.x, p.y, d.size.x, d.size.y}.intersects({0, 0, view.width, view.height})) {
                    y.push_back(key(p, d));
                }
            }
        }
        std::sort(x.begin(), x.end());
        std::sort(y.begin(), y.end());
        CHECK(x == y);
        REQUIRE(cache.update(m, art.sets, {-100, 100, 32, 32}));
        CHECK(cache.evictInvisible() > 0);
        CHECK(cache.chunkCount() == cache.visible().size());
    }
    Art wide({96, 32});
    Tilemap m = grid(GridType::Orthogonal);
    REQUIRE(m.setTile(m.layers()[0].id(), {0, 0}, tile(2, 2)));
    TileRenderCache cache;
    REQUIRE(cache.update(m, wide.sets, {0, 0, 10, 10}));
    CHECK_FALSE(cache.orderExact());
}
