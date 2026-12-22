#pragma once
// 레이어: 타일 · 객체 · 이미지 · 묶음 · 속성 값. 이름의 뜻은 게임이 정한다 (SDK 는 어떤 이름도 특별히 다루지 않는다).

#include <tiloryta/chunk/Chunk.hpp>
#include <tiloryta/layer/MapObject.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

// 맵 안에서 하나뿐이고 다시 쓰이지 않는다. 0 = 없음
struct LayerId {
    u32 value = 0;
    [[nodiscard]] constexpr bool valid() const noexcept { return value != 0; }
    friend constexpr auto operator<=>(const LayerId&, const LayerId&) noexcept = default;
};

enum class LayerType : u8 { Tile = 0, Object = 1, Image = 2, Group = 3, Property = 4 };
[[nodiscard]] std::string_view layerTypeName(LayerType type) noexcept;

// 타일 셀. storage() 로 청크 단위 기능을 모두 쓸 수 있다
class TileLayer {
public:
    TileLayer() = default;
    TileLayer(u32 chunkSize, std::optional<TileRegion> bounds) : m_storage(chunkSize, bounds) {}
    [[nodiscard]] TileInstance get(TileCoord c) const noexcept { return m_storage.get(c); }
    [[nodiscard]] const TileOverride* findOverride(TileCoord c) const noexcept { return m_storage.findOverride(c); }
    [[nodiscard]] const ChunkStorage& storage() const noexcept { return m_storage; }
    [[nodiscard]] ChunkStorage& storage() noexcept { return m_storage; }

private:
    ChunkStorage m_storage;
};

// 셀마다 정수 하나 (자원량 · 구역 번호 · 건설 규칙 등). 0 = 비어 있음
class PropertyLayer {
public:
    PropertyLayer() = default;
    PropertyLayer(u32 chunkSize, std::optional<TileRegion> bounds) : m_storage(chunkSize, bounds) {}
    [[nodiscard]] i32 get(TileCoord c) const noexcept { return m_storage.get(c); }
    [[nodiscard]] const PropertyChunkStorage& storage() const noexcept { return m_storage; }
    [[nodiscard]] PropertyChunkStorage& storage() noexcept { return m_storage; }

private:
    PropertyChunkStorage m_storage;
};

struct ImageLayer {
    std::string source; // SDK 는 열지 않는다
    SizeU size{};
    bool repeatX = false;
    bool repeatY = false;
    friend bool operator==(const ImageLayer&, const ImageLayer&) = default;
};

// 자식은 LayerInfo::parent 로 이 묶음을 가리킨다
struct GroupLayer {
    friend bool operator==(const GroupLayer&, const GroupLayer&) = default;
};

struct LayerInfo {
    LayerId id{};
    std::string name;
    LayerId parent{}; // GroupLayer. 0 = 없음
    bool visible = true;
    bool locked = false; // Tilemap 의 쓰기 함수가 PermissionDenied 로 막는다
    f32 opacity = 1.0f;
    Vec2 offset{};       // 월드 단위
    Vec2 parallax{1.0f, 1.0f};
    Properties properties{};
    friend bool operator==(const LayerInfo&, const LayerInfo&) = default;
};

class Layer {
public:
    using Data = std::variant<TileLayer, ObjectLayer, ImageLayer, GroupLayer, PropertyLayer>;
    Layer(LayerInfo info, Data data) : m_info(std::move(info)), m_data(std::move(data)) {}

    [[nodiscard]] const LayerInfo& info() const noexcept { return m_info; }
    [[nodiscard]] LayerId id() const noexcept { return m_info.id; }
    [[nodiscard]] const std::string& name() const noexcept { return m_info.name; }
    [[nodiscard]] LayerType type() const noexcept { return static_cast<LayerType>(m_data.index()); }

    // 종류가 다르면 nullptr
    [[nodiscard]] const TileLayer* tiles() const noexcept { return std::get_if<TileLayer>(&m_data); }
    [[nodiscard]] TileLayer* tiles() noexcept { return std::get_if<TileLayer>(&m_data); }
    [[nodiscard]] const ObjectLayer* objects() const noexcept { return std::get_if<ObjectLayer>(&m_data); }
    [[nodiscard]] ObjectLayer* objects() noexcept { return std::get_if<ObjectLayer>(&m_data); }
    [[nodiscard]] const ImageLayer* image() const noexcept { return std::get_if<ImageLayer>(&m_data); }
    [[nodiscard]] ImageLayer* image() noexcept { return std::get_if<ImageLayer>(&m_data); }
    [[nodiscard]] const PropertyLayer* values() const noexcept { return std::get_if<PropertyLayer>(&m_data); }
    [[nodiscard]] PropertyLayer* values() noexcept { return std::get_if<PropertyLayer>(&m_data); }

    [[nodiscard]] bool sameContent(const Layer& o) const;

private:
    friend class Tilemap;
    LayerInfo m_info;
    Data m_data;
};

} // namespace tiloryta
