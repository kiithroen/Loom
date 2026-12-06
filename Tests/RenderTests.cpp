// 2계층 그리기 GPU 테스트: HDR 캔버스(RGBA16F 선형)와 표준 스프라이트 셰이더(sRGB 변환·이미시브·외곽선).
// 숨긴 창으로 데스크톱 GL 컨텍스트를 만들고, 그린 결과를 GPU 에서 읽어 기대값과 비교한다

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "Framework/App.h"
#include "Framework/SceneShader.h"
#include "TestSupport.h"
#include "raylib.h"
#include "rlgl.h"

namespace {

using framework::Canvas;
using framework::SpriteMaterial;

bool SameColor(Color a, Color b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }

std::string ColorText(Color c) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "(%d,%d,%d,%d)", c.r, c.g, c.b, c.a);
    return buf;
}

Texture2D LoadPixels(std::vector<Color>& pixels, int width, int height) {
    Image image{pixels.data(), width, height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    Texture2D texture = LoadTextureFromImage(image);
    SetTextureFilter(texture, TEXTURE_FILTER_POINT);
    return texture;
}

// 렌더 텍스처를 GPU 에서 읽으면 GL 원점(아래)부터 줄이 온다. raylib 그리기 좌표(위가 0)로 뒤집어 돌려준다
template <typename Pixel>
std::vector<Pixel> ReadTexture(const Texture2D& texture) {
    const int w = texture.width;
    const int h = texture.height;
    const auto* data = static_cast<const Pixel*>(rlReadTexturePixels(texture.id, w, h, texture.format));
    std::vector<Pixel> out(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            out[static_cast<size_t>(y) * w + x] = data[static_cast<size_t>(h - 1 - y) * w + x];
        }
    }
    MemFree(const_cast<Pixel*>(data));
    return out;
}

// 캔버스를 같은 크기의 RGBA8 렌더 텍스처에 출력해(선형 → sRGB) 8비트 값으로 읽는다
std::vector<Color> PresentedPixels(const Canvas& canvas) {
    RenderTexture2D out = LoadRenderTexture(canvas.Width(), canvas.Height());
    BeginTextureMode(out);
    canvas.PresentTo(canvas.Width(), canvas.Height(), BLACK, true);
    EndTextureMode();
    std::vector<Color> pixels = ReadTexture<Color>(out.texture);
    UnloadRenderTexture(out);
    return pixels;
}

struct Half4 {
    uint16_t r, g, b, a;
};

float HalfToFloat(uint16_t h) {
    const int exponent = (h >> 10) & 0x1f;
    const int mantissa = h & 0x3ff;
    float v = 0.0f;
    if (exponent == 0) {
        v = std::ldexp(static_cast<float>(mantissa), -24);
    } else if (exponent == 31) {
        v = mantissa != 0 ? NAN : INFINITY;
    } else {
        v = std::ldexp(static_cast<float>(mantissa | 0x400), exponent - 25);
    }
    return (h & 0x8000) != 0 ? -v : v;
}

float Lin(unsigned char c) { return framework::SrgbToLinear(c / 255.0f); }

// 한 채널 단계(0~255)를 채널 c(0 빨강, 1 초록, 2 파랑, 3 회색)에 담은 색
Color LevelColor(int channel, int level) {
    const auto v = static_cast<unsigned char>(level);
    switch (channel) {
    case 0: return {v, 0, 0, 255};
    case 1: return {0, v, 0, 255};
    case 2: return {0, 0, v, 255};
    default: return {v, v, v, 255};
    }
}

// 불투명 팔레트 색은 선형 변환·RGBA16F·출력 변환을 거쳐도 원래 8비트 값으로 돌아와야 한다.
// 모든 채널 단계를 텍스처 경로(위 4줄)와 정점 색 경로(아래 4줄)로 그려 정확히 비교한다
bool TestPaletteRoundtrip(std::string& error) {
    constexpr int kW = 256;
    Canvas canvas(kW, 8, true);
    std::vector<Color> texels(kW * 4);
    for (int c = 0; c < 4; ++c) {
        for (int i = 0; i < kW; ++i) {
            texels[c * kW + i] = LevelColor(c, i);
        }
    }
    Texture2D texture = LoadPixels(texels, kW, 4);

    canvas.Begin();
    framework::ClearCanvas(BLACK);
    framework::DrawSprite(texture, {0, 0, kW, 4}, {0, 0, kW, 4}, {0, 0}, 0.0f, WHITE);
    for (int c = 0; c < 4; ++c) {
        for (int i = 0; i < kW; ++i) {
            DrawRectangle(i, 4 + c, 1, 1, LevelColor(c, i));
        }
    }
    canvas.End();
    const std::vector<Color> pixels = PresentedPixels(canvas);
    UnloadTexture(texture);

    int mismatches = 0;
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < kW; ++x) {
            const Color expected = LevelColor(y % 4, x);
            const Color actual = pixels[static_cast<size_t>(y) * kW + x];
            if (!SameColor(expected, actual)) {
                if (mismatches == 0) {
                    error = "(" + std::to_string(x) + "," + std::to_string(y) + ") 기대 " + ColorText(expected) +
                            " 실제 " + ColorText(actual);
                }
                ++mismatches;
            }
        }
    }
    if (mismatches > 0) {
        error += ", 어긋난 픽셀 " + std::to_string(mismatches) + "개";
        return false;
    }
    return true;
}

