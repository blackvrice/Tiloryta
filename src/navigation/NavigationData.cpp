#include <algorithm>
#include <limits>

#include <tiloryta/navigation/NavigationData.hpp>

#include "core/Internal.hpp"

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {
namespace {
template <class F>
void forEachTile(const TileRegion& r, F&& fn) {
    for (i64 y = r.y; y < r.bottom(); ++y) {
        for (i64 x = r.x; x < r.right(); ++x) {
            fn(TileCoord{static_cast<i32>(x), static_cast<i32>(y)});
        }
    }
}
// 타일 단위 좌표의 사각형 → 월드 (시계 방향)
std::array<WorldCoord, 4> cornersOf(const CoordinateConverter& conv, f64 x0, f64 y0, f64 x1, f64 y1) noexcept {
    const auto at = [&](f64 x, f64 y) { return conv.tileSpaceToWorld({x, y}).value_or(WorldCoord{}); };
    return {at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1)};
}
} // namespace

void mergeRegions(const BitGrid& bits, std::vector<TileRegion>& out) {
    const TileRegion& r = bits.region();
    BitGrid used(r);
    const auto free = [&](i64 x, i64 y) {
        const GridCoord c{static_cast<i32>(x), static_cast<i32>(y)};
        return bits.test(c) && !used.test(c);
    };
    for (i64 y = r.y; y < r.bottom(); ++y) {
        for (i64 x = r.x; x < r.right();) {
            if (!free(x, y)) {
                ++x;
                continue;
            }
            i64 x1 = x + 1;
            while (x1 < r.right() && free(x1, y)) {
                ++x1;
            }
            i64 y1 = y + 1;
            const auto rowFree = [&](i64 row) {
                for (i64 i = x; i < x1; ++i) {
                    if (!free(i, row)) {
                        return false;
                    }
                }
                return true;
            };
            while (y1 < r.bottom() && rowFree(y1)) {
                ++y1;
            }
            const TileRegion rect = TileRegion::fromBounds(x, y, x1, y1);
            forEachTile(rect, [&](TileCoord c) { used.set(c, true); });
            out.push_back(rect);
            x = x1;
        }
    }
}

// --- CollisionGrid -------------------------------------------------------------------------
Result<CollisionGrid> CollisionGrid::build(const MapQuery& query, std::optional<TileRegion> region) {
    return detail::guarded([&]() -> Result<CollisionGrid> {
        const auto& bounds = query.map().bounds().region;
        if (!region && !bounds) {
            return makeError(ErrorCode::InvalidArgument, "an infinite map needs an explicit region", query.map().name());
        }
        TileRegion r = region.value_or(bounds.value_or(TileRegion{}));
        if (bounds) {
            r = r.intersected(*bounds);
        }
        if (r.cellCount() > u64{1} << 32) {
            return makeError(ErrorCode::OutOfRange, "the collision region is too large", query.map().name());
        }
        CollisionGrid g;
        g.m_full = BitGrid(r);
        g.m_partial = BitGrid(r);
        g.update(query, r);
        return g;
    });
}
TileRegion CollisionGrid::update(const MapQuery& query, const TileRegion& changed) {
    TileRegion out;
    forEachTile(changed.intersected(region()), [&](TileCoord c) {
        const CellCollision k = query.getCollision(c);
        const bool partial = !k.full && k.count != 0;
        if (m_full.test(c) != k.full || m_partial.test(c) != partial) {
            m_full.set(c, k.full);
            m_partial.set(c, partial);
            out = out.united({c.x, c.y, 1, 1});
        }
    });
    return out;
}
CollisionShapes CollisionGrid::shapes(const MapQuery& query) const {
    CollisionShapes out;
    const CoordinateConverter conv = query.map().converter();
    const GridType type = conv.layout().type;
    std::vector<TileRegion> merged;
    if (type != GridType::Hexagonal) {
        mergeRegions(m_full, merged);
    }
    for (const TileRegion& r : merged) {
        if (type == GridType::Orthogonal) {
            out.rects.push_back({conv.regionBounds(r), r});
        } else {
            const auto c = cornersOf(conv, r.x, r.y, static_cast<f64>(r.right()), static_cast<f64>(r.bottom()));
            out.polygons.push_back({{c.begin(), c.end()}, r});
        }
    }
    forEachTile(region(), [&](TileCoord c) {
        const TileRegion one{c.x, c.y, 1, 1};
        if (type == GridType::Hexagonal && m_full.test(c)) {
            const CornerList k = conv.tileCorners(c);
            out.polygons.push_back({{k.begin(), k.end()}, one});
        }
        if (!m_partial.test(c)) {
            return;
        }
        const CellCollision k = query.getCollision(c);
        const auto world = [&](Vec2 p) -> WorldCoord {
            if (type == GridType::Hexagonal) {
                const WorldRect b = conv.tileBounds(c);
                return {b.x + p.x * b.width, b.y + p.y * b.height};
            }
            return conv.tileSpaceToWorld({static_cast<f64>(c.x) + p.x, static_cast<f64>(c.y) + p.y}).value_or(WorldCoord{});
        };
        for (u32 i = 0; i < k.count; ++i) {
            const TileCollision& shape = *k.shapes[i].collision;
            const TileTransform t = k.shapes[i].transform;
            for (const RectF& r : shape.rects) {
                const Vec2 a = t.apply({r.x, r.y});
                const Vec2 b = t.apply({r.x + r.width, r.y + r.height});
                const Vec2 lo{std::min(a.x, b.x), std::min(a.y, b.y)};
                const Vec2 hi{std::max(a.x, b.x), std::max(a.y, b.y)};
                if (type == GridType::Isometric) {
                    out.polygons.push_back({{world(lo), world({hi.x, lo.y}), world(hi), world({lo.x, hi.y})}, one});
                } else {
                    const WorldCoord p = world(lo);
                    const WorldCoord q = world(hi);
                    out.rects.push_back({{p.x, p.y, q.x - p.x, q.y - p.y}, one});
                }
            }
            if (shape.kind == TileCollision::Kind::Polygon) {
                CollisionPolygon poly{{}, one};
                for (const Vec2 p : shape.polygon) {
                    poly.points.push_back(world(t.apply(p)));
                }
                if (t.normalized().flipX()) { // 뒤집으면 꼭짓점이 도는 방향이 바뀐다
                    std::reverse(poly.points.begin(), poly.points.end());
                }
                out.polygons.push_back(std::move(poly));
            }
        }
    });
    return out;
}

