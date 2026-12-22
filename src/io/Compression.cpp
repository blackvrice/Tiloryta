#include <compressoryta/Compressoryta.hpp>

#include <tiloryta/io/Files.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {
namespace {

class ZstdCodec final : public ChunkCodec {
public:
    [[nodiscard]] CompressionType type() const noexcept override { return CompressionType::Zstd; }
    Result<void> compress(std::span<const u8> in, std::vector<u8>& out) const override {
        compressoryta::CompressionOptions o;
        o.format = compressoryta::CompressionFormat::Zstd;
        const auto bound = compressoryta::compressBound(o.format, in.size(), o);
        if (!bound) {
            return makeError(ErrorCode::SystemError, "compression failed: " + bound.error().message);
        }
        out.resize(static_cast<usize>(*bound));
        const auto r = compressoryta::compress(std::as_bytes(in), std::as_writable_bytes(std::span(out)), o);
        if (!r) {
            return makeError(ErrorCode::SystemError, "compression failed: " + r.error().message);
        }
        out.resize(static_cast<usize>(r->outputSize));
        return {};
    }
    Result<void> decompress(std::span<const u8> in, std::span<u8> out) const override {
        compressoryta::DecompressionOptions o;
        o.format = compressoryta::CompressionFormat::Zstd;
        o.allowConcatenated = false;
        o.expectedSize = out.size();
        o.limits.maxOutputSize = out.size();
        const auto r = compressoryta::decompress(std::as_bytes(in), std::as_writable_bytes(out), o);
        if (!r) {
            return makeError(ErrorCode::ParseError, r.error().message);
        }
        return r->outputSize == out.size() ? Result<void>() : makeError(ErrorCode::ParseError, "unexpected size");
    }
};

} // namespace

const ChunkCodec& zstdCodec() noexcept {
    static const ZstdCodec codec;
    return codec;
}

} // namespace tiloryta