// 출력은 알베도 × 틴트 + 이미시브 × 세기(선형)이고 1.0 을 넘는 값이 버퍼에 남아야 한다.
// 머티리얼을 바꿀 때 모아 둔 그리기를 먼저 보내지 않으면 앞 픽셀에 다음 머티리얼이 묻는다
bool TestEmissive(std::string& error) {
    constexpr int kW = 5;
    Canvas canvas(kW, 1, true);
    const Color base = {90, 160, 230, 255};
    const Color albedo = {200, 120, 40, 255};
    const Color tint = {180, 220, 90, 255};
    SpriteMaterial glowA;
    glowA.emissive = {255, 64, 16, 255};
    glowA.emissiveIntensity = 4.0f;
    SpriteMaterial glowB;
    glowB.emissive = {32, 200, 255, 255};
    glowB.emissiveIntensity = 2.5f;
    std::vector<Color> texel = {albedo};
    Texture2D texture = LoadPixels(texel, 1, 1);

    canvas.Begin();
    framework::ClearCanvas(BLACK);
    DrawRectangle(0, 0, 1, 1, base);
    framework::SetSpriteMaterial(glowA);
    DrawRectangle(1, 0, 1, 1, base);
    framework::SetSpriteMaterial(glowB);
    DrawRectangle(2, 0, 1, 1, base);
    framework::DrawSprite(texture, {0, 0, 1, 1}, {3, 0, 1, 1}, {0, 0}, 0.0f, tint);
    framework::ResetSpriteMaterial();
    DrawRectangle(4, 0, 1, 1, base);
    canvas.End();
    const std::vector<Half4> pixels = ReadTexture<Half4>(canvas.ColorTexture());
    UnloadTexture(texture);

    auto glow = [](const SpriteMaterial& m, int ch) {
        const unsigned char c = ch == 0 ? m.emissive.r : ch == 1 ? m.emissive.g : m.emissive.b;
        return Lin(c) * m.emissiveIntensity;
    };
    auto channel = [](Color c, int ch) { return ch == 0 ? c.r : ch == 1 ? c.g : c.b; };
    float expected[kW][3];
    for (int ch = 0; ch < 3; ++ch) {
        const float b = Lin(channel(base, ch));
        expected[0][ch] = b;
        expected[1][ch] = b + glow(glowA, ch);
        expected[2][ch] = b + glow(glowB, ch);
        expected[3][ch] = Lin(channel(albedo, ch)) * Lin(channel(tint, ch)) + glow(glowB, ch);
        expected[4][ch] = b;
    }
    float brightest = 0.0f;
    for (int x = 0; x < kW; ++x) {
        const uint16_t raw[3] = {pixels[x].r, pixels[x].g, pixels[x].b};
        for (int ch = 0; ch < 3; ++ch) {
            const float actual = HalfToFloat(raw[ch]);
            brightest = std::fmax(brightest, actual);
            // 반정밀도 가수 10비트의 반올림 오차
            const float tolerance = 1e-4f + std::fabs(expected[x][ch]) * 2e-3f;
            if (!(std::fabs(actual - expected[x][ch]) <= tolerance)) {
                error = "픽셀 " + std::to_string(x) + " 채널 " + std::to_string(ch) + " 기대 " +
                        std::to_string(expected[x][ch]) + " 실제 " + std::to_string(actual);
                return false;
            }
        }
    }
    if (brightest <= 1.0f) {
        error = "1.0 을 넘는 값이 버퍼에 남지 않았다";
        return false;
    }
    return true;
}

