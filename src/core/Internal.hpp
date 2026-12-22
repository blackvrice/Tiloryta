#pragma once
// 구현 전용 도우미 (설치하지 않는다).

#include <exception>
#include <new>
#include <span>
#include <stdexcept>

#include <tiloryta/core/Base.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE::detail {

// 내부 예외 (할당 실패 등) 를 공개 경계에서 Error 로 바꾼다
template <class F>
auto guarded(F&& body) -> decltype(body()) {
    try {
        return body();
    } catch (const std::bad_alloc&) {
        return makeError(ErrorCode::OutOfMemory, "memory allocation failed");
    } catch (const std::length_error&) {
        return makeError(ErrorCode::OutOfMemory, "container size limit exceeded");
    } catch (const std::exception& e) {
        return makeError(ErrorCode::Unknown, e.what());
    }
}

[[nodiscard]] inline std::string coordText(i64 x, i64 y) { return "(" + std::to_string(x) + ", " + std::to_string(y) + ")"; }

// 플랫폼과 무관한 64비트 섞기 (splitmix64). 위치 기반 난수에 쓴다
[[nodiscard]] constexpr u64 mix64(u64 z) noexcept {
    z += 0x9E37'79B9'7F4A'7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58'476D'1CE4'E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D0'49BB'1331'11EBull;
    return z ^ (z >> 31);
}

} // namespace tiloryta::detail
