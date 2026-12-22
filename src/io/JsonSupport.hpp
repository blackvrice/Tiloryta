#pragma once
// Serivexa 값을 읽는 도우미. Json.cpp 와 TiledJson.cpp 가 함께 쓴다
#include <algorithm>
#include <cmath>

#include <serivexa/json/Json.hpp>

#include <tiloryta/adapters/AxiontelaAdapter.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE::detail {

using serivexa::Array;
using serivexa::Object;
using serivexa::Value;

inline Result<Value> parseJson(std::string_view text) {
    serivexa::json::ParseOptions o;
    o.allowByteOrderMark = true;
    o.serialization.limits.maxInputBytes = usize{1} << 30;
    o.serialization.limits.maxTotalAllocation = usize{8} << 30;
    o.serialization.limits.maxArrayElements = usize{1} << 28;
    auto v = serivexa::json::parse(text, o);
    if (!v) {
        return fromAxiontela(v.error().toAxiontelaError());
    }
    return std::move(*v);
}

// 첫 오류만 기억하고 이후 읽기는 기본값을 준다. 마지막에 한 번 확인한다
class JsonReader {
public:
    [[nodiscard]] bool failed() const noexcept { return m_error.has_value(); }
    [[nodiscard]] Failure failure() const { return Failure{*m_error}; }
    void fail(std::string message, const std::string& where, ErrorCode code = ErrorCode::ParseError) {
        if (!m_error) {
            m_error = Error{code, std::move(message), where};
        }
    }
    void fail(const Error& e, const std::string& where) { fail(e.message, where, e.code); }

    // 객체이고 모르는 키가 없어야 한다
    const Object& object(const Value* v, std::initializer_list<std::string_view> keys, const std::string& where) {
        const Object& o = anyObject(v, where);
        for (const auto& [key, value] : o) {
            if (std::find(keys.begin(), keys.end(), key) == keys.end()) {
                fail("unknown field '" + key + "'", where);
            }
        }
        return o;
    }
    const Object& anyObject(const Value* v, const std::string& where) {
        static const Object empty;
        const Object* o = v == nullptr ? nullptr : v->getObject();
        if (o == nullptr) {
            fail("expected an object", where);
            return empty;
        }
        return *o;
    }
    // optional 이면 없을 때 빈 배열
    const Array& array(const Value* v, const std::string& where, bool optional = false) {
        static const Array empty;
        const Array* a = v == nullptr ? nullptr : v->getArray();
        if (a == nullptr) {
            if (v != nullptr || !optional) {
                fail("expected an array", where);
            }
            return empty;
        }
        return *a;
    }
    template <class T>
    T integer(const Value* v, const std::string& where) {
        if (v != nullptr) {
            if (auto r = v->as<T>()) {
                return *r;
            }
        }
        fail("expected an integer in range", where);
        return T{};
    }
    template <class T>
    T integerOr(const Value* v, T fallback, const std::string& where) {
        return v == nullptr ? fallback : integer<T>(v, where);
    }
    f64 number(const Value* v, const std::string& where) {
        if (v != nullptr) {
            if (auto r = v->asDouble()) {
                return *r;
            }
        }
        fail("expected a number", where);
        return 0.0;
    }
    f64 numberOr(const Value* v, f64 fallback, const std::string& where) { return v == nullptr ? fallback : number(v, where); }
    f32 real(const Value* v, const std::string& where) {
        const f32 f = static_cast<f32>(number(v, where));
        if (!std::isfinite(f)) {
            fail("number is out of range", where);
            return 0.0f;
        }
        return f;
    }
    bool boolean(const Value* v, bool fallback, const std::string& where) {
        if (v == nullptr) {
            return fallback;
        }
        const bool* b = v->getBool();
        if (b == nullptr) {
            fail("expected true or false", where);
            return fallback;
        }
        return *b;
    }
    std::string string(const Value* v, const std::string& where) {
        const std::string* s = v == nullptr ? nullptr : v->getString();
        if (s == nullptr) {
            fail("expected a string", where);
            return {};
        }
        return *s;
    }
    std::string stringOr(const Value* v, const std::string& where) { return v == nullptr ? std::string{} : string(v, where); }
    template <class E, usize N>
    E enumeration(const Value* v, const std::array<std::string_view, N>& names, const std::string& where) {
        const std::string s = string(v, where);
        const auto it = std::find(names.begin(), names.end(), s);
        if (it == names.end()) {
            fail("unknown value '" + s + "'", where);
            return E{};
        }
        return static_cast<E>(it - names.begin());
    }

private:
    std::optional<Error> m_error;
};

} // namespace tiloryta::detail
