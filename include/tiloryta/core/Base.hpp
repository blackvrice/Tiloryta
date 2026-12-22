#pragma once
// 공통 기반: 정수 별칭 · Error/Result · 기하 자료형. docs/ARCHITECTURE.md "오류 처리"
//
// - 외부 입력 (파일 · 좌표 · 옵션) 의 실패는 Result<T> 로 돌려준다. SDK 는 예외를 밖으로 던지지 않는다.
//   예외: 값 복사 · 컨테이너에 덧붙이는 함수의 메모리 부족은 std::bad_alloc 이 그대로 나간다 (docs/ARCHITECTURE.md).
// - 이 헤더는 C++20 만 요구한다. ErrorCode 의 숫자 값은 axiontela::ErrorCode 와 같다.
//   C++23 소비자는 adapters/AxiontelaAdapter.hpp 로 axiontela::Result 로 바꾼다.

#include <compare>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <tiloryta/core/Version.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

using i8 = std::int8_t;
using i16 = std::int16_t;
using i32 = std::int32_t;
using i64 = std::int64_t;
using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using usize = std::size_t;
using f32 = float;
using f64 = double;

// ★ 값은 axiontela::ErrorCode 와 같다 — 바꾸거나 재사용하지 않는다.
enum class ErrorCode : u16 {
    Unknown = 0,
    InvalidArgument = 1,
    NotFound = 2,
    AlreadyExists = 3,
    ParseError = 4,
    ValidationFailed = 5,
    VersionMismatch = 6,
    IoError = 7,
    Unsupported = 8,
    OutOfRange = 9,
    PermissionDenied = 10,
    OutOfMemory = 14,
    SystemError = 15,
};
[[nodiscard]] std::string_view errorCodeName(ErrorCode code) noexcept;

struct Error {
    ErrorCode code = ErrorCode::Unknown;
    std::string message; // 사람이 읽는 원인
    std::string context; // 위치 (파일 경로 · 레이어 이름 등). 없으면 빈 문자열

    // "ParseError: <message> [<context>]"
    [[nodiscard]] std::string describe() const;
};

struct Failure {
    Error error;
};
[[nodiscard]] inline Failure makeError(ErrorCode code, std::string message, std::string context = {}) {
    return Failure{Error{code, std::move(message), std::move(context)}};
}

// 값 또는 Error. std::expected 의 부분집합과 같은 이름을 쓴다. 오류일 때 값을 읽는 것은 프로그래머 오류다 (즉시 종료).
template <class T>
class [[nodiscard]] Result {
public:
    using value_type = T;
    Result(T value) : m_data(std::in_place_index<0>, std::move(value)) {}                 // NOLINT(google-explicit-constructor)
    Result(Failure failure) : m_data(std::in_place_index<1>, std::move(failure.error)) {} // NOLINT(google-explicit-constructor)

    [[nodiscard]] bool has_value() const noexcept { return m_data.index() == 0; }
    explicit operator bool() const noexcept { return has_value(); }
    [[nodiscard]] T& value() & noexcept { return *checked(); }
    [[nodiscard]] const T& value() const& noexcept { return *checked(); }
    [[nodiscard]] T&& value() && noexcept { return std::move(*checked()); }
    [[nodiscard]] T& operator*() & noexcept { return *checked(); }
    [[nodiscard]] const T& operator*() const& noexcept { return *checked(); }
    [[nodiscard]] T&& operator*() && noexcept { return std::move(*checked()); }
    [[nodiscard]] T* operator->() noexcept { return checked(); }
    [[nodiscard]] const T* operator->() const noexcept { return checked(); }
    [[nodiscard]] const Error& error() const noexcept {
        const Error* e = std::get_if<1>(&m_data);
        if (e == nullptr) {
            std::abort();
        }
        return *e;
    }
    // 오류를 다른 Result<U> 로 넘긴다: if (!r) return r.failure();
    [[nodiscard]] Failure failure() const { return Failure{error()}; }

private:
    T* checked() noexcept {
        T* p = std::get_if<0>(&m_data);
        if (p == nullptr) {
            std::abort();
        }
        return p;
    }
    const T* checked() const noexcept {
        const T* p = std::get_if<0>(&m_data);
        if (p == nullptr) {
            std::abort();
        }
        return p;
    }
    std::variant<T, Error> m_data;
};

template <>
class [[nodiscard]] Result<void> {
public:
    using value_type = void;
    Result() noexcept = default;
    Result(Failure failure) : m_error(std::move(failure.error)) {} // NOLINT(google-explicit-constructor)
    [[nodiscard]] bool has_value() const noexcept { return !m_error.has_value(); }
    explicit operator bool() const noexcept { return has_value(); }
    [[nodiscard]] const Error& error() const noexcept {
        if (!m_error) {
            std::abort();
        }
        return *m_error;
    }
    [[nodiscard]] Failure failure() const { return Failure{error()}; }

private:
    std::optional<Error> m_error;
};

// 실패는 아니지만 알려야 하는 일 (외부 포맷의 지원하지 않는 속성 등)
struct Warning {
    std::string message;
    std::string context;
    friend bool operator==(const Warning&, const Warning&) = default;
};

// --- 기하 (+X 오른쪽, +Y 아래. docs/COORDINATES.md) ------------------------------------------
struct Vec2 {
    f32 x = 0.0f;
    f32 y = 0.0f;
    friend constexpr bool operator==(const Vec2&, const Vec2&) noexcept = default;
    friend constexpr Vec2 operator+(Vec2 a, Vec2 b) noexcept { return {a.x + b.x, a.y + b.y}; }
    friend constexpr Vec2 operator-(Vec2 a, Vec2 b) noexcept { return {a.x - b.x, a.y - b.y}; }
};
struct SizeU {
    u32 width = 0;
    u32 height = 0;
    [[nodiscard]] constexpr bool empty() const noexcept { return width == 0 || height == 0; }
    friend constexpr bool operator==(const SizeU&, const SizeU&) noexcept = default;
};
// 정수 픽셀 사각형. 반열린 구간: x ≤ px < x + width
struct RectU {
    u32 x = 0;
    u32 y = 0;
    u32 width = 0;
    u32 height = 0;
    [[nodiscard]] constexpr bool empty() const noexcept { return width == 0 || height == 0; }
    [[nodiscard]] constexpr bool fitsIn(SizeU s) const noexcept {
        return u64{x} + width <= s.width && u64{y} + height <= s.height;
    }
    friend constexpr bool operator==(const RectU&, const RectU&) noexcept = default;
};
struct RectF {
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 width = 0.0f;
    f32 height = 0.0f;
    friend constexpr bool operator==(const RectF&, const RectF&) noexcept = default;
};
// 정규화 텍스처 좌표. (u0, v0) = 왼쪽 위 모서리, (u1, v1) = 오른쪽 아래 모서리
struct UvRect {
    f32 u0 = 0.0f;
    f32 v0 = 0.0f;
    f32 u1 = 0.0f;
    f32 v1 = 0.0f;
    friend constexpr bool operator==(const UvRect&, const UvRect&) noexcept = default;
};
struct Color {
    u8 r = 255;
    u8 g = 255;
    u8 b = 255;
    u8 a = 255;
    friend constexpr bool operator==(const Color&, const Color&) noexcept = default;
};

} // namespace tiloryta
