#include <charconv>

#include <tiloryta/interop/Csv.hpp>

#include "core/Internal.hpp"

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {
namespace {

template <class T>
bool parse(std::string_view s, T& out) {
    const auto r = std::from_chars(s.data(), s.data() + s.size(), out);
    return r.ec == std::errc{} && r.ptr == s.data() + s.size();
}
std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) {
        s.remove_suffix(1);
    }
    return s.size() >= 2 && s.front() == '"' && s.back() == '"' ? s.substr(1, s.size() - 2) : s;
}
Result<void> checkSeparator(char c) {
    return c == ':' || c == '\n' || c == '\r' || c == '-' || c == '"' || (c >= '0' && c <= '9') ? makeError(ErrorCode::InvalidArgument, "separator is not usable") : Result<void>();
}
bool readCell(std::string_view s, const CsvImportOptions& o, TileId& out) {
    out = {};
    if (o.format == CsvTileFormat::Local) {
        i64 v = 0;
        if (!parse(s, v) || v < -1) {
            return false;
        }
        out = v == -1 ? TileId{} : v > i64{TileId::kMaxLocal} ? TileId::invalid() : TileId::make(o.tileset, static_cast<u32>(v));
        return v == -1 || out.isValid();
    }
    if (s.empty()) {
        return true;
    }
    const usize colon = s.find(':');
    u16 set = 0;
    u32 local = 0;
    if (colon == std::string_view::npos || !parse(s.substr(0, colon), set) || !parse(s.substr(colon + 1), local)) {
        return false;
    }
    out = TileId::make({set}, local);
    return out.isValid();
}

} // namespace

Result<CsvExport> exportLayerCsv(const Tilemap& map, LayerId id, const CsvExportOptions& o) {
    return detail::guarded([&]() -> Result<CsvExport> {
        const Layer* l = map.layer(id);
        if (l == nullptr || l->tiles() == nullptr) {
            return makeError(ErrorCode::NotFound, "tile layer does not exist", map.name());
        }
        if (auto r = checkSeparator(o.separator); !r) {
            return r.failure();
        }
        CsvExport out;
        TilesetId tileset = o.tileset;
        if (o.region) {
            out.region = *o.region;
        } else if (map.bounds().region) {
            out.region = *map.bounds().region;
        }
        const ChunkStorage& s = l->tiles()->storage();
        i32 x0 = kMaxTileCoord, y0 = kMaxTileCoord, x1 = -kMaxTileCoord, y1 = -kMaxTileCoord;
        bool any = false;
        s.forEachChunk([&](const TileChunk& k) {
            const TileCoord origin = k.origin();
            for (u32 i = 0; i < k.cells().size(); ++i) {
                if (!k.cells()[i].id.isEmpty()) {
                    const TileCoord c{origin.x + static_cast<i32>(i % k.size()), origin.y + static_cast<i32>(i / k.size())};
                    x0 = std::min(x0, c.x);
                    y0 = std::min(y0, c.y);
                    x1 = std::max(x1, c.x);
                    y1 = std::max(y1, c.y);
                    any = true;
                    if (!tileset.valid()) {
                        tileset = k.cells()[i].id.tileset();
                    }
                }
            }
        });
        if (!o.region && !map.bounds().region && any) {
            out.region = {x0, y0, static_cast<u32>(i64{x1} - x0 + 1), static_cast<u32>(i64{y1} - y0 + 1)};
        }
        if (out.region.cellCount() > o.maxCells) {
            return makeError(ErrorCode::OutOfRange, "the region has more cells than the limit", l->name());
        }
        std::array<char, 16> buf{};
        const auto number = [&](u32 v) { out.text.append(buf.data(), std::to_chars(buf.data(), buf.data() + buf.size(), v).ptr); };
        for (i64 y = out.region.y; y < out.region.bottom(); ++y) {
            for (i64 x = out.region.x; x < out.region.right(); ++x) {
                const TileCoord c{static_cast<i32>(x), static_cast<i32>(y)};
                const TileInstance t = s.get(c);
                if (x > out.region.x) {
                    out.text.push_back(o.separator);
                }
                if (t.id.isEmpty()) {
                    out.text += o.format == CsvTileFormat::Local ? "-1" : "";
                } else if (o.format == CsvTileFormat::Local) {
                    if (t.id.tileset() != tileset) {
                        return makeError(ErrorCode::ValidationFailed, "the layer uses more than one tileset; use CsvTileFormat::TileRef", l->name());
                    }
                    number(t.id.local());
                } else {
                    number(t.id.tileset().value);
                    out.text.push_back(':');
                    number(t.id.local());
                }
                if (!t.transform.identity() || t.flags != TileFlags::None || t.height != 0) {
                    out.report.warn("CSV does not store the transform, flags or height of a cell", l->name());
                }
                if (s.findOverride(c) != nullptr) {
                    out.report.warn("CSV does not store cell properties", l->name());
                }
            }
            out.text.push_back('\n');
        }
        return out;
    });
}

