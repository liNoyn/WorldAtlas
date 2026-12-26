#include "gfx/PixelFont.h"

#include <windows.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <span>
#include <string>

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#endif
#include <stb/stb_truetype.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

namespace atlas::client::gfx {

namespace {

constexpr float kUnits    = 100; // font units per pixel of the game's font
constexpr int   kBaseline = 7;   // GUI pixels from the top of a line

// One Windows font, drawn without smoothing so that its own bitmaps are used.
class WindowsFont {
public:
    WindowsFont(wchar_t const* face, int size, int factor) : mSize(size), mFactor(factor) {
        mDc   = CreateCompatibleDC(nullptr);
        mFont = CreateFontW(-size, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            NONANTIALIASED_QUALITY, DEFAULT_PITCH, face);
        BITMAPINFO bi{};
        bi.bmiHeader.biSize        = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth       = cell();
        bi.bmiHeader.biHeight      = -cell();
        bi.bmiHeader.biPlanes      = 1;
        bi.bmiHeader.biBitCount    = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        mBitmap = CreateDIBSection(mDc, &bi, DIB_RGB_COLORS, reinterpret_cast<void**>(&mPixels), nullptr, 0);
        if (!mDc || !mFont || !mBitmap || !mPixels) return;
        mOldFont   = SelectObject(mDc, mFont);
        mOldBitmap = SelectObject(mDc, mBitmap);
        SetTextColor(mDc, RGB(255, 255, 255));
        SetBkMode(mDc, TRANSPARENT);
        TEXTMETRICW tm{};
        GetTextMetricsW(mDc, &tm);
        mAscent = tm.tmAscent;
        mOk = tm.tmHeight > 0;
    }
    ~WindowsFont() {
        if (mOldBitmap) SelectObject(mDc, mOldBitmap);
        if (mOldFont) SelectObject(mDc, mOldFont);
        if (mBitmap) DeleteObject(mBitmap);
        if (mFont) DeleteObject(mFont);
        if (mDc) DeleteDC(mDc);
    }
    WindowsFont(WindowsFont const&)            = delete;
    WindowsFont& operator=(WindowsFont const&) = delete;

    bool draw(ImWchar ch, int scale, PixelGlyph& out) {
        if (!mOk) return false;
        wchar_t const c = static_cast<wchar_t>(ch);
        WORD          index = 0xFFFF;
        if (GetGlyphIndicesW(mDc, &c, 1, &index, GGI_MARK_NONEXISTING_GLYPHS) != 1 || index == 0xFFFF) return false;
        SIZE size{};
        GetTextExtentPoint32W(mDc, &c, 1, &size);
        std::fill_n(mPixels, cell() * cell(), 0u);
        int const pad = mSize / 2; // room for glyphs that reach outside their cell
        TextOutW(mDc, pad, pad, &c, 1);
        GdiFlush();
        int x0 = cell(), y0 = cell(), x1 = -1, y1 = -1;
        for (int y = 0; y < cell(); ++y)
            for (int x = 0; x < cell(); ++x)
                if (mPixels[y * cell() + x] & 0xFF) x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
        out.advance = static_cast<float>(size.cx * mFactor);
        if (x1 < 0) return true; // blank, such as the ideographic space
        out.x = (x0 - pad) * mFactor;
        out.y = kBaseline * scale + (y0 - pad - mAscent) * mFactor;
        out.w = (x1 - x0 + 1) * mFactor;
        out.h = (y1 - y0 + 1) * mFactor;
        out.alpha.resize(static_cast<std::size_t>(out.w) * out.h);
        for (int y = 0; y < out.h; ++y)
            for (int x = 0; x < out.w; ++x)
                out.alpha[static_cast<std::size_t>(y) * out.w + x] = (mPixels[(y0 + y / mFactor) * cell() + x0 + x / mFactor] & 0xFF) ? 255 : 0;
        return true;
    }

private:
    int cell() const { return mSize * 2; }

