#pragma once
// 타일맵. 값 타입이다 — 복사하면 청크까지 모두 복사된다.
//
// - 유한 맵 (bounds 있음) 은 음수 좌표에서 시작해도 된다. 무한 맵은 쓴 청크만 메모리를 쓴다.
// - 타일셋 · 지형은 맵 밖의 TilesetRegistry · TerrainRegistry 에 있고 맵은 참조 (id · 이름) 만 가진다.
// - 레이어 벡터의 앞이 아래, 뒤가 위다.
// - 쓰기 함수는 실패하면 맵을 바꾸지 않는다. 잠긴 레이어 (잠긴 묶음 안 포함) 는 PermissionDenied.
// - 스레드 안전: 읽기만 하면 여러 스레드에서 써도 된다. 쓰기는 한 스레드만.

#include <tiloryta/layer/Layer.hpp>
#include <tiloryta/tileset/Tileset.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

struct TilemapId {
    u64 value = 0;
    friend constexpr auto operator<=>(const TilemapId&, const TilemapId&) noexcept = default;
};

// 맵이 쓸 수 있는 범위
struct TilemapBounds {
    std::optional<TileRegion> region; // 없으면 무한
    [[nodiscard]] static TilemapBounds infinite() noexcept { return {}; }
    [[nodiscard]] static TilemapBounds finite(const TileRegion& r) noexcept { return {r}; }
    [[nodiscard]] static TilemapBounds finite(u32 width, u32 height) noexcept { return {TileRegion{0, 0, width, height}}; }
    [[nodiscard]] bool isInfinite() const noexcept { return !region.has_value(); }
    [[nodiscard]] bool contains(TileCoord c) const noexcept { return region ? region->contains(c) : isSupported(c); }
    friend bool operator==(const TilemapBounds&, const TilemapBounds&) = default;
};

struct TilemapSettings {
    u32 chunkSize = kDefaultChunkSize; // 8 · 16 · 32 · 64 · 128
    std::optional<Color> background;
    friend bool operator==(const TilemapSettings&, const TilemapSettings&) = default;
};

struct TilemapDescriptor {
    TilemapId id{};
    std::string name;
    GridLayout layout{};
    TilemapBounds bounds{};
    TilemapSettings settings{};
    Properties properties{};
    [[nodiscard]] Result<void> validate() const;
    friend bool operator==(const TilemapDescriptor&, const TilemapDescriptor&) = default;
};

// 맵이 쓰는 타일셋. 실제 데이터는 TilesetRegistry 에서 찾는다
struct TilesetReference {
    TilesetId id{};
    std::string name;
    std::string source; // .tlset 파일 등. 비어 있어도 된다
    friend bool operator==(const TilesetReference&, const TilesetReference&) = default;
};

enum class CellStatus : u8 {
    Present = 0,     // 청크가 있다 (셀은 비어 있을 수 있다)
    NotCreated = 1,  // 맵 안이지만 청크가 만들어지지 않았다
    OutOfBounds = 2, // 유한 맵의 밖 또는 지원하지 않는 좌표
    NoLayer = 3,     // 타일 레이어가 아니다
};
struct TileLookup {
    CellStatus status = CellStatus::NoLayer;
    TileInstance tile{};
};

struct TileWrite {
    TileCoord coord{};
    TileInstance tile{};
};

// 두 쪽에 서로 다른 값이 있을 때
enum class MergePolicy : u8 {
    Fail = 0,         // 하나라도 부딪히면 아무것도 바꾸지 않고 ValidationFailed
    KeepExisting = 1, // 받는 쪽을 남긴다
    Overwrite = 2,    // 주는 쪽으로 덮는다
};
struct MergeReport {
    u64 cellsWritten = 0;
    u64 conflicts = 0; // 부딪힌 셀 · 속성 수
    usize objectsAdded = 0;
    usize layersAdded = 0;
};

