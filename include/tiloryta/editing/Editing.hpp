#pragma once
// 맵 편집 (UI 없음). docs/MAP_EDITING.md
//
//   MapEditTransaction tx(map, "언덕");       // 쓰면 맵이 바로 바뀐다 (미리 보기가 된다)
//   tx.fillRect(layer, region, tile);
//   auto command = tx.commit();               // 실패한 작업이 하나라도 있으면 모두 되돌리고 그 오류를 준다
//   if (command) history.push(std::move(*command));
//
// - 명령은 바뀐 셀의 앞 · 뒤 값만 가진다 (셀마다 18바이트). 맵 전체를 복사하지 않는다.
// - 다루는 것: 타일 · 타일 Override · 속성 값. 레이어 구조 · 객체 · 맵 크기의 변경은 기록하지 않는다 (docs/LIMITATIONS.md).
// - 트랜잭션이 열려 있는 동안 같은 레이어를 다른 길로 고치면 안 된다.

#include <deque>

#include <tiloryta/autotile/AutoTile.hpp>
#include <tiloryta/coordinate/BitGrid.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

// 고른 타일의 집합
class TileSelection {
public:
    TileSelection() = default;
    explicit TileSelection(const TileRegion& region) { add(region); }
    void add(const TileRegion& region);
    void add(TileCoord c) { add(TileRegion{c.x, c.y, 1, 1}); }
    void remove(const TileRegion& region) noexcept;
    void clear() noexcept { m_bits = {}; }
    // 겹치는 부분만 남긴다
    void intersect(const TileSelection& other) noexcept;
    [[nodiscard]] bool contains(TileCoord c) const noexcept { return m_bits.test(c); }
    [[nodiscard]] u64 count() const noexcept { return m_bits.count(); }
    [[nodiscard]] bool empty() const noexcept { return count() == 0; }
    [[nodiscard]] TileRegion bounds() const noexcept; // 고른 타일을 모두 담는 가장 작은 영역
    // fn(TileCoord), 행 우선
    template <class F>
    void forEach(F&& fn) const {
        const TileRegion& r = m_bits.region();
        for (i64 y = r.y; y < r.bottom(); ++y) {
            for (i64 x = r.x; x < r.right(); ++x) {
                if (const TileCoord c{static_cast<i32>(x), static_cast<i32>(y)}; m_bits.test(c)) {
                    fn(c);
                }
            }
        }
    }

private:
    BitGrid m_bits;
};

// 복사한 타일 조각. 돌리고 뒤집어 붙일 수 있다
class TileStamp {
public:
    // 고른 셀만 담는다. 맵 밖의 셀은 뺀다
    [[nodiscard]] static Result<TileStamp> copy(const Tilemap& map, LayerId layer, const TileSelection& selection);
    // 행 우선. 빈 타일도 붙일 때 덮으려면 paste 의 옵션을 쓴다
    [[nodiscard]] static Result<TileStamp> fromTiles(SizeU size, std::span<const TileInstance> tiles, GridType grid = GridType::Orthogonal);

    [[nodiscard]] SizeU size() const noexcept { return m_size; }
    [[nodiscard]] GridType grid() const noexcept { return m_grid; }
    [[nodiscard]] bool has(u32 x, u32 y) const noexcept { return x < m_size.width && y < m_size.height && m_used[index(x, y)] != 0; }
    [[nodiscard]] TileInstance at(u32 x, u32 y) const noexcept { return has(x, y) ? m_tiles[index(x, y)] : TileInstance{}; }
    [[nodiscard]] const TileOverride* overrideAt(u32 x, u32 y) const noexcept;

    // 화면에서 시계 방향 90도 × quarterTurns. Orthogonal 은 그림의 변환도 함께 돌린다.
    // Isometric 은 칸의 자리만 바꾼다 (마름모 그림은 90도 돌릴 수 없다). Hexagonal 은 Unsupported
    [[nodiscard]] Result<TileStamp> rotated(u32 quarterTurns = 1) const;
    [[nodiscard]] Result<TileStamp> flippedX() const; // 좌우
    [[nodiscard]] Result<TileStamp> flippedY() const; // 상하

private:
    friend class MapEditTransaction;
    struct OverrideEntry {
        usize index = 0;
        TileOverride value{};
    };
    [[nodiscard]] usize index(u32 x, u32 y) const noexcept { return usize{y} * m_size.width + x; }
    template <class Map, class Turn>
    [[nodiscard]] Result<TileStamp> mapped(SizeU size, Map&& to, Turn&& turn) const;
    SizeU m_size{};
    GridType m_grid = GridType::Orthogonal;
    std::optional<TileCoord> m_origin; // Hexagonal: 밀리는 줄의 홀짝을 맞추는 데 쓴다
    HexOrientation m_hex = HexOrientation::PointyTop;
    std::vector<TileInstance> m_tiles;
    std::vector<u8> m_used;
    std::vector<OverrideEntry> m_overrides; // index 순
};