Result<CsvGrid> parseCsv(std::string_view text, const CsvImportOptions& o) {
    return detail::guarded([&]() -> Result<CsvGrid> {
        if (auto r = checkSeparator(o.separator); !r) {
            return r.failure();
        }
        if (o.format == CsvTileFormat::Local && !o.tileset.valid()) {
            return makeError(ErrorCode::InvalidArgument, "CsvTileFormat::Local needs a tileset");
        }
        if (text.starts_with("\xEF\xBB\xBF")) {
            text.remove_prefix(3);
        }
        CsvGrid out;
        while (!text.empty()) {
            const usize end = std::min(text.find('\n'), text.size());
            std::string_view line = text.substr(0, end);
            text.remove_prefix(std::min(end + 1, text.size()));
            if (line.ends_with('\r')) {
                line.remove_suffix(1);
            }
            if (line.empty() && text.empty() && out.height > 0 && out.width != 1) {
                break; // 마지막 빈 줄
            }
            u32 x = 0;
            for (;;) {
                const usize comma = line.find(o.separator);
                TileInstance t;
                if (!readCell(trim(line.substr(0, comma)), o, t.id)) {
                    return makeError(ErrorCode::ParseError, "cell is not a tile: '" + std::string(line.substr(0, std::min<usize>(comma, 32))) + "'",
                                     "line " + std::to_string(out.height + 1) + ", column " + std::to_string(x + 1));
                }
                if (out.tiles.size() >= o.maxCells) {
                    return makeError(ErrorCode::OutOfRange, "the file has more cells than the limit");
                }
                out.tiles.push_back(t);
                ++x;
                if (comma == std::string_view::npos) {
                    break;
                }
                line.remove_prefix(comma + 1);
            }
            if (out.height == 0) {
                out.width = x;
            } else if (x != out.width) {
                return makeError(ErrorCode::ParseError, "expected " + std::to_string(out.width) + " cells, found " + std::to_string(x), "line " + std::to_string(out.height + 1));
            }
            ++out.height;
        }
        return out;
    });
}
Result<TileRegion> importLayerCsv(std::string_view text, Tilemap& map, LayerId layer, const CsvImportOptions& o) {
    auto grid = parseCsv(text, o);
    if (!grid) {
        return grid.failure();
    }
    const TileRegion region{o.origin.x, o.origin.y, grid->width, grid->height};
    if (region.empty()) {
        return region;
    }
    if (map.bounds().region && map.bounds().region->intersected(region) != region) {
        return makeError(ErrorCode::OutOfRange, "the CSV does not fit in the map", map.name());
    }
    auto r = map.writeRegion(layer, region, grid->tiles);
    return r ? Result<TileRegion>(region) : r.failure();
}

} // namespace tiloryta