    int            mSize, mFactor, mAscent = 0;
    bool           mOk = false;
    HDC            mDc = nullptr;
    HFONT          mFont = nullptr;
    HBITMAP        mBitmap = nullptr;
    HGDIOBJ        mOldFont = nullptr, mOldBitmap = nullptr;
    std::uint32_t* mPixels = nullptr;
};

// The smooth letters of Bedrock's own menus (Noto Sans), read from the player's installation. The first of the files that has a
// character draws it; ideographs are looked for in the font of the language first.
class MenuFont {
public:
    explicit MenuFont(bool chinese) : mChinese(chinese) {}
    bool draw(ImWchar ch, int scale, PixelGlyph& out) {
        static constexpr char const* kLatin[] = {"NotoSansMerged-Regular", "NotoSansJP-Regular", "NotoSansKR-Regular"};
        static constexpr char const* kJapanese[] = {"NotoSansJP-Regular", "NotoSansSC-Regular", "NotoSansTC-Regular", "NotoSansKR-Regular", "NotoSansMerged-Regular"};
        static constexpr char const* kChinese[] = {"NotoSansSC-Regular", "NotoSansTC-Regular", "NotoSansJP-Regular", "NotoSansKR-Regular", "NotoSansMerged-Regular"};
        auto const order = ch < 0x2E80 ? std::span<char const* const>(kLatin) : mChinese ? std::span<char const* const>(kChinese) : std::span<char const* const>(kJapanese);
        for (auto const* name : order) {
            auto const& face  = load(name);
            int const   index = face.data.empty() ? 0 : stbtt_FindGlyphIndex(&face.info, ch);
            if (!index) continue;
            float const s = stbtt_ScaleForMappingEmToPixels(&face.info, static_cast<float>(kEm * scale));
            int         advance = 0, bearing = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
            stbtt_GetGlyphHMetrics(&face.info, index, &advance, &bearing);
            out.advance = std::round(static_cast<float>(advance) * s);
            stbtt_GetGlyphBitmapBox(&face.info, index, s, s, &x0, &y0, &x1, &y1);
            if (x1 <= x0 || y1 <= y0) return true; // a space
            out.x = x0;
            out.y = kBaseline * scale + y0;
            out.w = x1 - x0;
            out.h = y1 - y0;
            out.alpha.resize(static_cast<std::size_t>(out.w) * out.h);
            stbtt_MakeGlyphBitmap(&face.info, out.alpha.data(), out.w, out.h, out.w, s, s, index);
            return true;
        }
        return false;
    }

private:
    static constexpr int kEm = 8; // GUI pixels
    struct Face {
        std::vector<unsigned char> data;
        stbtt_fontinfo             info{};
    };
    bool mChinese;

    // Read once, when a character first asks for it. The names of the files end in a number that changes with the game.
    static Face const& load(std::string const& name) {
        static std::map<std::string, Face> faces;
        if (auto it = faces.find(name); it != faces.end()) return it->second;
        auto&       face = faces[name];
        wchar_t     buf[MAX_PATH * 2];
        DWORD const n    = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
        auto        game = std::filesystem::path(std::wstring(buf, n)).parent_path();
        std::error_code error;
        for (auto const& entry : std::filesystem::directory_iterator(game / "data" / "gui" / "dist" / "hbui" / "fonts", error)) {
            auto const file = entry.path().filename().wstring();
            if (file.size() <= name.size() || !std::equal(name.begin(), name.end(), file.begin(), [](char a, wchar_t b) { return static_cast<wchar_t>(a) == b; })) continue;
            std::ifstream in(entry.path(), std::ios::binary);
            face.data.assign(std::istreambuf_iterator<char>(in), {});
            if (face.data.empty() || !stbtt_InitFont(&face.info, face.data.data(), stbtt_GetFontOffsetForIndex(face.data.data(), 0))) face.data.clear();
            break;
        }
        return face;
    }
};

// The letters Bedrock itself uses where its pixel font has none (Japanese, Chinese, Korean ...): the sheets glyph_XX.png of
// 256 characters each, read from the player's installation. A character is 16 x 16 pixels, half a GUI pixel each.
class GameSheets {
public:
    bool draw(ImWchar ch, int scale, PixelGlyph& out) {
        int const page = ch >> 8;
        if (page >= 0xE0 && page <= 0xF8) return false; // the game's pictures for buttons and the like
        auto const& sheet = load(page);
        if (sheet.alpha.empty()) return false;
        int const cell = sheet.side / 16, x0 = (ch & 15) * cell, y0 = ((ch >> 4) & 15) * cell;
        auto const at = [&](int x, int y) { return sheet.alpha[static_cast<std::size_t>(y0 + y) * sheet.side + x0 + x]; };
        int first = cell, last = -1;
        for (int y = 0; y < cell; ++y)
            for (int x = 0; x < cell; ++x)
                if (at(x, y) > 127) first = std::min(first, x), last = std::max(last, x);
        bool const wide = (ch >= 0x2E80 && ch <= 0x9FFF) || (ch >= 0xAC00 && ch <= 0xD7A3) || (ch >= 0xF900 && ch <= 0xFAFF) || (ch >= 0xFE30 && ch <= 0xFE4F)
                       || (ch >= 0xFF00 && ch <= 0xFF60) || (ch >= 0xFFE0 && ch <= 0xFFE6);
        if (last < 0 && !wide) return false;
        if (wide) first = 0, last = cell - 1; // as wide as each other; the rest as wide as they are
        int const side = 8 * scale; // screen pixels of a whole character
        out.advance = static_cast<float>(((last - first + 1) * 8 + cell - 1) / cell * scale + scale);
        out.w = std::max(1, (last - first + 1) * side / cell);
        out.h = side;
        out.x = out.y = 0;
        out.alpha.assign(static_cast<std::size_t>(out.w) * out.h, 0);
        for (int y = 0; y < out.h; ++y)
            for (int x = 0; x < out.w; ++x) { // the mean of what the screen pixel covers: sharp at even scales, even strokes at odd ones
                float const l = first + static_cast<float>(x) * cell / side, r = l + static_cast<float>(cell) / side;
                float const t = static_cast<float>(y) * cell / side, b = t + static_cast<float>(cell) / side;
                float       sum = 0, area = 0;
                for (int sy = static_cast<int>(t); sy < b && sy < cell; ++sy)
                    for (int sx = static_cast<int>(l); sx < r && sx < cell; ++sx) {
                        float const part = (std::min(r, sx + 1.f) - std::max(l, static_cast<float>(sx))) * (std::min(b, sy + 1.f) - std::max(t, static_cast<float>(sy)));
                        if (part <= 0) continue;
                        area += part;
                        if (at(sx, sy) > 127) sum += part;
                    }
                out.alpha[static_cast<std::size_t>(y) * out.w + x] = static_cast<std::uint8_t>(area > 0 ? 255 * sum / area + .5f : 0);
            }
        return true;
    }

private:
    struct Sheet {
        int                       side = 0;
        std::vector<std::uint8_t> alpha;
    };
    std::map<int, Sheet>       mSheets;
    std::vector<unsigned char> mArchive;
    bool                       mRead = false;

