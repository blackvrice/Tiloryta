#pragma once
// 청크 저장소. docs/CHUNK_SYSTEM.md
//
// - 청크는 값을 처음 쓸 때 만들어진다. 비어 있는 값을 쓰거나 읽는 것은 청크를 만들지 않는다.
// - 청크 하나 = 연속 배열 (행 우선) + 희소 Override 표. 청크의 주소는 지워질 때까지 바뀌지 않는다.
// - 순회 순서는 언제나 (y, x) 오름차순이다 (결정론).
// - 유한 맵은 청크 표를 바로 찾고, 무한 맵은 해시로 찾는다. 좌표 범위만큼 메모리를 잡지 않는다.
// - 스레드 안전: 읽기만 하면 여러 스레드에서 써도 된다. 쓰기는 한 스레드만.

#include <bit>
#include <memory>
#include <span>
#include <unordered_map>

#include <tiloryta/tile/Tile.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

// 청크 좌표를 한 값으로 묶은 식별자 (파일 이름 · 외부 표의 키)
struct ChunkId {
    u64 value = 0;
    [[nodiscard]] static constexpr ChunkId of(ChunkCoord c) noexcept {
        return {(u64{static_cast<u32>(c.y)} << 32) | static_cast<u32>(c.x)};
    }
    [[nodiscard]] constexpr ChunkCoord coord() const noexcept {
        return {static_cast<i32>(static_cast<u32>(value)), static_cast<i32>(static_cast<u32>(value >> 32))};
    }
    friend constexpr auto operator<=>(const ChunkId&, const ChunkId&) noexcept = default;
};

enum class ChunkState : u8 {
    Missing = 0, // 만들어지지 않음 (모든 셀이 비어 있는 것으로 읽힌다)
    Clean = 1,
    Dirty = 2, // 마지막 clearDirty 뒤에 바뀜
};

// 최소 · 최대 (둘 다 포함)
struct ChunkBounds {
    ChunkCoord min{};
    ChunkCoord max{};
    friend constexpr bool operator==(const ChunkBounds&, const ChunkBounds&) noexcept = default;
};

struct ChunkStatistics {
    usize chunkCount = 0;
    usize emptyChunkCount = 0;
    usize dirtyChunkCount = 0;
    u64 nonEmptyCells = 0;
    u64 overrideCount = 0;
    usize memoryBytes = 0;
    friend bool operator==(const ChunkStatistics&, const ChunkStatistics&) = default;
};

template <class T>
class BasicChunkStorage;

// T{} 가 "비어 있음" 이다
template <class T>
class BasicChunk {
public:
    [[nodiscard]] ChunkCoord coord() const noexcept { return m_coord; }
    [[nodiscard]] ChunkId id() const noexcept { return ChunkId::of(m_coord); }
    [[nodiscard]] u32 size() const noexcept { return m_size; }
    [[nodiscard]] TileCoord origin() const noexcept { return chunkToTile(m_coord, m_size); }
    [[nodiscard]] TileRegion region() const noexcept {
        const TileCoord o = origin();
        return {o.x, o.y, m_size, m_size};
    }
    // 행 우선, size × size 개
    [[nodiscard]] std::span<const T> cells() const noexcept { return m_cells; }
    [[nodiscard]] const T& at(LocalCoord l) const noexcept { return m_cells[index(l)]; }
    [[nodiscard]] u32 nonEmptyCount() const noexcept { return m_nonEmpty; }
    [[nodiscard]] bool empty() const noexcept { return m_nonEmpty == 0 && m_overrides.empty(); }

    // 바뀔 때마다 커지고, 지웠다 다시 만들어도 되돌아가지 않는다. 캐시가 이 값을 비교한다
    [[nodiscard]] u64 version() const noexcept { return m_version; }
    [[nodiscard]] ChunkState state() const noexcept { return m_dirtyRegion.empty() ? ChunkState::Clean : ChunkState::Dirty; }
    // 마지막 clearDirty 뒤에 바뀐 셀을 모두 담는 사각형 (맵 좌표)
    [[nodiscard]] TileRegion dirtyRegion() const noexcept { return m_dirtyRegion; }

