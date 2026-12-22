// 끝이 없는 맵: 쓴 곳의 청크만 만들어지고, 멀어지면 저장한 뒤 메모리에서 내린다.
#include <map>

#include "Sample.hpp"
#if defined(SAMPLE_HAS_IO)
#include <tiloryta/io/Files.hpp>
#endif
using namespace sample;

namespace {
// 게임이 정하는 저장 방식의 예: 메모리에 압축하지 않은 .tlchunk 바이트로 둔다
class MemorySource final : public ChunkSource {
public:
    Result<bool> load(ChunkCoord c, ChunkStorage& storage) override {
        const auto it = m_files.find({c.x, c.y});
        if (it == m_files.end()) {
            return false;
        }
        auto r = decodeChunk(it->second, storage);
        return r ? Result<bool>(true) : r.failure();
    }
    Result<void> save(const TileChunk& chunk) override {
        auto bytes = encodeChunk(chunk);
        if (!bytes) {
            return bytes.failure();
        }
        m_files[{chunk.coord().x, chunk.coord().y}] = std::move(*bytes);
        return {};
    }
    Result<void> remove(ChunkCoord c) override {
        m_files.erase({c.x, c.y});
        return {};
    }
    [[nodiscard]] usize size() const { return m_files.size(); }

private:
    std::map<std::pair<i32, i32>, std::vector<u8>> m_files;
};

void travel(ChunkSource& source) {
    Tilemap map = must(TilemapBuilder("endless").infinite().chunkSize(32).layer("Ground").build());
    const LayerId ground = map.layers()[0].id();
    ChunkStorage& storage = map.layer(ground)->tiles()->storage();
    ChunkManager chunks(storage, source);

    usize most = 0;
    for (i32 step = -300; step <= 300; ++step) { // 오른쪽 아래로 걸어가며 길을 남긴다
        const TileCoord at{step * 10, step * 7};
        must(chunks.requestRegion({at.x - 40, at.y - 40, 80, 80}));
        must(map.setTile(ground, at, TileId::make({1}, static_cast<u32>(step + 300))));
        must(chunks.unloadOutside({at.x - 60, at.y - 60, 120, 120}));
        most = std::max(most, storage.chunkCount());
    }
    must(chunks.flush());
    std::printf("walked 6000 x 4200 tiles, at most %zu chunks in memory\n", most);
    SAMPLE_CHECK(most < 30);
    must(chunks.requestRegion({-3000, -2100, 1, 1})); // 처음 자리로 돌아와도 그대로다
    SAMPLE_CHECK(map.getTile(ground, {-3000, -2100}).id.local() == 0);
    SAMPLE_CHECK(map.lookupTile(ground, {900000, 5}).status == CellStatus::NotCreated); // "없다" 와 "맵 밖" 은 다르다
}
} // namespace

int main(int argc, char** argv) {
    Tilemap sparse = must(TilemapBuilder("sparse").infinite().layer("a").build());
    const LayerId layer = sparse.layers()[0].id();
    for (const TileCoord c : {TileCoord{-1000000, -1000000}, TileCoord{0, 0}, TileCoord{1000000, 1000000}}) {
        must(sparse.setTile(layer, c, TileId::make({1}, 1)));
    }
    const TilemapStatistics s = sparse.statistics();
    std::printf("3 tiles, 2,000,000 apart: %zu chunks, %zu bytes\n", s.chunks.chunkCount, s.memoryBytes);
    SAMPLE_CHECK(s.chunks.chunkCount == 3);
    must(sparse.eraseTile(layer, {0, 0}));
    SAMPLE_CHECK(sparse.trimEmptyChunks() == 1);

    MemorySource memory;
    travel(memory);
    std::printf("the source holds %zu chunks\n", memory.size());
#if defined(SAMPLE_HAS_IO)
    if (argc > 1) {
        DirectoryChunkSource files(std::filesystem::path(argv[1]) / "chunks"); // 청크마다 파일 하나
        travel(files);
    }
#else
    (void)argc;
    (void)argv;
#endif
}