// 외곽선은 불투명 텍셀의 상하좌우 바깥 한 텍셀에 그린다. src 바깥(옆 스프라이트, 텍스처 밖)은 투명으로 보고,
// 뒤집기·확대에서도 같은 모양이어야 한다. 배경은 ClearCanvas 색이 sRGB 그대로 돌아와야 한다
bool TestOutline(std::string& error) {
    constexpr int kAtlasW = 8;
    constexpr int kAtlasH = 4;
    // 스프라이트 A(0,0,4,4)의 불투명 텍셀. 오른쪽 끝 텍셀 옆은 아틀라스에서 불투명한 스프라이트 B(4,0,4,4)다
    const char* kMask[4] = {"...#", ".##.", ".##.", "...."};
    const Color body = {0, 255, 0, 255};
    const Color neighbor = {255, 0, 0, 255};
    const Color outline = {255, 0, 255, 255};
    const Color background = {20, 40, 60, 255};
    std::vector<Color> texels(kAtlasW * kAtlasH, Color{0, 0, 0, 0});
    for (int y = 0; y < kAtlasH; ++y) {
        for (int x = 0; x < 4; ++x) {
            if (kMask[y][x] == '#') {
                texels[y * kAtlasW + x] = body;
            }
            texels[y * kAtlasW + 4 + x] = neighbor;
        }
    }
    Texture2D texture = LoadPixels(texels, kAtlasW, kAtlasH);

    struct Placement {
        int x, y, scale;
        bool flipX;
    };
    const Placement placements[] = {{2, 2, 1, false}, {10, 2, 1, true}, {18, 3, 2, false}};
    constexpr int kW = 32;
    constexpr int kH = 16;
    Canvas canvas(kW, kH, true);
    SpriteMaterial material;
    material.outline = outline;
    material.outlineIntensity = 1.0f;

    canvas.Begin();
    framework::ClearCanvas(background);
    framework::SetSpriteMaterial(material);
    for (const Placement& p : placements) {
        const auto size = static_cast<float>(4 * p.scale);
        framework::DrawSprite(texture, {0, 0, p.flipX ? -4.0f : 4.0f, 4}, {static_cast<float>(p.x), static_cast<float>(p.y), size, size},
                              {0, 0}, 0.0f, WHITE);
    }
    framework::ResetSpriteMaterial();
    canvas.End();
    const std::vector<Color> pixels = PresentedPixels(canvas);
    UnloadTexture(texture);

    auto opaque = [&](int sx, int sy) { return sx >= 0 && sx < 4 && sy >= 0 && sy < 4 && kMask[sy][sx] == '#'; };
    int mismatches = 0;
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            Color expected = background;
            for (const Placement& p : placements) {
                // 넓힌 사각형은 스프라이트 바깥 한 텍셀까지다
                const int gx = static_cast<int>(std::floor(static_cast<float>(x - p.x) / p.scale));
                const int gy = static_cast<int>(std::floor(static_cast<float>(y - p.y) / p.scale));
                if (gx < -1 || gx > 4 || gy < -1 || gy > 4) {
                    continue;
                }
                const int sx = p.flipX ? 3 - gx : gx;
                if (opaque(sx, gy)) {
                    expected = body;
                } else if (opaque(sx - 1, gy) || opaque(sx + 1, gy) || opaque(sx, gy - 1) || opaque(sx, gy + 1)) {
                    expected = outline;
                }
            }
            const Color actual = pixels[static_cast<size_t>(y) * kW + x];
            if (!SameColor(expected, actual)) {
                if (mismatches == 0) {
                    error = "(" + std::to_string(x) + "," + std::to_string(y) + ") 기대 " + ColorText(expected) +
                            " 실제 " + ColorText(actual);
                }
                ++mismatches;
            }
        }
    }
    if (mismatches > 0) {
        error += ", 어긋난 픽셀 " + std::to_string(mismatches) + "개";
        return false;
    }
    return true;
}

bool NoWindow(std::string& error) {
    error = "숨긴 창의 그래픽 컨텍스트를 만들지 못했다";
    return false;
}

}  // namespace

void RunRenderTests(int& passed, int& failed) {
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(64, 64, "loom render tests");
    if (!IsWindowReady()) {
        RunTest("Render/window", NoWindow, passed, failed);
        return;
    }
    RunTest("Render/palette_roundtrip", TestPaletteRoundtrip, passed, failed);
    RunTest("Render/emissive", TestEmissive, passed, failed);
    RunTest("Render/outline", TestOutline, passed, failed);
    CloseWindow();
}
