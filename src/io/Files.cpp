#include <axiontela/io/FileIo.hpp>

#include <tiloryta/adapters/AxiontelaAdapter.hpp>
#include <tiloryta/io/Files.hpp>

#include "core/Internal.hpp"

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {
namespace {

namespace fs = std::filesystem;
constexpr u64 kMaxFileBytes = u64{8} << 30;

std::span<const u8> asBytes(const std::string& s) { return {reinterpret_cast<const u8*>(s.data()), s.size()}; }
std::string display(const fs::path& path) { return axiontela::io::displayPath(path); }

Result<std::string> readAll(const fs::path& path) {
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec) {
        return makeError(ec == std::errc::no_such_file_or_directory ? ErrorCode::NotFound : ErrorCode::IoError, ec.message(), display(path));
    }
    if (size > kMaxFileBytes) {
        return makeError(ErrorCode::OutOfRange, "file is too large", display(path));
    }
    auto text = axiontela::io::readFile(path);
    if (!text) {
        return fromAxiontela(text.error());
    }
    return std::move(*text);
}
// 오류에 파일 경로를 붙인다
template <class T>
Result<T> located(Result<T>&& r, const fs::path& path) {
    if (r) {
        return std::move(r);
    }
    Error e = r.error();
    const std::string where = display(path);
    e.context = e.context.empty() || e.context == where ? where : where + ": " + e.context;
    return Failure{std::move(e)};
}
template <class T, class FromBinary, class FromJson>
Result<T> loadFile(const fs::path& path, FromBinary fromBinary, FromJson fromJson) {
    return detail::guarded([&]() -> Result<T> {
        auto data = readAll(path);
        if (!data) {
            return located(Result<T>(data.failure()), path);
        }
        const bool binary = data->starts_with("TLRY");
        return located(binary ? fromBinary(asBytes(*data)) : fromJson(*data), path);
    });
}
Result<void> writeAll(const fs::path& path, std::string_view bytes) {
    if (auto r = axiontela::io::writeFileAtomic(path, bytes); !r) {
        return fromAxiontela(r.error());
    }
    return {};
}
Result<void> writeBinary(const fs::path& path, const Result<std::vector<u8>>& bytes) {
    return bytes ? writeAll(path, {reinterpret_cast<const char*>(bytes->data()), bytes->size()}) : located(Result<void>(bytes.failure()), path);
}
Result<void> writeText(const fs::path& path, const Result<std::string>& text) {
    return text ? writeAll(path, *text) : located(Result<void>(text.failure()), path);
}
DecodeOptions decoding(const DecodeLimits& limits) { return {&zstdCodec(), limits}; }
EncodeOptions encoding(CompressionType c) { return {c == CompressionType::Zstd ? &zstdCodec() : nullptr}; }

} // namespace

Result<Tilemap> loadMap(const fs::path& path, const DecodeLimits& limits) {
    return loadFile<Tilemap>(path, [&](auto b) { return decodeMap(b, decoding(limits)); }, [&](std::string_view s) { return mapFromJson(s, limits); });
}
Result<void> saveMap(const fs::path& path, const Tilemap& map, const SaveOptions& o) {
    return detail::guarded([&] {
        return o.encoding == FileEncoding::Json ? writeText(path, mapToJson(map)) : writeBinary(path, encodeMap(map, encoding(o.compression)));
    });
}
Result<std::shared_ptr<const Tileset>> loadTileset(const fs::path& path, const DecodeLimits& limits) {
    return loadFile<std::shared_ptr<const Tileset>>(path, [&](auto b) { return decodeTileset(b, decoding(limits)); }, [&](std::string_view s) { return tilesetFromJson(s, limits); });
}
Result<void> saveTileset(const fs::path& path, const Tileset& tileset, FileEncoding e) {
    return detail::guarded([&] { return e == FileEncoding::Json ? writeText(path, tilesetToJson(tileset)) : writeBinary(path, encodeTileset(tileset)); });
}
Result<TerrainRegistry> loadTerrain(const fs::path& path, const DecodeLimits& limits) {
    return loadFile<TerrainRegistry>(path, [&](auto b) { return decodeTerrain(b, decoding(limits)); }, [&](std::string_view s) { return terrainFromJson(s, limits); });
}
Result<void> saveTerrain(const fs::path& path, const TerrainRegistry& terrains, FileEncoding e) {
    return detail::guarded([&] { return e == FileEncoding::Json ? writeText(path, terrainToJson(terrains)) : writeBinary(path, encodeTerrain(terrains)); });
}
Result<std::vector<AutoTileRuleSet>> loadRules(const fs::path& path, const DecodeLimits& limits) {
    return loadFile<std::vector<AutoTileRuleSet>>(path, [&](auto b) { return decodeRules(b, decoding(limits)); }, [&](std::string_view s) { return rulesFromJson(s, limits); });
}
Result<void> saveRules(const fs::path& path, std::span<const AutoTileRuleSet> rules, FileEncoding e) {
    return detail::guarded([&] { return e == FileEncoding::Json ? writeText(path, rulesToJson(rules)) : writeBinary(path, encodeRules(rules)); });
}
Result<void> saveChunk(const fs::path& path, const TileChunk& chunk, CompressionType compression) {
    return detail::guarded([&] { return writeBinary(path, encodeChunk(chunk, encoding(compression))); });
}
Result<ChunkCoord> loadChunk(const fs::path& path, ChunkStorage& storage, const DecodeLimits& limits) {
    return detail::guarded([&]() -> Result<ChunkCoord> {
        auto data = readAll(path);
        if (!data) {
            return located(Result<ChunkCoord>(data.failure()), path);
        }
        return located(decodeChunk(asBytes(*data), storage, decoding(limits)), path);
    });
}