    struct OverrideEntry {
        u16 index = 0; // 행 우선 셀 번호
        TileOverride value{};
        friend bool operator==(const OverrideEntry&, const OverrideEntry&) = default;
    };
    [[nodiscard]] std::span<const OverrideEntry> overrides() const noexcept { return m_overrides; } // index 순
    [[nodiscard]] const TileOverride* findOverride(LocalCoord l) const noexcept {
        if (m_overrides.empty()) {
            return nullptr;
        }
        const auto it = lower(m_overrides, index(l));
        return it != m_overrides.end() && it->index == index(l) ? &it->value : nullptr;
    }
    [[nodiscard]] u32 index(LocalCoord l) const noexcept { return u32{l.y} * m_size + l.x; }
    [[nodiscard]] usize memoryBytes() const noexcept {
        usize n = sizeof(*this) + m_cells.capacity() * sizeof(T) + m_overrides.capacity() * sizeof(OverrideEntry);
        for (const OverrideEntry& e : m_overrides) {
            n += e.value.properties.memoryBytes();
        }
        return n;
    }

private:
    friend class BasicChunkStorage<T>;
    static auto lower(auto& v, u32 i) {
        return std::lower_bound(v.begin(), v.end(), i, [](const OverrideEntry& e, u32 k) { return e.index < k; });
    }
    ChunkCoord m_coord{};
    u32 m_size = 0;
    u32 m_nonEmpty = 0;
    u64 m_version = 0;
    TileRegion m_dirtyRegion{};
    std::vector<T> m_cells;
    std::vector<OverrideEntry> m_overrides;
};

template <class T>
class BasicChunkStorage {
public:
    using Chunk = BasicChunk<T>;

    // chunkSize 는 isValidChunkSize 여야 한다 (Tilemap 이 확인한다). bounds 가 없으면 무한
    explicit BasicChunkStorage(u32 chunkSize = kDefaultChunkSize, std::optional<TileRegion> bounds = {})
        : m_size(chunkSize), m_shift(static_cast<u32>(std::countr_zero(chunkSize))), m_bounds(bounds) {
        buildDense();
    }
    BasicChunkStorage(const BasicChunkStorage& o) : m_size(o.m_size), m_shift(o.m_shift), m_bounds(o.m_bounds), m_revision(o.m_revision) {
        buildDense();
        m_order.reserve(o.m_order.size());
        for (const Chunk* c : o.m_order) {
            insert(std::make_unique<Chunk>(*c));
        }
    }
    BasicChunkStorage(BasicChunkStorage&&) noexcept = default;
    BasicChunkStorage& operator=(const BasicChunkStorage& o) {
        if (this != &o) {
            BasicChunkStorage copy(o);
            *this = std::move(copy);
        }
        return *this;
    }
    BasicChunkStorage& operator=(BasicChunkStorage&&) noexcept = default;
    ~BasicChunkStorage() = default;

    [[nodiscard]] u32 chunkSize() const noexcept { return m_size; }
    [[nodiscard]] const std::optional<TileRegion>& bounds() const noexcept { return m_bounds; }
    [[nodiscard]] bool contains(TileCoord c) const noexcept { return m_bounds ? m_bounds->contains(c) : isSupported(c); }
    [[nodiscard]] ChunkCoord chunkOf(TileCoord c) const noexcept { return {c.x >> m_shift, c.y >> m_shift}; } // 산술 시프트 = 내림
    [[nodiscard]] LocalCoord localOf(TileCoord c) const noexcept {
        return {static_cast<u16>(static_cast<u32>(c.x) & (m_size - 1)), static_cast<u16>(static_cast<u32>(c.y) & (m_size - 1))};
    }