// --- NavigationGrid ------------------------------------------------------------------------
Result<NavigationGrid> NavigationGrid::build(const SubGrid& grid, const NavigationOptions& options) {
    return detail::guarded([&]() -> Result<NavigationGrid> {
        if (grid.layout().type == GridType::Hexagonal) {
            return makeError(ErrorCode::Unsupported, "a hexagonal grid has no rectangular navigation grid");
        }
        if (options.type.value >= kMaxMovementTypes || options.unitSize == 0 || options.unitSize > 256) {
            return makeError(ErrorCode::InvalidArgument, "movement type or unit size is not valid");
        }
        NavigationGrid g;
        g.m_region = grid.region();
        g.m_options = options;
        g.m_cells.resize(g.m_region.cellCount());
        const CoordinateConverter conv(grid.layout());
        const f64 n = grid.subdivisions();
        const auto at = [&](f64 x, f64 y) { return conv.tileSpaceToWorld({x / n, y / n}).value_or(WorldCoord{}); };
        g.m_origin = at(g.m_region.x, g.m_region.y);
        g.m_axisX = at(g.m_region.x + 1.0, g.m_region.y) - g.m_origin;
        g.m_axisY = at(g.m_region.x, g.m_region.y + 1.0) - g.m_origin;
        g.update(grid, g.m_region);
        return g;
    });
}
namespace {
// 셀을 하나씩 더해 가며 감싸는 영역을 구한다
struct Extent {
    i32 x0 = std::numeric_limits<i32>::max(), y0 = std::numeric_limits<i32>::max();
    i32 x1 = std::numeric_limits<i32>::min(), y1 = std::numeric_limits<i32>::min();
    void add(GridCoord c) noexcept {
        x0 = std::min(x0, c.x);
        y0 = std::min(y0, c.y);
        x1 = std::max(x1, c.x);
        y1 = std::max(y1, c.y);
    }
    [[nodiscard]] GridRegion region() const noexcept { return x1 < x0 ? GridRegion{} : GridRegion::fromBounds(x0, y0, i64{x1} + 1, i64{y1} + 1); }
};
} // namespace
GridRegion NavigationGrid::update(const SubGrid& grid, const GridRegion& changed) {
    // 유닛이 밟는 셀이 바뀌면 왼쪽 · 위의 셀도 달라진다
    const i64 reach = i64{m_options.unitSize} - 1;
    const GridRegion r = changed.empty() ? GridRegion{} : GridRegion::fromBounds(changed.x - reach, changed.y - reach, changed.right(), changed.bottom()).intersected(m_region);
    Extent out;
    const auto cost = [&](GridCoord c) {
        return m_options.includeBlockers ? grid.movementCost(c, m_options.type) : grid.staticCost(c, m_options.type);
    };
    // 큰 유닛: k×k 창의 최댓값을 가로 · 세로로 나누어 구한다. 창을 두 배씩 키우므로 셀마다 log2(k) 번이면 된다
    constexpr u32 kBlocked = 0x1'0000; // 어떤 비용보다 크다
    const usize w = r.width + static_cast<usize>(reach);
    if (reach > 0 && !r.empty()) {
        const usize h = r.height + static_cast<usize>(reach);
        m_window.resize(w * h);
        for (usize y = 0; y < h; ++y) {
            for (usize x = 0; x < w; ++x) {
                const u16 k = cost({static_cast<i32>(r.x + static_cast<i64>(x)), static_cast<i32>(r.y + static_cast<i64>(y))});
                m_window[y * w + x] = k == 0 ? kBlocked : k;
            }
        }
        // 앞에서부터 제자리에서 합친다 (뒤의 값은 아직 이전 단계의 것이다)
        const auto widen = [&](usize dx, usize dy) {
            for (usize y = 0; y + dy < h; ++y) {
                u32* row = m_window.data() + y * w;
                const u32* other = row + dy * w + dx;
                for (usize x = 0; x + dx < w; ++x) {
                    row[x] = std::max(row[x], other[x]);
                }
            }
        };
        const usize k = m_options.unitSize;
        usize size = 1;
        for (; size * 2 <= k; size *= 2) {
            widen(size, 0);
            widen(0, size);
        }
        if (size < k) {
            widen(k - size, 0);
            widen(0, k - size);
        }
    }
    forEachTile(r, [&](TileCoord t) {
        NavigationCell cell{u16{0}, grid.height({t.x, t.y})};
        if (reach == 0) {
            cell.cost = cost({t.x, t.y});
        } else if (const u32 k = m_window[static_cast<usize>(t.y - r.y) * w + static_cast<usize>(t.x - r.x)]; k != kBlocked) {
            cell.cost = static_cast<u16>(k);
        }
        NavigationCell& to = m_cells[static_cast<usize>(t.y - m_region.y) * m_region.width + static_cast<usize>(t.x - m_region.x)];
        if (to != cell) {
            to = cell;
            out.add({t.x, t.y});
        }
    });
    return out.region();
}

