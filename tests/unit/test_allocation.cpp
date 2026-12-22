// 매 프레임 부르는 함수가 힙을 할당하지 않는지 전역 operator new 를 세어 확인한다
#include <atomic>
#include <cstdlib>
#include <new>

#include "TestUtil.hpp"

namespace {
std::atomic<std::size_t> g_allocations{0};
void* counted(std::size_t n) {
    ++g_allocations;
    if (void* p = std::malloc(n == 0 ? 1 : n)) {
        return p;
    }
    throw std::bad_alloc();
}
} // namespace
void* operator new(std::size_t n) { return counted(n); }
void* operator new[](std::size_t n) { return counted(n); }
// stable_sort 의 임시 버퍼가 쓴다. 빠뜨리면 ASan 이 짝이 맞지 않는다고 한다
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
    ++g_allocations;
    return std::malloc(n == 0 ? 1 : n);
}
void* operator new[](std::size_t n, const std::nothrow_t& t) noexcept { return operator new(n, t); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using namespace testutil;

TEST_CASE("allocation: 런타임 조회 · 쓰기 · 장애물 · 렌더 데이터는 할당하지 않는다") {
    World w;
    Tilemap m = makeMap(128, 128);
    const LayerId base = *m.addTileLayer("base");
    const LayerId top = *m.addTileLayer("top");
    REQUIRE(m.fillRegion(base, {0, 0, 128, 128}, {World::id(0), {}, {}, 0}));
    REQUIRE(m.fillRegion(top, {40, 40, 10, 10}, {World::id(World::kDecor), {}, {}, 0}));
    const MapQuery q(m, w.tilesets, w.terrains);
    auto sub = SubGrid::create(q);
    REQUIRE(sub);
    auto nav = NavigationGrid::build(*sub, {w.ground, 1, true});
    REQUIRE(nav);
    std::vector<TileHit> hits(4096);
    std::vector<ChunkCoord> chunks;
    std::vector<ObstacleData> obstacles;
    TileRenderData render;
    TileRenderCache cache;
    const RenderOptions options; // MSVC Debug 의 vector 는 비어 있어도 할당하므로 밖에 둔다
    u64 sum = 0;
    const auto frame = [&](i32 i) {
        const WorldRect camera{200.0 + (i % 7) * 10, 300, 1280, 720};
        sum += q.getTilesInRect(base, {i % 60, 5, 40, 40}, hits).written;
        sum += q.getTilesInCircle(base, {50, 50}, 9, hits).written;
        sum += q.getTilesAlongLine(base, {1, 1}, {90, 60}, hits).written;
        sum += q.findTilesById(top, World::id(World::kDecor), hits).written;
        sum += q.getNeighbors({5, 5}, Neighborhood::EdgeAndCorner).count;
        sum += q.getMovementCost({i % 100, 7}, w.ground);
        q.getVisibleChunks(base, camera, chunks);
        CHECK(m.setTile(base, {i % 128, 9}, World::id(static_cast<u32>(i % 5))).has_value());
        const auto b = sub->addBlocker({{10, 10, 12, 12}, TerrainMask::all(), true, 0});
        CHECK(b.has_value());
        CHECK(sub->canPlace({40, 40, 8, 8}));
        nav->update(*sub, sub->dirtyRegion());
        collectObstacles(*sub, obstacles);
        CHECK(sub->removeBlocker(*b).has_value());
        nav->update(*sub, sub->dirtyRegion());
        sub->clearDirty();
        CHECK(buildRenderData(m, w.tilesets, camera, options, render).has_value());
        CHECK(cache.update(m, w.tilesets, camera, options).has_value());
        m.clearDirty();
    };
    for (i32 i = 0; i < 20; ++i) { // 버퍼가 한 번 커지는 것은 괜찮다
        frame(i);
    }
    const std::size_t before = g_allocations;
    for (i32 i = 20; i < 60; ++i) {
        frame(i);
    }
    const std::size_t after = g_allocations;
    CHECK(after - before == 0);
    CHECK(sum > 0);
}