Result<MapFile> MapFile::open(const fs::path& path, const DecodeLimits& limits) {
    return detail::guarded([&]() -> Result<MapFile> {
        std::error_code ec;
        const u64 size = fs::file_size(path, ec);
        if (ec) {
            return makeError(ec == std::errc::no_such_file_or_directory ? ErrorCode::NotFound : ErrorCode::IoError, ec.message(), display(path));
        }
        std::ifstream in(path, std::ios::binary);
        std::vector<u8> bytes(static_cast<usize>(std::min<u64>(size, kBinaryHeaderSize)));
        const auto read = [&](usize from) { return static_cast<bool>(in.read(reinterpret_cast<char*>(bytes.data() + from), static_cast<std::streamsize>(bytes.size() - from))); };
        if (!in || !read(0)) {
            return makeError(ErrorCode::IoError, "file cannot be read", display(path));
        }
        const auto need = mapMetadataSize(bytes);
        if (!need) {
            return located(Result<MapFile>(need.failure()), path);
        }
        if (*need > size) {
            return makeError(ErrorCode::ParseError, "file is truncated", display(path));
        }
        bytes.resize(static_cast<usize>(*need));
        if (!read(kBinaryHeaderSize)) {
            return makeError(ErrorCode::IoError, "file cannot be read", display(path));
        }
        auto m = decodeMapMetadata(bytes, decoding(limits));
        if (!m) {
            return located(Result<MapFile>(m.failure()), path);
        }
        if (m->fileSize != size) {
            return makeError(ErrorCode::ParseError, m->fileSize > size ? "file is truncated" : "file has unexpected data at the end", display(path));
        }
        return MapFile(std::move(in), std::move(*m), limits);
    });
}
Result<void> MapFile::read(const ChunkRecord& k, Tilemap& into) {
    m_buffer.resize(k.storedSize);
    m_stream.clear();
    m_stream.seekg(static_cast<std::streamoff>(k.offset));
    if (!m_stream.read(reinterpret_cast<char*>(m_buffer.data()), static_cast<std::streamsize>(m_buffer.size()))) {
        return makeError(ErrorCode::IoError, "chunk cannot be read", detail::coordText(k.coord.x, k.coord.y));
    }
    return decodeMapChunk(k, m_buffer, into, decoding(m_limits));
}
Result<bool> MapFile::loadChunk(LayerId layer, ChunkCoord coord, Tilemap& into) {
    return detail::guarded([&]() -> Result<bool> {
        for (const ChunkRecord& k : m_metadata.chunks) {
            if (k.layer == layer && k.coord == coord) {
                auto r = read(k, into);
                return r ? Result<bool>(true) : r.failure();
            }
        }
        return false;
    });
}
Result<usize> MapFile::loadRegion(const TileRegion& region, Tilemap& into) {
    return detail::guarded([&]() -> Result<usize> {
        usize n = 0;
        const u32 size = m_metadata.map.chunkSize();
        for (const ChunkRecord& k : m_metadata.chunks) {
            const TileCoord o = chunkToTile(k.coord, size);
            if (!region.intersected({o.x, o.y, size, size}).empty()) {
                if (auto r = read(k, into); !r) {
                    return r.failure();
                }
                ++n;
            }
        }
        return n;
    });
}

fs::path DirectoryChunkSource::pathOf(ChunkCoord c) const { return m_directory / (std::to_string(c.x) + "_" + std::to_string(c.y) + ".tlchunk"); }
Result<bool> DirectoryChunkSource::load(ChunkCoord coord, ChunkStorage& storage) {
    return detail::guarded([&]() -> Result<bool> {
        const fs::path path = pathOf(coord);
        std::error_code ec;
        if (!fs::exists(path, ec)) {
            return ec ? Result<bool>(makeError(ErrorCode::IoError, ec.message(), display(path))) : Result<bool>(false);
        }
        // 다른 자리의 청크를 덮어쓰지 않게 따로 읽어 좌표를 확인한다
        ChunkStorage temp(storage.chunkSize(), storage.bounds());
        auto c = loadChunk(path, temp);
        if (!c) {
            return c.failure();
        }
        if (*c != coord) {
            return makeError(ErrorCode::ValidationFailed, "chunk file contains a different chunk", display(path));
        }
        const TileChunk* k = temp.find(coord);
        std::vector<TileChunk::OverrideEntry> overrides(k->overrides().begin(), k->overrides().end());
        if (!storage.insertChunk(coord, {k->cells().begin(), k->cells().end()}, std::move(overrides))) {
            return makeError(ErrorCode::OutOfRange, "chunk is outside the map", display(path));
        }
        return true;
    });
}
Result<void> DirectoryChunkSource::save(const TileChunk& chunk) {
    return detail::guarded([&]() -> Result<void> {
        if (auto r = axiontela::io::createDirectories(m_directory); !r) {
            return fromAxiontela(r.error());
        }
        return saveChunk(pathOf(chunk.coord()), chunk, m_compression);
    });
}
Result<void> DirectoryChunkSource::remove(ChunkCoord coord) {
    return detail::guarded([&]() -> Result<void> {
        std::error_code ec;
        fs::remove(pathOf(coord), ec);
        return ec ? Result<void>(makeError(ErrorCode::IoError, ec.message(), display(pathOf(coord)))) : Result<void>();
    });
}

} // namespace tiloryta