    [[nodiscard]] const Chunk* find(ChunkCoord c) const noexcept {
        if (!m_dense.empty()) {
            const i64 dx = i64{c.x} - m_denseOrigin.x;
            const i64 dy = i64{c.y} - m_denseOrigin.y;
            return dx >= 0 && dy >= 0 && dx < m_denseWidth && dy < m_denseHeight ? m_dense[static_cast<usize>(dy * m_denseWidth + dx)] : nullptr;
        }
        const auto it = m_owned.find(c);
        return it == m_owned.end() ? nullptr : it->second.get();
    }
    [[nodiscard]] ChunkState state(ChunkCoord c) const noexcept {
        const Chunk* k = find(c);
        return k == nullptr ? ChunkState::Missing : k->state();
    }
    // 범위 밖 · 만들어지지 않은 청크는 T{}
    [[nodiscard]] T get(TileCoord c) const noexcept {
        const Chunk* k = find(chunkOf(c));
        return k == nullptr ? T{} : k->at(localOf(c));
    }

    // 범위 밖이면 false. 같은 값이면 아무것도 바꾸지 않는다
    bool set(TileCoord c, const T& value) {
        if (!contains(c)) {
            return false;
        }
        const ChunkCoord cc = chunkOf(c);
        Chunk* k = findMutable(cc);
        if (k == nullptr) {
            if (value == T{}) {
                return true;
            }
            k = &create(cc);
        }
        const LocalCoord l = localOf(c);
        writeCell(*k, k->index(l), value) ? touch(*k, {c.x, c.y, 1, 1}) : void();
        return true;
    }
    // 영역을 한 값으로 채운다 (범위로 자른다). 바뀐 셀 수를 돌려준다
    u64 fill(const TileRegion& region, const T& value) {
        return writeRows(region, value == T{}, [&](Chunk& k, u32 at, TileCoord, u32 n) {
            u32 changed = 0;
            for (u32 i = 0; i < n; ++i) {
                changed += writeCell(k, at + i, value) ? 1u : 0u;
            }
            return changed;
        });
    }
    // values: 행 우선, region 크기. 범위 밖 셀은 건너뛴다. 바뀐 셀 수를 돌려준다
    u64 write(const TileRegion& region, std::span<const T> values) {
        if (values.size() < region.cellCount()) {
            return 0;
        }
        const auto source = [&](TileCoord c) {
            return static_cast<usize>(i64{c.y} - region.y) * region.width + static_cast<usize>(i64{c.x} - region.x);
        };
        return writeRows(region, false, [&](Chunk& k, u32 at, TileCoord c, u32 n) {
            u32 changed = 0;
            const T* s = values.data() + source(c);
            for (u32 i = 0; i < n; ++i) {
                changed += writeCell(k, at + i, s[i]) ? 1u : 0u;
            }
            return changed;
        });
    }
    // out: 행 우선, region 크기 이상. 없는 셀은 T{}
    bool read(const TileRegion& region, std::span<T> out) const noexcept {
        if (out.size() < region.cellCount()) {
            return false;
        }
        for (i64 y = region.y; y < region.bottom(); ++y) {
            T* row = out.data() + static_cast<usize>(y - region.y) * region.width;
            for (i64 x = region.x; x < region.right();) {
                const TileCoord c{static_cast<i32>(x), static_cast<i32>(y)};
                const LocalCoord l = localOf(c);
                const u32 n = static_cast<u32>(std::min<i64>(m_size - l.x, region.right() - x));
                const Chunk* k = find(chunkOf(c));
                T* to = row + (x - region.x);
                if (k == nullptr) {
                    std::fill_n(to, n, T{});
                } else {
                    std::copy_n(k->m_cells.data() + k->index(l), n, to);
                }
                x += n;
            }
        }
        return true;
    }

