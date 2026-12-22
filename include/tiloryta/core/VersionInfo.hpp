#pragma once
// 링크된 라이브러리의 버전. 헤더의 버전은 core/Version.hpp 의 매크로다.

#include <tiloryta/core/Base.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

struct Version {
    u32 major = 0;
    u32 minor = 0;
    u32 patch = 0;
    friend constexpr auto operator<=>(const Version&, const Version&) noexcept = default;
};
[[nodiscard]] Version libraryVersion() noexcept;
[[nodiscard]] std::string_view libraryVersionString() noexcept;
[[nodiscard]] std::string_view libraryGitCommit() noexcept;

} // namespace tiloryta
