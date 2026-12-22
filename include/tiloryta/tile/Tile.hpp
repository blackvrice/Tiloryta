#pragma once
// 타일 자료형. 공유되는 원본 (TileDefinition) 과 셀마다 저장하는 8바이트 값 (TileInstance) 을 나눈다.
//
// TileId 는 [TilesetId 12비트][타일셋 안의 번호 20비트] 다. 타일셋을 늘리거나 바꿔도 다른 타일셋의 id 가 밀리지 않으므로
// 맵에 저장된 참조가 엉뚱한 타일을 가리키지 않는다.

#include <span>
#include <type_traits>

#include <tiloryta/coordinate/Coordinate.hpp>
#include <tiloryta/core/Properties.hpp>
#include <tiloryta/terrain/Terrain.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

// 1 ~ 4094. 0 은 없음
struct TilesetId {
    static constexpr u16 kMax = 4094;
    u16 value = 0;
    [[nodiscard]] constexpr bool valid() const noexcept { return value != 0 && value <= kMax; }
    friend constexpr auto operator<=>(const TilesetId&, const TilesetId&) noexcept = default;
};

struct TileId {
    static constexpr u32 kLocalBits = 20;
    static constexpr u32 kMaxLocal = (1u << kLocalBits) - 1;
    u32 value = 0;