    // 비어 있는 value 는 지우기와 같다. 범위 밖이면 false
    bool setOverride(TileCoord c, const TileOverride& value) {
        if (!contains(c)) {
            return false;
        }
        Chunk* k = findMutable(chunkOf(c));
        if (k == nullptr) {
            if (value.empty()) {
                return true;
            }
            k = &create(chunkOf(c));
        }
        const u32 i = k->index(localOf(c));
        const auto it = Chunk::lower(k->m_overrides, i);
        const bool exists = it != k->m_overrides.end() && it->index == i;
        if (value.empty() ? !exists : exists && it->value == value) {
            return true;
        }
        if (value.empty()) {
            k->m_overrides.erase(it);
        } else if (exists) {
            it->value = value;
        } else {
            k->m_overrides.insert(it, {static_cast<u16>(i), value});
        }
        touch(*k, {c.x, c.y, 1, 1});
        return true;
    }
    [[nodiscard]] const TileOverride* findOverride(TileCoord c) const noexcept {
        const Chunk* k = find(chunkOf(c));
        return k == nullptr ? nullptr : k->findOverride(localOf(c));
    }

    // 청크를 통째로 넣는다 (불러오기). cells 는 size² 개여야 한다. 범위 밖 셀에 값이 있으면 false. Clean 상태로 들어간다
    bool insertChunk(ChunkCoord coord, std::vector<T> cells, std::vector<typename Chunk::OverrideEntry> overrides) {
        if (cells.size() != usize{m_size} * m_size || !isSupported(chunkToTile(coord, m_size))) {
            return false;
        }
        auto k = std::make_unique<Chunk>();
        k->m_coord = coord;
        k->m_size = m_size;
        k->m_cells = std::move(cells);
        k->m_overrides = std::move(overrides);
        k->m_version = ++m_revision;
        const TileCoord o = k->origin();
        const auto inside = [&](u32 i) { return contains({o.x + static_cast<i32>(i % m_size), o.y + static_cast<i32>(i / m_size)}); };
        for (u32 i = 0; i < k->m_cells.size(); ++i) {
            if (!(k->m_cells[i] == T{})) {
                if (!inside(i)) {
                    return false;
                }
                ++k->m_nonEmpty;
            }
        }
        for (usize i = 0; i < k->m_overrides.size(); ++i) {
            const u32 at = k->m_overrides[i].index;
            if (at >= k->m_cells.size() || !inside(at) || k->m_overrides[i].value.empty() || (i > 0 && k->m_overrides[i - 1].index >= at)) {
                return false;
            }
        }
        if (m_bounds && k->region().intersected(*m_bounds).empty()) {
            return false;
        }
        eraseChunk(coord);
        insert(std::move(k));
        return true;
    }
    bool eraseChunk(ChunkCoord c) {
        const auto it = m_owned.find(c);
        if (it == m_owned.end()) {
            return false;
        }
        m_order.erase(orderAt(c));
        if (!m_dense.empty()) {
            m_dense[denseIndex(c)] = nullptr;
        }
        m_owned.erase(it);
        ++m_revision;
        return true;
    }
    void clear() {
        m_order.clear();
        m_owned.clear();
        std::fill(m_dense.begin(), m_dense.end(), nullptr);
        ++m_revision;
    }
    // 비어 있는 청크를 지우고 그 좌표를 돌려준다 (파일로 저장했다면 그 파일도 지워야 한다)
    std::vector<ChunkCoord> trimEmpty() {
        std::vector<ChunkCoord> removed;
        for (const Chunk* k : m_order) {
            if (k->empty()) {
                removed.push_back(k->coord());
            }
        }
        for (const ChunkCoord c : removed) {
            m_owned.erase(c);
            if (!m_dense.empty()) {
                m_dense[denseIndex(c)] = nullptr;
            }
        }
        if (!removed.empty()) {
            rebuildOrder();
            ++m_revision;
        }
        return removed;
    }
    // 범위를 바꾼다. 새 범위 밖의 셀은 사라진다
    void setBounds(std::optional<TileRegion> bounds) {
        m_bounds = bounds;
        for (Chunk* k : m_order) {
            const TileRegion r = k->region();
            const TileRegion keep = bounds ? r.intersected(*bounds) : r;
            if (keep == r) {
                continue;
            }
            const TileCoord o = k->origin();
            u32 changed = 0;
            const auto outside = [&](u32 i) { return !keep.contains(i64{o.x} + i % m_size, i64{o.y} + i / m_size); };
            for (u32 i = 0; i < k->m_cells.size(); ++i) {
                if (outside(i)) {
                    changed += writeCell(*k, i, T{}) ? 1u : 0u;
                }
            }
            changed += static_cast<u32>(std::erase_if(k->m_overrides, [&](const auto& e) { return outside(e.index); }));
            if (changed != 0) {
                touch(*k, r);
            }
        }
        // 새 범위와 겹치지 않는 청크는 찾기 표에 자리가 없으므로 지운다
        std::vector<ChunkCoord> gone;
        for (const Chunk* k : m_order) {
            if (bounds && k->region().intersected(*bounds).empty()) {
                gone.push_back(k->coord());
            }
        }
        for (const ChunkCoord c : gone) {
            m_owned.erase(c);
        }
        rebuildOrder();
        buildDense();
        for (Chunk* k : m_order) {
            if (!m_dense.empty()) {
                m_dense[denseIndex(k->coord())] = k;
            }
        }
        ++m_revision;
    }