enum class BrushShape : u8 { Square = 0, Circle = 1 };
struct TileBrush {
    BrushShape shape = BrushShape::Square;
    u32 size = 1; // 지름 (타일). 짝수면 오른쪽 · 아래로 한 칸 더 간다
    TilePalette palette;
    u64 seed = 0;
    [[nodiscard]] static TileBrush single(const TileInstance& tile, u32 size = 1, BrushShape shape = BrushShape::Square);
    [[nodiscard]] bool covers(i32 dx, i32 dy) const noexcept; // 가운데에서 잰 칸
};

struct FloodFillOptions {
    std::optional<TileRegion> region; // 이 안에서만. 무한 맵은 region 이나 maxCells 가 있어야 한다
    u64 maxCells = 0;                 // 넘으면 OutOfRange 이고 아무것도 바꾸지 않는다. 0 = 제한 없음
};
struct PasteOptions {
    bool overwriteWithEmpty = false; // 조각의 빈 셀도 쓴다
};

// 한 번의 편집. MapEditTransaction 이 만든다
class MapEditCommand {
public:
    [[nodiscard]] const std::string& label() const noexcept { return m_label; }
    [[nodiscard]] bool empty() const noexcept { return m_tiles.empty() && m_values.empty() && m_overrides.empty(); }
    [[nodiscard]] u64 changedCells() const noexcept;
    [[nodiscard]] TileRegion changedRegion(LayerId layer) const noexcept; // 청크 단위로 어림한 영역이 아니라 정확한 영역
    [[nodiscard]] usize memoryBytes() const noexcept;
    // 지금 값이 기록과 다르거나 레이어가 없거나 잠겨 있으면 아무것도 바꾸지 않고 실패한다
    Result<void> undo(Tilemap& map) const { return apply(map, true); }
    Result<void> redo(Tilemap& map) const { return apply(map, false); }

private:
    friend class MapEditTransaction;
    template <class T>
    struct Delta {
        LayerId layer{};
        ChunkCoord chunk{};
        std::vector<u16> cells; // 행 우선 셀 번호
        std::vector<T> before;
        std::vector<T> after;
    };
    struct OverrideDelta {
        LayerId layer{};
        TileCoord coord{};
        TileOverride before{};
        TileOverride after{};
    };
    Result<void> apply(Tilemap& map, bool undo) const;
    std::string m_label;
    u32 m_chunkSize = kDefaultChunkSize;
    std::vector<Delta<TileInstance>> m_tiles;
    std::vector<Delta<i32>> m_values;
    std::vector<OverrideDelta> m_overrides;
};

class MapEditTransaction {
public:
    explicit MapEditTransaction(Tilemap& map, std::string label = {}) : m_map(&map), m_label(std::move(label)) {}
    ~MapEditTransaction() { rollback(); } // commit 하지 않으면 되돌린다
    MapEditTransaction(const MapEditTransaction&) = delete;
    MapEditTransaction& operator=(const MapEditTransaction&) = delete;

    [[nodiscard]] const Tilemap& map() const noexcept { return *m_map; }
    // 처음 실패한 작업의 오류. 실패한 뒤의 작업은 모두 같은 오류를 돌려준다
    [[nodiscard]] const std::optional<Error>& failure() const noexcept { return m_failure; }

    // --- 셀 --- (영역 · 원 · 선은 맵 범위로 자른다. 한 칸짜리 쓰기는 맵 밖이면 실패한다)
    Result<void> setTile(LayerId layer, TileCoord c, const TileInstance& tile);
    Result<void> setOverride(LayerId layer, TileCoord c, const TileOverride& value);
    Result<void> setValue(LayerId layer, TileCoord c, i32 value);
    Result<u64> fillValues(LayerId layer, const TileRegion& region, i32 value);