struct TilemapStatistics {
    usize layerCount = 0;
    usize tileLayerCount = 0;
    usize objectCount = 0;
    ChunkStatistics chunks{}; // 타일 · 속성 레이어의 합
    usize memoryBytes = 0;
};

class Tilemap {
public:
    // InvalidArgument: 크기 0 · 잘못된 청크 크기 · 타일 크기. OutOfRange: 지원 좌표 밖
    [[nodiscard]] static Result<Tilemap> create(TilemapDescriptor descriptor);

    [[nodiscard]] const TilemapDescriptor& descriptor() const noexcept { return m_desc; }
    [[nodiscard]] const std::string& name() const noexcept { return m_desc.name; }
    [[nodiscard]] const GridLayout& layout() const noexcept { return m_desc.layout; }
    [[nodiscard]] const TilemapBounds& bounds() const noexcept { return m_desc.bounds; }
    [[nodiscard]] u32 chunkSize() const noexcept { return m_desc.settings.chunkSize; }
    [[nodiscard]] CoordinateConverter converter() const noexcept { return CoordinateConverter(m_desc.layout, m_desc.settings.chunkSize); }
    void setName(std::string name) { m_desc.name = std::move(name); }
    void setId(TilemapId id) noexcept { m_desc.id = id; }
    [[nodiscard]] Properties& properties() noexcept { return m_desc.properties; }

    // --- 타일셋 참조 ---
    Result<void> addTilesetReference(TilesetReference reference); // 같은 참조를 다시 더하면 아무 일도 없다
    bool removeTilesetReference(TilesetId id);
    [[nodiscard]] std::span<const TilesetReference> tilesets() const noexcept { return m_tilesets; }

    // --- 레이어 ---
    Result<LayerId> addTileLayer(std::string name, LayerId parent = {});
    Result<LayerId> addObjectLayer(std::string name, LayerId parent = {});
    Result<LayerId> addPropertyLayer(std::string name, LayerId parent = {});
    Result<LayerId> addGroupLayer(std::string name, LayerId parent = {});
    Result<LayerId> addImageLayer(std::string name, ImageLayer image, LayerId parent = {});
    // 묶음을 지우면 그 안의 레이어도 모두 지운다
    Result<void> removeLayer(LayerId id);
    Result<LayerId> duplicateLayer(LayerId id, std::string name); // 원본 바로 위. 묶음은 Unsupported
    Result<void> moveLayer(LayerId id, usize index);              // 0 = 맨 아래
    Result<void> setLayerParent(LayerId id, LayerId parent);      // 순환은 InvalidArgument
    // info.id 의 레이어 정보를 바꾼다 (이름 · 표시 · 잠금 · 투명도 · Offset · Parallax · 속성)
    Result<void> updateLayer(LayerInfo info);
    Result<void> setLayerVisible(LayerId id, bool visible);
    Result<void> setLayerLocked(LayerId id, bool locked);
    Result<void> setLayerOpacity(LayerId id, f32 opacity);
    // source 를 target 에 합치고 source 를 지운다. 종류가 다르면 Unsupported,
    // 투명도 · Offset · Parallax 가 다르면 모습이 달라지므로 ValidationFailed
    Result<MergeReport> mergeLayers(LayerId target, LayerId source, MergePolicy policy = MergePolicy::Fail);

    [[nodiscard]] std::span<const Layer> layers() const noexcept { return m_layers; }
    [[nodiscard]] const Layer* layer(LayerId id) const noexcept;
    // 데이터를 직접 고칠 수 있다 (잠금을 보지 않는다)
    [[nodiscard]] Layer* layer(LayerId id) noexcept;
    [[nodiscard]] const Layer* findLayer(std::string_view name) const noexcept; // 같은 이름이 여럿이면 맨 아래
    [[nodiscard]] std::optional<usize> layerIndex(LayerId id) const noexcept;
    // 조건에 맞는 레이어의 id (아래 → 위). pred(const Layer&) → bool
    template <class Pred>
    [[nodiscard]] std::vector<LayerId> filterLayers(Pred&& pred) const {
        std::vector<LayerId> out;
        for (const Layer& l : m_layers) {
            if (pred(l)) {
                out.push_back(l.id());
            }
        }
        return out;
    }
    // 묶음까지 따진 값
    [[nodiscard]] bool isLayerVisible(LayerId id) const noexcept;
    [[nodiscard]] bool isLayerLocked(LayerId id) const noexcept;
    [[nodiscard]] f32 layerOpacity(LayerId id) const noexcept;
    [[nodiscard]] Vec2 layerOffset(LayerId id) const noexcept;
    [[nodiscard]] Vec2 layerParallax(LayerId id) const noexcept;