    // fn(const Chunk&), (y, x) 순. 순회 중에 청크를 만들거나 지우면 안 된다
    template <class F>
    void forEachChunk(F&& fn) const {
        for (const Chunk* k : m_order) {
            fn(*k);
        }
    }
    // region 과 겹치는 만들어진 청크만
    template <class F>
    void forEachChunkIn(const TileRegion& region, F&& fn) const {
        if (region.empty()) {
            return;
        }
        const ChunkCoord lo = chunkOf({region.x, region.y});
        const ChunkCoord hi = chunkOf({static_cast<i32>(region.right() - 1), static_cast<i32>(region.bottom() - 1)});
        const u64 span = (static_cast<u64>(i64{hi.x} - lo.x) + 1) * (static_cast<u64>(i64{hi.y} - lo.y) + 1);
        if (span > m_order.size()) { // 영역이 만들어진 청크보다 넓으면 청크 쪽을 훑는다
            for (auto it = orderAt({lo.x, lo.y}); it != m_order.end() && (*it)->coord().y <= hi.y; ++it) {
                if (const i32 x = (*it)->coord().x; x >= lo.x && x <= hi.x) {
                    fn(static_cast<const Chunk&>(**it));
                }
            }
            return;
        }
        for (i32 y = lo.y; y <= hi.y; ++y) {
            for (i32 x = lo.x; x <= hi.x; ++x) {
                if (const Chunk* k = find({x, y})) {
                    fn(*k);
                }
            }
        }
    }
    // fn(TileCoord, const T&): region 안의 비어 있지 않은 셀. 청크 순, 청크 안에서는 행 우선
    template <class F>
    void forEachCell(const TileRegion& region, F&& fn) const {
        forEachChunkIn(region, [&](const Chunk& k) {
            if (k.nonEmptyCount() == 0) {
                return;
            }
            const TileRegion r = k.region().intersected(region);
            const TileCoord o = k.origin();
            for (i64 y = r.y; y < r.bottom(); ++y) {
                const T* row = k.m_cells.data() + static_cast<usize>(y - o.y) * m_size;
                for (i64 x = r.x; x < r.right(); ++x) {
                    if (const T& v = row[x - o.x]; !(v == T{})) {
                        fn(TileCoord{static_cast<i32>(x), static_cast<i32>(y)}, v);
                    }
                }
            }
        });
    }

