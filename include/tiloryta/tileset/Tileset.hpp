#pragma once
// 타일셋. TilesetBuilder 로 만들고 나면 바뀌지 않으므로 shared_ptr<const Tileset> 하나를 여러 맵이 함께 쓴다.
//
// 바꾸려면 새로 만들어 TilesetRegistry::replace 한다. 이미 쓰이던 타일이 없어지면 거절한다 (허용하려면 명시해야 한다).

#include <memory>

#include <tiloryta/tile/Tile.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

enum class TilesetKind : u8 {
    Grid = 0,   // 한 이미지를 같은 크기로 나눈다
    Images = 1, // 타일마다 이미지 하나
    Atlas = 2,  // 이미지 안의 임의 사각형 (여러 페이지)
};

struct TextureRef {
    std::string source; // 렌더러 · 에셋 시스템이 푸는 이름이나 경로. SDK 는 열지 않는다
    SizeU size{};
    friend bool operator==(const TextureRef&, const TextureRef&) = default;
};

struct TilesetDescriptor {
    TilesetId id{};
    std::string name;
    TilesetKind kind = TilesetKind::Grid;
    SizeU tileSize{32, 32}; // Grid 의 칸 크기. Images · Atlas 는 기본값일 뿐이다
    u32 margin = 0;         // Grid: 이미지 가장자리
    u32 spacing = 0;        // Grid: 칸 사이
    Properties properties{};
    friend bool operator==(const TilesetDescriptor&, const TilesetDescriptor&) = default;
};

class Tileset {
public:
    [[nodiscard]] const TilesetDescriptor& descriptor() const noexcept { return m_desc; }
    [[nodiscard]] TilesetId id() const noexcept { return m_desc.id; }
    [[nodiscard]] const std::string& name() const noexcept { return m_desc.name; }
    [[nodiscard]] std::span<const TextureRef> textures() const noexcept { return m_textures; }
    [[nodiscard]] std::span<const TileDefinition> tiles() const noexcept { return m_tiles; } // id 순
    [[nodiscard]] TileId tileId(u32 local) const noexcept { return TileId::make(m_desc.id, local); }

    [[nodiscard]] const TileDefinition* find(u32 local) const noexcept;
    [[nodiscard]] const TileDefinition* find(std::string_view name) const noexcept;
    // 그림 영역의 텍스처 좌표. 텍스처 크기를 모르면 0
    [[nodiscard]] UvRect uv(const SpriteRef& sprite) const noexcept;
    // 타일의 category 를 처음 나온 순서로
    [[nodiscard]] std::vector<std::string> categories() const;
    [[nodiscard]] SizeU maxTileSize() const noexcept { return m_maxSize; }

    friend bool operator==(const Tileset& a, const Tileset& b) {
        return a.m_desc == b.m_desc && a.m_textures == b.m_textures && a.m_tiles == b.m_tiles;
    }

private:
    friend class TilesetBuilder;
    TilesetDescriptor m_desc;
    std::vector<TextureRef> m_textures;
    std::vector<TileDefinition> m_tiles;
    std::vector<u32> m_dense; // local → 위치 + 1. 번호가 성기면 비워 두고 이진 탐색한다
    SizeU m_maxSize{};
};

class TilesetBuilder {
public:
    explicit TilesetBuilder(TilesetDescriptor descriptor) : m_desc(std::move(descriptor)) {}

    // Grid: 이미지를 나눠 왼쪽 위부터 행 순서로 0, 1, 2 … 를 정의한다. 한 번만 부를 수 있다
    Result<u32> setGridTexture(TextureRef texture);
    // Images · Atlas: 텍스처를 더하고 색인을 준다
    Result<u32> addTexture(TextureRef texture);
    // Images: 텍스처 하나가 타일 하나. local 이 없으면 비어 있는 다음 번호
    Result<u32> addImageTile(TextureRef texture, TileDescriptor tile = {}, std::optional<u32> local = {});
    // Atlas
    Result<u32> addAtlasTile(const SpriteRef& sprite, TileDescriptor tile = {}, std::optional<u32> local = {});
    // 이미 있는 타일의 정보를 바꾼다 (그림은 그대로)
    Result<void> describeTile(u32 local, TileDescriptor tile);

