#include "Framework/DebugFont.h"

#include <algorithm>
#include <string>
#include <vector>

#include "Framework/AssetDir.h"

namespace framework {
namespace {

// 글꼴을 못 실었을 때 쓰는 raylib 기본 글꼴 크기(DrawText 의 크기 인자)
constexpr int kFallbackSize = 10;
// 아틀라스에서 글리프 사이에 두는 빈 텍셀. 점 필터로 정수 배만 그리므로 한 텍셀이면 옆 글리프가 번지지 않는다
constexpr int kGlyphPadding = 1;

Font g_font{};
bool g_loaded = false;

// 글리프를 들어온 순서대로 kDebugFontAtlasWidth 폭의 줄에 이어 담은 GRAY_ALPHA 아틀라스(회색 255, 알파는 글리프 값)를 만들고
// recs 에 글리프마다 패딩을 뺀 자리를 적는다. 높이는 담은 만큼이다(2의 거듭제곱이 아니다). raylib 의 GenImageFontAtlas 는
// 한글 음절 전부를 담으면 폭을 4096 으로 잡아 GLES·WebGL 이 보장하는 텍스처 크기를 넘는다
Image PackAtlas(const GlyphInfo* glyphs, int count, Rectangle* recs) {
    int x = kGlyphPadding;
    int y = kGlyphPadding;
    int rowHeight = 0;
    for (int i = 0; i < count; ++i) {
        const int w = glyphs[i].image.width;
        const int h = glyphs[i].image.height;
        if (x + w + kGlyphPadding > kDebugFontAtlasWidth) {
            x = kGlyphPadding;
            y += rowHeight + kGlyphPadding;
            rowHeight = 0;
        }
        recs[i] = {static_cast<float>(x), static_cast<float>(y), static_cast<float>(w), static_cast<float>(h)};
        x += w + kGlyphPadding;
        rowHeight = std::max(rowHeight, h);
    }
    const int height = y + rowHeight + kGlyphPadding;
    auto* pixels = static_cast<unsigned char*>(MemAlloc(static_cast<unsigned int>(kDebugFontAtlasWidth * height * 2)));
    for (int i = 0; i < count; ++i) {
        const auto* src = static_cast<const unsigned char*>(glyphs[i].image.data);
        const int gx = static_cast<int>(recs[i].x);
        const int gy = static_cast<int>(recs[i].y);
        for (int py = 0; py < glyphs[i].image.height; ++py) {
            for (int px = 0; px < glyphs[i].image.width; ++px) {
                unsigned char* dst = pixels + (static_cast<size_t>(gy + py) * kDebugFontAtlasWidth + gx + px) * 2;
                dst[0] = 255;
                dst[1] = src[py * glyphs[i].image.width + px];
            }
        }
    }
    return Image{pixels, kDebugFontAtlasWidth, height, 1, PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA};
}

// 싣는 코드 포인트 범위(양 끝 포함)
std::vector<int> DebugCodepoints() {
    constexpr int kRanges[][2] = {
        {0x0020, 0x007E},  // ASCII
        {0x00A0, 0x00FF},  // 라틴-1 보충(·, × 등)
        {0x2010, 0x2027},  // 일반 구두점(…, ‘’ “” 등)
        {0x2190, 0x2193},  // 화살표
        {0x3131, 0x318E},  // 한글 호환 자모
        {0xAC00, 0xD7A3},  // 한글 음절
    };
    std::vector<int> codepoints;
    for (const auto& range : kRanges) {
        for (int c = range[0]; c <= range[1]; ++c) {
            codepoints.push_back(c);
        }
    }
    return codepoints;
}

}  // namespace

bool LoadDebugFont() {
    if (g_loaded) {
        return true;
    }
    const std::string path = (FrameworkAssetRoot() / "Fonts" / "neodgm.ttf").string();
    int dataSize = 0;
    unsigned char* data = LoadFileData(path.c_str(), &dataSize);
    if (data == nullptr) {
        TraceLog(LOG_WARNING, "FONT: debug font not found (%s), using the default font", path.c_str());
        return false;
    }
    std::vector<int> codepoints = DebugCodepoints();
    // raylib 은 글꼴에 있는 글자의 글리프만 앞에서부터 채워 돌려주고 그 수를 found 에 넣는다
    int found = 0;
    GlyphInfo* glyphs = LoadFontData(data, dataSize, kDebugFontSize, codepoints.data(),
                                     static_cast<int>(codepoints.size()), FONT_DEFAULT, &found);
    UnloadFileData(data);
    if (glyphs == nullptr) {
        TraceLog(LOG_WARNING, "FONT: failed to read the debug font (%s), using the default font", path.c_str());
        return false;
    }

    // 그림 없는 글리프도 빼서 글꼴에 없는 글자와 함께 raylib 이 '?' 로 그리게 한다. raylib 은 공백에도 빈 그림을 만든다.
    // Neo둥근모는 16px 에 맞춘 외곽선이라 이 크기로 래스터화하면 회색 없이 0·255 만 나온다
    int count = 0;
    for (int i = 0; i < found; ++i) {
        if (glyphs[i].image.data != nullptr) {
            glyphs[count++] = glyphs[i];
        }
    }
    if (count == 0) {
        UnloadFontData(glyphs, found);
        TraceLog(LOG_WARNING, "FONT: debug font has no glyphs");
        return false;
    }

    auto* recs = static_cast<Rectangle*>(MemAlloc(static_cast<unsigned int>(count * sizeof(Rectangle))));
    Image atlas = PackAtlas(glyphs, count, recs);
    // 그리기는 아틀라스만 쓴다. 글리프마다 따로 든 그림(ImageDrawText 용)은 지워 메모리를 아낀다
    for (int i = 0; i < count; ++i) {
        UnloadImage(glyphs[i].image);
        glyphs[i].image = Image{};
    }
    g_font.baseSize = kDebugFontSize;
    g_font.glyphCount = count;
    g_font.glyphPadding = kGlyphPadding;
    g_font.glyphs = glyphs;
    g_font.recs = recs;
    g_font.texture = LoadTextureFromImage(atlas);
    UnloadImage(atlas);
    if (g_font.texture.id == 0) {
        MemFree(recs);
        MemFree(glyphs);
        g_font = Font{};
        TraceLog(LOG_WARNING, "FONT: failed to upload debug font atlas");
        return false;
    }
    SetTextureFilter(g_font.texture, TEXTURE_FILTER_POINT);
    g_loaded = true;
    TraceLog(LOG_INFO, "FONT: debug font loaded (%d glyphs, atlas %dx%d)", count, g_font.texture.width, g_font.texture.height);
    return true;
}

void UnloadDebugFont() {
    if (!g_loaded) {
        return;
    }
    UnloadFont(g_font);
    g_font = Font{};
    g_loaded = false;
}

bool IsDebugFontLoaded() { return g_loaded; }

Font GetDebugFont() { return g_loaded ? g_font : GetFontDefault(); }

void DrawDebugText(const char* text, int x, int y, Color color, int scale) {
    if (!g_loaded) {
        DrawText(text, x, y, kFallbackSize * scale, color);
        return;
    }
    DrawTextEx(g_font, text, {static_cast<float>(x), static_cast<float>(y)}, static_cast<float>(kDebugFontSize * scale), 0.0f,
               color);
}

int MeasureDebugText(const char* text, int scale) {
    if (!g_loaded) {
        return MeasureText(text, kFallbackSize * scale);
    }
    return static_cast<int>(MeasureTextEx(g_font, text, static_cast<float>(kDebugFontSize * scale), 0.0f).x);
}

int DebugTextHeight(int scale) { return (g_loaded ? kDebugFontSize : kFallbackSize) * scale; }

}  // namespace framework
