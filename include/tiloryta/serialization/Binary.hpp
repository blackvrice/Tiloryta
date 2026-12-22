#pragma once
// 런타임용 바이너리: .tlmap · .tlset · .tlterrain · .tlrules · .tlchunk. 형식은 docs/TILEMAP_FORMAT.md
//
// - 언제나 리틀 엔디언, 자료형마다 정해진 크기. 같은 내용은 플랫폼과 관계없이 같은 바이트가 된다.
// - 읽기는 새 객체를 만들어 돌려준다. 실패해도 이미 있는 맵은 바뀌지 않는다.
// - 모든 크기 · 개수 · 위치 · 체크섬을 할당 전에 확인한다.
// - 파일을 여는 일과 압축은 Tiloryta::IO 가 한다. 코어만 쓰면 압축하지 않은 파일을 다룬다.

#include <tiloryta/autotile/AutoTile.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

inline constexpr u16 kBinaryFormatVersion = 1;
inline constexpr usize kBinaryHeaderSize = 64;

enum class FileKind : u8 { Map = 1, Tileset = 2, Terrain = 3, Rules = 4, Chunk = 5 };
[[nodiscard]] std::string_view fileKindName(FileKind kind) noexcept;

enum class CompressionType : u8 { None = 0, Zstd = 1 };

// 청크 하나를 압축하고 푸는 방법. Tiloryta::IO 의 zstdCodec() 이 구현한다
class ChunkCodec {
public:
    ChunkCodec() = default;
    ChunkCodec(const ChunkCodec&) = delete;
    ChunkCodec& operator=(const ChunkCodec&) = delete;
    virtual ~ChunkCodec() = default;
    [[nodiscard]] virtual CompressionType type() const noexcept = 0;
    // out 을 비우고 채운다
    virtual Result<void> compress(std::span<const u8> in, std::vector<u8>& out) const = 0;
    // out 을 정확히 가득 채워야 한다
    virtual Result<void> decompress(std::span<const u8> in, std::span<u8> out) const = 0;
};

struct EncodeOptions {
    const ChunkCodec* codec = nullptr; // 없으면 압축하지 않는다. 작아지지 않는 청크도 압축하지 않는다
};
struct DecodeLimits {
    u32 maxLayers = 4096;
    u32 maxObjects = 1u << 20;
    u32 maxStrings = 1u << 20;
    u64 maxChunks = u64{1} << 22;
    u64 maxCellBytes = u64{4} << 30; // 셀 배열의 합
    u64 maxTiles = u64{1} << 20;     // 타일셋 하나
};
struct DecodeOptions {
    const ChunkCodec* codec = nullptr; // 압축된 청크가 있는데 없으면 Unsupported
    DecodeLimits limits{};
};

// 머리만 보고 종류를 알아낸다. Tiloryta 파일이 아니면 ParseError, 새 버전이면 VersionMismatch
[[nodiscard]] Result<FileKind> peekFileKind(std::span<const u8> bytes);

[[nodiscard]] Result<std::vector<u8>> encodeMap(const Tilemap& map, const EncodeOptions& options = {});
[[nodiscard]] Result<Tilemap> decodeMap(std::span<const u8> bytes, const DecodeOptions& options = {});
[[nodiscard]] Result<std::vector<u8>> encodeTileset(const Tileset& tileset);
[[nodiscard]] Result<std::shared_ptr<const Tileset>> decodeTileset(std::span<const u8> bytes, const DecodeOptions& options = {});
[[nodiscard]] Result<std::vector<u8>> encodeTerrain(const TerrainRegistry& terrains);
[[nodiscard]] Result<TerrainRegistry> decodeTerrain(std::span<const u8> bytes, const DecodeOptions& options = {});
[[nodiscard]] Result<std::vector<u8>> encodeRules(std::span<const AutoTileRuleSet> rules);
[[nodiscard]] Result<std::vector<AutoTileRuleSet>> decodeRules(std::span<const u8> bytes, const DecodeOptions& options = {});

// --- 일부만 읽기 ---
struct ChunkRecord {
    LayerId layer{};
    ChunkCoord coord{};
    bool values = false; // 속성 레이어
    CompressionType compression = CompressionType::None;
    u64 offset = 0; // 파일의 처음부터
    u32 storedSize = 0;
    u32 rawSize = 0;
    u64 checksum = 0; // 저장된 바이트의 체크섬
};
struct MapMetadata {
    Tilemap map; // 레이어 · 객체 · 속성은 모두 있고 셀은 비어 있다
    std::vector<ChunkRecord> chunks; // 레이어 순, 그 안에서는 (y, x) 순
    u64 fileSize = 0;
};
// 파일의 첫 kBinaryHeaderSize 바이트 → 메타데이터를 읽는 데 필요한 앞부분의 크기
[[nodiscard]] Result<u64> mapMetadataSize(std::span<const u8> header);
// bytes 는 앞부분만 있어도 된다
[[nodiscard]] Result<MapMetadata> decodeMapMetadata(std::span<const u8> bytes, const DecodeOptions& options = {});
// stored: 파일의 [offset, offset + storedSize). into 의 그 청크를 바꾼다 (Clean 상태로)
Result<void> decodeMapChunk(const ChunkRecord& record, std::span<const u8> stored, Tilemap& into, const DecodeOptions& options = {});

[[nodiscard]] Result<std::vector<u8>> encodeChunk(const TileChunk& chunk, const EncodeOptions& options = {});
// storage 에 넣고 좌표를 돌려준다. 청크 크기가 다르면 ValidationFailed. 실패하면 storage 는 그대로다
Result<ChunkCoord> decodeChunk(std::span<const u8> bytes, ChunkStorage& storage, const DecodeOptions& options = {});

} // namespace tiloryta
