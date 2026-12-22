#pragma once
// 샘플이 함께 쓰는 것: 결과 확인, 작은 지형 · 타일셋, 글자로 그리기.
// 그림은 파일 이름만 적는다 — Tiloryta 는 이미지를 열지 않는다.

#include <cstdio>
#include <cstdlib>
#include <string>

#include <tiloryta/Tiloryta.hpp>

namespace sample {
using namespace tiloryta;

inline void fail(const char* what, int line) {
    std::fprintf(stderr, "sample failed at line %d: %s\n", line, what);
    std::exit(1);
}
// 성공한 Result 의 값을 꺼낸다. 실패면 이유를 쓰고 끝낸다
template <class T>
T must(Result<T> r) {
    if (!r) {
        std::fprintf(stderr, "error: %s\n", r.error().describe().c_str());
        std::exit(1);
    }
    if constexpr (!std::is_void_v<T>) {
        return std::move(*r);
    }
}
#define SAMPLE_CHECK(condition) ((condition) ? static_cast<void>(0) : ::sample::fail(#condition, __LINE__))

// 타일마다 글자 하나로 레이어를 그린다
template <class ToChar>
void print(const TileRegion& region, ToChar&& toChar) {
    for (i64 y = region.y; y < region.bottom(); ++y) {
        std::string line = "  ";
        for (i64 x = region.x; x < region.right(); ++x) {
            line += toChar(TileCoord{static_cast<i32>(x), static_cast<i32>(y)});
        }
        std::printf("%s\n", line.c_str());
    }
}
} // namespace sample
