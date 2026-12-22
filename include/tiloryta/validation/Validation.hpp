#pragma once
// 맵 검사: 읽을 수는 있지만 쓰면 문제가 되는 것을 찾는다. 맵을 바꾸지 않는다

#include <tiloryta/map/Tilemap.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

enum class ValidationSeverity : u8 { Info = 0, Warning = 1, Error = 2 };
enum class ValidationCode : u16 {
    UnknownTileset = 1,    // 셀이나 참조가 등록되지 않은 타일셋을 가리킨다
    UnknownTile = 2,       // 타일셋에 없는 번호
    UndeclaredTileset = 3, // 셀이 쓰는 타일셋이 맵의 참조 목록에 없다
    TilesetNameMismatch = 4,
    UnknownTerrain = 5,
    OverrideOnEmptyCell = 6,
    DuplicateLayerName = 7,
    ObjectOutsideMap = 8,
    EmptyChunk = 9, // trimEmptyChunks 로 지울 수 있다
    UnusedTileset = 10,
};
[[nodiscard]] std::string_view validationCodeName(ValidationCode code) noexcept;
[[nodiscard]] std::string_view validationSeverityName(ValidationSeverity severity) noexcept;

struct ValidationIssue {
    ValidationSeverity severity = ValidationSeverity::Warning;
    ValidationCode code{};
    std::string message;
    LayerId layer{};                 // 없으면 0
    std::optional<TileCoord> coord;  // 처음 나온 자리
    u64 count = 1;                   // 같은 문제가 나온 횟수
};
struct ValidationReport {
    std::vector<ValidationIssue> issues; // 레이어 순, 그 안에서는 처음 나온 순서
    [[nodiscard]] usize count(ValidationSeverity severity) const noexcept;
    [[nodiscard]] bool ok() const noexcept { return count(ValidationSeverity::Error) == 0; }
};

// 레지스트리가 없으면 (nullptr) 그것이 필요한 검사는 건너뛴다
[[nodiscard]] Result<ValidationReport> validateMap(const Tilemap& map, const TilesetRegistry* tilesets = nullptr, const TerrainRegistry* terrains = nullptr);

} // namespace tiloryta
