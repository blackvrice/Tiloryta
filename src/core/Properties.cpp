#include <algorithm>
#include <cmath>

#include <tiloryta/core/Properties.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {
namespace {
auto lower(auto& entries, std::string_view key) {
    return std::lower_bound(entries.begin(), entries.end(), key,
                            [](const Properties::Entry& e, std::string_view k) { return e.key < k; });
}
} // namespace

Result<void> Properties::set(std::string_view key, PropertyValue value) {
    if (key.empty()) {
        return makeError(ErrorCode::InvalidArgument, "property key is empty");
    }
    if (const f64* d = std::get_if<f64>(&value); d != nullptr && !std::isfinite(*d)) {
        return makeError(ErrorCode::InvalidArgument, "property value is not finite", std::string(key));
    }
    const auto it = lower(m_entries, key);
    if (it != m_entries.end() && it->key == key) {
        it->value = std::move(value);
    } else {
        m_entries.insert(it, Entry{std::string(key), std::move(value)});
    }
    return {};
}

const PropertyValue* Properties::find(std::string_view key) const noexcept {
    const auto it = lower(m_entries, key);
    return it != m_entries.end() && it->key == key ? &it->value : nullptr;
}

bool Properties::erase(std::string_view key) noexcept {
    const auto it = lower(m_entries, key);
    if (it == m_entries.end() || it->key != key) {
        return false;
    }
    m_entries.erase(it);
    return true;
}

usize Properties::memoryBytes() const noexcept {
    usize n = m_entries.capacity() * sizeof(Entry);
    for (const Entry& e : m_entries) {
        n += e.key.capacity();
        if (const std::string* s = std::get_if<std::string>(&e.value)) {
            n += s->capacity();
        }
    }
    return n;
}

} // namespace tiloryta