    [[nodiscard]] usize chunkCount() const noexcept { return m_order.size(); }
    // 어느 청크든 바뀌면 커진다
    [[nodiscard]] u64 revision() const noexcept { return m_revision; }
    // 만들어진 청크의 범위. 없으면 nullopt
    [[nodiscard]] std::optional<ChunkBounds> chunkBounds() const noexcept {
        if (m_order.empty()) {
            return std::nullopt;
        }
        ChunkBounds b{m_order.front()->coord(), m_order.front()->coord()};
        for (const Chunk* k : m_order) {
            b.min = {std::min(b.min.x, k->coord().x), std::min(b.min.y, k->coord().y)};
            b.max = {std::max(b.max.x, k->coord().x), std::max(b.max.y, k->coord().y)};
        }
        return b;
    }
    // 비어 있지 않은 셀을 모두 담는 가장 작은 영역
    [[nodiscard]] TileRegion usedRegion() const noexcept {
        TileRegion r;
        for (const Chunk* k : m_order) {
            if (k->nonEmptyCount() == 0 || r.contains(k->region())) {
                continue;
            }
            const TileCoord o = k->origin();
            for (u32 i = 0; i < k->m_cells.size(); ++i) {
                if (!(k->m_cells[i] == T{})) {
                    r = r.united({o.x + static_cast<i32>(i % m_size), o.y + static_cast<i32>(i / m_size), 1, 1});
                }
            }
        }
        return r;
    }
    [[nodiscard]] TileRegion dirtyRegion() const noexcept {
        TileRegion r;
        for (const Chunk* k : m_order) {
            r = r.united(k->dirtyRegion());
        }
        return r;
    }
    void clearDirty() noexcept {
        for (Chunk* k : m_order) {
            k->m_dirtyRegion = {};
        }
    }
    bool clearDirty(ChunkCoord c) noexcept {
        Chunk* k = findMutable(c);
        if (k != nullptr) {
            k->m_dirtyRegion = {};
        }
        return k != nullptr;
    }
    [[nodiscard]] ChunkStatistics statistics() const noexcept {
        ChunkStatistics s;
        s.chunkCount = m_order.size();
        // 해시 노드는 (키 · 포인터 · 다음 노드) 로 어림한다
        s.memoryBytes = sizeof(*this) + m_order.capacity() * sizeof(Chunk*) + m_dense.capacity() * sizeof(Chunk*) +
                        m_owned.bucket_count() * sizeof(void*) + m_owned.size() * (sizeof(ChunkCoord) + 3 * sizeof(void*));
        for (const Chunk* k : m_order) {
            s.emptyChunkCount += k->empty() ? 1u : 0u;
            s.dirtyChunkCount += k->state() == ChunkState::Dirty ? 1u : 0u;
            s.nonEmptyCells += k->nonEmptyCount();
            s.overrideCount += k->overrides().size();
            s.memoryBytes += k->memoryBytes();
        }
        return s;
    }
    // 셀과 Override 가 같은가 (버전 · Dirty · 비어 있는 청크의 유무는 보지 않는다)
    [[nodiscard]] bool sameContent(const BasicChunkStorage& o) const noexcept {
        if (m_size != o.m_size || m_bounds != o.m_bounds) {
            return false;
        }
        const auto covered = [](const BasicChunkStorage& a, const BasicChunkStorage& b) {
            for (const Chunk* k : a.m_order) {
                if (k->empty()) {
                    continue;
                }
                const Chunk* other = b.find(k->coord());
                if (other == nullptr || other->m_cells != k->m_cells || other->m_overrides != k->m_overrides) {
                    return false;
                }
            }
            return true;
        };
        return covered(*this, o) && covered(o, *this);
    }

private:
    static constexpr u64 kMaxDense = u64{1} << 22; // 이보다 많은 청크 자리는 해시로 찾는다 (32 MiB)

