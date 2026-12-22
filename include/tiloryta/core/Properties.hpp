#pragma once
// 사용자 정의 속성: 키 (바이트 순 정렬) → bool · i64 · f64 · string

#include <span>
#include <type_traits>

#include <tiloryta/core/Base.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

using PropertyValue = std::variant<bool, i64, f64, std::string>;

class Properties {
public:
    struct Entry {
        std::string key;
        PropertyValue value;
        friend bool operator==(const Entry&, const Entry&) = default;
    };

    // 이미 있는 키는 값을 바꾼다. 빈 키 · 유한하지 않은 f64 는 InvalidArgument
    Result<void> set(std::string_view key, PropertyValue value);
    // 문자열 리터럴이 bool 로 바뀌지 않게 한다
    Result<void> set(std::string_view key, const char* value) { return set(key, PropertyValue(std::string(value))); }
    // bool 은 bool, 정수는 i64, 실수는 f64 로 넣는다 (u64 는 직접 바꿔야 한다)
    template <class T>
        requires(std::is_arithmetic_v<T> && !std::is_same_v<T, u64>)
    Result<void> set(std::string_view key, T value) {
        using V = std::conditional_t<std::is_same_v<T, bool>, bool, std::conditional_t<std::is_integral_v<T>, i64, f64>>;
        return set(key, PropertyValue(static_cast<V>(value)));
    }

    [[nodiscard]] const PropertyValue* find(std::string_view key) const noexcept;
    template <class T>
    [[nodiscard]] const T* get(std::string_view key) const noexcept {
        const PropertyValue* v = find(key);
        return v == nullptr ? nullptr : std::get_if<T>(v);
    }
    bool erase(std::string_view key) noexcept;
    void clear() noexcept { m_entries.clear(); }
    [[nodiscard]] bool empty() const noexcept { return m_entries.empty(); }
    [[nodiscard]] usize size() const noexcept { return m_entries.size(); }
    [[nodiscard]] std::span<const Entry> entries() const noexcept { return m_entries; }
    [[nodiscard]] usize memoryBytes() const noexcept;
    friend bool operator==(const Properties&, const Properties&) = default;

private:
    std::vector<Entry> m_entries;
};

} // namespace tiloryta
