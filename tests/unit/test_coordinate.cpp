#include <cmath>
#include <limits>

#include "TestUtil.hpp"
using namespace testutil;

namespace {
std::vector<GridLayout> layouts() {
    std::vector<GridLayout> v;
    v.reserve(16); // GCC 14 의 잘못된 -Wstringop-overflow 를 피한다
    v.push_back({GridType::Orthogonal, {}, {}, 32, 32, {}});
    v.push_back({GridType::Orthogonal, {}, {}, 16, 24, {5.5, -7.25}});
    v.push_back({GridType::Isometric, {}, {}, 64, 32, {}});
    v.push_back({GridType::Isometric, {}, {}, 130, 66, {-100, 40}});
    for (const auto o : {HexOrientation::PointyTop, HexOrientation::FlatTop}) {
        for (const auto f : {HexOffset::Odd, HexOffset::Even}) {
            v.push_back({GridType::Hexagonal, o, f, 28, 32, {}});
            v.push_back({GridType::Hexagonal, o, f, 60, 40, {3, 9}});
        }
    }
    return v;
}
} // namespace

TEST_CASE("coordinate: 음수의 내림 나눗셈과 나머지") {
    CHECK(floorDiv(-1, 32) == -1);
    CHECK(floorMod(-1, 32) == 31);
    CHECK(floorDiv(-32, 32) == -1);
    CHECK(floorMod(-32, 32) == 0);
    CHECK(floorDiv(-33, 32) == -2);
    CHECK(floorDiv(31, 32) == 0);
    for (const u32 size : {8u, 16u, 32u, 64u, 128u}) {
        for (i32 v = -300; v <= 300; ++v) {
            const TileCoord c{v, -v};
            CHECK(localToGlobal(tileToChunk(c, size), globalToLocal(c, size), size) == c);
        }
    }
    CHECK(chunkToTile({-1, 2}, 32) == TileCoord{-32, 64});
}
TEST_CASE("coordinate: 타일 중심의 왕복 변환") {
    for (const GridLayout& l : layouts()) {
        const CoordinateConverter c(l);
        for (i32 y = -9; y <= 9; ++y) {
            for (i32 x = -9; x <= 9; ++x) {
                const TileCoord t{x, y};
                CHECK(c.worldToTile(c.tileCenter(t)) == t);
                const WorldRect b = c.tileBounds(t);
                CHECK(b.x == doctest::Approx(c.tileToWorld(t).x));
                CHECK(b.x + b.width / 2 == doctest::Approx(c.tileCenter(t).x));
                CHECK(b.y + b.height / 2 == doctest::Approx(c.tileCenter(t).y));
                for (const WorldCoord p : c.tileCorners(t)) {
                    CHECK(p.x >= b.x - 1e-9);
                    CHECK(p.x <= b.x + b.width + 1e-9);
                }
            }
        }
        for (const TileCoord t : {TileCoord{100000, -100000}, TileCoord{-kMaxTileCoord / 4, kMaxTileCoord / 4}}) {
            CHECK(c.worldToTile(c.tileCenter(t)) == t);
        }
    }
}
TEST_CASE("coordinate: 경계는 왼쪽 · 위를 포함한다") {
    const CoordinateConverter c({GridType::Orthogonal, {}, {}, 32, 32, {}});
    CHECK(c.worldToTile({0, 0}) == TileCoord{0, 0});
    CHECK(c.worldToTile({32, 0}) == TileCoord{1, 0});
    CHECK(c.worldToTile({std::nextafter(32.0, 0.0), 0}) == TileCoord{0, 0});
    CHECK(c.worldToTile({-0.001, -0.001}) == TileCoord{-1, -1});
    CHECK(c.worldToTile({-32, -32}) == TileCoord{-1, -1});
    const CoordinateConverter iso({GridType::Isometric, {}, {}, 64, 32, {}});
    CHECK(iso.worldToTile({0, 0}) == TileCoord{0, 0});     // 위쪽 꼭짓점
    CHECK(iso.worldToTile({32, 16}) == TileCoord{1, 0});   // 오른쪽 꼭짓점은 다음 열
    CHECK(iso.worldToTile({-32, 16}) == TileCoord{0, 1});  // 왼쪽 꼭짓점은 다음 행
    CHECK(iso.worldToTile({0, 32}) == TileCoord{1, 1});
}
TEST_CASE("coordinate: Hex 점은 가장 가까운 중심의 타일에 속한다") {
    // 정육각형이면 cube 반올림 = 가장 가까운 중심
    for (const auto o : {HexOrientation::PointyTop, HexOrientation::FlatTop}) {
        const f64 a = std::sqrt(3.0) * 16.0;
        const GridLayout l{GridType::Hexagonal, o, HexOffset::Odd, o == HexOrientation::PointyTop ? a : 32.0, o == HexOrientation::PointyTop ? 32.0 : a, {}};
        const CoordinateConverter c(l);
        Rng rng(3);
        for (int i = 0; i < 3000; ++i) {
            const WorldCoord p{rng.range(-20000, 20000) / 100.0, rng.range(-20000, 20000) / 100.0};
            const TileCoord t = *c.worldToTile(p);
            const auto d2 = [&](TileCoord k) {
                const WorldCoord m = c.tileCenter(k) - p;
                return m.x * m.x + m.y * m.y;
            };
            for (const TileCoord n : c.neighbors(t)) {
                CHECK(d2(t) <= d2(n) + 1e-9);
            }
        }
    }
}
TEST_CASE("coordinate: axial · cube 왕복과 이웃 · 거리") {
    for (const GridLayout& l : layouts()) {
        const CoordinateConverter c(l);
        for (i32 y = -5; y <= 5; ++y) {
            for (i32 x = -5; x <= 5; ++x) {
                const TileCoord t{x, y};
                const NeighborList n = c.neighbors(t);
                CHECK(n.count == (l.type == GridType::Hexagonal ? 6u : 4u));
                for (const TileCoord k : n) {
                    CHECK(c.gridDistance(t, k) == 1);
                }
                if (l.type == GridType::Hexagonal) {
                    CHECK(c.fromAxial(c.toAxial(t)) == t);
                    const CubeCoord q = axialToCube(c.toAxial(t));
                    CHECK(q.q + q.r + q.s == 0);
                    CHECK(cubeToAxial(q) == c.toAxial(t));
                } else {
                    CHECK(c.neighbors(t, Neighborhood::EdgeAndCorner).count == 8);
                }
            }
        }
    }
    const CoordinateConverter o({});
    CHECK(o.gridDistance({-3, 2}, {4, -1}) == 10);
    CHECK(o.gridDistance({-3, 2}, {4, -1}, Neighborhood::EdgeAndCorner) == 7);
}
TEST_CASE("coordinate: Hex 거리는 너비 우선 탐색과 같다") {
    for (const GridLayout& l : layouts()) {
        const CoordinateConverter c(l);
        std::vector<TileCoord> frontier{{0, 1}};
        std::vector<std::pair<TileCoord, u32>> seen{{{0, 1}, 0}};
        for (u32 d = 1; d <= 4; ++d) {
            std::vector<TileCoord> next;
            for (const TileCoord f : frontier) {
                for (const TileCoord n : c.neighbors(f)) {
                    if (std::none_of(seen.begin(), seen.end(), [&](const auto& s) { return s.first == n; })) {
                        seen.emplace_back(n, d);
                        next.push_back(n);
                    }
                }
            }
            frontier = next;
        }
        for (const auto& [t, d] : seen) {
            CHECK(c.gridDistance({0, 1}, t) == d);
        }
    }
}
TEST_CASE("coordinate: 사각형과 겹치는 타일을 빠뜨리지 않는다") {
    Rng rng(11);
    for (const GridLayout& l : layouts()) {
        const CoordinateConverter c(l);
        for (int i = 0; i < 60; ++i) {
            const WorldRect r{rng.range(-400, 400) + 0.25, rng.range(-400, 400) + 0.25, static_cast<f64>(rng.range(1, 200)), static_cast<f64>(rng.range(1, 200))};
            const TileRegion t = c.tilesInWorldRect(r);
            for (int k = 0; k < 30; ++k) {
                const WorldCoord p{r.x + r.width * rng.range(0, 99) / 100.0, r.y + r.height * rng.range(0, 99) / 100.0};
                CHECK(t.contains(*c.worldToTile(p)));
            }
            const WorldRect all = c.regionBounds(t);
            CHECK(all.x <= r.x + 1e-6);
            CHECK(all.y <= r.y + 1e-6);
        }
    }
}
TEST_CASE("coordinate: 유한하지 않거나 범위 밖인 점") {
    const CoordinateConverter c({});
    CHECK_FALSE(c.worldToTile({std::nan(""), 0}));
    CHECK_FALSE(c.worldToTile({std::numeric_limits<f64>::infinity(), 0}));
    CHECK_FALSE(c.worldToTile({1e300, 0}));
    CHECK_FALSE(GridLayout{GridType::Orthogonal, {}, {}, 0, 32, {}}.validate());
    CHECK_FALSE(GridLayout{GridType::Orthogonal, {}, {}, std::nan(""), 32, {}}.validate());
}
TEST_CASE("region: 넘침 없이 계산한다") {
    const i32 lo = std::numeric_limits<i32>::min();
    const TileRegion all = TileRegion::fromBounds(i64{lo} * 4, i64{lo} * 4, i64{1} << 40, i64{1} << 40);
    CHECK(all.x == lo);
    CHECK(all.cellCount() > 0);
    CHECK(all.expanded(100) == all);
    CHECK(all.intersected({-1, -1, 2, 2}) == TileRegion{-1, -1, 2, 2});
    CHECK(TileRegion{0, 0, 4, 4}.united({10, -2, 1, 1}) == TileRegion{0, -2, 11, 6});
    CHECK(TileRegion{0, 0, 4, 4}.intersected({4, 0, 4, 4}).empty());
    CHECK(TileBounds{{-1, -1}, {1, 1}}.region() == TileRegion{-1, -1, 3, 3});
}