    void buildDense() {
        m_dense.clear();
        m_dense.shrink_to_fit();
        if (!m_bounds || m_bounds->empty()) {
            return;
        }
        const ChunkCoord lo = chunkOf({m_bounds->x, m_bounds->y});
        const ChunkCoord hi = chunkOf({static_cast<i32>(m_bounds->right() - 1), static_cast<i32>(m_bounds->bottom() - 1)});
        const i64 w = i64{hi.x} - lo.x + 1;
        const i64 h = i64{hi.y} - lo.y + 1;
        if (static_cast<u64>(w) * static_cast<u64>(h) > kMaxDense) {
            return;
        }
        m_denseOrigin = lo;
        m_denseWidth = w;
        m_denseHeight = h;
        m_dense.assign(static_cast<usize>(w * h), nullptr);
    }
    [[nodiscard]] usize denseIndex(ChunkCoord c) const noexcept {
        return static_cast<usize>((i64{c.y} - m_denseOrigin.y) * m_denseWidth + (i64{c.x} - m_denseOrigin.x));
    }
    [[nodiscard]] Chunk* findMutable(ChunkCoord c) noexcept { return const_cast<Chunk*>(std::as_const(*this).find(c)); }
    [[nodiscard]] auto orderAt(ChunkCoord c) const {
        return std::lower_bound(m_order.begin(), m_order.end(), c, [](const Chunk* k, ChunkCoord v) { return k->coord() < v; });
    }
    void rebuildOrder() {
        m_order.clear();
        for (const auto& [coord, chunk] : m_owned) {
            m_order.push_back(chunk.get());
        }
        std::sort(m_order.begin(), m_order.end(), [](const Chunk* a, const Chunk* b) { return a->coord() < b->coord(); });
    }
    Chunk& insert(std::unique_ptr<Chunk> k) {
        Chunk* p = k.get();
        const ChunkCoord c = p->m_coord;
        if (m_order.size() == m_order.capacity()) {
            m_order.reserve(std::max<usize>(16, m_order.capacity() * 2)); // 아래 insert 가 실패하지 않게
        }
        m_owned.emplace(c, std::move(k));
        m_order.insert(orderAt(c), p);
        if (!m_dense.empty()) {
            m_dense[denseIndex(c)] = p;
        }
        return *p;
    }
    Chunk& create(ChunkCoord c) {
        auto k = std::make_unique<Chunk>();
        k->m_coord = c;
        k->m_size = m_size;
        k->m_cells.assign(usize{m_size} * m_size, T{});
        k->m_version = ++m_revision;
        return insert(std::move(k));
    }
    static bool writeCell(Chunk& k, u32 i, const T& value) noexcept {
        T& cell = k.m_cells[i];
        if (cell == value) {
            return false;
        }
        const bool was = !(cell == T{});
        const bool now = !(value == T{});
        k.m_nonEmpty = k.m_nonEmpty + (now ? 1u : 0u) - (was ? 1u : 0u);
        cell = value;
        return true;
    }
    void touch(Chunk& k, const TileRegion& changed) noexcept {
        k.m_version = ++m_revision;
        k.m_dirtyRegion = k.m_dirtyRegion.united(changed);
    }
    // 영역을 청크마다의 행 조각으로 나눠 fn(chunk, 첫 셀 번호, 첫 좌표, 개수) → 바뀐 수. skipMissing 이면 없는 청크를 만들지 않는다
    template <class F>
    u64 writeRows(const TileRegion& region, bool skipMissing, F&& fn) {
        const TileRegion all = TileRegion::fromBounds(-i64{kMaxTileCoord}, -i64{kMaxTileCoord}, i64{kMaxTileCoord} + 1, i64{kMaxTileCoord} + 1);
        const TileRegion r = region.intersected(m_bounds.value_or(all));
        if (r.empty()) {
            return 0;
        }
        u64 total = 0;
        const auto writeChunk = [&](Chunk& k) {
            const TileRegion part = k.region().intersected(r);
            u64 changed = 0;
            for (i64 y = part.y; y < part.bottom(); ++y) {
                const TileCoord c{part.x, static_cast<i32>(y)};
                changed += fn(k, k.index(localOf(c)), c, part.width);
            }
            if (changed != 0) {
                touch(k, part);
                total += changed;
            }
        };
        if (skipMissing) {
            std::vector<ChunkCoord> hit;
            forEachChunkIn(r, [&](const Chunk& k) { hit.push_back(k.coord()); });
            for (const ChunkCoord c : hit) {
                writeChunk(*findMutable(c));
            }
            return total;
        }
        const ChunkCoord lo = chunkOf({r.x, r.y});
        const ChunkCoord hi = chunkOf({static_cast<i32>(r.right() - 1), static_cast<i32>(r.bottom() - 1)});
        for (i32 cy = lo.y; cy <= hi.y; ++cy) {
            for (i32 cx = lo.x; cx <= hi.x; ++cx) {
                Chunk* k = findMutable({cx, cy});
                const bool created = k == nullptr;
                if (created) {
                    k = &create({cx, cy});
                }
                writeChunk(*k);
                if (created && k->empty()) { // 빈 값만 썼다
                    eraseChunk({cx, cy});
                }
            }
        }
        return total;
    }