    // --- 타일 ---
    // 없으면 빈 타일. 이유를 구분하려면 lookupTile
    [[nodiscard]] TileInstance getTile(LayerId layer, TileCoord c) const noexcept;
    [[nodiscard]] TileLookup lookupTile(LayerId layer, TileCoord c) const noexcept;
    // id 가 비어 있으면 셀을 지운다 (나머지 필드는 버린다)
    Result<void> setTile(LayerId layer, TileCoord c, const TileInstance& tile);
    Result<void> setTile(LayerId layer, TileCoord c, TileId id) { return setTile(layer, c, TileInstance{id, {}, TileFlags::None, 0}); }
    Result<void> eraseTile(LayerId layer, TileCoord c) { return setTile(layer, c, TileInstance{}); }
    Result<void> setTiles(LayerId layer, std::span<const TileWrite> writes); // 모두 확인한 뒤에 쓴다
    // 맵 범위로 자른다. 바뀐 셀 수
    Result<u64> fillRegion(LayerId layer, const TileRegion& region, const TileInstance& tile);
    // 행 우선. 유한 맵의 밖으로 나가면 OutOfRange
    Result<u64> writeRegion(LayerId layer, const TileRegion& region, std::span<const TileInstance> tiles);
    // 밖의 셀은 빈 타일로 채운다
    Result<void> readRegion(LayerId layer, const TileRegion& region, std::span<TileInstance> out) const;
    // 비어 있는 value 는 지우기
    Result<void> setOverride(LayerId layer, TileCoord c, const TileOverride& value);

    // --- 속성 레이어 ---
    [[nodiscard]] i32 getValue(LayerId layer, TileCoord c) const noexcept;
    Result<void> setValue(LayerId layer, TileCoord c, i32 value);
    Result<u64> fillValues(LayerId layer, const TileRegion& region, i32 value);

    // --- 객체 ---
    // id 가 0 이면 새 id 를 준다
    Result<MapObjectId> addObject(LayerId layer, MapObject object);
    Result<void> updateObject(LayerId layer, MapObject object);
    Result<void> removeObject(LayerId layer, MapObjectId id);

    // --- 맵 전체 ---
    // 범위를 바꾼다. 새 범위 밖의 타일 · 값은 사라진다 (객체는 그대로)
    Result<void> resize(const TilemapBounds& bounds);
    Result<void> resize(u32 width, u32 height); // 왼쪽 위는 그대로. 무한 맵이면 (0, 0) 부터
    // 내용 · 범위 · 객체를 함께 옮긴다. Hexagonal 은 밀리는 축으로 짝수만큼만 (모양이 바뀌므로 Unsupported)
    Result<void> translate(i32 dx, i32 dy);
    // 유한 맵의 왼쪽 위 좌표를 바꾼다 (translate 와 같다)
    Result<void> setOrigin(TileCoord origin);
    void clear() noexcept; // 레이어는 남기고 내용만 지운다
    // 같은 좌표를 쓰는 유한 맵으로 잘라 낸다. 객체는 position 이 영역의 타일 위에 있는 것만
    [[nodiscard]] Result<Tilemap> extract(const TileRegion& region) const;
    // 이름 · 종류가 같은 레이어끼리 합치고 없는 레이어는 더한다. 범위를 벗어나는 셀이 있으면 OutOfRange. 실패하면 바뀌지 않는다
    Result<MergeReport> merge(const Tilemap& other, TileCoord offset = {}, MergePolicy policy = MergePolicy::Fail);

