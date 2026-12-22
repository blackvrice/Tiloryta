#pragma once
// 파일로 저장하고 불러온다.
//
// - 저장은 임시 파일에 쓴 뒤 바꿔치기한다. 도중에 실패해도 원래 파일은 그대로다.
// - 읽을 때 바이너리와 JSON 을 내용으로 구별한다.

#include <filesystem>
#include <fstream>

#include <tiloryta/io/Json.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

enum class FileEncoding : u8 { Binary = 0, Json = 1 };
struct SaveOptions {
    FileEncoding encoding = FileEncoding::Binary;
    CompressionType compression = CompressionType::Zstd; // 바이너리 맵 · 청크에만 쓴다
};

// zstd 로 청크를 압축한다. 프로그램이 끝날 때까지 살아 있고 여러 스레드에서 써도 된다
[[nodiscard]] const ChunkCodec& zstdCodec() noexcept;

[[nodiscard]] Result<Tilemap> loadMap(const std::filesystem::path& path, const DecodeLimits& limits = {});
Result<void> saveMap(const std::filesystem::path& path, const Tilemap& map, const SaveOptions& options = {});
[[nodiscard]] Result<std::shared_ptr<const Tileset>> loadTileset(const std::filesystem::path& path, const DecodeLimits& limits = {});
Result<void> saveTileset(const std::filesystem::path& path, const Tileset& tileset, FileEncoding encoding = FileEncoding::Binary);
[[nodiscard]] Result<TerrainRegistry> loadTerrain(const std::filesystem::path& path, const DecodeLimits& limits = {});
Result<void> saveTerrain(const std::filesystem::path& path, const TerrainRegistry& terrains, FileEncoding encoding = FileEncoding::Binary);
[[nodiscard]] Result<std::vector<AutoTileRuleSet>> loadRules(const std::filesystem::path& path, const DecodeLimits& limits = {});
Result<void> saveRules(const std::filesystem::path& path, std::span<const AutoTileRuleSet> rules, FileEncoding encoding = FileEncoding::Binary);
Result<void> saveChunk(const std::filesystem::path& path, const TileChunk& chunk, CompressionType compression = CompressionType::Zstd);
Result<ChunkCoord> loadChunk(const std::filesystem::path& path, ChunkStorage& storage, const DecodeLimits& limits = {});

// 바이너리 .tlmap 을 열어 필요한 청크만 읽는다. 여는 동안 파일을 바꾸면 안 된다
class MapFile {
public:
    // 메타데이터만 읽는다
    [[nodiscard]] static Result<MapFile> open(const std::filesystem::path& path, const DecodeLimits& limits = {});
    // map 은 셀이 비어 있다. 복사해서 청크를 채운다
    [[nodiscard]] const MapMetadata& metadata() const noexcept { return m_metadata; }
    // 파일에 없으면 false
    Result<bool> loadChunk(LayerId layer, ChunkCoord coord, Tilemap& into);
    // region 과 겹치는 모든 레이어의 청크. 읽은 수를 돌려준다
    Result<usize> loadRegion(const TileRegion& region, Tilemap& into);

private:
    MapFile(std::ifstream stream, MapMetadata metadata, DecodeLimits limits)
        : m_stream(std::move(stream)), m_metadata(std::move(metadata)), m_limits(limits) {}
    Result<void> read(const ChunkRecord& record, Tilemap& into);
    std::ifstream m_stream;
    MapMetadata m_metadata;
    DecodeLimits m_limits;
    std::vector<u8> m_buffer;
};

// 폴더에 청크마다 <x>_<y>.tlchunk 하나씩 두는 ChunkSource. 무한 맵의 레이어 하나에 폴더 하나를 쓴다
class DirectoryChunkSource final : public ChunkSource {
public:
    explicit DirectoryChunkSource(std::filesystem::path directory, CompressionType compression = CompressionType::Zstd)
        : m_directory(std::move(directory)), m_compression(compression) {}
    [[nodiscard]] std::filesystem::path pathOf(ChunkCoord coord) const;
    Result<bool> load(ChunkCoord coord, ChunkStorage& storage) override;
    Result<void> save(const TileChunk& chunk) override;
    Result<void> remove(ChunkCoord coord) override;

private:
    std::filesystem::path m_directory;
    CompressionType m_compression;
};

} // namespace tiloryta