    u32 m_size;
    u32 m_shift;
    std::optional<TileRegion> m_bounds;
    std::unordered_map<ChunkCoord, std::unique_ptr<Chunk>> m_owned;
    std::vector<Chunk*> m_order; // (y, x) 순
    std::vector<Chunk*> m_dense; // 유한 맵의 찾기 표
    ChunkCoord m_denseOrigin{};
    i64 m_denseWidth = 0;
    i64 m_denseHeight = 0;
    u64 m_revision = 0;
};

using TileChunk = BasicChunk<TileInstance>;
using ChunkStorage = BasicChunkStorage<TileInstance>;
using PropertyChunk = BasicChunk<i32>;
using PropertyChunkStorage = BasicChunkStorage<i32>;

// 청크를 어디서 가져오고 어디에 저장하는가. 저장소와 분리되어 있어 나중에 비동기 구현으로 바꿀 수 있다 (0.1.0 은 동기식)
class ChunkSource {
public:
    ChunkSource() = default;
    ChunkSource(const ChunkSource&) = delete;
    ChunkSource& operator=(const ChunkSource&) = delete;
    virtual ~ChunkSource() = default;
    // 청크를 storage 에 넣는다 (insertChunk). 저장된 것이 없으면 false
    virtual Result<bool> load(ChunkCoord coord, ChunkStorage& storage) = 0;
    virtual Result<void> save(const TileChunk& chunk) = 0;
    // 저장된 것이 없어도 성공
    virtual Result<void> remove(ChunkCoord coord) = 0;
};

// 청크를 불러오고 내보내는 정책. storage · source 는 이 객체보다 오래 살아야 한다
class ChunkManager {
public:
    ChunkManager(ChunkStorage& storage, ChunkSource& source) noexcept : m_storage(storage), m_source(source) {}

    // 없으면 불러온다. 저장된 것도 없으면 nullptr
    Result<const TileChunk*> request(ChunkCoord c);
    // 영역의 청크를 모두 불러온다. 새로 불러온 수를 돌려준다
    Result<usize> requestRegion(const TileRegion& region);
    // Dirty 청크를 저장하고 Clean 으로 만든다. 비어 있는 청크는 지우고 저장된 것도 지운다. 처리한 청크 수를 돌려준다
    Result<usize> flush();
    // 바뀌었으면 저장한 뒤 메모리에서 내린다. 저장에 실패하면 내리지 않는다
    Result<void> unload(ChunkCoord c);
    // region 과 겹치지 않는 청크를 모두 내린다. 내린 수를 돌려준다
    Result<usize> unloadOutside(const TileRegion& region);

private:
    ChunkStorage& m_storage;
    ChunkSource& m_source;
};

} // namespace tiloryta
