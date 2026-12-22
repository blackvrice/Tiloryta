#pragma once
// Tiled (https://www.mapeditor.org) 의 JSON 맵 · 타일셋 가져오기. 지원 범위는 docs/TILEMAP_FORMAT.md
//
// - orthogonal · isometric · hexagonal, 유한 · 무한 맵, CSV · base64 (무압축 · gzip · zlib · zstd) 데이터
// - 표현하지 못하는 기능은 report 에 경고로 남는다. 맵을 옳게 만들 수 없으면 (staggered 등) 오류다

#include <filesystem>
#include <functional>

#include <tiloryta/interop/ImportReport.hpp>
#include <tiloryta/map/Tilemap.hpp>
#include <tiloryta/tileset/Tileset.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

struct TiledImportOptions {
    TilesetId firstTilesetId{1}; // 타일셋마다 차례로 하나씩 늘려 준다
    u32 chunkSize = kDefaultChunkSize;
    u64 maxCells = u64{1} << 28; // 모든 레이어의 합
    // 맵이 가리키는 외부 타일셋의 내용을 준다. 없으면 외부 타일셋이 있는 맵은 오류다
    std::function<Result<std::string>(std::string_view source)> openTileset;
};
struct TiledTileset {
    std::shared_ptr<const Tileset> tileset;
    ImportReport report;
};
struct TiledMap {
    Tilemap map;
    std::vector<std::shared_ptr<const Tileset>> tilesets;
    ImportReport report;
};
[[nodiscard]] Result<TiledTileset> importTiledTileset(std::string_view json, TilesetId id);
[[nodiscard]] Result<TiledMap> importTiledMap(std::string_view json, const TiledImportOptions& options = {});
// 외부 타일셋은 맵 파일의 폴더를 기준으로 찾는다. 그 폴더 밖은 열지 않는다 (allowOutside 로 바꾼다)
[[nodiscard]] Result<TiledMap> importTiledMapFile(const std::filesystem::path& path, TiledImportOptions options = {}, bool allowOutside = false);

} // namespace tiloryta
