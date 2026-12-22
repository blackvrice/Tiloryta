#pragma once
// 타일 레이어 하나 ↔ CSV. 타일 번호만 옮긴다 — 회전 · 높이 · 셀 속성은 경고로 알린다.

#include <optional>

#include <tiloryta/interop/ImportReport.hpp>
#include <tiloryta/map/Tilemap.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

enum class CsvTileFormat : u8 {
    TileRef = 0, // "타일셋:번호", 빈 칸은 빈 글자 ("1:5"). 타일셋이 여럿이어도 된다
    Local = 1,   // 타일셋 안의 번호, 빈 칸은 -1. 타일셋 하나만 쓴다 (Tiled 의 CSV 내보내기와 같다)
};
struct CsvExportOptions {
    CsvTileFormat format = CsvTileFormat::TileRef;
    TilesetId tileset{};              // Local 에서 쓸 타일셋. 0 이면 레이어의 첫 타일로 정한다
    std::optional<TileRegion> region; // 없으면 맵 전체, 무한 맵은 타일이 있는 영역
    char separator = ',';
    u64 maxCells = u64{1} << 26;
};
struct CsvExport {
    std::string text;
    TileRegion region{}; // text 의 첫 칸이 region 의 왼쪽 위다
    ImportReport report;
};
[[nodiscard]] Result<CsvExport> exportLayerCsv(const Tilemap& map, LayerId layer, const CsvExportOptions& options = {});

struct CsvImportOptions {
    CsvTileFormat format = CsvTileFormat::TileRef;
    TilesetId tileset{}; // Local 에서 필요하다
    TileCoord origin{};  // 첫 칸을 놓을 자리
    char separator = ',';
    u64 maxCells = u64{1} << 26;
};
struct CsvGrid {
    u32 width = 0;
    u32 height = 0;
    std::vector<TileInstance> tiles; // 행 우선
};
// 줄마다 칸 수가 같아야 한다
[[nodiscard]] Result<CsvGrid> parseCsv(std::string_view text, const CsvImportOptions& options = {});
// 읽은 영역을 통째로 바꾼다 (빈 칸은 지운다). 맵 밖으로 나가면 아무것도 바꾸지 않고 OutOfRange
Result<TileRegion> importLayerCsv(std::string_view text, Tilemap& map, LayerId layer, const CsvImportOptions& options = {});

} // namespace tiloryta
