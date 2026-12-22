#pragma once
// 사각형 영역에 붙은 비트맵. 타일 단위와 세부 셀 단위에 모두 쓴다

#include <bit>
#include <span>

#include <tiloryta/coordinate/Coordinate.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

using GridRegion = TileRegion; // 셀 단위의 영역

// 영역에 붙은 비트맵
class BitGrid {
public:
    BitGrid() = default;
    explicit BitGrid(const GridRegion& region) : m_region(region), m_stride((usize{region.width} + 63) / 64), m_words(m_stride * region.height) {}
    [[nodiscard]] const GridRegion& region() const noexcept { return m_region; }
    // 영역 밖은 false
    [[nodiscard]] bool test(GridCoord c) const noexcept {
        if (!m_region.contains(c.x, c.y)) {
            return false;
        }
        const u32 x = static_cast<u32>(c.x - m_region.x);
        return (m_words[word(x, c.y)] >> (x & 63) & 1u) != 0;
    }
    [[nodiscard]] bool test(TileCoord c) const noexcept { return test(GridCoord{c.x, c.y}); }
    void set(TileCoord c, bool value) noexcept { set(GridCoord{c.x, c.y}, value); }
    void set(GridCoord c, bool value) noexcept {
        if (m_region.contains(c.x, c.y)) {
            const u32 x = static_cast<u32>(c.x - m_region.x);
            u64& w = m_words[word(x, c.y)];
            const u64 bit = u64{1} << (x & 63);
            w = value ? w | bit : w & ~bit;
        }
    }
    [[nodiscard]] u64 count() const noexcept {
        u64 n = 0;
        for (const u64 w : m_words) {
            n += static_cast<u64>(std::popcount(w));
        }
        return n;
    }
    // 행마다 (width + 63) / 64 개. 낮은 비트가 왼쪽
    [[nodiscard]] std::span<const u64> words() const noexcept { return m_words; }
    friend bool operator==(const BitGrid&, const BitGrid&) = default;

private:
    [[nodiscard]] usize word(u32 x, i32 y) const noexcept { return static_cast<usize>(y - m_region.y) * m_stride + x / 64; }
    GridRegion m_region{};
    usize m_stride = 0;
    std::vector<u64> m_words;
};

} // namespace tiloryta
