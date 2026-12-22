#pragma once
// CollisionShapes → Dynamoryta 2D 정적 강체 하나 (헤더 전용). C++23 과 Dynamoryta 0.3 (Dynamoryta::Physics) 링크가 필요하다.
//
//   auto body = tiloryta::createStaticBody(world, collision.shapes(query), {.unitsPerMeter = 32});
//
// Dynamoryta 는 볼록 다각형만 받으므로 오목한 타일 모양은 Unsupported 다 (타일셋에서 볼록하게 나누거나 사각형을 쓴다).
// 맵이 바뀌면 옛 강체를 지우고 다시 만든다 (CollisionGrid::update 가 바뀐 영역이 있는지 알려 준다).

#include <dynamoryta/world/PhysicsWorld2D.hpp>

#include <tiloryta/navigation/NavigationData.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

struct DynamorytaOptions {
    f64 unitsPerMeter = 1.0; // 월드 단위 (보통 픽셀) ÷ 물리 단위
    dynamoryta::Material material{};
    dynamoryta::CollisionFilter filter{};
};
namespace detail {
[[nodiscard]] inline bool isConvex(const std::vector<WorldCoord>& p) noexcept {
    bool left = false;
    bool right = false;
    for (usize i = 0; i < p.size(); ++i) {
        const WorldCoord a = p[i];
        const WorldCoord b = p[(i + 1) % p.size()];
        const WorldCoord c = p[(i + 2) % p.size()];
        const f64 cross = (b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x);
        left = left || cross > 0;
        right = right || cross < 0;
    }
    return !(left && right);
}
} // namespace detail

// 모양마다 콜라이더 하나. userData = 그 모양이 나온 타일의 왼쪽 위 (y << 32 | x). 실패하면 만들던 강체를 지운다
[[nodiscard]] inline Result<dynamoryta::BodyId2D> createStaticBody(dynamoryta::PhysicsWorld2D& world, const CollisionShapes& shapes, const DynamorytaOptions& o = {}) {
    if (!(o.unitsPerMeter > 0)) {
        return makeError(ErrorCode::InvalidArgument, "unitsPerMeter must be positive");
    }
    dynamoryta::BodyDesc2D bd;
    bd.type = dynamoryta::BodyType::Static;
    const auto body = world.createBody(bd);
    if (!body) {
        return makeError(ErrorCode::InvalidArgument, body.error().message);
    }
    const auto meters = [&](f64 v) { return static_cast<f32>(v / o.unitsPerMeter); };
    const auto add = [&](dynamoryta::ShapeRef2D shape, dynamoryta::Vec2 at, const TileRegion& tiles) -> Result<void> {
        dynamoryta::ColliderDesc2D c;
        c.shape = std::move(shape);
        c.localTransform.position = at;
        c.material = o.material;
        c.filter = o.filter;
        c.userData = (u64{static_cast<u32>(tiles.y)} << 32) | static_cast<u32>(tiles.x);
        const auto r = world.addCollider(*body, c);
        return r ? Result<void>() : makeError(ErrorCode::InvalidArgument, r.error().message);
    };
    Result<void> ok;
    for (usize i = 0; ok && i < shapes.rects.size(); ++i) {
        const WorldRect& r = shapes.rects[i].bounds;
        ok = add(dynamoryta::BoxShape2({meters(r.width * 0.5), meters(r.height * 0.5)}), {meters(r.x + r.width * 0.5), meters(r.y + r.height * 0.5)}, shapes.rects[i].tiles);
    }
    std::vector<dynamoryta::Vec2> points;
    for (usize i = 0; ok && i < shapes.polygons.size(); ++i) {
        const CollisionPolygon& p = shapes.polygons[i];
        if (!detail::isConvex(p.points)) {
            ok = makeError(ErrorCode::Unsupported, "Dynamoryta needs convex polygons", "tile (" + std::to_string(p.tiles.x) + ", " + std::to_string(p.tiles.y) + ")");
            break;
        }
        // 첫 점을 기준으로 두어 큰 좌표에서도 정밀도를 지킨다
        points.clear();
        for (const WorldCoord w : p.points) {
            points.push_back({meters(w.x - p.points[0].x), meters(w.y - p.points[0].y)});
        }
        auto shape = dynamoryta::ConvexPolygonShape(points);
        ok = shape ? add(std::move(*shape), {meters(p.points[0].x), meters(p.points[0].y)}, p.tiles) : makeError(ErrorCode::InvalidArgument, shape.error().message);
    }
    if (!ok) {
        static_cast<void>(world.destroyBody(*body));
        return ok.failure();
    }
    return *body;
}

} // namespace tiloryta
