#pragma once
// NavigationGrid → Navoryta GridMap · NavWorld 레이어 (헤더 전용). C++23 과 Navoryta 0.1 링크가 필요하다.
//
//   auto nav   = tiloryta::NavigationGrid::build(subGrid, {ground});
//   auto layer = tiloryta::addNavorytaLayer(world, nav->view());   // 또는 GridMap 만: toNavoryta(nav->view())
//   ... 맵이 바뀌면 updateNavoryta(world, *layer, nav->view(), changedRegion);
//
// - Navoryta 의 격자는 정사각형 셀만 다룬다 → Orthogonal 이고 셀의 가로 · 세로가 같아야 한다. 아니면 Unsupported
// - Navoryta 의 비용은 1 ~ 255 다. costDivisor 로 나누어 (올림) 맞춘다. 그래도 넘으면 OutOfRange
// - 셀 (0, 0) 은 view.region 의 왼쪽 위다. 평면은 (x, y), 위쪽은 z

#include <navoryta/world/NavWorld.hpp>

#include <tiloryta/navigation/NavigationData.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

struct NavorytaOptions {
    u16 costDivisor = 1;
    u8 area = 0; // Navoryta AreaId (0 ~ 63)
};
namespace detail {
[[nodiscard]] inline std::optional<u8> navorytaCost(u16 cost, u16 divisor) noexcept {
    const u32 v = (u32{cost} + divisor - 1) / divisor;
    return v <= 255 ? std::optional<u8>(static_cast<u8>(v)) : std::nullopt;
}
// set(x, y, cost). 비용을 모두 확인한 뒤에 쓴다
template <class Set>
Result<void> copyNavorytaCells(const NavigationGridView& view, const GridRegion& region, const NavorytaOptions& o, Set&& set) {
    if (o.costDivisor == 0) {
        return makeError(ErrorCode::InvalidArgument, "costDivisor must be at least 1");
    }
    const GridRegion r = region.intersected(view.region);
    const auto each = [&](auto&& fn) {
        for (i64 y = r.y; y < r.bottom(); ++y) {
            for (i64 x = r.x; x < r.right(); ++x) {
                const i64 cx = x - view.region.x;
                const i64 cy = y - view.region.y;
                if (!fn(static_cast<i32>(cx), static_cast<i32>(cy), view.cells[static_cast<usize>(cy) * view.region.width + static_cast<usize>(cx)].cost)) {
                    return false;
                }
            }
        }
        return true;
    };
    if (!each([&](i32, i32, u16 cost) { return navorytaCost(cost, o.costDivisor).has_value(); })) {
        return makeError(ErrorCode::OutOfRange, "a movement cost is larger than 255 after costDivisor");
    }
    return each([&](i32 x, i32 y, u16 cost) { return set(x, y, *navorytaCost(cost, o.costDivisor)); })
               ? Result<void>()
               : makeError(ErrorCode::InvalidArgument, "the Navoryta grid does not accept the cell");
}
} // namespace detail

// 모두 막힌 격자의 설명
[[nodiscard]] inline Result<navoryta::GridDesc> navorytaGridDesc(const NavigationGridView& view, const NavorytaOptions& o = {}) {
    if (view.axisX.y != 0 || view.axisY.x != 0 || !(view.axisX.x > 0) || view.axisX.x != view.axisY.y) {
        return makeError(ErrorCode::Unsupported, "Navoryta grids need square cells on an orthogonal map");
    }
    navoryta::GridDesc d;
    d.width = view.region.width;
    d.height = view.region.height;
    d.cellSize = static_cast<f32>(view.axisX.x);
    d.origin = {static_cast<f32>(view.origin.x), static_cast<f32>(view.origin.y), 0.0f};
    d.up = navoryta::UpAxis::Z;
    d.defaultCost = 0;
    d.defaultArea = o.area;
    return d;
}
// 바뀐 영역만 옮긴다. region 은 view 와 같은 셀 좌표
inline Result<void> updateNavoryta(navoryta::GridMap& grid, const NavigationGridView& view, const GridRegion& region, const NavorytaOptions& o = {}) {
    if (grid.width() != view.region.width || grid.height() != view.region.height) {
        return makeError(ErrorCode::InvalidArgument, "the grid does not match the navigation data");
    }
    return detail::copyNavorytaCells(view, region, o, [&](i32 x, i32 y, u8 cost) { return grid.setCell(x, y, cost, o.area); });
}
inline Result<void> updateNavoryta(navoryta::NavWorld& world, navoryta::LayerHandle layer, const NavigationGridView& view, const GridRegion& region,
                                   const NavorytaOptions& o = {}) {
    return detail::copyNavorytaCells(view, region, o, [&](i32 x, i32 y, u8 cost) { return static_cast<bool>(world.setCell(layer, x, y, cost, o.area)); });
}

[[nodiscard]] inline Result<navoryta::LayerHandle> addNavorytaLayer(navoryta::NavWorld& world, const NavigationGridView& view, const NavorytaOptions& o = {}) {
    const auto d = navorytaGridDesc(view, o);
    if (!d) {
        return d.failure();
    }
    const auto layer = world.addGridLayer(*d);
    if (!layer) {
        return makeError(ErrorCode::InvalidArgument, layer.error().message);
    }
    if (auto r = updateNavoryta(world, *layer, view, view.region, o); !r) {
        static_cast<void>(world.removeLayer(*layer));
        return r.failure();
    }
    return *layer;
}
[[nodiscard]] inline Result<navoryta::GridMap> toNavoryta(const NavigationGridView& view, const NavorytaOptions& o = {}) {
    const auto d = navorytaGridDesc(view, o);
    if (!d) {
        return d.failure();
    }
    auto grid = navoryta::GridMap::create(*d);
    if (!grid) {
        return makeError(ErrorCode::InvalidArgument, grid.error().message);
    }
    if (auto r = updateNavoryta(*grid, view, view.region, o); !r) {
        return r.failure();
    }
    return std::move(*grid);
}

} // namespace tiloryta