    [[nodiscard]] static constexpr TileId empty() noexcept { return {}; }                  // 타일이 없는 셀
    [[nodiscard]] static constexpr TileId invalid() noexcept { return {0xFFFF'FFFFu}; }    // 해석할 수 없는 참조
    [[nodiscard]] static constexpr TileId make(TilesetId tileset, u32 local) noexcept {
        return tileset.valid() && local <= kMaxLocal ? TileId{(u32{tileset.value} << kLocalBits) | local} : invalid();
    }
    [[nodiscard]] constexpr bool isEmpty() const noexcept { return value == 0; }
    // 형식이 올바르고 비어 있지 않은가. 등록된 타일인지는 TilesetRegistry 가 안다
    [[nodiscard]] constexpr bool isValid() const noexcept { return tileset().valid(); }
    [[nodiscard]] constexpr TilesetId tileset() const noexcept { return {static_cast<u16>(value >> kLocalBits)}; }
    [[nodiscard]] constexpr u32 local() const noexcept { return value & kMaxLocal; }
    friend constexpr auto operator<=>(const TileId&, const TileId&) noexcept = default;
};

// 등록된 타일의 런타임 핸들. 타일셋이 해제되거나 교체되면 무효가 된다. 저장하지 않는다
struct TileHandle {
    TileId id = TileId::invalid();
    u32 generation = 0;
    friend constexpr bool operator==(const TileHandle&, const TileHandle&) noexcept = default;
};

// 적용 순서: 좌우 반전 → 상하 반전 → 시계 방향 90도 × rotation (화면 기준, +Y 아래)
struct TileTransform {
    u8 bits = 0; // 0-1: 회전, 2: 좌우 반전, 3: 상하 반전
    [[nodiscard]] static constexpr TileTransform make(u32 quarterTurns, bool flipX = false, bool flipY = false) noexcept {
        return {static_cast<u8>((quarterTurns & 3u) | (flipX ? 4u : 0u) | (flipY ? 8u : 0u))};
    }
    [[nodiscard]] constexpr u32 rotation() const noexcept { return bits & 3u; }
    [[nodiscard]] constexpr bool flipX() const noexcept { return (bits & 4u) != 0; }
    [[nodiscard]] constexpr bool flipY() const noexcept { return (bits & 8u) != 0; }
    [[nodiscard]] constexpr bool identity() const noexcept { return bits == 0; }
    // 상하 반전을 없앤 표준형 (좌우 반전 + 180도와 같다). 보이는 모습이 같으면 표준형도 같다
    [[nodiscard]] constexpr TileTransform normalized() const noexcept {
        return flipY() ? make(rotation() + 2, !flipX(), false) : *this;
    }
    // 이 변환을 한 뒤 화면에서 시계 방향으로 더 돌린다 / 뒤집는다. 결과는 표준형이다
    [[nodiscard]] constexpr TileTransform rotatedCw(u32 quarterTurns = 1) const noexcept {
        const TileTransform n = normalized();
        return make(n.rotation() + (quarterTurns & 3u), n.flipX());
    }
    [[nodiscard]] constexpr TileTransform flippedX() const noexcept {
        const TileTransform n = normalized(); // F·R(r) = R(-r)·F
        return make(4u - n.rotation(), !n.flipX());
    }
    [[nodiscard]] constexpr TileTransform flippedY() const noexcept { return flippedX().rotatedCw(2); }
    // 단위 정사각형 안의 점을 옮긴다
    [[nodiscard]] constexpr Vec2 apply(Vec2 p) const noexcept {
        if (flipX()) {
            p.x = 1.0f - p.x;
        }
        if (flipY()) {
            p.y = 1.0f - p.y;
        }
        for (u32 i = 0; i < rotation(); ++i) {
            p = {1.0f - p.y, p.x};
        }
        return p;
    }
    friend constexpr bool operator==(const TileTransform&, const TileTransform&) noexcept = default;
};

// 셀마다 다른 상태. 정의 (TileDefinition) 의 속성에 더해진다
enum class TileFlags : u8 {
    None = 0,
    BlocksMovement = 1u << 0, // 정의와 관계없이 막는다
    BlocksBuilding = 1u << 1,
    User0 = 1u << 4,
    User1 = 1u << 5,
    User2 = 1u << 6,
    User3 = 1u << 7,
};
[[nodiscard]] constexpr TileFlags operator|(TileFlags a, TileFlags b) noexcept {
    return static_cast<TileFlags>(static_cast<u8>(a) | static_cast<u8>(b));
}
[[nodiscard]] constexpr TileFlags operator&(TileFlags a, TileFlags b) noexcept {
    return static_cast<TileFlags>(static_cast<u8>(a) & static_cast<u8>(b));
}
[[nodiscard]] constexpr bool hasFlag(TileFlags set, TileFlags flag) noexcept { return (set & flag) != TileFlags::None; }

// 맵 셀 하나 (8바이트)
struct TileInstance {
    TileId id{};
    TileTransform transform{};
    TileFlags flags = TileFlags::None;
    i16 height = 0;
    [[nodiscard]] constexpr bool isEmpty() const noexcept { return id.isEmpty(); }
    friend constexpr bool operator==(const TileInstance&, const TileInstance&) noexcept = default;
};
static_assert(sizeof(TileInstance) == 8 && std::is_trivially_copyable_v<TileInstance>);

// 드물게 쓰는 셀별 속성. 셀 배열이 아니라 청크의 희소 표에 둔다
struct TileOverride {
    std::optional<TerrainId> terrain;
    std::optional<u16> movementCost; // 0 = 통과할 수 없음
    std::optional<bool> buildable;
    std::optional<bool> solid;
    Properties properties{};
    [[nodiscard]] bool empty() const noexcept {
        return !terrain && !movementCost && !buildable && !solid && properties.empty();
    }
    friend bool operator==(const TileOverride&, const TileOverride&) = default;
};

// 텍스처 (타일셋의 textures 색인) 안의 그림 영역. 그리는 일은 렌더러가 한다
struct SpriteRef {
    u32 texture = 0;
    RectU rect{};
    u64 spriteId = 0; // 외부 스프라이트 시스템의 id (예: spriteryta::SpriteId::value). 0 = 없음
    friend constexpr bool operator==(const SpriteRef&, const SpriteRef&) noexcept = default;
};

// 충돌 모양. 좌표는 타일을 0 ~ 1 로 본 값이고 TileTransform 이 함께 적용된다
struct TileCollision {
    enum class Kind : u8 { None = 0, Full = 1, Rects = 2, Polygon = 3 };
    Kind kind = Kind::None;
    std::vector<RectF> rects;   // Kind::Rects
    std::vector<Vec2> polygon;  // Kind::Polygon (꼭짓점 3개 이상, 스스로 교차하지 않는 순서)

    [[nodiscard]] static TileCollision full() { return {Kind::Full, {}, {}}; }
    [[nodiscard]] static TileCollision fromRects(std::vector<RectF> r) { return {Kind::Rects, std::move(r), {}}; }
    [[nodiscard]] static TileCollision fromPolygon(std::vector<Vec2> p) { return {Kind::Polygon, {}, std::move(p)}; }
    [[nodiscard]] Result<void> validate() const;
    // 변환을 적용한 뒤 [x0, x1) × [y0, y1) (타일 단위) 을 막는가. 사각형은 면적이 겹치면, 다각형은 가운데 점이 안에 있으면 막는다
    [[nodiscard]] bool blocks(TileTransform transform, f32 x0, f32 y0, f32 x1, f32 y1) const noexcept;
    friend bool operator==(const TileCollision&, const TileCollision&) = default;
};
[[nodiscard]] bool pointInPolygon(std::span<const Vec2> polygon, Vec2 p) noexcept;

// 게임 규칙에 쓰는 기본 속성
struct TileProperties {
    TerrainId terrain{};
    u16 movementCost = 0; // 0 = 지형의 비용을 쓴다 (지형도 없으면 1)
    TileCollision collision{};
    bool buildable = true;
    Properties custom{};
    friend bool operator==(const TileProperties&, const TileProperties&) = default;
};

struct TileAnimation {
    struct Frame {
        u32 local = 0; // 같은 타일셋 안의 타일
        u32 durationMs = 100;
        friend constexpr bool operator==(const Frame&, const Frame&) noexcept = default;
    };
    std::vector<Frame> frames;
    [[nodiscard]] bool empty() const noexcept { return frames.empty(); }
    [[nodiscard]] u64 totalMs() const noexcept;
    // 반복 재생에서 timeMs 의 프레임. 비어 있으면 nullopt
    [[nodiscard]] std::optional<u32> localAt(u64 timeMs) const noexcept;
    friend bool operator==(const TileAnimation&, const TileAnimation&) = default;
};

struct TileMetadata {
    std::string name;     // 비어 있어도 된다. 있으면 타일셋 안에서 하나뿐이어야 한다
    std::string category; // 편집기의 묶음
    friend bool operator==(const TileMetadata&, const TileMetadata&) = default;
};

// 타일을 정의할 때 사용자가 주는 정보
struct TileDescriptor {
    TileMetadata metadata{};
    TileProperties properties{};
    TileAnimation animation{};
};

// 공유되는 원본. Tileset 이 소유하고 만들어진 뒤에는 바뀌지 않는다
struct TileDefinition {
    TileId id{};
    TileMetadata metadata{};
    SpriteRef sprite{};
    SizeU size{}; // 그림 크기 (픽셀)
    TileProperties properties{};
    TileAnimation animation{};
    friend bool operator==(const TileDefinition&, const TileDefinition&) = default;
};

// 셀 값과 정의를 함께 본 읽기 전용 보기. 맵 · 레지스트리를 고치면 무효가 된다
struct Tile {
    TileInstance instance{};
    const TileDefinition* definition = nullptr;  // 비었거나 등록되지 않은 타일이면 nullptr
    const TileOverride* overrides = nullptr;     // 없으면 nullptr
};

} // namespace tiloryta

template <>
struct std::hash<tiloryta::TileId> {
    std::size_t operator()(const tiloryta::TileId& id) const noexcept {
        return static_cast<std::size_t>((std::uint64_t{id.value} * 0x9E37'79B9'7F4A'7C15ull) >> 16);
    }
};
