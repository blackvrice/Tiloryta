#pragma once
// 편집기용 JSON. 바이너리와 같은 내용을 사람이 읽고 비교할 수 있게 쓴다. 형식은 docs/TILEMAP_FORMAT.md
// 모르는 필드는 오류다 — 오타나 새 버전의 내용을 말없이 버리지 않는다.

#include <string>

#include <tiloryta/serialization/Binary.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

[[nodiscard]] Result<std::string> mapToJson(const Tilemap& map);
[[nodiscard]] Result<Tilemap> mapFromJson(std::string_view text, const DecodeLimits& limits = {});
[[nodiscard]] Result<std::string> tilesetToJson(const Tileset& tileset);
[[nodiscard]] Result<std::shared_ptr<const Tileset>> tilesetFromJson(std::string_view text, const DecodeLimits& limits = {});
[[nodiscard]] Result<std::string> terrainToJson(const TerrainRegistry& terrains);
[[nodiscard]] Result<TerrainRegistry> terrainFromJson(std::string_view text, const DecodeLimits& limits = {});
[[nodiscard]] Result<std::string> rulesToJson(std::span<const AutoTileRuleSet> rules);
[[nodiscard]] Result<std::vector<AutoTileRuleSet>> rulesFromJson(std::string_view text, const DecodeLimits& limits = {});

} // namespace tiloryta