NavigationRegions findNavigationRegions(const NavigationGrid& grid) {
    NavigationRegions out;
    const GridRegion r = grid.region();
    out.labels = {r, std::vector<u32>(r.cellCount())};
    const auto label = [&](GridCoord c) -> u32& {
        return out.labels.values[static_cast<usize>(c.y - r.y) * r.width + static_cast<usize>(c.x - r.x)];
    };
    std::vector<GridCoord> open;
    forEachTile(r, [&](TileCoord t) {
        const GridCoord start{t.x, t.y};
        if (grid.cell(start).cost == 0 || label(start) != 0) {
            return;
        }
        NavigationRegion n;
        n.id = static_cast<u32>(out.regions.size() + 1);
        n.first = start;
        label(start) = n.id;
        open.push_back(start);
        Extent bounds;
        while (!open.empty()) {
            const GridCoord c = open.back();
            open.pop_back();
            ++n.cellCount;
            bounds.add(c);
            for (const GridCoord k : {GridCoord{c.x, c.y - 1}, {c.x + 1, c.y}, {c.x, c.y + 1}, {c.x - 1, c.y}}) {
                if (grid.cell(k).cost != 0 && label(k) == 0) {
                    label(k) = n.id;
                    open.push_back(k);
                }
            }
        }
        n.bounds = bounds.region();
        out.regions.push_back(n);
    });
    return out;
}

void collectObstacles(const SubGrid& grid, std::vector<ObstacleData>& out) {
    out.clear();
    const CoordinateConverter conv(grid.layout());
    const f64 n = grid.subdivisions();
    grid.forEachBlocker([&](BlockerId id, const DynamicBlocker& b) {
        ObstacleData o{id, b.region, {}, b.blocks, b.userData};
        if (grid.layout().type == GridType::Hexagonal) {
            const WorldRect r = conv.regionBounds(b.region);
            o.corners = {WorldCoord{r.x, r.y}, {r.x + r.width, r.y}, {r.x + r.width, r.y + r.height}, {r.x, r.y + r.height}};
        } else {
            o.corners = cornersOf(conv, b.region.x / n, b.region.y / n, static_cast<f64>(b.region.right()) / n, static_cast<f64>(b.region.bottom()) / n);
        }
        out.push_back(o);
    });
}

} // namespace tiloryta