    // --- 도구 --- (바뀐 셀 수를 돌려준다)
    Result<u64> erase(LayerId layer, const TileRegion& region);       // Override 도 지운다
    Result<u64> erase(LayerId layer, const TileSelection& selection);
    Result<u64> fillRect(LayerId layer, const TileRegion& region, const TileInstance& tile);
    Result<u64> fillSelection(LayerId layer, const TileSelection& selection, const TileInstance& tile);
    // Orthogonal · Isometric: 중심 거리 ≤ radius. Hexagonal: Hex 거리
    Result<u64> fillCircle(LayerId layer, TileCoord center, f64 radius, const TileInstance& tile);
    Result<u64> drawLine(LayerId layer, TileCoord from, TileCoord to, const TileInstance& tile);
    Result<u64> paint(LayerId layer, TileCoord at, const TileBrush& brush);
    Result<u64> stroke(LayerId layer, TileCoord from, TileCoord to, const TileBrush& brush); // 연필 끌기
    // 변으로 이어진 같은 id 의 셀 (빈 셀에서 시작하면 빈 셀)
    Result<u64> floodFill(LayerId layer, TileCoord start, const TileInstance& tile, const FloodFillOptions& options = {});
    // id 만 바꾸고 변환 · 높이 · 상태는 남긴다. region 이 없으면 레이어 전체
    Result<u64> replaceTile(LayerId layer, TileId from, TileId to, std::optional<TileRegion> region = {});
    Result<TileStamp> cut(LayerId layer, const TileSelection& selection);
    // at: 조각의 왼쪽 위. 맵 밖으로 나가는 셀은 버린다. Hexagonal 은 밀리는 줄의 홀짝이 다르면 Unsupported
    Result<u64> paste(LayerId layer, TileCoord at, const TileStamp& stamp, const PasteOptions& options = {});
    // 이 트랜잭션이 바꾼 영역의 Auto-Tiling 을 다시 계산한다
    Result<u64> autoTile(LayerId layer, const AutoTileResolver& resolver);

    // 되돌리고 비운다 (다시 쓸 수 있다)
    void rollback() noexcept;
    // 실패한 작업이 있으면 되돌리고 그 오류를 돌려준다
    [[nodiscard]] Result<MapEditCommand> commit();

private:
    // 처음 쓰기 전의 청크
    template <class T>
    struct Snapshot {
        LayerId layer{};
        ChunkCoord chunk{};
        bool existed = false;
        std::vector<T> cells;
    };
    struct SnapshotKey {
        u32 layer = 0;
        ChunkCoord chunk{};
        bool operator==(const SnapshotKey&) const noexcept = default;
    };
    struct KeyHash {
        usize operator()(const SnapshotKey& k) const noexcept {
            return std::hash<ChunkCoord>{}(k.chunk) ^ (usize{k.layer} * usize{0x9E37'79B1u});
        }
    };
    struct OverrideSnapshot {
        LayerId layer{};
        TileCoord coord{};
        TileOverride before{};
    };
    template <class F>
    auto step(F&& body) -> decltype(body());
    void remember(LayerId layer, const TileRegion& region);
    void rememberOverride(LayerId layer, TileCoord c);
    Result<void> eraseOverride(LayerId layer, TileCoord c);
    [[nodiscard]] Result<const TileLayer*> tiles(LayerId layer) const;
    Result<u64> writeAll(LayerId layer, std::span<const TileWrite> writes); // 맵 밖은 버린다

    Tilemap* m_map;
    std::string m_label;
    std::optional<Error> m_failure;
    std::vector<Snapshot<TileInstance>> m_tiles;
    std::vector<Snapshot<i32>> m_values;
    std::vector<OverrideSnapshot> m_overrides;
    std::unordered_map<SnapshotKey, usize, KeyHash> m_known;
};

struct MapEditHistoryLimits {
    usize maxBytes = usize{64} << 20;
    usize maxCommands = 1000;
};

class MapEditHistory {
public:
    explicit MapEditHistory(MapEditHistoryLimits limits = {}) : m_limits(limits) {}
    // 다시 실행 목록을 비우고 더한다. 한도를 넘으면 오래된 것부터 버린다. 명령 하나가 한도보다 크면 기록을 모두 비우고 false.
    // 바뀐 셀이 없는 명령은 넣지 않는다
    bool push(MapEditCommand command);
    [[nodiscard]] bool canUndo() const noexcept { return m_position > 0; }
    [[nodiscard]] bool canRedo() const noexcept { return m_position < m_commands.size(); }
    // 할 것이 없으면 NotFound. 실패하면 맵과 기록이 그대로다
    Result<void> undo(Tilemap& map);
    Result<void> redo(Tilemap& map);
    [[nodiscard]] const MapEditCommand* nextUndo() const noexcept { return canUndo() ? &m_commands[m_position - 1] : nullptr; }
    [[nodiscard]] const MapEditCommand* nextRedo() const noexcept { return canRedo() ? &m_commands[m_position] : nullptr; }
    [[nodiscard]] usize size() const noexcept { return m_commands.size(); }
    [[nodiscard]] usize memoryBytes() const noexcept { return m_bytes; }
    [[nodiscard]] const MapEditHistoryLimits& limits() const noexcept { return m_limits; }
    void setLimits(MapEditHistoryLimits limits);
    void clear() noexcept;

private:
    void trim();
    MapEditHistoryLimits m_limits;
    std::deque<MapEditCommand> m_commands; // [0, m_position) 은 되돌릴 것, 나머지는 다시 할 것
    usize m_position = 0;
    usize m_bytes = 0;
};

} // namespace tiloryta
