#pragma once
// 타일이 아닌 배치 정보 (시작 위치 · 트리거 영역 · 자원 …). 게임 개체를 만들거나 이벤트를 실행하지 않는다.

#include <tiloryta/coordinate/Coordinate.hpp>
#include <tiloryta/tile/Tile.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

// 맵 안에서 하나뿐이고 다시 쓰이지 않는다. 0 = 없음
struct MapObjectId {
    u32 value = 0;
    [[nodiscard]] constexpr bool valid() const noexcept { return value != 0; }
    friend constexpr auto operator<=>(const MapObjectId&, const MapObjectId&) noexcept = default;
};

enum class MapObjectShape : u8 { Point = 0, Rectangle = 1, Ellipse = 2, Polygon = 3, Polyline = 4, Tile = 5 };

using MapObjectProperties = Properties;

struct MapObject {
    MapObjectId id{};
    std::string name;
    std::string type; // 게임이 정하는 분류
    MapObjectShape shape = MapObjectShape::Point;
    WorldCoord position{};          // 왼쪽 위 (Rectangle · Ellipse · Tile) 또는 기준점
    f64 width = 0.0;                // Rectangle · Ellipse · Tile
    f64 height = 0.0;
    f64 rotation = 0.0;             // 도, 시계 방향, position 기준
    std::vector<WorldCoord> points; // Polygon (3개 이상) · Polyline (2개 이상). position 에서 잰 값
    TileInstance tile{};            // Tile
    bool visible = true;
    MapObjectProperties properties{};

    [[nodiscard]] Result<void> validate() const;
    // 회전까지 적용한 월드 경계 사각형
    [[nodiscard]] WorldRect bounds() const noexcept;
    // 점이 모양 안에 있는가. Point · Polyline 은 언제나 false
    [[nodiscard]] bool contains(WorldCoord p) const noexcept;
    friend bool operator==(const MapObject&, const MapObject&) = default;
};

class ObjectLayer {
public:
    ObjectLayer() = default;
    // 불러오기용. 객체마다 validate 하고 id 가 있어야 한다. id 의 중복은 Tilemap::finishRestore 가 본다
    [[nodiscard]] static Result<ObjectLayer> restore(std::vector<MapObject> objects);
    [[nodiscard]] std::span<const MapObject> objects() const noexcept { return m_objects; } // 추가한 순서 = 그리는 순서
    [[nodiscard]] const MapObject* find(MapObjectId id) const noexcept;
    [[nodiscard]] const MapObject* find(std::string_view name) const noexcept; // 같은 이름이 여럿이면 첫 번째
    // fn(const MapObject&)
    template <class F>
    void forEachOfType(std::string_view type, F&& fn) const {
        for (const MapObject& o : m_objects) {
            if (o.type == type) {
                fn(o);
            }
        }
    }
    // 경계 사각형이 area 와 겹치거나, 넓이 없는 객체가 area 안에 있는 것
    template <class F>
    void forEachIn(const WorldRect& area, F&& fn) const {
        for (const MapObject& o : m_objects) {
            const WorldRect b = o.bounds();
            const bool inside = b.x >= area.x && b.y >= area.y && b.x < area.x + area.width && b.y < area.y + area.height;
            if (inside || b.intersects(area)) {
                fn(o);
            }
        }
    }
    friend bool operator==(const ObjectLayer&, const ObjectLayer&) = default;

private:
    friend class Tilemap;
    std::vector<MapObject> m_objects;
};
using MapObjectGroup = ObjectLayer;

} // namespace tiloryta