    static std::filesystem::path folder() {
        wchar_t     buf[MAX_PATH * 2];
        DWORD const n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
        auto        game = std::filesystem::path(std::wstring(buf, n)).parent_path();
        return game / "data" / "resource_packs" / "vanilla";
    }
    static std::vector<unsigned char> bytes(std::filesystem::path const& file) {
        std::ifstream in(file, std::ios::binary);
        if (!in) return {};
        return {std::istreambuf_iterator<char>(in), {}};
    }
    // Loose file, or a part of the archive the game keeps the folder in: a header of 16 bytes (the number of files at 8), 256 bytes
    // for each file (length of the name, name, place and size at 248), then the files.
    std::vector<unsigned char> file(std::string const& name) {
        if (auto loose = bytes(folder() / "font" / name); !loose.empty()) return loose;
        if (!mRead) mRead = true, mArchive = bytes(folder() / "__brarchive" / "font.brarchive");
        auto const number = [&](std::size_t p) { return static_cast<std::size_t>(mArchive[p] | mArchive[p + 1] << 8 | mArchive[p + 2] << 16 | static_cast<std::uint32_t>(mArchive[p + 3]) << 24); };
        if (mArchive.size() < 16) return {};
        std::size_t const count = number(8);
        if (count > 65536 || 16 + count * 256 > mArchive.size()) return {};
        std::size_t const body = 16 + count * 256;
        for (std::size_t i = 0; i < count; ++i) {
            std::size_t const head = 16 + i * 256, length = mArchive[head];
            if (length != name.size() || !std::equal(name.begin(), name.end(), mArchive.begin() + static_cast<std::ptrdiff_t>(head + 1))) continue;
            std::size_t const from = number(head + 248), size = number(head + 252);
            if (from > mArchive.size() - body || size > mArchive.size() - body - from) return {};
            auto const at = mArchive.begin() + static_cast<std::ptrdiff_t>(body + from);
            return {at, at + static_cast<std::ptrdiff_t>(size)};
        }
        return {};
    }
    Sheet const& load(int page) {
        if (auto it = mSheets.find(page); it != mSheets.end()) return it->second;
        auto&                 sheet = mSheets[page];
        static constexpr char kHex[] = "0123456789ABCDEF";
        auto png = file(std::string("glyph_") + kHex[page >> 4] + kHex[page & 15] + ".png");
        if (png.empty()) return sheet;
        bool const             com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        IWICImagingFactory*    factory{};
        IWICStream*            stream{};
        IWICBitmapDecoder*     decoder{};
        IWICBitmapFrameDecode* frame{};
        IWICFormatConverter*   image{};
        UINT                   w = 0, h = 0;
        if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->CreateStream(&stream))
            && SUCCEEDED(stream->InitializeFromMemory(png.data(), static_cast<DWORD>(png.size())))
            && SUCCEEDED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) && SUCCEEDED(decoder->GetFrame(0, &frame))
            && SUCCEEDED(factory->CreateFormatConverter(&image))
            && SUCCEEDED(image->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))
            && SUCCEEDED(image->GetSize(&w, &h)) && w == h && w >= 16 && w <= 1024 && w % 16 == 0) {
            std::vector<std::uint8_t> rgba(static_cast<std::size_t>(w) * h * 4);
            if (SUCCEEDED(image->CopyPixels(nullptr, w * 4, static_cast<UINT>(rgba.size()), rgba.data()))) {
                sheet.side = static_cast<int>(w);
                sheet.alpha.resize(static_cast<std::size_t>(w) * h);
                for (std::size_t i = 0; i < sheet.alpha.size(); ++i) sheet.alpha[i] = rgba[i * 4 + 3];
            }
        }
        auto const drop = [](IUnknown* one) {
            if (one) one->Release();
        };
        drop(image), drop(frame), drop(decoder), drop(stream), drop(factory);
        if (com) CoUninitialize();
        return sheet;
    }
};

} // namespace

