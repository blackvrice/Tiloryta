#pragma once
// 렌더러에 넘길 데이터. GPU 를 부르지 않는다 (그리는 일은 Graphoryta 나 게임의 렌더러). docs/RENDERING.md
//
// 두 가지 길이 있다:
//   buildRenderData   보이는 타일을 프레임마다 모은다. 잘라 내기가 정확하고 순서가 언제나 맞는다
//   TileRenderCache   청크마다 만들어 두고 바뀐 청크만 다시 만든다. 큰 맵 · 거의 바뀌지 않는 맵에 맞다
//
// 그리는 순서와 묶기 규칙 (투명한 타일이 어긋나지 않게):
//   1. 레이어는 아래 → 위. 서로 다른 레이어의 타일은 한 묶음이 되지 않는다.
//   2. 그림이 칸을 벗어나지 않는 Orthogonal 레이어는 타일끼리 겹치지 않으므로 텍스처별로 모은다.
//   3. Isometric (x + y, 그다음 x), Hexagonal 과 칸보다 큰 그림이 있는 Orthogonal (y, 그다음 x) 은 순서를 지키고,
//      잇달아 나온 같은 텍스처만 한 묶음이 된다.
//
// 좌표: 결과는 viewport 의 왼쪽 위를 원점으로 하는 f32 다 (먼 좌표에서도 정밀도를 잃지 않는다).
// 그림은 칸의 왼쪽 아래에 맞춘다 (Tiled 와 같다).

#include <tiloryta/query/MapQuery.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

// 타일 하나의 인스턴스 데이터 (40바이트). 그대로 GPU 버퍼에 복사할 수 있다
struct TileInstanceData {
    Vec2 position{}; // 사각형의 왼쪽 위
    Vec2 size{};     // 회전까지 적용한 크기
    UvRect uv{};
    Color color{};   // 흰색 × 투명도 (곱하지 않은 알파)
    u32 transform = 0; // TileTransform::bits. uv 를 돌리고 뒤집는다
    friend bool operator==(const TileInstanceData&, const TileInstanceData&) = default;
};
static_assert(sizeof(TileInstanceData) == 40 && std::is_trivially_copyable_v<TileInstanceData>);

struct TileRenderBatch {
    LayerId layer{};
    TilesetId tileset{};
    u32 texture = 0; // Tileset::textures 의 색인
    u32 first = 0;   // instances 의 범위
    u32 count = 0;
    friend bool operator==(const TileRenderBatch&, const TileRenderBatch&) = default;
};

struct TileVertex {
    Vec2 position{};
    Vec2 uv{};
    Color color{};
    friend bool operator==(const TileVertex&, const TileVertex&) = default;
};
static_assert(sizeof(TileVertex) == 20);
// 타일마다 꼭짓점 4개 (화면에서 왼쪽 위 · 오른쪽 위 · 오른쪽 아래 · 왼쪽 아래), 색인 6개 (0 1 2, 0 2 3). 쓴 개수를 돌려준다
usize writeVertices(std::span<const TileInstanceData> instances, std::span<TileVertex> out) noexcept;
usize writeIndices(usize tileCount, std::span<u32> out, u32 firstVertex = 0) noexcept;

struct RenderOptions {
    u64 timeMs = 0;             // 애니메이션 타일의 프레임을 고른다
    f64 unitsPerPixel = 1.0;    // 그림 1 픽셀의 월드 크기
    f64 heightOffset = 0.0;     // TileInstance::height 1 마다 위로 올리는 월드 크기
    i32 maxHeight = 0;          // heightOffset 을 쓸 때 맵에 있는 높이의 최대 절댓값 (잘라 내기의 여유)
    WorldCoord parallaxOrigin{}; // 화면 가운데가 여기 있을 때 Parallax 의 어긋남이 0 이다
    std::vector<LayerId> layers; // 비어 있으면 모든 타일 레이어
    bool includeHidden = false;
};

// 레이어 하나의 보이는 범위
struct TileRenderRegion {
    LayerId layer{};
    WorldRect area{};         // 레이어 좌표의 화면 사각형
    WorldCoord displacement{}; // 레이어 좌표 → 월드: Offset + (화면 가운데 − parallaxOrigin) × (1 − Parallax)
    TileRegion tiles{};       // area 와 겹칠 수 있는 타일 (큰 그림의 여유 포함)
};
[[nodiscard]] TileRenderRegion layerRenderRegion(const Tilemap& map, const TilesetRegistry& tilesets, LayerId layer, const WorldRect& viewport,
                                                 const RenderOptions& options = {}) noexcept;

using VisibleTileList = std::vector<TileHit>;
struct VisibleChunkList {
    LayerId layer{};
    std::vector<ChunkCoord> chunks; // (y, x) 순
};
// 그려야 하는 레이어마다 하나. 아래 → 위
void collectVisibleChunks(const Tilemap& map, const TilesetRegistry& tilesets, const WorldRect& viewport, const RenderOptions& options,
                          std::vector<VisibleChunkList>& out);

