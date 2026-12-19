#include "gfx/PixelFont.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>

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
    WindowsFont& first  = chinese ? zh : ja;
    WindowsFont& second = chinese ? ja : zh;

    float const s = static_cast<float>(scale) / kUnits;
    for (ImWchar const* r = ranges; r[0] && r[1]; r += 2) {
        for (unsigned c = std::max<unsigned>(r[0], 0x20); c <= r[1]; ++c) {
            PixelGlyph g;
            g.ch = static_cast<ImWchar>(c);
            if (int const index = stbtt_FindGlyphIndex(&game, static_cast<int>(c))) {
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
            } else if (!first.draw(g.ch, scale, g) && !second.draw(g.ch, scale, g)) {
                continue;
            }
            out.push_back(std::move(g));
            if (c == 0xFFFF) break;
        }
    }
    return out;
}

} // namespace atlas::client::gfx
