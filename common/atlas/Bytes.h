#pragma once
// Little-endian byte reader/writer used by every WorldAtlas format. Pure C++.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace atlas {

struct FormatError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

class ByteReader {
public:
    ByteReader() = default;
    explicit ByteReader(std::span<std::uint8_t const> data) : mData(data) {}
    ByteReader(void const* data, std::size_t size)
    : mData(static_cast<std::uint8_t const*>(data), size) {}

    [[nodiscard]] std::size_t position() const { return mPos; }
    [[nodiscard]] std::size_t remaining() const { return mData.size() - mPos; }
    [[nodiscard]] bool        atEnd() const { return mPos >= mData.size(); }

    void need(std::size_t n) const {
        if (n > remaining()) throw FormatError("unexpected end of data");
    }
    void skip(std::size_t n) {
        need(n);
        mPos += n;
    }
    std::span<std::uint8_t const> bytes(std::size_t n) {
        need(n);
        auto out = mData.subspan(mPos, n);
        mPos += n;
        return out;
    }

    template <class T>
    T le() {
        static_assert(std::is_trivially_copyable_v<T>);
        need(sizeof(T));
        T v;
        std::memcpy(&v, mData.data() + mPos, sizeof(T)); // x64 is little-endian
        mPos += sizeof(T);
        return v;
    }
    std::uint8_t  u8() { return le<std::uint8_t>(); }
    std::int8_t   i8() { return le<std::int8_t>(); }
    std::uint16_t u16() { return le<std::uint16_t>(); }
    std::int16_t  i16() { return le<std::int16_t>(); }
    std::uint32_t u32() { return le<std::uint32_t>(); }
    std::int32_t  i32() { return le<std::int32_t>(); }
    std::uint64_t u64() { return le<std::uint64_t>(); }
    std::int64_t  i64() { return le<std::int64_t>(); }
    float         f32() { return le<float>(); }
    double        f64() { return le<double>(); }

    // u16 length-prefixed UTF-8 string, bounded.
    std::string str16(std::size_t maxLen = 4096) {
        auto n = u16();
        if (n > maxLen) throw FormatError("string too long");
        auto b = bytes(n);
        return {reinterpret_cast<char const*>(b.data()), b.size()};
    }

private:
    std::span<std::uint8_t const> mData;
    std::size_t                   mPos = 0;
};

class ByteWriter {
public:
    [[nodiscard]] std::vector<std::uint8_t>&       data() { return mData; }
    [[nodiscard]] std::vector<std::uint8_t> const& data() const { return mData; }
    std::vector<std::uint8_t>                      take() { return std::move(mData); }
    [[nodiscard]] std::size_t                      size() const { return mData.size(); }

    template <class T>
    void le(T v) {
        static_assert(std::is_trivially_copyable_v<T>);
        auto old = mData.size();
        mData.resize(old + sizeof(T));
        std::memcpy(mData.data() + old, &v, sizeof(T));
    }
    void u8(std::uint8_t v) { le(v); }
    void i8(std::int8_t v) { le(v); }
    void u16(std::uint16_t v) { le(v); }
    void i16(std::int16_t v) { le(v); }
    void u32(std::uint32_t v) { le(v); }
    void i32(std::int32_t v) { le(v); }
    void u64(std::uint64_t v) { le(v); }
    void f32(float v) { le(v); }
    void bytes(std::span<std::uint8_t const> b) { mData.insert(mData.end(), b.begin(), b.end()); }
    void bytes(void const* p, std::size_t n) {
        auto const* b = static_cast<std::uint8_t const*>(p);
        mData.insert(mData.end(), b, b + n);
    }
    void str16(std::string_view s) {
        if (s.size() > 0xFFFF) throw FormatError("string too long");
        u16(static_cast<std::uint16_t>(s.size()));
        bytes(s.data(), s.size());
    }
    // Overwrite a previously written u32 at an offset.
    void patchU32(std::size_t offset, std::uint32_t v) { std::memcpy(mData.data() + offset, &v, 4); }

private:
    std::vector<std::uint8_t> mData;
};

} // namespace atlas
