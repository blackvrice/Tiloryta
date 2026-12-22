#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>

#include <tiloryta/serialization/Binary.hpp>

#include "core/Internal.hpp"

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {
namespace {

constexpr std::array<u8, 4> kMagic{'T', 'L', 'R', 'Y'};
constexpr usize kSectionEntrySize = 32;
constexpr usize kChunkEntrySize = 40;

enum class Section : u32 { Strings = 1, Map = 2, Tilesets = 3, Layers = 4, Objects = 5, ChunkIndex = 6, Data = 7, Body = 8 };

// 8바이트씩 섞는 해시. 손상을 알아내는 용도이고 암호학적이지 않다
u64 checksumOf(std::span<const u8> b, u64 h = 0x5449'4C4F'5259'5441ull) noexcept {
    h ^= b.size() * 0x9E37'79B9'7F4A'7C15ull;
    usize i = 0;
    for (; i + 8 <= b.size(); i += 8) {
        u64 w = 0;
        if constexpr (std::endian::native == std::endian::little) {
            std::memcpy(&w, b.data() + i, 8);
        } else {
            for (usize k = 0; k < 8; ++k) {
                w |= u64{b[i + k]} << (8 * k);
            }
        }
        h = std::rotl((h ^ w) * 0xBF58'476D'1CE4'E5B9ull, 29);
    }
    u64 w = 0;
    for (usize k = 0; i + k < b.size(); ++k) {
        w |= u64{b[i + k]} << (8 * k);
    }
    return detail::mix64(h ^ w);
}

// --- 쓰기 -------------------------------------------------------------------------------
class StringTable {
public:
    u32 index(std::string_view s) {
        const auto it = m_index.find(s);
        if (it != m_index.end()) {
            return it->second;
        }
        const u32 i = static_cast<u32>(m_index.size());
        m_index.emplace(std::string(s), i);
        m_order.emplace_back(s);
        return i;
    }
    [[nodiscard]] const std::vector<std::string>& all() const noexcept { return m_order; }

private:
    std::map<std::string, u32, std::less<>> m_index;
    std::vector<std::string> m_order;
};

class Writer {
public:
    explicit Writer(StringTable* strings = nullptr) : m_strings(strings) {}
    std::vector<u8> bytes;

    template <class T>
        requires std::is_integral_v<T>
    void num(T v) {
        using U = std::make_unsigned_t<T>;
        const U u = static_cast<U>(v);
        for (usize i = 0; i < sizeof(T); ++i) {
            bytes.push_back(static_cast<u8>(u >> (8 * i)));
        }
    }
    void flag(bool v) { bytes.push_back(v ? 1 : 0); }
    void real(f64 v) { num(std::bit_cast<u64>(v)); }
    void real(f32 v) { num(std::bit_cast<u32>(v)); }
    // 표가 있으면 색인, 없으면 길이와 바이트
    void str(std::string_view s) {
        if (m_strings != nullptr) {
            num(m_strings->index(s));
            return;
        }
        raw(s);
    }
    void raw(std::string_view s) {
        num(static_cast<u32>(s.size()));
        bytes.insert(bytes.end(), s.begin(), s.end());
    }
    void properties(const Properties& p) {
        num(static_cast<u32>(p.size()));
        for (const Properties::Entry& e : p.entries()) {
            str(e.key);
            num(static_cast<u8>(e.value.index()));
            if (const bool* b = std::get_if<bool>(&e.value)) {
                flag(*b);
            } else if (const i64* i = std::get_if<i64>(&e.value)) {
                num(*i);
            } else if (const f64* d = std::get_if<f64>(&e.value)) {
                real(*d);
            } else {
                str(std::get<std::string>(e.value));
            }
        }
    }
    void tile(const TileInstance& t) {
        num(t.id.value);
        num(t.transform.bits);
        num(static_cast<u8>(t.flags));
        num(t.height);
    }

private:
    StringTable* m_strings;
};

struct SectionData {
    Section type;
    std::vector<u8> bytes;
    u64 checksum = 0;
};
std::vector<u8> container(FileKind kind, std::vector<SectionData>& sections) {
    const usize table = kBinaryHeaderSize + sections.size() * kSectionEntrySize;
    u64 at = table;
    u64 metadata = 0;
    Writer t;
    for (SectionData& s : sections) {
        at = (at + 7) & ~u64{7};
        if (s.type == Section::Data) {
            metadata = at;
        }
        s.checksum = s.type == Section::Data ? 0 : checksumOf(s.bytes); // 데이터는 청크마다 확인한다
        t.num(static_cast<u32>(s.type));
        t.num(u32{0});
        t.num(at);
        t.num(static_cast<u64>(s.bytes.size()));
        t.num(s.checksum);
        at += s.bytes.size();
    }
    Writer h;
    h.bytes.assign(kMagic.begin(), kMagic.end());
    h.num(kBinaryFormatVersion);
    h.num(static_cast<u8>(kind));
    h.num(u8{1}); // 리틀 엔디언
    h.num(static_cast<u32>(kBinaryHeaderSize));
    h.num(static_cast<u32>(sections.size()));
    h.num(at);
    h.num(metadata == 0 ? at : metadata);
    h.num(checksumOf(t.bytes, checksumOf(h.bytes)));
    h.bytes.resize(kBinaryHeaderSize);
    std::vector<u8> out;
    out.reserve(static_cast<usize>(at));
    out.insert(out.end(), h.bytes.begin(), h.bytes.end());
    out.insert(out.end(), t.bytes.begin(), t.bytes.end());
    for (const SectionData& s : sections) {
        out.resize((out.size() + 7) & ~usize{7});
        out.insert(out.end(), s.bytes.begin(), s.bytes.end());
    }
    return out;
}
SectionData stringSection(const StringTable& strings) {
    Writer w;
    w.num(static_cast<u32>(strings.all().size()));
    for (const std::string& s : strings.all()) {
        w.raw(s);
    }
    return {Section::Strings, std::move(w.bytes)};
}

// --- 읽기 -------------------------------------------------------------------------------
// 첫 오류를 기억하고 이후 읽기는 0 을 준다
class Reader {
public:
    Reader(std::span<const u8> bytes, const std::vector<std::string_view>* strings = nullptr) : m_bytes(bytes), m_strings(strings) {}
    [[nodiscard]] bool failed() const noexcept { return m_error != nullptr; }
    void fail(const char* message) noexcept {
        if (m_error == nullptr) {
            m_error = message;
        }
    }
    [[nodiscard]] Failure failure(std::string where = {}) const {
        return makeError(ErrorCode::ParseError, m_error == nullptr ? "data is not valid" : m_error, std::move(where));
    }
    [[nodiscard]] usize remaining() const noexcept { return m_bytes.size() - m_at; }
    std::span<const u8> take(u64 n) noexcept {
        if (failed() || n > remaining()) {
            fail("data is truncated");
            return {};
        }
        const auto s = m_bytes.subspan(m_at, static_cast<usize>(n));
        m_at += static_cast<usize>(n);
        return s;
    }
    template <class T>
        requires std::is_integral_v<T>
    T num() noexcept {
        const auto s = take(sizeof(T));
        std::make_unsigned_t<T> v = 0;
        for (usize i = 0; i < s.size(); ++i) {
            v = static_cast<std::make_unsigned_t<T>>(v | static_cast<std::make_unsigned_t<T>>(std::make_unsigned_t<T>{s[i]} << (8 * i)));
        }
        return static_cast<T>(v);
    }
    bool flag() noexcept {
        const u8 v = num<u8>();
        if (v > 1) {
            fail("flag must be 0 or 1");
        }
        return v == 1;
    }
    f64 real64() noexcept { return std::bit_cast<f64>(num<u64>()); }
    f32 real32() noexcept { return std::bit_cast<f32>(num<u32>()); }
    template <class E>
    E enumeration(E last) noexcept {
        const u8 v = num<u8>();
        if (v > static_cast<u8>(last)) {
            fail("unknown value for an enumeration");
            return E{};
        }
        return static_cast<E>(v);
    }
    // 원소 하나가 적어도 minBytes 이므로 남은 크기보다 많을 수 없다 → 할당 전에 거른다
    u32 count(usize minBytes, u64 limit = 0xFFFF'FFFFu) noexcept {
        const u32 n = num<u32>();
        if (u64{n} * minBytes > remaining()) {
            fail("count is larger than the data");
            return 0;
        }
        if (n > limit) {
            fail("count is larger than the limit");
            return 0;
        }
        return n;
    }
    std::string_view raw() noexcept {
        const auto s = take(num<u32>());
        return s.empty() ? std::string_view{} : std::string_view{reinterpret_cast<const char*>(s.data()), s.size()};
    }
    std::string str() {
        if (m_strings == nullptr) {
            return std::string(raw());
        }
        const u32 i = num<u32>();
        if (i >= m_strings->size()) {
            fail("string index is out of range");
            return {};
        }
        return std::string((*m_strings)[i]);
    }
    Properties properties() {
        Properties p;
        std::string last;
        const u32 n = count(6);
        for (u32 i = 0; i < n && !failed(); ++i) {
            std::string key = str();
            if (i > 0 && key <= last) {
                fail("property keys are not sorted");
                break;
            }
            PropertyValue v;
            switch (num<u8>()) {
            case 0: v = flag(); break;
            case 1: v = num<i64>(); break;
            case 2: v = real64(); break;
            case 3: v = str(); break;
            default: fail("unknown property type"); break;
            }
            if (!failed() && !p.set(key, std::move(v))) {
                fail("property is not valid");
            }
            last = std::move(key);
        }
        return p;
    }
    TileInstance tile() noexcept {
        TileInstance t;
        t.id.value = num<u32>();
        t.transform.bits = num<u8>();
        t.flags = static_cast<TileFlags>(num<u8>());
        t.height = num<i16>();
        checkTile(t);
        return t;
    }
    void checkTile(const TileInstance& t) noexcept {
        if (t.id.isEmpty() ? t != TileInstance{} : !t.id.isValid() || t.transform.bits > 15) {
            fail("tile value is not valid");
        }
    }
    void end() noexcept {
        if (!failed() && remaining() != 0) {
            fail("unexpected data at the end");
        }
    }

private:
    std::span<const u8> m_bytes;
    const std::vector<std::string_view>* m_strings;
    usize m_at = 0;
    const char* m_error = nullptr;
};

struct Header {
    FileKind kind{};
    u32 sections = 0;
    u64 fileSize = 0;
    u64 metadataSize = 0;
    u64 checksum = 0;
};
Result<Header> readHeader(std::span<const u8> bytes) {
    if (bytes.size() < 4 || !std::equal(kMagic.begin(), kMagic.end(), bytes.begin())) {
        return makeError(ErrorCode::ParseError, "not a Tiloryta file");
    }
    if (bytes.size() < kBinaryHeaderSize) {
        return makeError(ErrorCode::ParseError, "file is truncated");
    }
    Reader r(bytes.subspan(4, kBinaryHeaderSize - 4));
    Header h;
    const u16 version = r.num<u16>();
    const u8 kind = r.num<u8>();
    const u8 endian = r.num<u8>();
    if (endian != 1) {
        return makeError(ErrorCode::Unsupported, "only little-endian files are supported");
    }
    if (version == 0 || version > kBinaryFormatVersion) {
        return makeError(ErrorCode::VersionMismatch, "file format version " + std::to_string(version) + " is not supported (this library reads up to " +
                                                         std::to_string(kBinaryFormatVersion) + ")");
    }
    if (kind < 1 || kind > 5) {
        return makeError(ErrorCode::ParseError, "unknown file kind");
    }
    h.kind = static_cast<FileKind>(kind);
    const u32 size = r.num<u32>();
    h.sections = r.num<u32>();
    h.fileSize = r.num<u64>();
    h.metadataSize = r.num<u64>();
    h.checksum = r.num<u64>();
    const u64 table = kBinaryHeaderSize + u64{h.sections} * kSectionEntrySize;
    if (size != kBinaryHeaderSize || h.sections == 0 || h.sections > 16 || h.metadataSize < table || h.metadataSize > h.fileSize) {
        return makeError(ErrorCode::ParseError, "file header is not valid");
    }
    const auto rest = bytes.subspan(40, kBinaryHeaderSize - 40);
    if (std::any_of(rest.begin(), rest.end(), [](u8 b) { return b != 0; })) {
        return makeError(ErrorCode::ParseError, "file header is not valid");
    }
    return h;
}

class Document {
public:
    // prefixOnly: 데이터 부분이 없어도 된다
    static Result<Document> open(std::span<const u8> bytes, FileKind kind, const DecodeLimits& limits, bool prefixOnly = false) {
        auto h = readHeader(bytes);
        if (!h) {
            return h.failure();
        }
        if (h->kind != kind) {
            return makeError(ErrorCode::ValidationFailed, "file contains a " + std::string(fileKindName(h->kind)) + ", expected a " + std::string(fileKindName(kind)));
        }
        if (bytes.size() < (prefixOnly ? h->metadataSize : h->fileSize)) {
            return makeError(ErrorCode::ParseError, "file is truncated");
        }
        if (!prefixOnly && bytes.size() != h->fileSize) {
            return makeError(ErrorCode::ParseError, "file has unexpected data at the end");
        }
        const usize table = usize{h->sections} * kSectionEntrySize;
        const auto entries = bytes.subspan(kBinaryHeaderSize, table);
        if (checksumOf(entries, checksumOf(bytes.first(32))) != h->checksum) {
            return makeError(ErrorCode::ParseError, "file header is damaged");
        }
        Document d;
        d.header = *h;
        Reader r(entries);
        u64 last = kBinaryHeaderSize + table;
        for (u32 i = 0; i < h->sections; ++i) {
            Entry e;
            e.type = static_cast<Section>(r.num<u32>());
            const u32 reserved = r.num<u32>();
            e.offset = r.num<u64>();
            e.size = r.num<u64>();
            const u64 checksum = r.num<u64>();
            if (reserved != 0 || e.offset < last || e.offset > h->fileSize || e.size > h->fileSize - e.offset || d.find(e.type) != nullptr) {
                return makeError(ErrorCode::ParseError, "section table is not valid");
            }
            last = e.offset + e.size;
            if (e.type == Section::Data) {
                if (e.offset != h->metadataSize) {
                    return makeError(ErrorCode::ParseError, "section table is not valid");
                }
            } else {
                if (last > h->metadataSize) {
                    return makeError(ErrorCode::ParseError, "section table is not valid");
                }
                e.bytes = bytes.subspan(static_cast<usize>(e.offset), static_cast<usize>(e.size));
                if (checksumOf(e.bytes) != checksum) {
                    return makeError(ErrorCode::ParseError, "file is damaged (section " + std::to_string(static_cast<u32>(e.type)) + ")");
                }
            }
            d.m_entries.push_back(e);
        }
        if (last != h->fileSize) {
            return makeError(ErrorCode::ParseError, "section table is not valid");
        }
        if (const Entry* s = d.find(Section::Strings)) {
            Reader t(s->bytes);
            const u32 n = t.count(4, limits.maxStrings);
            d.strings.reserve(n);
            for (u32 i = 0; i < n; ++i) {
                d.strings.push_back(t.raw());
            }
            t.end();
            if (t.failed()) {
                return t.failure("string table");
            }
        }
        return d;
    }
    struct Entry {
        Section type{};
        u64 offset = 0;
        u64 size = 0;
        std::span<const u8> bytes;
    };
    [[nodiscard]] const Entry* find(Section s) const noexcept {
        const auto it = std::find_if(m_entries.begin(), m_entries.end(), [&](const Entry& e) { return e.type == s; });
        return it == m_entries.end() ? nullptr : &*it;
    }
    // 없으면 빈 읽기 → 첫 값을 읽을 때 실패한다
    [[nodiscard]] Reader reader(Section s) const noexcept {
        const Entry* e = find(s);
        return Reader(e == nullptr ? std::span<const u8>{} : e->bytes, &strings);
    }
    Header header;
    std::vector<std::string_view> strings;

private:
    std::vector<Entry> m_entries;
};

// --- 청크 내용 --------------------------------------------------------------------------
// 값 배열을 (0 = 모두 0, 1 = 모두 같은 값, 2 = 모두 적음) 으로 쓴다
template <class T, class Get>
void writePlane(Writer& w, usize n, Get&& get) {
    bool same = true;
    const T first = get(usize{0});
    for (usize i = 1; i < n && same; ++i) {
        same = get(i) == first;
    }
    w.num(static_cast<u8>(!same ? 2 : first == T{} ? 0 : 1));
    if (!same) {
        for (usize i = 0; i < n; ++i) {
            w.num(get(i));
        }
    } else if (first != T{}) {
        w.num(first);
    }
}
template <class T, class Set>
void readPlane(Reader& r, usize n, Set&& set) {
    const u8 mode = r.num<u8>();
    if (mode == 0) {
        return;
    }
    if (mode == 1) {
        const T v = r.num<T>();
        for (usize i = 0; i < n; ++i) {
            set(i, v);
        }
        return;
    }
    if (mode != 2) {
        r.fail("unknown cell encoding");
        return;
    }
    const auto s = r.take(u64{n} * sizeof(T));
    using U = std::make_unsigned_t<T>;
    for (usize i = 0; i < n && !r.failed(); ++i) {
        U v = 0;
        for (usize k = 0; k < sizeof(T); ++k) {
            v = static_cast<U>(v | static_cast<U>(U{s[i * sizeof(T) + k]} << (8 * k)));
        }
        set(i, static_cast<T>(v));
    }
}

std::vector<u8> packTiles(const TileChunk& k) {
    Writer w;
    const auto c = k.cells();
    writePlane<u32>(w, c.size(), [&](usize i) { return c[i].id.value; });
    writePlane<u8>(w, c.size(), [&](usize i) { return c[i].transform.bits; });
    writePlane<u8>(w, c.size(), [&](usize i) { return static_cast<u8>(c[i].flags); });
    writePlane<i16>(w, c.size(), [&](usize i) { return c[i].height; });
    w.num(static_cast<u32>(k.overrides().size()));
    for (const auto& e : k.overrides()) {
        const TileOverride& o = e.value;
        w.num(e.index);
        w.num(static_cast<u8>((o.terrain ? 1u : 0u) | (o.movementCost ? 2u : 0u) | (o.buildable ? 4u : 0u) | (o.solid ? 8u : 0u) |
                              (o.properties.empty() ? 0u : 16u)));
        if (o.terrain) {
            w.num(o.terrain->value);
        }
        if (o.movementCost) {
            w.num(*o.movementCost);
        }
        if (o.buildable) {
            w.flag(*o.buildable);
        }
        if (o.solid) {
            w.flag(*o.solid);
        }
        if (!o.properties.empty()) {
            w.properties(o.properties);
        }
    }
    return std::move(w.bytes);
}
bool unpackTiles(std::span<const u8> raw, ChunkCoord coord, ChunkStorage& into) {
    Reader r(raw);
    std::vector<TileInstance> cells(usize{into.chunkSize()} * into.chunkSize());
    readPlane<u32>(r, cells.size(), [&](usize i, u32 v) { cells[i].id.value = v; });
    readPlane<u8>(r, cells.size(), [&](usize i, u8 v) { cells[i].transform.bits = v; });
    readPlane<u8>(r, cells.size(), [&](usize i, u8 v) { cells[i].flags = static_cast<TileFlags>(v); });
    readPlane<i16>(r, cells.size(), [&](usize i, i16 v) { cells[i].height = v; });
    for (const TileInstance& t : cells) {
        r.checkTile(t);
    }
    std::vector<TileChunk::OverrideEntry> overrides;
    const u32 n = r.count(3, cells.size());
    overrides.reserve(n);
    for (u32 i = 0; i < n && !r.failed(); ++i) {
        TileChunk::OverrideEntry e;
        e.index = r.num<u16>();
        const u8 has = r.num<u8>();
        if (has == 0 || has > 31) {
            r.fail("cell property mask is not valid");
        }
        if ((has & 1) != 0) {
            e.value.terrain = TerrainId{r.num<u16>()};
        }
        if ((has & 2) != 0) {
            e.value.movementCost = r.num<u16>();
        }
        if ((has & 4) != 0) {
            e.value.buildable = r.flag();
        }
        if ((has & 8) != 0) {
            e.value.solid = r.flag();
        }
        if ((has & 16) != 0) {
            e.value.properties = r.properties();
        }
        overrides.push_back(std::move(e));
    }
    r.end();
    return !r.failed() && into.insertChunk(coord, std::move(cells), std::move(overrides));
}
std::vector<u8> packValues(const PropertyChunk& k) {
    Writer w;
    const auto c = k.cells();
    writePlane<i32>(w, c.size(), [&](usize i) { return c[i]; });
    return std::move(w.bytes);
}
bool unpackValues(std::span<const u8> raw, ChunkCoord coord, PropertyChunkStorage& into) {
    Reader r(raw);
    std::vector<i32> cells(usize{into.chunkSize()} * into.chunkSize());
    readPlane<i32>(r, cells.size(), [&](usize i, i32 v) { cells[i] = v; });
    r.end();
    return !r.failed() && into.insertChunk(coord, std::move(cells), {});
}

// 청크들을 모아 색인과 데이터를 만든다
class ChunkPacker {
public:
    explicit ChunkPacker(const ChunkCodec* codec) : m_codec(codec) {}
    Result<void> add(LayerId layer, ChunkCoord coord, bool values, std::vector<u8> raw) {
        CompressionType type = CompressionType::None;
        const std::vector<u8>* stored = &raw;
        if (m_codec != nullptr) {
            if (auto r = m_codec->compress(raw, m_packed); !r) {
                return r;
            }
            if (m_packed.size() < raw.size()) {
                stored = &m_packed;
                type = m_codec->type();
            }
        }
        m_index.num(layer.value);
        m_index.num(coord.x);
        m_index.num(coord.y);
        m_index.num(static_cast<u8>(type));
        m_index.flag(values);
        m_index.num(u16{0});
        m_index.num(static_cast<u64>(m_data.size()));
        m_index.num(static_cast<u32>(stored->size()));
        m_index.num(static_cast<u32>(raw.size()));
        m_index.num(checksumOf(*stored));
        m_data.insert(m_data.end(), stored->begin(), stored->end());
        ++m_count;
        return {};
    }
    void finish(u32 chunkSize, std::vector<SectionData>& out) {
        Writer head;
        head.num(chunkSize);
        head.num(m_count);
        head.bytes.insert(head.bytes.end(), m_index.bytes.begin(), m_index.bytes.end());
        out.push_back({Section::ChunkIndex, std::move(head.bytes)});
        out.push_back({Section::Data, std::move(m_data)});
    }

private:
    const ChunkCodec* m_codec;
    std::vector<u8> m_packed;
    Writer m_index;
    std::vector<u8> m_data;
    u32 m_count = 0;
};

Result<std::vector<ChunkRecord>> readIndex(const Document& doc, u32 chunkSize, const DecodeLimits& limits) {
    Reader r = doc.reader(Section::ChunkIndex);
    const Document::Entry* data = doc.find(Section::Data);
    if (data == nullptr) {
        r.fail("chunk data is missing");
    }
    if (const u32 size = r.num<u32>(); !r.failed() && size != chunkSize) {
        r.fail("chunk size does not match the map");
    }
    const u32 n = r.count(kChunkEntrySize, limits.maxChunks);
    std::vector<ChunkRecord> out;
    out.reserve(n);
    u64 bytes = 0;
    u64 at = 0;
    for (u32 i = 0; i < n && !r.failed(); ++i) {
        ChunkRecord k;
        k.layer.value = r.num<u32>();
        k.coord.x = r.num<i32>();
        k.coord.y = r.num<i32>();
        k.compression = r.enumeration(CompressionType::Zstd);
        k.values = r.flag();
        const u16 reserved = r.num<u16>();
        k.offset = r.num<u64>();
        k.storedSize = r.num<u32>();
        k.rawSize = r.num<u32>();
        k.checksum = r.num<u64>();
        // 데이터는 색인 순서로 빈틈없이 이어진다 → 겹치거나 벗어난 위치를 모두 거른다
        if (reserved != 0 || k.offset != at || k.storedSize > data->size - at || (k.compression == CompressionType::None && k.storedSize != k.rawSize)) {
            r.fail("chunk position or size is not valid");
            break;
        }
        at += k.storedSize;
        k.offset += data->offset;
        const u64 cells = u64{chunkSize} * chunkSize * (k.values ? sizeof(i32) : sizeof(TileInstance));
        bytes += cells + k.rawSize;
        if (bytes > limits.maxCellBytes) {
            return makeError(ErrorCode::OutOfRange, "the map needs more memory than the limit (" + std::to_string(limits.maxCellBytes) + " bytes)");
        }
        out.push_back(k);
    }
    r.end();
    if (!r.failed() && at != data->size) {
        r.fail("chunk data has unused bytes");
    }
    if (r.failed()) {
        return r.failure("chunk index");
    }
    return out;
}
// 저장된 바이트를 확인하고 푼다
Result<std::span<const u8>> unpack(const ChunkRecord& k, std::span<const u8> stored, const DecodeOptions& options, std::vector<u8>& buffer) {
    const auto where = [&] { return "chunk " + detail::coordText(k.coord.x, k.coord.y); };
    if (stored.size() != k.storedSize || checksumOf(stored) != k.checksum) {
        return makeError(ErrorCode::ParseError, "chunk is damaged", where());
    }
    if (k.compression == CompressionType::None) {
        return stored;
    }
    if (options.codec == nullptr || options.codec->type() != k.compression) {
        return makeError(ErrorCode::Unsupported, "chunk is compressed and no matching codec was given (use Tiloryta::IO)", where());
    }
    if (k.rawSize > options.limits.maxCellBytes) {
        return makeError(ErrorCode::OutOfRange, "chunk is larger than the memory limit", where());
    }
    buffer.resize(k.rawSize);
    if (auto r = options.codec->decompress(stored, buffer); !r) {
        return makeError(ErrorCode::ParseError, "chunk cannot be decompressed: " + r.error().message, where());
    }
    return std::span<const u8>(buffer);
}

// --- 공통 자료형 ------------------------------------------------------------------------
void writeObject(Writer& w, const MapObject& o) {
    w.num(o.id.value);
    w.str(o.name);
    w.str(o.type);
    w.num(static_cast<u8>(o.shape));
    w.flag(o.visible);
    for (const f64 v : {o.position.x, o.position.y, o.width, o.height, o.rotation}) {
        w.real(v);
    }
    w.num(static_cast<u32>(o.points.size()));
    for (const WorldCoord p : o.points) {
        w.real(p.x);
        w.real(p.y);
    }
    w.tile(o.tile);
    w.properties(o.properties);
}
MapObject readObject(Reader& r) {
    MapObject o;
    o.id.value = r.num<u32>();
    o.name = r.str();
    o.type = r.str();
    o.shape = r.enumeration(MapObjectShape::Tile);
    o.visible = r.flag();
    o.position.x = r.real64();
    o.position.y = r.real64();
    o.width = r.real64();
    o.height = r.real64();
    o.rotation = r.real64();
    const u32 n = r.count(16);
    o.points.reserve(n);
    for (u32 i = 0; i < n; ++i) {
        const f64 x = r.real64();
        o.points.push_back({x, r.real64()});
    }
    o.tile = r.tile();
    o.properties = r.properties();
    return o;
}
void writeTileInfo(Writer& w, const TileDefinition& t) {
    w.str(t.metadata.name);
    w.str(t.metadata.category);
    w.num(t.properties.terrain.value);
    w.num(t.properties.movementCost);
    w.flag(t.properties.buildable);
    const TileCollision& c = t.properties.collision;
    w.num(static_cast<u8>(c.kind));
    w.num(static_cast<u32>(c.rects.size()));
    for (const RectF& k : c.rects) {
        for (const f32 v : {k.x, k.y, k.width, k.height}) {
            w.real(v);
        }
    }
    w.num(static_cast<u32>(c.polygon.size()));
    for (const Vec2 p : c.polygon) {
        w.real(p.x);
        w.real(p.y);
    }
    w.num(static_cast<u32>(t.animation.frames.size()));
    for (const TileAnimation::Frame& f : t.animation.frames) {
        w.num(f.local);
        w.num(f.durationMs);
    }
    w.properties(t.properties.custom);
}
TileDescriptor readTileInfo(Reader& r) {
    TileDescriptor t;
    t.metadata.name = r.str();
    t.metadata.category = r.str();
    t.properties.terrain.value = r.num<u16>();
    t.properties.movementCost = r.num<u16>();
    t.properties.buildable = r.flag();
    t.properties.collision.kind = r.enumeration(TileCollision::Kind::Polygon);
    for (u32 n = r.count(16); n > 0; --n) {
        RectF k;
        k.x = r.real32();
        k.y = r.real32();
        k.width = r.real32();
        k.height = r.real32();
        t.properties.collision.rects.push_back(k);
    }
    for (u32 n = r.count(8); n > 0; --n) {
        const f32 x = r.real32();
        t.properties.collision.polygon.push_back({x, r.real32()});
    }
    for (u32 n = r.count(8); n > 0; --n) {
        const u32 local = r.num<u32>();
        t.animation.frames.push_back({local, r.num<u32>()});
    }
    t.properties.custom = r.properties();
    return t;
}
bool plain(const TileDefinition& t) { return t.metadata == TileMetadata{} && t.properties == TileProperties{} && t.animation.empty(); }

void writeRules(Writer& w, const std::vector<AutoTileRule>& rules) {
    w.num(static_cast<u32>(rules.size()));
    for (const AutoTileRule& r : rules) {
        w.num(r.required);
        w.num(r.forbidden);
        w.num(r.priority);
        w.num(static_cast<u32>(r.variants.size()));
        for (const AutoTileVariant& v : r.variants) {
            w.tile(v.tile);
            w.num(v.weight);
        }
    }
}
std::vector<AutoTileRule> readRules(Reader& r) {
    std::vector<AutoTileRule> out;
    for (u32 n = r.count(10); n > 0 && !r.failed(); --n) {
        AutoTileRule k;
        k.required = r.num<u8>();
        k.forbidden = r.num<u8>();
        k.priority = r.num<i32>();
        for (u32 m = r.count(12); m > 0; --m) {
            const TileInstance t = r.tile();
            k.variants.push_back({t, r.num<u32>()});
        }
        out.push_back(std::move(k));
    }
    return out;
}

template <class Body>
Result<std::vector<u8>> encodeSimple(FileKind kind, Body&& body) {
    return detail::guarded([&]() -> Result<std::vector<u8>> {
        StringTable strings;
        Writer w(&strings);
        body(w);
        std::vector<SectionData> sections;
        sections.push_back(stringSection(strings));
        sections.push_back({Section::Body, std::move(w.bytes)});
        return container(kind, sections);
    });
}

Result<Tilemap> readMap(const Document& doc, const DecodeLimits& limits) {
    Reader r = doc.reader(Section::Map);
    TilemapDescriptor d;
    d.id.value = r.num<u64>();
    d.name = r.str();
    d.layout.type = r.enumeration(GridType::Hexagonal);
    d.layout.hexOrientation = r.enumeration(HexOrientation::FlatTop);
    d.layout.hexOffset = r.enumeration(HexOffset::Even);
    d.layout.tileWidth = r.real64();
    d.layout.tileHeight = r.real64();
    d.layout.origin.x = r.real64();
    d.layout.origin.y = r.real64();
    if (r.flag()) {
        TileRegion b;
        b.x = r.num<i32>();
        b.y = r.num<i32>();
        b.width = r.num<u32>();
        b.height = r.num<u32>();
        d.bounds.region = b;
    }
    d.settings.chunkSize = r.num<u32>();
    if (r.flag()) {
        Color c;
        c.r = r.num<u8>();
        c.g = r.num<u8>();
        c.b = r.num<u8>();
        c.a = r.num<u8>();
        d.settings.background = c;
    }
    const u32 nextLayer = r.num<u32>();
    const u32 nextObject = r.num<u32>();
    d.properties = r.properties();
    r.end();
    if (r.failed()) {
        return r.failure("map");
    }
    auto map = Tilemap::create(std::move(d));
    if (!map) {
        return map;
    }
    Reader t = doc.reader(Section::Tilesets);
    for (u32 n = t.count(10, TilesetId::kMax); n > 0 && !t.failed(); --n) {
        TilesetReference ref;
        ref.id.value = t.num<u16>();
        ref.name = t.str();
        ref.source = t.str();
        if (t.failed()) {
            break;
        }
        if (auto ok = map->addTilesetReference(std::move(ref)); !ok) {
            return ok.failure();
        }
    }
    t.end();
    if (t.failed()) {
        return t.failure("tileset table");
    }
    Reader l = doc.reader(Section::Layers);
    Reader o = doc.reader(Section::Objects);
    u64 objects = 0;
    for (u32 n = l.count(39, limits.maxLayers); n > 0 && !l.failed() && !o.failed(); --n) {
        LayerInfo i;
        i.id.value = l.num<u32>();
        const LayerType type = l.enumeration(LayerType::Property);
        i.visible = l.flag();
        i.locked = l.flag();
        i.name = l.str();
        i.parent.value = l.num<u32>();
        i.opacity = l.real32();
        i.offset.x = l.real32();
        i.offset.y = l.real32();
        i.parallax.x = l.real32();
        i.parallax.y = l.real32();
        i.properties = l.properties();
        Layer::Data data;
        switch (type) {
        case LayerType::Tile: data = TileLayer(map->chunkSize(), map->bounds().region); break;
        case LayerType::Property: data = PropertyLayer(map->chunkSize(), map->bounds().region); break;
        case LayerType::Group: data = GroupLayer{}; break;
        case LayerType::Image: {
            ImageLayer image;
            image.source = l.str();
            image.size.width = l.num<u32>();
            image.size.height = l.num<u32>();
            image.repeatX = l.flag();
            image.repeatY = l.flag();
            data = std::move(image);
            break;
        }
        case LayerType::Object: {
            const u32 count = l.num<u32>();
            objects += count;
            if (objects > limits.maxObjects || u64{count} * 60 > o.remaining()) {
                l.fail("object count is not valid");
                break;
            }
            std::vector<MapObject> list;
            list.reserve(count);
            for (u32 k = 0; k < count && !o.failed(); ++k) {
                list.push_back(readObject(o));
            }
            if (o.failed()) {
                break;
            }
            auto restored = ObjectLayer::restore(std::move(list));
            if (!restored) {
                return restored.failure();
            }
            data = std::move(*restored);
            break;
        }
        }
        if (l.failed() || o.failed()) {
            break;
        }
        if (auto ok = map->restoreLayer(Layer(std::move(i), std::move(data))); !ok) {
            return ok.failure();
        }
    }
    l.end();
    o.end();
    if (l.failed()) {
        return l.failure("layer table");
    }
    if (o.failed()) {
        return o.failure("objects");
    }
    if (auto ok = map->finishRestore(nextLayer, nextObject); !ok) {
        return ok.failure();
    }
    return map;
}

} // namespace

std::string_view fileKindName(FileKind kind) noexcept {
    switch (kind) {
    case FileKind::Map: return "map";
    case FileKind::Tileset: return "tileset";
    case FileKind::Terrain: return "terrain";
    case FileKind::Rules: return "rules";
    case FileKind::Chunk: return "chunk";
    }
    return "unknown";
}
Result<FileKind> peekFileKind(std::span<const u8> bytes) {
    auto h = readHeader(bytes);
    return h ? Result<FileKind>(h->kind) : h.failure();
}

// --- 맵 --------------------------------------------------------------------------------
Result<std::vector<u8>> encodeMap(const Tilemap& map, const EncodeOptions& options) {
    return detail::guarded([&]() -> Result<std::vector<u8>> {
        StringTable strings;
        const TilemapDescriptor& d = map.descriptor();
        Writer m(&strings);
        m.num(d.id.value);
        m.str(d.name);
        m.num(static_cast<u8>(d.layout.type));
        m.num(static_cast<u8>(d.layout.hexOrientation));
        m.num(static_cast<u8>(d.layout.hexOffset));
        for (const f64 v : {d.layout.tileWidth, d.layout.tileHeight, d.layout.origin.x, d.layout.origin.y}) {
            m.real(v);
        }
        m.flag(d.bounds.region.has_value());
        if (d.bounds.region) {
            m.num(d.bounds.region->x);
            m.num(d.bounds.region->y);
            m.num(d.bounds.region->width);
            m.num(d.bounds.region->height);
        }
        m.num(d.settings.chunkSize);
        m.flag(d.settings.background.has_value());
        if (const auto& c = d.settings.background) {
            for (const u8 v : {c->r, c->g, c->b, c->a}) {
                m.num(v);
            }
        }
        m.num(map.nextLayerId());
        m.num(map.nextObjectId());
        m.properties(d.properties);

        Writer t(&strings);
        t.num(static_cast<u32>(map.tilesets().size()));
        for (const TilesetReference& r : map.tilesets()) {
            t.num(r.id.value);
            t.str(r.name);
            t.str(r.source);
        }
        Writer l(&strings);
        Writer o(&strings);
        ChunkPacker chunks(options.codec);
        l.num(static_cast<u32>(map.layers().size()));
        for (const Layer& layer : map.layers()) {
            const LayerInfo& i = layer.info();
            l.num(i.id.value);
            l.num(static_cast<u8>(layer.type()));
            l.flag(i.visible);
            l.flag(i.locked);
            l.str(i.name);
            l.num(i.parent.value);
            for (const f32 v : {i.opacity, i.offset.x, i.offset.y, i.parallax.x, i.parallax.y}) {
                l.real(v);
            }
            l.properties(i.properties);
            Result<void> packed;
            if (const TileLayer* tl = layer.tiles()) {
                tl->storage().forEachChunk([&](const TileChunk& k) {
                    if (!k.empty() && packed) {
                        packed = chunks.add(i.id, k.coord(), false, packTiles(k));
                    }
                });
            } else if (const PropertyLayer* p = layer.values()) {
                p->storage().forEachChunk([&](const PropertyChunk& k) {
                    if (!k.empty() && packed) {
                        packed = chunks.add(i.id, k.coord(), true, packValues(k));
                    }
                });
            } else if (const ImageLayer* image = layer.image()) {
                l.str(image->source);
                l.num(image->size.width);
                l.num(image->size.height);
                l.flag(image->repeatX);
                l.flag(image->repeatY);
            } else if (const ObjectLayer* objects = layer.objects()) {
                l.num(static_cast<u32>(objects->objects().size()));
                for (const MapObject& obj : objects->objects()) {
                    writeObject(o, obj);
                }
            }
            if (!packed) {
                return packed.failure();
            }
        }
        std::vector<SectionData> sections;
        sections.push_back(stringSection(strings));
        sections.push_back({Section::Map, std::move(m.bytes)});
        sections.push_back({Section::Tilesets, std::move(t.bytes)});
        sections.push_back({Section::Layers, std::move(l.bytes)});
        sections.push_back({Section::Objects, std::move(o.bytes)});
        chunks.finish(map.chunkSize(), sections);
        return container(FileKind::Map, sections);
    });
}

Result<u64> mapMetadataSize(std::span<const u8> header) {
    auto h = readHeader(header);
    if (!h) {
        return h.failure();
    }
    if (h->kind != FileKind::Map) {
        return makeError(ErrorCode::ValidationFailed, "file contains a " + std::string(fileKindName(h->kind)) + ", expected a map");
    }
    return h->metadataSize;
}
Result<MapMetadata> decodeMapMetadata(std::span<const u8> bytes, const DecodeOptions& options) {
    return detail::guarded([&]() -> Result<MapMetadata> {
        auto doc = Document::open(bytes, FileKind::Map, options.limits, true);
        if (!doc) {
            return doc.failure();
        }
        auto map = readMap(*doc, options.limits);
        if (!map) {
            return map.failure();
        }
        auto chunks = readIndex(*doc, map->chunkSize(), options.limits);
        if (!chunks) {
            return chunks.failure();
        }
        return MapMetadata{std::move(*map), std::move(*chunks), doc->header.fileSize};
    });
}
Result<void> decodeMapChunk(const ChunkRecord& k, std::span<const u8> stored, Tilemap& into, const DecodeOptions& options) {
    return detail::guarded([&]() -> Result<void> {
        std::vector<u8> buffer;
        auto raw = unpack(k, stored, options, buffer);
        if (!raw) {
            return raw.failure();
        }
        Layer* l = into.layer(k.layer);
        const bool ok = l != nullptr && (k.values ? l->values() != nullptr && unpackValues(*raw, k.coord, l->values()->storage())
                                                  : l->tiles() != nullptr && unpackTiles(*raw, k.coord, l->tiles()->storage()));
        return ok ? Result<void>() : makeError(ErrorCode::ParseError, "chunk content is not valid", "chunk " + detail::coordText(k.coord.x, k.coord.y));
    });
}
Result<Tilemap> decodeMap(std::span<const u8> bytes, const DecodeOptions& options) {
    auto m = decodeMapMetadata(bytes, options);
    if (!m) {
        return m.failure();
    }
    if (bytes.size() != m->fileSize) {
        return makeError(ErrorCode::ParseError, bytes.size() < m->fileSize ? "file is truncated" : "file has unexpected data at the end");
    }
    for (usize i = 0; i < m->chunks.size(); ++i) {
        const ChunkRecord& k = m->chunks[i];
        if (i > 0 && m->chunks[i - 1].layer == k.layer && !(m->chunks[i - 1].coord < k.coord)) {
            return makeError(ErrorCode::ParseError, "chunks are not in order", "chunk index");
        }
        if (auto r = decodeMapChunk(k, bytes.subspan(static_cast<usize>(k.offset), k.storedSize), m->map, options); !r) {
            return r.failure();
        }
    }
    return std::move(m->map);
}

// --- 청크 -------------------------------------------------------------------------------
Result<std::vector<u8>> encodeChunk(const TileChunk& chunk, const EncodeOptions& options) {
    return detail::guarded([&]() -> Result<std::vector<u8>> {
        ChunkPacker p(options.codec);
        if (auto r = p.add({}, chunk.coord(), false, packTiles(chunk)); !r) {
            return r.failure();
        }
        std::vector<SectionData> sections;
        p.finish(chunk.size(), sections);
        return container(FileKind::Chunk, sections);
    });
}
Result<ChunkCoord> decodeChunk(std::span<const u8> bytes, ChunkStorage& storage, const DecodeOptions& options) {
    return detail::guarded([&]() -> Result<ChunkCoord> {
        auto doc = Document::open(bytes, FileKind::Chunk, options.limits);
        if (!doc) {
            return doc.failure();
        }
        if (Reader r = doc->reader(Section::ChunkIndex); r.num<u32>() != storage.chunkSize() && !r.failed()) {
            return makeError(ErrorCode::ValidationFailed, "chunk size does not match the map");
        }
        auto index = readIndex(*doc, storage.chunkSize(), options.limits);
        if (!index) {
            return index.failure();
        }
        if (index->size() != 1 || index->front().values) {
            return makeError(ErrorCode::ParseError, "chunk file must contain one tile chunk");
        }
        const ChunkRecord& k = index->front();
        std::vector<u8> buffer;
        auto raw = unpack(k, bytes.subspan(static_cast<usize>(k.offset), k.storedSize), options, buffer);
        if (!raw) {
            return raw.failure();
        }
        if (!unpackTiles(*raw, k.coord, storage)) {
            return makeError(ErrorCode::ParseError, "chunk content is not valid", "chunk " + detail::coordText(k.coord.x, k.coord.y));
        }
        return k.coord;
    });
}

// --- 타일셋 -----------------------------------------------------------------------------
Result<std::vector<u8>> encodeTileset(const Tileset& s) {
    return encodeSimple(FileKind::Tileset, [&](Writer& w) {
        const TilesetDescriptor& d = s.descriptor();
        w.num(d.id.value);
        w.str(d.name);
        w.num(static_cast<u8>(d.kind));
        for (const u32 v : {d.tileSize.width, d.tileSize.height, d.margin, d.spacing}) {
            w.num(v);
        }
        w.properties(d.properties);
        w.num(static_cast<u32>(s.textures().size()));
        for (const TextureRef& t : s.textures()) {
            w.str(t.source);
            w.num(t.size.width);
            w.num(t.size.height);
        }
        // Grid 는 그림의 자리를 다시 계산할 수 있으므로 설명이 있는 타일만 쓴다
        const bool grid = d.kind == TilesetKind::Grid;
        u32 count = 0;
        for (const TileDefinition& t : s.tiles()) {
            count += grid && plain(t) ? 0u : 1u;
        }
        w.num(count);
        for (const TileDefinition& t : s.tiles()) {
            if (grid && plain(t)) {
                continue;
            }
            w.num(t.id.local());
            if (!grid) {
                for (const u32 v : {t.sprite.texture, t.sprite.rect.x, t.sprite.rect.y, t.sprite.rect.width, t.sprite.rect.height}) {
                    w.num(v);
                }
                w.num(t.sprite.spriteId);
            }
            writeTileInfo(w, t);
        }
    });
}
Result<std::shared_ptr<const Tileset>> decodeTileset(std::span<const u8> bytes, const DecodeOptions& options) {
    return detail::guarded([&]() -> Result<std::shared_ptr<const Tileset>> {
        auto doc = Document::open(bytes, FileKind::Tileset, options.limits);
        if (!doc) {
            return doc.failure();
        }
        Reader r = doc->reader(Section::Body);
        TilesetDescriptor d;
        d.id.value = r.num<u16>();
        d.name = r.str();
        d.kind = r.enumeration(TilesetKind::Atlas);
        d.tileSize.width = r.num<u32>();
        d.tileSize.height = r.num<u32>();
        d.margin = r.num<u32>();
        d.spacing = r.num<u32>();
        d.properties = r.properties();
        std::vector<TextureRef> textures;
        for (u32 n = r.count(12, options.limits.maxTiles); n > 0 && !r.failed(); --n) {
            TextureRef t;
            t.source = r.str();
            t.size.width = r.num<u32>();
            t.size.height = r.num<u32>();
            textures.push_back(std::move(t));
        }
        const bool grid = d.kind == TilesetKind::Grid;
        const std::string name = d.name;
        if (r.failed()) {
            return r.failure(name);
        }
        TilesetBuilder b(d);
        if (grid && !textures.empty()) {
            if (textures.size() != 1) {
                return makeError(ErrorCode::ParseError, "a grid tileset takes exactly one texture", name);
            }
            if (const SizeU s = textures[0].size;
                u64{s.width / std::max(1u, d.tileSize.width)} * (s.height / std::max(1u, d.tileSize.height)) > options.limits.maxTiles) {
                return makeError(ErrorCode::OutOfRange, "the tileset has more tiles than the limit", name);
            }
            if (auto ok = b.setGridTexture(std::move(textures[0])); !ok) {
                return ok.failure();
            }
        }
        std::vector<TileDefinition> tiles;
        const u32 n = r.count(grid ? 34 : 62, options.limits.maxTiles);
        for (u32 i = 0; i < n && !r.failed(); ++i) {
            const u32 local = r.num<u32>();
            if (local > TileId::kMaxLocal) {
                r.fail("tile number is too large");
                break;
            }
            SpriteRef sprite;
            if (!grid) {
                sprite.texture = r.num<u32>();
                sprite.rect.x = r.num<u32>();
                sprite.rect.y = r.num<u32>();
                sprite.rect.width = r.num<u32>();
                sprite.rect.height = r.num<u32>();
                sprite.spriteId = r.num<u64>();
            }
            TileDescriptor info = readTileInfo(r);
            if (r.failed()) {
                break;
            }
            if (grid) {
                if (auto ok = b.describeTile(local, std::move(info)); !ok) {
                    return ok.failure();
                }
            } else {
                tiles.push_back({TileId{local}, std::move(info.metadata), sprite, {sprite.rect.width, sprite.rect.height}, std::move(info.properties),
                                 std::move(info.animation)});
            }
        }
        r.end();
        if (r.failed()) {
            return r.failure(name);
        }
        if (!grid) {
            if (auto ok = b.restore(std::move(textures), std::move(tiles)); !ok) {
                return ok.failure();
            }
        }
        return b.build();
    });
}

// --- 지형 -------------------------------------------------------------------------------
Result<std::vector<u8>> encodeTerrain(const TerrainRegistry& terrains) {
    return encodeSimple(FileKind::Terrain, [&](Writer& w) {
        w.num(static_cast<u32>(terrains.movementTypes().size()));
        for (const std::string& s : terrains.movementTypes()) {
            w.str(s);
        }
        w.num(static_cast<u32>(terrains.definitions().size()));
        for (const TerrainDefinition& d : terrains.definitions()) {
            const TerrainProperties& p = d.properties;
            w.num(d.id.value);
            w.str(d.name);
            w.num(p.passable.bits);
            w.num(p.cost.base);
            for (const u16 v : p.cost.overrides) {
                w.num(v);
            }
            w.flag(p.buildable);
            w.flag(p.blocksVision);
            w.flag(p.blocksProjectiles);
            w.num(p.height);
            w.properties(p.custom);
        }
    });
}
Result<TerrainRegistry> decodeTerrain(std::span<const u8> bytes, const DecodeOptions& options) {
    return detail::guarded([&]() -> Result<TerrainRegistry> {
        auto doc = Document::open(bytes, FileKind::Terrain, options.limits);
        if (!doc) {
            return doc.failure();
        }
        Reader r = doc->reader(Section::Body);
        TerrainRegistry out;
        for (u32 n = r.count(4, kMaxMovementTypes); n > 0 && !r.failed(); --n) {
            const std::string name = r.str();
            if (auto ok = out.addMovementType(name); !r.failed() && !ok) {
                return ok.failure();
            }
        }
        for (u32 n = r.count(83, 0xFFFF); n > 0 && !r.failed(); --n) {
            TerrainDefinition d;
            TerrainProperties& p = d.properties;
            d.id.value = r.num<u16>();
            d.name = r.str();
            p.passable.bits = r.num<u32>();
            p.cost.base = r.num<u16>();
            for (u16& v : p.cost.overrides) {
                v = r.num<u16>();
            }
            p.buildable = r.flag();
            p.blocksVision = r.flag();
            p.blocksProjectiles = r.flag();
            p.height = r.num<i16>();
            p.custom = r.properties();
            if (!r.failed() && !d.id.valid()) {
                r.fail("terrain id is empty");
            }
            if (r.failed()) {
                break;
            }
            if (auto ok = out.add(std::move(d)); !ok) {
                return ok.failure();
            }
        }
        r.end();
        return r.failed() ? Result<TerrainRegistry>(r.failure("terrain")) : Result<TerrainRegistry>(std::move(out));
    });
}

// --- 규칙 -------------------------------------------------------------------------------
Result<std::vector<u8>> encodeRules(std::span<const AutoTileRuleSet> rules) {
    return encodeSimple(FileKind::Rules, [&](Writer& w) {
        w.num(static_cast<u32>(rules.size()));
        for (const AutoTileRuleSet& s : rules) {
            w.str(s.name);
            w.num(s.terrain.value);
            w.num(static_cast<u8>(s.mode));
            w.flag(s.connectsOutside);
            w.num(static_cast<u32>(s.connects.size()));
            for (const TerrainId t : s.connects) {
                w.num(t.value);
            }
            writeRules(w, s.rules);
            w.num(static_cast<u32>(s.transitions.size()));
            for (const TerrainTransition& t : s.transitions) {
                w.num(t.to.value);
                w.num(t.priority);
                writeRules(w, t.rules);
            }
        }
    });
}
Result<std::vector<AutoTileRuleSet>> decodeRules(std::span<const u8> bytes, const DecodeOptions& options) {
    return detail::guarded([&]() -> Result<std::vector<AutoTileRuleSet>> {
        auto doc = Document::open(bytes, FileKind::Rules, options.limits);
        if (!doc) {
            return doc.failure();
        }
        Reader r = doc->reader(Section::Body);
        std::vector<AutoTileRuleSet> out;
        for (u32 n = r.count(20); n > 0 && !r.failed(); --n) {
            AutoTileRuleSet s;
            s.name = r.str();
            s.terrain.value = r.num<u16>();
            s.mode = r.enumeration(NeighborMode::EdgesAndCorners);
            s.connectsOutside = r.flag();
            for (u32 m = r.count(2); m > 0; --m) {
                s.connects.push_back({r.num<u16>()});
            }
            s.rules = readRules(r);
            for (u32 m = r.count(10); m > 0 && !r.failed(); --m) {
                TerrainTransition t;
                t.to.value = r.num<u16>();
                t.priority = r.num<i32>();
                t.rules = readRules(r);
                s.transitions.push_back(std::move(t));
            }
            out.push_back(std::move(s));
        }
        r.end();
        return r.failed() ? Result<std::vector<AutoTileRuleSet>>(r.failure("rules")) : Result<std::vector<AutoTileRuleSet>>(std::move(out));
    });
}

} // namespace tiloryta
