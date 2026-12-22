#include <map>

#include "TestUtil.hpp"
using namespace testutil;

namespace {
TileInstance tile(u32 local) { return {TileId::make({1}, local), {}, {}, 0}; }
} // namespace

TEST_CASE("chunk: 읽거나 빈 값을 쓰면 만들어지지 않는다") {
    ChunkStorage s(32);
    CHECK(s.get({-5, 1000000}).isEmpty());
    CHECK(s.set({5, 5}, {}));
    CHECK(s.fill({-100, -100, 200, 200}, {}) == 0);
    CHECK(s.statistics().chunkCount == 0);
    CHECK(s.state({0, 0}) == ChunkState::Missing);
    CHECK(s.set({-1, -1}, tile(1)));
    CHECK(s.statistics().chunkCount == 1);
    CHECK(s.state({-1, -1}) == ChunkState::Dirty);
    CHECK_FALSE(s.set({kMaxTileCoord, i32{0x7FFFFFFF}}, tile(1)));
}
TEST_CASE("chunk: 무작위 조작이 단순 모형과 같다") {
    for (const u32 size : {8u, 16u, 32u, 64u, 128u}) {
        for (const bool finite : {false, true}) {
            const TileRegion bounds{-70, -45, 140, 100};
            ChunkStorage s(size, finite ? std::optional(bounds) : std::nullopt);
            std::map<TileCoord, TileInstance> model;
            Rng rng(size + (finite ? 1u : 0u));
            const auto put = [&](TileCoord c, TileInstance t) {
                if (finite && !bounds.contains(c)) {
                    return;
                }
                if (t.isEmpty()) {
                    model.erase(c);
                } else {
                    model[c] = t;
                }
            };
            for (int step = 0; step < 300; ++step) {
                const TileRegion r{rng.range(-90, 80), rng.range(-60, 60), static_cast<u32>(rng.range(0, 40)), static_cast<u32>(rng.range(0, 30))};
                const TileInstance t = rng.chance(30) ? TileInstance{} : tile(static_cast<u32>(rng.range(0, 5)));
                const auto each = [&](auto&& fn) {
                    for (u64 i = 0; i < r.cellCount(); ++i) {
                        fn(TileCoord{r.x + static_cast<i32>(i % r.width), r.y + static_cast<i32>(i / r.width)}, static_cast<usize>(i));
                    }
                };
                switch (rng.range(0, 3)) {
                case 0:
                    s.fill(r, t);
                    each([&](TileCoord c, usize) { put(c, t); });
                    break;
                case 1:
                    CHECK(s.set({r.x, r.y}, t) == (!finite || bounds.contains(TileCoord{r.x, r.y})));
                    put({r.x, r.y}, t);
                    break;
                case 2: {
                    std::vector<TileInstance> v;
                    for (u64 i = 0; i < r.cellCount(); ++i) {
                        v.push_back(rng.chance(40) ? TileInstance{} : tile(static_cast<u32>(rng.range(0, 3))));
                    }
                    s.write(r, v);
                    each([&](TileCoord c, usize i) { put(c, v[i]); });
                    break;
                }
                default: s.trimEmpty(); break;
                }
            }
            std::map<TileCoord, TileInstance> seen;
            s.forEachCell({-200, -200, 400, 400}, [&](TileCoord c, const TileInstance& t) { CHECK(seen.emplace(c, t).second); });
            CHECK(seen == model);
            CHECK(s.statistics().nonEmptyCells == model.size());
            std::vector<TileInstance> all(400 * 400);
            CHECK(s.read({-200, -200, 400, 400}, all));
            for (usize i = 0; i < all.size(); ++i) {
                const TileCoord c{static_cast<i32>(i % 400) - 200, static_cast<i32>(i / 400) - 200};
                const auto it = model.find(c);
                if (all[i] != (it == model.end() ? TileInstance{} : it->second)) {
                    FAIL("read mismatch");
                }
            }
            const ChunkStorage copy = s;
            CHECK(copy.sameContent(s));
        }
    }
}
TEST_CASE("chunk: Dirty 영역과 버전") {
    ChunkStorage s(16);
    s.set({3, 4}, tile(1));
    s.set({7, 9}, tile(1));
    s.set({-1, 0}, tile(1));
    CHECK(s.dirtyRegion() == TileRegion{-1, 0, 9, 10});
    CHECK(s.find({0, 0})->dirtyRegion() == TileRegion{3, 4, 5, 6});
    s.clearDirty();
    CHECK(s.dirtyRegion().empty());
    CHECK(s.state({0, 0}) == ChunkState::Clean);
    const u64 v = s.find({0, 0})->version();
    s.set({3, 4}, tile(1)); // 같은 값
    CHECK(s.find({0, 0})->version() == v);
    CHECK(s.state({0, 0}) == ChunkState::Clean);
    s.set({3, 4}, tile(2));
    CHECK(s.find({0, 0})->version() > v);
    CHECK(s.state({-1, 0}) == ChunkState::Clean);
    s.eraseChunk({0, 0});
    s.set({3, 4}, tile(2));
    CHECK(s.find({0, 0})->version() > v + 1);
}
TEST_CASE("chunk: 비어 있는 청크를 정리한다") {
    ChunkStorage s(8);
    for (i32 i = 0; i < 100; ++i) {
        s.set({i * 8, -i * 8}, tile(1));
    }
    for (i32 i = 0; i < 100; i += 2) {
        s.set({i * 8, -i * 8}, {});
    }
    CHECK(s.statistics().emptyChunkCount == 50);
    CHECK(s.trimEmpty().size() == 50);
    CHECK(s.statistics().chunkCount == 50);
    ChunkCoord last{-1000, -1000};
    s.forEachChunk([&](const TileChunk& k) {
        CHECK(last < k.coord());
        last = k.coord();
    });
}
TEST_CASE("chunk: Override 는 희소 표에 들어간다") {
    ChunkStorage s(32);
    TileOverride o;
    o.movementCost = u16{9};
    CHECK(s.setOverride({-3, -3}, o));
    CHECK(s.setOverride({-4, -3}, o));
    CHECK(s.findOverride({-3, -3})->movementCost == u16{9});
    CHECK(s.findOverride({3, 3}) == nullptr);
    CHECK(s.statistics().overrideCount == 2);
    CHECK_FALSE(s.find({-1, -1})->empty());
    CHECK(s.setOverride({-3, -3}, {}));
    CHECK(s.setOverride({-4, -3}, {}));
    CHECK(s.find({-1, -1})->empty());
}
TEST_CASE("chunk: 먼 좌표의 희소 맵은 쓴 만큼만 메모리를 쓴다") {
    ChunkStorage s(32);
    Rng rng(5);
    for (int i = 0; i < 200; ++i) {
        s.set({rng.range(-kMaxTileCoord, kMaxTileCoord), rng.range(-kMaxTileCoord, kMaxTileCoord)}, tile(1));
    }
    const ChunkStatistics st = s.statistics();
    CHECK(st.nonEmptyCells == 200);
    CHECK(st.memoryBytes < 200 * (32 * 32 * 8 + 1024));
}
namespace {
class FakeSource final : public ChunkSource {
public:
    std::map<ChunkCoord, std::pair<std::vector<TileInstance>, std::vector<TileChunk::OverrideEntry>>> data;
    int saves = 0;
    bool failSave = false;
    Result<bool> load(ChunkCoord c, ChunkStorage& into) override {
        const auto it = data.find(c);
        if (it == data.end()) {
            return false;
        }
        return into.insertChunk(c, it->second.first, it->second.second);
    }
    Result<void> save(const TileChunk& k) override {
        if (failSave) {
            return makeError(ErrorCode::IoError, "disk full");
        }
        ++saves;
        data[k.coord()] = {{k.cells().begin(), k.cells().end()}, {k.overrides().begin(), k.overrides().end()}};
        return {};
    }
    Result<void> remove(ChunkCoord c) override {
        data.erase(c);
        return {};
    }
};
} // namespace
TEST_CASE("chunk manager: 저장하고 내렸다가 다시 부른다") {
    ChunkStorage s(16);
    FakeSource source;
    ChunkManager m(s, source);
    for (i32 i = -3; i < 3; ++i) {
        s.set({i * 16, 0}, tile(static_cast<u32>(i + 3)));
    }
    const ChunkStorage before = s;
    source.failSave = true;
    CHECK_FALSE(m.unloadOutside({0, 0, 16, 16}));
    CHECK(s.sameContent(before)); // 저장하지 못한 청크는 내리지 않는다
    source.failSave = false;
    CHECK(m.unloadOutside({0, 0, 16, 16}));
    CHECK(s.statistics().chunkCount == 1);
    CHECK(m.requestRegion({-48, 0, 96, 16}));
    CHECK(s.sameContent(before));
    const int saves = source.saves;
    CHECK(m.flush());
    const int first = source.saves - saves;
    CHECK(first <= 1);
    CHECK(m.flush());
    CHECK(source.saves - saves == first); // 바뀐 것이 없으면 저장하지 않는다
}