std::vector<unsigned char> readGameFont() {
    wchar_t     buf[MAX_PATH * 2];
    DWORD const n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    std::ifstream in(std::filesystem::path(std::wstring(buf, n)).parent_path() / "data" / "fonts" / "Mojangles.ttf", std::ios::binary);
    if (!in) return {};
    return {std::istreambuf_iterator<char>(in), {}};
}

std::vector<PixelGlyph> pixelGlyphs(std::vector<unsigned char> const& gameFont, int scale, ImWchar const* ranges, bool chinese) {
    std::vector<PixelGlyph> out;
    stbtt_fontinfo          game;
    if (gameFont.empty() || !stbtt_InitFont(&game, gameFont.data(), stbtt_GetFontOffsetForIndex(gameFont.data(), 0))) return out;

    // An ideograph is 8 GUI pixels wide: a bitmap size the Windows fonts have, times a whole number.
    static constexpr struct { int size, factor; } kSizes[] = {{9, 1}, {16, 1}, {12, 2}, {16, 2}, {13, 3}, {16, 3}};
    auto const [size, factor] = kSizes[std::clamp(scale, 1, 6) - 1];
    WindowsFont ja(L"MS Gothic", size, factor), zh(L"SimSun", size, factor);
    MenuFont menu(chinese);
    static GameSheets sheets; // the Windows fonts only where the game has no letter
    WindowsFont& first  = chinese ? zh : ja;
    WindowsFont& second = chinese ? ja : zh;

    float const s = static_cast<float>(scale) / kUnits;
    for (ImWchar const* r = ranges; r[0] && r[1]; r += 2) {
        for (unsigned c = std::max<unsigned>(r[0], 0x20); c <= r[1]; ++c) {
            PixelGlyph g;
            g.ch = static_cast<ImWchar>(c);
            if (menu.draw(g.ch, scale, g)) {
                // the letters of the game's menus
            } else if (int const index = stbtt_FindGlyphIndex(&game, static_cast<int>(c))) {
                int advance = 0, bearing = 0;
                stbtt_GetGlyphHMetrics(&game, index, &advance, &bearing);
                g.advance = std::round(static_cast<float>(advance) * s);
                if (c == ' ' || c == 0xA0) {
                    g.advance = static_cast<float>(4 * scale);
                } else {
                    // the outlines start half a font pixel in: shift them onto whole pixels
                    float const shift = (scale & 1) ? 0.5f : 0.0f;
                    int x0, y0, x1, y1;
                    stbtt_GetGlyphBitmapBoxSubpixel(&game, index, s, s, shift, 0, &x0, &y0, &x1, &y1);
                    if (x1 > x0 && y1 > y0) {
                        g.x = x0 - (scale + 1) / 2;
                        g.y = kBaseline * scale + y0;
                        g.w = x1 - x0;
                        g.h = y1 - y0;
                        g.alpha.resize(static_cast<std::size_t>(g.w) * g.h);
                        stbtt_MakeGlyphBitmapSubpixel(&game, g.alpha.data(), g.w, g.h, g.w, s, s, shift, 0, index);
                    }
                }
            } else if (!sheets.draw(g.ch, scale, g) && !first.draw(g.ch, scale, g) && !second.draw(g.ch, scale, g)) {
                continue;
            }
            out.push_back(std::move(g));
            if (c == 0xFFFF) break;
        }
    }
    return out;
}

} // namespace atlas::client::gfx