// 타일 하나를 그리는 데 필요한 모든 것 (미리 보기 · 타일 객체용)
struct TileDrawData {
    TileId id{};     // 애니메이션을 적용한 타일
    SpriteRef sprite{};
    WorldRect bounds{};
    UvRect uv{};
    TileTransform transform{};
    friend bool operator==(const TileDrawData&, const TileDrawData&) = default;
};
// 등록되지 않은 타일이면 nullopt
[[nodiscard]] std::optional<TileDrawData> makeTileDrawData(const CoordinateConverter& converter, const TilesetRegistry& tilesets, TileCoord c,
                                                           const TileInstance& tile, const RenderOptions& options = {}) noexcept;

// 결과 버퍼. 다시 쓰면 할당하지 않는다
class TileRenderData {
public:
    [[nodiscard]] std::span<const TileInstanceData> instances() const noexcept { return m_instances; }
    [[nodiscard]] std::span<const TileRenderBatch> batches() const noexcept { return m_batches; }
    void clear() noexcept {
        m_instances.clear();
        m_batches.clear();
    }

private:
    friend struct RenderBuilder;
    struct Item {
        u64 order = 0;
        TileInstanceData data{};
        u32 tileset = 0;
        u32 texture = 0;
    };
    std::vector<TileInstanceData> m_instances;
    std::vector<TileRenderBatch> m_batches;
    std::vector<Item> m_items;
};

// 화면 사각형의 넓이가 양수여야 한다. 등록되지 않은 타일은 그리지 않는다
Result<void> buildRenderData(const Tilemap& map, const TilesetRegistry& tilesets, const WorldRect& viewport, const RenderOptions& options,
                             TileRenderData& out);

class TileRenderCache {
public:
    // 청크 하나의 인스턴스. 좌표는 청크의 첫 칸이 원점이고 색은 불투명이다
    struct Chunk {
        LayerId layer{};
        ChunkCoord coord{};
        u64 revision = 0; // 다시 만들 때마다 커진다. GPU 버퍼를 새로 올릴지 정하는 데 쓴다
        std::vector<TileInstanceData> instances;
        std::vector<TileRenderBatch> batches;
    };
    struct Visible {
        const Chunk* chunk = nullptr;
        Vec2 translation{}; // 화면 왼쪽 위에서 잰 청크 원점
        f32 opacity = 1.0f;
    };
    struct UpdateStatistics {
        usize rebuilt = 0;
        usize reused = 0;
    };

    // 보이는 청크만 만들거나 다시 만든다: 청크 버전 · 타일셋 등록 · 옵션이 바뀌었거나, 보이는 프레임이 달라진 애니메이션 타일이 있을 때
    Result<UpdateStatistics> update(const Tilemap& map, const TilesetRegistry& tilesets, const WorldRect& viewport, const RenderOptions& options = {});
    // 그리는 순서. 다음 update 까지 유효하다
    [[nodiscard]] std::span<const Visible> visible() const noexcept { return m_visible; }
    // 보이는 청크에 칸보다 넓은 그림이 있거나 Hexagonal 에 칸보다 큰 그림이 있으면 청크 사이의 순서가 정확하지 않다 → buildRenderData 를 쓴다
    [[nodiscard]] bool orderExact() const noexcept { return m_orderExact; }
    // 보이지 않는 청크를 버린다. 버린 수
    usize evictInvisible();
    void clear() noexcept;
    [[nodiscard]] usize chunkCount() const noexcept { return m_chunks.size(); }
    [[nodiscard]] usize memoryBytes() const noexcept;

private:
    struct Entry {
        Chunk chunk;
        u64 version = 0;
        std::vector<std::pair<TileId, u32>> animated; // 나온 애니메이션 타일과 그때의 프레임
        u64 lastUsed = 0;
        bool crossesChunks = false; // 이웃 청크의 타일과 순서가 얽힌다
    };
    struct Key {
        u32 layer = 0;
        ChunkCoord chunk{};
        bool operator==(const Key&) const noexcept = default;
    };
    struct KeyHash {
        usize operator()(const Key& k) const noexcept { return std::hash<ChunkCoord>{}(k.chunk) ^ (usize{k.layer} * usize{0x9E37'79B1u}); }
    };
    std::unordered_map<Key, std::unique_ptr<Entry>, KeyHash> m_chunks;
    std::vector<Visible> m_visible;
    TileRenderData m_scratch;
    u64 m_tilesetRevision = 0;
    f64 m_unitsPerPixel = 0.0;
    f64 m_heightOffset = 0.0;
    GridLayout m_layout{};
    u64 m_counter = 0;
    u64 m_frame = 0;
    bool m_orderExact = true;
};

} // namespace tiloryta