    // 불러오기용 (Images · Atlas): 텍스처와 타일을 통째로 정한다. 타일은 local 순이어야 한다. 타일셋 번호는 build 가 붙인다
    Result<void> restore(std::vector<TextureRef> textures, std::vector<TileDefinition> tiles);

    // 이름 · 애니메이션 참조 · 충돌 모양 · 번호 중복을 모두 확인한다
    [[nodiscard]] Result<std::shared_ptr<const Tileset>> build() const;

private:
    Result<u32> add(const SpriteRef& sprite, TileDescriptor tile, std::optional<u32> local);
    TilesetDescriptor m_desc;
    std::vector<TextureRef> m_textures;
    std::vector<TileDefinition> m_tiles; // local 순
};

struct ReplaceTilesetOptions {
    bool allowRemovedTiles = false;
};

class TilesetRegistry {
public:
    Result<TilesetId> add(std::shared_ptr<const Tileset> tileset); // id 가 겹치면 AlreadyExists
    // 같은 id 의 타일셋을 바꾼다. 옛 타일이 새 타일셋에 없으면 ValidationFailed (allowRemovedTiles 로 허용)
    Result<void> replace(std::shared_ptr<const Tileset> tileset, const ReplaceTilesetOptions& options = {});
    Result<void> remove(TilesetId id);

    [[nodiscard]] std::shared_ptr<const Tileset> get(TilesetId id) const noexcept {
        return id.value < m_slots.size() ? m_slots[id.value].tileset : nullptr;
    }
    [[nodiscard]] const Tileset* find(TilesetId id) const noexcept {
        return id.value < m_slots.size() ? m_slots[id.value].tileset.get() : nullptr;
    }
    [[nodiscard]] const TileDefinition* find(TileId id) const noexcept {
        const Tileset* t = find(id.tileset());
        return t == nullptr ? nullptr : t->find(id.local());
    }
    [[nodiscard]] const Tileset* find(std::string_view name) const noexcept;
    [[nodiscard]] std::optional<TileHandle> handle(TileId id) const noexcept;
    [[nodiscard]] const TileDefinition* resolve(TileHandle handle) const noexcept;
    [[nodiscard]] std::vector<TilesetId> ids() const; // 오름차순
    [[nodiscard]] usize size() const noexcept;
    // 등록 · 교체 · 해제마다 오른다. 렌더 캐시가 쓴다
    [[nodiscard]] u64 revision() const noexcept { return m_revision; }

private:
    struct Slot {
        std::shared_ptr<const Tileset> tileset;
        u32 generation = 0;
    };
    std::vector<Slot> m_slots; // TilesetId 로 바로 찾는다
    u64 m_revision = 0;
};

// 편집기에서 고르는 타일 목록. 무작위로 칠할 때 weight 를 쓴다
class TilePalette {
public:
    struct Entry {
        TileInstance tile{};
        u32 weight = 1;
        std::string label;
        friend bool operator==(const Entry&, const Entry&) = default;
    };
    TilePalette() = default;
    explicit TilePalette(std::string name) : m_name(std::move(name)) {}
    // category 가 비어 있으면 모든 타일
    [[nodiscard]] static TilePalette fromTileset(const Tileset& tileset, std::string_view category = {});

    [[nodiscard]] const std::string& name() const noexcept { return m_name; }
    void add(Entry entry) { m_entries.push_back(std::move(entry)); }
    bool remove(usize index);
    [[nodiscard]] std::span<const Entry> entries() const noexcept { return m_entries; }
    // 같은 seed · 좌표면 언제나 같은 타일. 비었거나 weight 합이 0 이면 빈 타일
    [[nodiscard]] TileInstance pick(TileCoord at, u64 seed) const noexcept;

private:
    std::string m_name;
    std::vector<Entry> m_entries;
};

} // namespace tiloryta
