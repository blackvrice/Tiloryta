#pragma once
// 타일맵 시야 판정(Bresenham LOS) 및 A* 경로 탐색 쿼리 (Query 모듈, v0.2.0).
//
// - C++20 헤드리스 코어로서 임의의 통과 가능 여부 술어(isWalkable)로 동작한다.

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <queue>
#include <vector>

#include <tiloryta/coordinate/Coordinate.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

// Bresenham 직선 알고리즘으로 from -> to 까지 모든 타일이 투명/통과 가능한지 판정한다.
template <typename IsPassableFn>
[[nodiscard]] bool hasLineOfSight(TileCoord from, TileCoord to, IsPassableFn&& isPassable) {
    i32 x0 = from.x;
    i32 y0 = from.y;
    const i32 x1 = to.x;
    const i32 y1 = to.y;

    const i32 dx = std::abs(x1 - x0);
    const i32 dy = -std::abs(y1 - y0);
    const i32 sx = (x0 < x1) ? 1 : -1;
    const i32 sy = (y0 < y1) ? 1 : -1;
    i32 err = dx + dy;

    for (;;) {
        if (!isPassable(TileCoord{x0, y0})) return false;
        if (x0 == x1 && y0 == y1) return true;
        const i32 e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

struct TilePathOptions {
    bool allowDiagonal = false;
    usize maxExpandedNodes = 4096u;
};

// 격자 A* 최단 경로 탐색: 시작점부터 목표점까지의 타일 좌표열을 반환 (경로 없으면 nullopt).
template <typename IsWalkableFn>
[[nodiscard]] std::optional<std::vector<TileCoord>> findTilePath(TileCoord start, TileCoord goal,
                                                                 IsWalkableFn&& isWalkable,
                                                                 const TilePathOptions& options = {}) {
    if (!isWalkable(start) || !isWalkable(goal)) return std::nullopt;
    if (start == goal) return std::vector<TileCoord>{start};

    auto heuristic = [&](TileCoord a, TileCoord b) -> i32 {
        const i32 dx = std::abs(a.x - b.x);
        const i32 dy = std::abs(a.y - b.y);
        return options.allowDiagonal ? std::max(dx, dy) * 10 + std::min(dx, dy) * 4 : (dx + dy) * 10;
    };

    struct OpenNode {
        i32 f = 0;
        TileCoord pos{};
        bool operator>(const OpenNode& o) const noexcept {
            if (f != o.f) return f > o.f;
            return pos > o.pos;
        }
    };

    std::priority_queue<OpenNode, std::vector<OpenNode>, std::greater<OpenNode>> open;
    std::map<TileCoord, i32> gScore;
    std::map<TileCoord, TileCoord> cameFrom;

    gScore[start] = 0;
    open.push({heuristic(start, goal), start});

    static constexpr std::array<TileCoord, 4> kDirs4{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
    static constexpr std::array<TileCoord, 8> kDirs8{
        {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}}};

    usize expanded = 0;
    while (!open.empty() && expanded < options.maxExpandedNodes) {
        const TileCoord cur = open.top().pos;
        open.pop();
        if (cur == goal) {
            std::vector<TileCoord> path;
            for (TileCoord p = goal; p != start; p = cameFrom[p]) {
                path.push_back(p);
            }
            path.push_back(start);
            std::reverse(path.begin(), path.end());
            return path;
        }
        ++expanded;

        const i32 curG = gScore[cur];
        const usize dirCount = options.allowDiagonal ? 8u : 4u;
        for (usize i = 0; i < dirCount; ++i) {
            const TileCoord d = options.allowDiagonal ? kDirs8[i] : kDirs4[i];
            const TileCoord nb{cur.x + d.x, cur.y + d.y};
            if (!isWalkable(nb)) continue;
            const i32 stepCost = (d.x != 0 && d.y != 0) ? 14 : 10;
            const i32 tentativeG = curG + stepCost;
            auto it = gScore.find(nb);
            if (it == gScore.end() || tentativeG < it->second) {
                gScore[nb] = tentativeG;
                cameFrom[nb] = cur;
                open.push({tentativeG + heuristic(nb, goal), nb});
            }
        }
    }
    return std::nullopt;
}

} // namespace tiloryta