    [[nodiscard]] TilemapStatistics statistics() const noexcept;
    // 비어 있는 청크를 모두 지운다. 지운 수
    usize trimEmptyChunks();
    void clearDirty() noexcept;
    // 저장되는 모든 내용이 같은가 (버전 · Dirty 는 보지 않는다)
    [[nodiscard]] bool sameContent(const Tilemap& o) const;

    // 불러오기용: 다음에 줄 id. 직렬화가 id 를 그대로 되살린다.
    // 순서: create → restoreLayer 를 아래에서 위로 → finishRestore
    [[nodiscard]] u32 nextLayerId() const noexcept { return m_nextLayer; }
    [[nodiscard]] u32 nextObjectId() const noexcept { return m_nextObject; }
    // 저장된 레이어를 id 그대로 맨 위에 더한다. 저장소의 청크 크기 · 범위가 맵과 같아야 한다
    Result<void> restoreLayer(Layer layer);
    // 묶음 관계와 객체 id 의 중복을 확인하고 다음 id 를 이어 받는다
    Result<void> finishRestore(u32 nextLayer, u32 nextObject);

private:
    Tilemap() = default;
    Result<LayerId> addLayer(std::string name, LayerId parent, Layer::Data data);
    [[nodiscard]] Result<TileLayer*> writableTiles(LayerId id);
    [[nodiscard]] Result<PropertyLayer*> writableValues(LayerId id);
    [[nodiscard]] Result<ObjectLayer*> writableObjects(LayerId id);
    [[nodiscard]] Failure outOfRange(TileCoord c) const;
    template <class F>
    void forEachAncestor(LayerId id, F&& fn) const noexcept;

    TilemapDescriptor m_desc;
    std::vector<TilesetReference> m_tilesets; // id 순
    std::vector<Layer> m_layers;
    u32 m_nextLayer = 1;
    u32 m_nextObject = 1;
};

class TilemapBuilder {
public:
    explicit TilemapBuilder(std::string name) { m_desc.name = std::move(name); }
    TilemapBuilder& size(u32 width, u32 height) { return bounds(TileRegion{0, 0, width, height}); }
    TilemapBuilder& bounds(const TileRegion& region) {
        m_desc.bounds = TilemapBounds::finite(region);
        return *this;
    }
    TilemapBuilder& infinite() {
        m_desc.bounds = TilemapBounds::infinite();
        return *this;
    }
    TilemapBuilder& tileSize(f64 width, f64 height) {
        m_desc.layout.tileWidth = width;
        m_desc.layout.tileHeight = height;
        return *this;
    }
    TilemapBuilder& grid(GridType type) {
        m_desc.layout.type = type;
        return *this;
    }
    TilemapBuilder& hexagonal(HexOrientation orientation, HexOffset offset = HexOffset::Odd) {
        m_desc.layout.type = GridType::Hexagonal;
        m_desc.layout.hexOrientation = orientation;
        m_desc.layout.hexOffset = offset;
        return *this;
    }
    TilemapBuilder& chunkSize(u32 size) {
        m_desc.settings.chunkSize = size;
        return *this;
    }
    TilemapBuilder& tileset(const Tileset& t, std::string source = {}) {
        m_tilesets.push_back({t.id(), t.name(), std::move(source)});
        return *this;
    }
    TilemapBuilder& layer(std::string name, LayerType type = LayerType::Tile) {
        m_layers.emplace_back(std::move(name), type);
        return *this;
    }
    [[nodiscard]] Result<Tilemap> build() const;

private:
    TilemapDescriptor m_desc;
    std::vector<TilesetReference> m_tilesets;
    std::vector<std::pair<std::string, LayerType>> m_layers;
};

} // namespace tiloryta
