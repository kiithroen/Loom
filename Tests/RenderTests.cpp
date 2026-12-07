// 2계층 그리기 GPU 테스트: HDR 캔버스(RGBA16F 선형), 표준 스프라이트 셰이더(sRGB 변환·이미시브·발광 텍셀·외곽선·림 라이트),
// 후처리(블룸·최종 패스·비네트·색 보정 LUT), LDR 캔버스의 CRT 출력. 숨긴 창으로 데스크톱 GL 컨텍스트를 만들고, 그린 결과를 GPU 에서 읽어 기대값과 비교한다

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "Framework/App.h"
#include "Framework/DebugFont.h"
#include "Framework/GraphicsBaseline.h"
#include "Framework/SceneShader.h"
#include "Framework/SpriteAnimDraw.h"
#include "Framework/SpriteGlow.h"
#include "Framework/Synth.h"
#include "TestSupport.h"
#include "raylib.h"
#include "rlgl.h"

namespace {

using framework::Canvas;
using framework::PostFxSettings;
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

// 블룸을 만든 뒤 캔버스를 scale 배 크기의 RGBA8 렌더 텍스처에 출력해(최종 패스) 8비트 값으로 읽는다
std::vector<Color> PresentedPixels(Canvas& canvas, int scale = 1) {
    canvas.ApplyPostFx();
    const int w = canvas.Width() * scale;
    const int h = canvas.Height() * scale;
    RenderTexture2D out = LoadRenderTexture(w, h);
    BeginTextureMode(out);
    canvas.PresentTo(w, h, BLACK, true);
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
// 모든 채널 단계를 텍스처 경로(위 4줄)와 정점 색 경로(아래 4줄)로 그려 정확히 비교한다. 최종 패스의 디더 노이즈는
// 화면 픽셀 위치로 정해지므로 크게 늘려 출력해 단계마다 노이즈 값의 양 끝까지 거치게 한다
bool TestPaletteRoundtrip(std::string& error) {
    constexpr int kW = 256;
    constexpr int kScale = 16;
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
    UnloadTexture(texture);

    // 블룸은 켠 채로 둔다(기본 설정). 1.0 이하 값은 블룸에 하나도 남지 않아야 한다
    const std::vector<Color> pixels = PresentedPixels(canvas, kScale);
    int mismatches = 0;
    for (int y = 0; y < 8 * kScale; ++y) {
        for (int x = 0; x < kW * kScale; ++x) {
            const Color expected = LevelColor((y / kScale) % 4, x / kScale);
            const Color actual = pixels[static_cast<size_t>(y) * kW * kScale + x];
            if (!SameColor(expected, actual)) {
                if (mismatches == 0) {
                    error = "화면 (" + std::to_string(x) + "," + std::to_string(y) + ") 기대 " + ColorText(expected) +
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

// 출력은 알베도 × 틴트 × 밝기 + 이미시브 × 세기(선형)이고 1.0 을 넘는 값이 버퍼에 남아야 한다.
// 머티리얼을 바꿀 때 모아 둔 그리기를 먼저 보내지 않으면 앞 픽셀에 다음 머티리얼이 묻는다
bool TestEmissive(std::string& error) {
    constexpr int kW = 6;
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
    // 밝기만 다른 머티리얼로 바꿔도 배치가 끊겨야 한다
    SpriteMaterial brightB = glowB;
    brightB.brightness = 3.0f;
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
    framework::SetSpriteMaterial(brightB);
    framework::DrawSprite(texture, {0, 0, 1, 1}, {4, 0, 1, 1}, {0, 0}, 0.0f, tint);
    framework::ResetSpriteMaterial();
    DrawRectangle(5, 0, 1, 1, base);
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
        expected[4][ch] = Lin(channel(albedo, ch)) * Lin(channel(tint, ch)) * brightB.brightness + glow(glowB, ch);
        expected[5][ch] = b;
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

// 알파 255 - n 텍셀은 불투명 발광 텍셀이다: 알베도에 발광 배율을 곱하고(머티리얼 밝기와도 곱한다) 배경이 비치지 않는다.
// 발광 표시 범위 밖 알파는 보통 반투명이고, 외곽선은 발광 텍셀을 불투명으로 본다
bool TestGlowTexel(std::string& error) {
    constexpr int kW = 8;
    constexpr int kH = 3;
    const Color albedo = {200, 150, 60, 255};
    const Color background = {40, 80, 120, 255};
    const Color outline = {255, 0, 255, 255};
    // 텍셀 0 보통 불투명, 1 가장 약한 발광, 2 가장 센 발광, 3 반투명
    const unsigned char alphas[] = {255, framework::GlowAlpha(1), framework::GlowAlpha(framework::kGlowLevels), 128};
    std::vector<Color> texels;
    for (unsigned char a : alphas) {
        texels.push_back({albedo.r, albedo.g, albedo.b, a});
    }
    Texture2D texture = LoadPixels(texels, static_cast<int>(texels.size()), 1);
    SpriteMaterial bright;
    bright.brightness = 2.0f;
    SpriteMaterial outlined;
    outlined.outline = outline;
    outlined.outlineIntensity = 1.0f;
    auto draw = [&](int texel, int x, int y) {
        framework::DrawSprite(texture, {static_cast<float>(texel), 0, 1, 1}, {static_cast<float>(x), static_cast<float>(y), 1, 1},
                              {0, 0}, 0.0f, WHITE);
    };

    Canvas canvas(kW, kH, true);
    canvas.Begin();
    framework::ClearCanvas(background);
    for (int i = 0; i < 4; ++i) {
        draw(i, i, 1);
    }
    framework::SetSpriteMaterial(bright);
    draw(2, 4, 1);
    framework::SetSpriteMaterial(outlined);
    draw(2, 6, 1);
    framework::ResetSpriteMaterial();
    canvas.End();
    const std::vector<Half4> pixels = ReadTexture<Half4>(canvas.ColorTexture());
    UnloadTexture(texture);

    auto channel = [](Color c, int ch) { return ch == 0 ? c.r : ch == 1 ? c.g : c.b; };
    auto expectedAt = [&](int x, int y, int ch) {
        const float body = Lin(channel(albedo, ch));
        const float bg = Lin(channel(background, ch));
        const float strongest = framework::GlowMultiplier(alphas[2]);
        if (y == 1 && x < 4) {
            if (x == 3) {
                const float a = alphas[3] / 255.0f;
                return body * a + bg * (1.0f - a);
            }
            return body * framework::GlowMultiplier(alphas[x]);
        }
        if (y == 1 && x == 4) {
            return body * strongest * bright.brightness;
        }
        if (y == 1 && x == 6) {
            return body * strongest;
        }
        if ((y == 1 && (x == 5 || x == 7)) || (x == 6 && y != 1)) {
            return Lin(channel(outline, ch)) * outlined.outlineIntensity;
        }
        return bg;
    };
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            const Half4& px = pixels[static_cast<size_t>(y) * kW + x];
            const uint16_t raw[3] = {px.r, px.g, px.b};
            for (int ch = 0; ch < 3; ++ch) {
                const float expected = expectedAt(x, y, ch);
                const float actual = HalfToFloat(raw[ch]);
                const float tolerance = 1e-4f + std::fabs(expected) * 2e-3f;
                if (!(std::fabs(actual - expected) <= tolerance)) {
                    error = "(" + std::to_string(x) + "," + std::to_string(y) + ") 채널 " + std::to_string(ch) + " 기대 " +
                            std::to_string(expected) + " 실제 " + std::to_string(actual);
                    return false;
                }
            }
        }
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

float EncodeSrgb(float c) { return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f; }

int Expected8(float linear) {
    const float v = EncodeSrgb(std::fmin(std::fmax(linear, 0.0f), 1.0f));
    return static_cast<int>(std::lround(v * 255.0f));
}

// 최종 패스는 1.0 을 넘는 값을 채널마다 따로 자른다(색 비율을 지키지 않아 주황이 노랑·흰색 쪽으로 간다). 이미시브로
// 1.0 을 넘긴 색은 기준 식과 맞는지(최종 패스의 노이즈와 반정밀도 오차로 1 단계까지 허용), 팔레트 색은 정확히 그대로인지
// 본다. 블룸은 끈다
bool TestClamp(std::string& error) {
    const Color hues[] = {{255, 120, 30, 255}, {60, 200, 255, 255}, {180, 80, 255, 255}, {255, 255, 255, 255}};
    const float intensities[] = {0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f};
    const Color palette[] = {{31, 40, 46, 255}, {128, 128, 128, 255}, {255, 255, 255, 255}, {255, 0, 0, 255}};
    constexpr int kHdrCount = 4 * 6;
    constexpr int kW = kHdrCount + 4;
    Canvas canvas(kW, 1, true);

    canvas.Begin();
    framework::ClearCanvas(BLACK);
    int x = 0;
    for (const Color& hue : hues) {
        for (const float k : intensities) {
            SpriteMaterial glow;
            glow.emissive = hue;
            glow.emissiveIntensity = k;
            framework::SetSpriteMaterial(glow);
            DrawRectangle(x++, 0, 1, 1, BLACK);
        }
    }
    framework::ResetSpriteMaterial();
    for (const Color& c : palette) {
        DrawRectangle(x++, 0, 1, 1, c);
    }
    canvas.End();
    // 기준 식의 입력은 버퍼에 실제로 들어간 반정밀도 값이다
    const std::vector<Half4> hdr = ReadTexture<Half4>(canvas.ColorTexture());

    PostFxSettings settings;
    settings.bloom = false;
    canvas.SetPostFx(settings);
    const std::vector<Color> pixels = PresentedPixels(canvas);
    for (int i = 0; i < kW; ++i) {
        const float c[3] = {HalfToFloat(hdr[i].r), HalfToFloat(hdr[i].g), HalfToFloat(hdr[i].b)};
        const int actual[3] = {pixels[i].r, pixels[i].g, pixels[i].b};
        const bool paletteExact = i >= kHdrCount;
        const Color& original = palette[std::max(0, i - kHdrCount)];
        const int originals[3] = {original.r, original.g, original.b};
        for (int ch = 0; ch < 3; ++ch) {
            const int expected = paletteExact ? originals[ch] : Expected8(c[ch]);
            const int tolerance = paletteExact ? 0 : 1;
            if (std::abs(actual[ch] - expected) > tolerance) {
                error = "픽셀 " + std::to_string(i) + " 채널 " + std::to_string(ch) + " 기대 " + std::to_string(expected) +
                        " 실제 " + std::to_string(actual[ch]);
                return false;
            }
        }
    }
    return true;
}

// 화면 배율 출력에서 캔버스 픽셀 (cx, cy) 가 덮는 scale x scale 칸의 빨강 채널 평균(반올림). 블룸은 선형 샘플링이라
// 칸 안의 한 화면 픽셀만 읽으면 캔버스 픽셀 가운데에서 비껴 읽는다
int RedAt(const std::vector<Color>& pixels, int screenW, int scale, int cx, int cy) {
    int sum = 0;
    for (int y = 0; y < scale; ++y) {
        for (int x = 0; x < scale; ++x) {
            sum += pixels[static_cast<size_t>(cy * scale + y) * screenW + cx * scale + x].r;
        }
    }
    return (sum + scale * scale / 2) / (scale * scale);
}

// 블룸: 밝은 점 둘레가 밝아지고 멀수록 약해지며 방향마다 비슷하다. 가장자리는 반대편으로 넘어가지 않는다.
// 1.0 이하 색은 번지지 않고, 블룸을 끄면 씬이 화면 배율로 포인트 샘플링된 그대로다
bool TestBloom(std::string& error) {
    constexpr int kW = 160;
    constexpr int kH = 90;
    constexpr int kScale = 2;
    constexpr int kScreenW = kW * kScale;
    const Color background = {60, 60, 60, 255};
    const int bg = background.r;
    Canvas canvas(kW, kH, true);
    SpriteMaterial hot;
    hot.emissive = WHITE;
    hot.emissiveIntensity = 16.0f;

    auto drawScene = [&](int hotX, int hotY, bool paletteOnly) {
        canvas.Begin();
        framework::ClearCanvas(background);
        if (paletteOnly) {
            DrawRectangle(hotX, hotY, 1, 1, WHITE);
            DrawRectangle(hotX + 1, hotY, 1, 1, RED);
        } else {
            framework::SetSpriteMaterial(hot);
            DrawRectangle(hotX, hotY, 1, 1, BLACK);
            framework::ResetSpriteMaterial();
        }
        canvas.End();
    };
    auto fail = [&](const std::string& what, int value) {
        error = what + " (값 " + std::to_string(value) + ", 배경 " + std::to_string(bg) + ")";
        return false;
    };

    canvas.SetPostFx(PostFxSettings{});
    drawScene(80, 45, false);
    std::vector<Color> pixels = PresentedPixels(canvas, kScale);
    auto glow = [&](int dx, int dy) { return RedAt(pixels, kScreenW, kScale, 80 + dx, 45 + dy) - bg; };
    const int near[4] = {glow(2, 0), glow(-2, 0), glow(0, 2), glow(0, -2)};
    for (const int g : near) {
        if (g <= 10) {
            return fail("밝은 점 두 픽셀 옆이 충분히 밝지 않다", g + bg);
        }
    }
    const int nearMax = std::max(std::max(near[0], near[1]), std::max(near[2], near[3]));
    const int nearMin = std::min(std::min(near[0], near[1]), std::min(near[2], near[3]));
    if (nearMax - nearMin > std::max(3, nearMax / 10)) {
        return fail("방향마다 번짐이 다르다(최대-최소)", nearMax - nearMin);
    }
    if (!(glow(2, 0) > glow(6, 0) && glow(6, 0) > glow(14, 0))) {
        return fail("멀어질수록 약해지지 않는다(6 픽셀)", glow(6, 0) + bg);
    }
    if (std::abs(RedAt(pixels, kScreenW, kScale, 2, 2) - bg) > 2) {
        return fail("먼 구석까지 번졌다", RedAt(pixels, kScreenW, kScale, 2, 2));
    }

    // 점이 2x2 묶음의 다른 자리(홀수 좌표)에 있어도 가까운 번짐이 같다
    drawScene(81, 46, false);
    pixels = PresentedPixels(canvas, kScale);
    const int shifted[4] = {RedAt(pixels, kScreenW, kScale, 83, 46) - bg, RedAt(pixels, kScreenW, kScale, 79, 46) - bg,
                            RedAt(pixels, kScreenW, kScale, 81, 48) - bg, RedAt(pixels, kScreenW, kScale, 81, 44) - bg};
    for (int i = 0; i < 4; ++i) {
        if (std::abs(shifted[i] - near[i]) > std::max(3, near[i] / 10)) {
            return fail("점 위치의 짝·홀에 따라 번짐이 다르다", shifted[i] + bg);
        }
    }

    // 왼쪽 끝 점은 오른쪽 끝으로 넘어가지 않는다(텍스처 반복 없음)
    drawScene(0, 45, false);
    pixels = PresentedPixels(canvas, kScale);
    if (RedAt(pixels, kScreenW, kScale, 2, 45) - bg <= 10) {
        return fail("왼쪽 끝 점 옆이 밝지 않다", RedAt(pixels, kScreenW, kScale, 2, 45));
    }
    if (std::abs(RedAt(pixels, kScreenW, kScale, kW - 1, 45) - bg) > 2) {
        return fail("왼쪽 끝 점이 오른쪽 끝으로 번졌다", RedAt(pixels, kScreenW, kScale, kW - 1, 45));
    }

    // 1.0 이하 색(흰색·빨강)은 블룸을 켜도 번지지 않는다
    drawScene(80, 45, true);
    pixels = PresentedPixels(canvas, kScale);
    for (int y = 0; y < kH * kScale; ++y) {
        for (int x = 0; x < kScreenW; ++x) {
            const int cx = x / kScale;
            const int cy = y / kScale;
            const Color expected = cy == 45 && cx == 80 ? WHITE : cy == 45 && cx == 81 ? RED : background;
            const Color actual = pixels[static_cast<size_t>(y) * kScreenW + x];
            if (!SameColor(expected, actual)) {
                error = "팔레트 색이 번졌다 (" + std::to_string(x) + "," + std::to_string(y) + ") 기대 " +
                        ColorText(expected) + " 실제 " + ColorText(actual);
                return false;
            }
        }
    }

    // 블룸을 끄면(다시 그리지 않아도) 밝은 점 칸만 흰색이고 나머지는 배경 그대로다. 캔버스 한 픽셀이 화면 2x2 칸을 채운다
    canvas.SetPostFx(PostFxSettings{});
    drawScene(80, 45, false);
    PresentedPixels(canvas, kScale);
    PostFxSettings off;
    off.bloom = false;
    canvas.SetPostFx(off);
    pixels = PresentedPixels(canvas, kScale);
    for (int y = 0; y < kH * kScale; ++y) {
        for (int x = 0; x < kScreenW; ++x) {
            const bool hotCell = x / kScale == 80 && y / kScale == 45;
            const Color expected = hotCell ? WHITE : background;
            const Color actual = pixels[static_cast<size_t>(y) * kScreenW + x];
            if (!SameColor(expected, actual)) {
                error = "블룸을 껐는데 (" + std::to_string(x) + "," + std::to_string(y) + ") 기대 " +
                        ColorText(expected) + " 실제 " + ColorText(actual);
                return false;
            }
        }
    }
    return true;
}

// 비네트 기준 식: 출력 사각형 w x h 의 화면 픽셀 (x, y) 가운데를 가운데 0, 가장자리 ±1 로 잰 위치에서 1 - vignette × r⁴,
// r² = (u² + v²) / 2
float VignetteFactor(float vignette, int x, int y, int w, int h) {
    const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(w) * 2.0f - 1.0f;
    const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(h) * 2.0f - 1.0f;
    const float r2 = (u * u + v * v) * 0.5f;
    return 1.0f - vignette * r2 * r2;
}

// 비네트: 화면 픽셀마다 자르기 전 선형 값에 기준 식의 배율을 곱한다(노이즈와 반정밀도 오차로 1 단계까지 허용). 오른쪽 아래 구석의
// 1.0 을 넘는 색은 곱한 뒤에 잘려야 한다(먼저 자르면 비네트 안쪽에서 더 어둡게 나온다). 블룸은 끈다
bool TestVignette(std::string& error) {
    constexpr int kW = 40;
    constexpr int kH = 24;
    constexpr int kScale = 3;
    constexpr int kScreenW = kW * kScale;
    constexpr int kScreenH = kH * kScale;
    constexpr float kVignette = 0.8f;
    Canvas canvas(kW, kH, true);
    canvas.Begin();
    framework::ClearCanvas({200, 170, 120, 255});
    SpriteMaterial glow;
    glow.emissive = WHITE;
    glow.emissiveIntensity = 1.5f;
    framework::SetSpriteMaterial(glow);
    DrawRectangle(kW - 6, kH - 6, 6, 6, BLACK);
    framework::ResetSpriteMaterial();
    canvas.End();
    // 기준 식의 입력은 버퍼에 실제로 들어간 반정밀도 값이다
    const std::vector<Half4> hdr = ReadTexture<Half4>(canvas.ColorTexture());

    PostFxSettings settings;
    settings.bloom = false;
    settings.vignette = kVignette;
    canvas.SetPostFx(settings);
    const std::vector<Color> pixels = PresentedPixels(canvas, kScale);
    for (int y = 0; y < kScreenH; ++y) {
        for (int x = 0; x < kScreenW; ++x) {
            const Half4& texel = hdr[static_cast<size_t>(y / kScale) * kW + x / kScale];
            const float factor = VignetteFactor(kVignette, x, y, kScreenW, kScreenH);
            const Color& actual = pixels[static_cast<size_t>(y) * kScreenW + x];
            const int expected[3] = {Expected8(HalfToFloat(texel.r) * factor), Expected8(HalfToFloat(texel.g) * factor),
                                     Expected8(HalfToFloat(texel.b) * factor)};
            const int got[3] = {actual.r, actual.g, actual.b};
            for (int ch = 0; ch < 3; ++ch) {
                if (std::abs(got[ch] - expected[ch]) > 1) {
                    error = "화면 (" + std::to_string(x) + "," + std::to_string(y) + ") 채널 " + std::to_string(ch) +
                            " 기대 " + std::to_string(expected[ch]) + " 실제 " + std::to_string(got[ch]);
                    return false;
                }
            }
        }
    }
    return true;
}

// 그림 strip 을 LUT 로 올린다. 실패하면 error 에 까닭을 남긴다
bool LoadLut(framework::ColorLut& lut, const Image& strip, std::string& error) {
    std::string reason;
    if (!lut.LoadFromImage(strip, reason)) {
        error = "LUT 를 올리지 못했다: " + reason;
        return false;
    }
    return true;
}

// 항등 LUT(한 변 16 칸)를 걸어도 모든 채널 단계가 원래 8비트 값으로 나온다. 노이즈 값의 양 끝까지 거치게 늘려 출력한다
bool TestColorLutIdentity(std::string& error) {
    constexpr int kW = 256;
    constexpr int kScale = 8;
    framework::ColorLut lut;
    Image identity = framework::GenColorLutIdentity(16);
    const bool loaded = LoadLut(lut, identity, error);
    UnloadImage(identity);
    if (!loaded) {
        return false;
    }
    Canvas canvas(kW, 4, true);
    canvas.Begin();
    framework::ClearCanvas(BLACK);
    for (int c = 0; c < 4; ++c) {
        for (int i = 0; i < kW; ++i) {
            DrawRectangle(i, c, 1, 1, LevelColor(c, i));
        }
    }
    canvas.End();
    canvas.SetColorLut(&lut);
    const std::vector<Color> pixels = PresentedPixels(canvas, kScale);
    for (int y = 0; y < 4 * kScale; ++y) {
        for (int x = 0; x < kW * kScale; ++x) {
            const Color expected = LevelColor(y / kScale, x / kScale);
            const Color actual = pixels[static_cast<size_t>(y) * kW * kScale + x];
            if (!SameColor(expected, actual)) {
                error = "화면 (" + std::to_string(x) + "," + std::to_string(y) + ") 기대 " + ColorText(expected) +
                        " 실제 " + ColorText(actual);
                return false;
            }
        }
    }
    return true;
}

// 검사용 색 보정 LUT. 채널마다 다른 채널을 섞고 곱·제곱 항이 있어 축이나 조각 순서가 어긋나거나 보간을 건너뛰면 드러난다.
// 기울기가 1 안팎이라 입력의 반정밀도 오차가 출력에서 커지지 않는다
Image MakeGradeLut(int n) {
    Image image = GenImageColor(n * n, n, BLACK);
    auto* pixels = static_cast<Color*>(image.data);
    auto to8 = [](float v) { return static_cast<unsigned char>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
    const float last = static_cast<float>(n - 1);
    for (int g = 0; g < n; ++g) {
        for (int b = 0; b < n; ++b) {
            for (int r = 0; r < n; ++r) {
                const float fr = static_cast<float>(r) / last;
                const float fg = static_cast<float>(g) / last;
                const float fb = static_cast<float>(b) / last;
                pixels[static_cast<size_t>(g) * n * n + b * n + r] = {
                    to8(0.15f + 0.5f * fb + 0.35f * fr * fg), to8(0.1f + 0.6f * fr + 0.3f * fb * fb),
                    to8(0.05f + 0.5f * fg + 0.45f * (1.0f - fr) * fb), 255};
            }
        }
    }
    return image;
}

// 스트립 칸의 8비트 색을 0 ~ 1 로 읽어 삼선형 보간한 값(셰이더 gradeColor 의 기준 식)
std::array<float, 3> GradeReference(const Image& strip, const std::array<float, 3>& srgb) {
    const int n = strip.height;
    const auto* pixels = static_cast<const Color*>(strip.data);
    const float last = static_cast<float>(n - 1);
    int base[3];
    float frac[3];
    for (int k = 0; k < 3; ++k) {
        const float p = srgb[k] * last;
        const float b = std::fmin(std::floor(p), last - 1.0f);
        base[k] = static_cast<int>(b);
        frac[k] = p - b;
    }
    std::array<float, 3> out = {0.0f, 0.0f, 0.0f};
    for (int corner = 0; corner < 8; ++corner) {
        const int d[3] = {corner & 1, (corner >> 1) & 1, (corner >> 2) & 1};
        float weight = 1.0f;
        for (int k = 0; k < 3; ++k) {
            weight *= d[k] != 0 ? frac[k] : 1.0f - frac[k];
        }
        const int r = base[0] + d[0];
        const int g = base[1] + d[1];
        const int b = base[2] + d[2];
        const Color c = pixels[static_cast<size_t>(g) * n * n + b * n + r];
        out[0] += weight * static_cast<float>(c.r) / 255.0f;
        out[1] += weight * static_cast<float>(c.g) / 255.0f;
        out[2] += weight * static_cast<float>(c.b) / 255.0f;
    }
    return out;
}

// LUT 검사 입력 색: 끝 값과 원색에 고정 시드 의사 난수 색을 더한다
std::vector<Color> GradeInputs() {
    std::vector<Color> colors = {{0, 0, 0, 255},   {255, 255, 255, 255}, {128, 128, 128, 255},
                                 {255, 0, 0, 255}, {0, 255, 0, 255},     {0, 0, 255, 255}};
    uint32_t state = 12345u;
    auto next = [&state]() {
        state = state * 1664525u + 1013904223u;
        return static_cast<unsigned char>(state >> 24);
    };
    while (colors.size() < 96) {
        colors.push_back({next(), next(), next(), 255});
    }
    return colors;
}

// canvas 의 첫 줄에 inputs 를 그려 둔 채 strip LUT 를 amount 비율로 걸어 출력하고, 색마다 원래 색과 기준 보간을 amount 로
// 섞은 값과 비교한다. LUT 에 들어가는 값은 8비트 입력과 반정밀도 오차만큼 다르고 노이즈도 있어 1 단계까지 허용한다
bool CheckGrade(Canvas& canvas, const std::vector<Color>& inputs, const Image& strip, float amount, std::string& error) {
    framework::ColorLut lut;
    if (!LoadLut(lut, strip, error)) {
        return false;
    }
    PostFxSettings settings;
    settings.bloom = false;
    settings.colorLutAmount = amount;
    canvas.SetPostFx(settings);
    canvas.SetColorLut(&lut);
    const std::vector<Color> pixels = PresentedPixels(canvas);
    canvas.SetColorLut(nullptr);
    for (size_t i = 0; i < inputs.size(); ++i) {
        const std::array<float, 3> in = {inputs[i].r / 255.0f, inputs[i].g / 255.0f, inputs[i].b / 255.0f};
        const std::array<float, 3> graded = GradeReference(strip, in);
        const int got[3] = {pixels[i].r, pixels[i].g, pixels[i].b};
        for (int ch = 0; ch < 3; ++ch) {
            const int expected = static_cast<int>(std::lround((in[ch] + (graded[ch] - in[ch]) * amount) * 255.0f));
            if (std::abs(got[ch] - expected) > 1) {
                error = "LUT " + std::to_string(strip.height) + "칸, 비율 " + std::to_string(amount) + ": 입력 " +
                        ColorText(inputs[i]) + " 채널 " + std::to_string(ch) + " 기대 " + std::to_string(expected) +
                        " 실제 " + std::to_string(got[ch]);
                return false;
            }
        }
    }
    return true;
}

// 색 보정 LUT: 칸 사이 값이 스트립 칸의 삼선형 보간과 같고, 한 변 칸 수가 달라도 같으며, 섞는 비율만큼 원래 색과 섞인다
bool TestColorLutGrade(std::string& error) {
    const std::vector<Color> inputs = GradeInputs();
    const int w = static_cast<int>(inputs.size());
    Canvas canvas(w, 1, true);
    canvas.Begin();
    framework::ClearCanvas(BLACK);
    for (int i = 0; i < w; ++i) {
        DrawRectangle(i, 0, 1, 1, inputs[static_cast<size_t>(i)]);
    }
    canvas.End();
    Image lut16 = MakeGradeLut(16);
    Image lut8 = MakeGradeLut(8);
    const bool ok = CheckGrade(canvas, inputs, lut16, 1.0f, error) && CheckGrade(canvas, inputs, lut8, 1.0f, error) &&
                    CheckGrade(canvas, inputs, lut16, 0.4f, error);
    UnloadImage(lut16);
    UnloadImage(lut8);
    return ok;
}

// 스트립 규칙(가로 N*N, 세로 N, N 은 kColorLutMinSize ~ kColorLutMaxSize)에 맞는 그림만 올리고, 맞지 않으면 돌던 LUT 를 그대로 둔다
bool TestColorLutLoad(std::string& error) {
    constexpr int kMin = framework::kColorLutMinSize;
    constexpr int kMax = framework::kColorLutMaxSize;
    struct Case {
        int width;
        int height;
        bool accepted;
    };
    const Case cases[] = {
        {16 * 16, 16, true},           {16 * 16 - 1, 16, false}, {16 * 16, 15, false},
        {kMin * kMin, kMin, true},     {(kMin - 1) * (kMin - 1), kMin - 1, false},
        {kMax * kMax, kMax, true},     {(kMax + 1) * (kMax + 1), kMax + 1, false},
    };
    framework::ColorLut lut;
    int loadedSize = 0;
    for (const Case& c : cases) {
        Image image = GenImageColor(c.width, c.height, BLACK);
        std::string reason;
        const bool accepted = lut.LoadFromImage(image, reason);
        UnloadImage(image);
        const std::string label = std::to_string(c.width) + "x" + std::to_string(c.height);
        if (accepted != c.accepted) {
            error = label + (accepted ? " 를 받았다" : " 를 받지 않았다: " + reason);
            return false;
        }
        if (accepted) {
            loadedSize = c.height;
        } else if (reason.empty()) {
            error = label + " 를 받지 않은 까닭이 비었다";
            return false;
        }
        if (lut.Size() != loadedSize || !lut.IsLoaded()) {
            error = label + " 뒤 LUT 크기 " + std::to_string(lut.Size()) + ", 기대 " + std::to_string(loadedSize);
            return false;
        }
    }

    // 에셋 PNG 로 읽기: 항등 LUT 를 임시 폴더에 써서 읽고, 없는 파일은 까닭을 남기고 돌던 LUT 를 둔다
    const std::filesystem::path dir = std::filesystem::temp_directory_path();
    const std::string name = "loom_render_tests_lut.png";
    Image identity = framework::GenColorLutIdentity(8);
    const bool exported = ExportImage(identity, (dir / name).string().c_str());
    UnloadImage(identity);
    if (!exported) {
        error = "임시 LUT PNG 를 쓰지 못했다";
        return false;
    }
    std::string reason;
    const bool fileLoaded = lut.Load(dir, name, reason);
    std::filesystem::remove(dir / name);
    if (!fileLoaded || lut.Size() != 8) {
        error = "PNG LUT 를 읽지 못했다: " + reason;
        return false;
    }
    reason.clear();
    if (lut.Load(dir, "loom_render_tests_missing_lut.png", reason) || reason.empty() || lut.Size() != 8) {
        error = "없는 LUT 파일을 읽은 뒤 크기 " + std::to_string(lut.Size()) + ", 까닭 '" + reason + "'";
        return false;
    }
    return true;
}

// 림 라이트 검사용 스프라이트. 아틀라스 (1,1) 의 6x6 비대칭 모양이고, 아틀라스 밖은 투명으로 읽히므로 둘레 두 텍셀이 비어 있는 셈이다
constexpr int kRimAtlas = 8;
constexpr int kRimSprite = 6;
constexpr const char* kRimMask[kRimSprite] = {"##....", "####..", "######", "######", ".#####", "...###"};
constexpr Color kRimBody = {40, 40, 40, 255};

Texture2D LoadRimSprite() {
    std::vector<Color> texels(kRimAtlas * kRimAtlas, Color{0, 0, 0, 0});
    for (int y = 0; y < kRimSprite; ++y) {
        for (int x = 0; x < kRimSprite; ++x) {
            if (kRimMask[y][x] == '#') {
                texels[(y + 1) * kRimAtlas + x + 1] = kRimBody;
            }
        }
    }
    return LoadPixels(texels, kRimAtlas, kRimAtlas);
}

float RimOpaque(int sx, int sy) {
    return sx >= 0 && sx < kRimSprite && sy >= 0 && sy < kRimSprite && kRimMask[sy][sx] == '#' ? 1.0f : 0.0f;
}

// 셰이더와 같은 규칙의 CPU 기준. 5x5 이웃에서 가장 가까운 투명 텍셀까지 거리로 띠 가중치를, 불투명 이웃을 거리 제곱으로
// 나눠 더한 안쪽 방향의 반대로 바깥 노말(스프라이트 텍셀 좌표, 정규화)을 구한다. 노말을 정할 수 없으면 0 벡터다
struct RimTexel {
    float band = 0.0f;
    float nx = 0.0f;
    float ny = 0.0f;
};

RimTexel RimShape(int sx, int sy, float rimWidth) {
    float inX = 0.0f;
    float inY = 0.0f;
    float dist = 9.0f;
    for (int dy = -2; dy <= 2; ++dy) {
        for (int dx = -2; dx <= 2; ++dx) {
            const int r2 = dx * dx + dy * dy;
            if (r2 == 0) {
                continue;
            }
            const float o = RimOpaque(sx + dx, sy + dy);
            inX += static_cast<float>(dx) * o / static_cast<float>(r2);
            inY += static_cast<float>(dy) * o / static_cast<float>(r2);
            dist = o == 0.0f ? std::min(dist, std::sqrt(static_cast<float>(r2))) : dist;
        }
    }
    RimTexel out;
    out.band = RimOpaque(sx, sy) > 0.0f ? std::clamp(1.0f - (dist - 1.0f) / rimWidth, 0.0f, 1.0f) : 0.0f;
    const float n = std::hypot(inX, inY);
    if (n > 1e-5f) {
        out.nx = -inX / n;
        out.ny = -inY / n;
    }
    return out;
}

struct RimPlacement {
    int x, y, scale;
    bool flipX, flipY;
    float rim, rimWidth;
};

// 림 스프라이트를 배치마다 그린 HDR 캔버스(배경 검정)를 읽는다. light 는 배치를 그리기 전에 빛을 정한다
template <typename SetLights>
std::vector<Half4> DrawRimPlacements(std::span<const RimPlacement> placements, int w, int h, SetLights&& light) {
    Texture2D texture = LoadRimSprite();
    Canvas canvas(w, h, true);
    canvas.Begin();
    framework::ClearCanvas(BLACK);
    light();
    for (const RimPlacement& p : placements) {
        SpriteMaterial material;
        material.rim = p.rim;
        material.rimWidth = p.rimWidth;
        framework::SetSpriteMaterial(material);
        const auto size = static_cast<float>(kRimSprite * p.scale);
        framework::DrawSprite(texture, {1, 1, p.flipX ? -6.0f : 6.0f, p.flipY ? -6.0f : 6.0f},
                              {static_cast<float>(p.x), static_cast<float>(p.y), size, size}, {0, 0}, 0.0f, WHITE);
    }
    framework::ResetSpriteMaterial();
    canvas.End();
    std::vector<Half4> pixels = ReadTexture<Half4>(canvas.ColorTexture());
    UnloadTexture(texture);
    return pixels;
}

// 캔버스 픽셀마다 기대 선형 색을 계산해 비교한다. lightAt(배치, 캔버스 노말, 픽셀 가운데)은 띠 가중치와 rim 을 곱하기 전의
// 빛(선형 RGB)이다. 빛을 받은 텍셀 수를 lit 에 돌려준다
template <typename LightAt>
bool CompareRim(const std::vector<Half4>& pixels, std::span<const RimPlacement> placements, int w, int h, LightAt&& lightAt,
                int& lit, std::string& error) {
    lit = 0;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            float expected[3] = {0.0f, 0.0f, 0.0f};
            for (const RimPlacement& p : placements) {
                const int gx = static_cast<int>(std::floor(static_cast<float>(x - p.x) / p.scale));
                const int gy = static_cast<int>(std::floor(static_cast<float>(y - p.y) / p.scale));
                if (gx < 0 || gx >= kRimSprite || gy < 0 || gy >= kRimSprite) {
                    continue;
                }
                const int sx = p.flipX ? kRimSprite - 1 - gx : gx;
                const int sy = p.flipY ? kRimSprite - 1 - gy : gy;
                if (RimOpaque(sx, sy) == 0.0f) {
                    continue;
                }
                const RimTexel t = RimShape(sx, sy, p.rimWidth);
                const Vector2 normal = {p.flipX ? -t.nx : t.nx, p.flipY ? -t.ny : t.ny};
                const std::array<float, 3> light = lightAt(p, normal, Vector2{x + 0.5f, y + 0.5f});
                const float k = t.band * p.rim;
                lit += k * (light[0] + light[1] + light[2]) > 0.0f ? 1 : 0;
                expected[0] = Lin(kRimBody.r) + light[0] * k;
                expected[1] = Lin(kRimBody.g) + light[1] * k;
                expected[2] = Lin(kRimBody.b) + light[2] * k;
            }
            const Half4& px = pixels[static_cast<size_t>(y) * w + x];
            const float actual[3] = {HalfToFloat(px.r), HalfToFloat(px.g), HalfToFloat(px.b)};
            for (int ch = 0; ch < 3; ++ch) {
                if (!(std::fabs(actual[ch] - expected[ch]) <= 0.004f + expected[ch] * 0.004f)) {
                    error = "(" + std::to_string(x) + "," + std::to_string(y) + ") 채널 " + std::to_string(ch) + " 기대 " +
                            std::to_string(expected[ch]) + " 실제 " + std::to_string(actual[ch]);
                    return false;
                }
            }
        }
    }
    return true;
}

// 림 라이트(방향광): 둘레 띠(rimWidth)의 텍셀만 빛을 받고, 바깥 노말을 그린 방향(좌우·상하 뒤집기, 확대)으로 옮긴 뒤
// 빛이 오는 쪽과의 코사인 × 띠 가중치만큼 더한다. 비대칭 모양과 대각선 빛으로 가로·세로 부호를 함께 본다. rim 이 0 인 사본은 그대로다
bool TestRimLight(std::string& error) {
    const RimPlacement placements[] = {{1, 1, 1, false, false, 1.0f, 1.0f},  {9, 1, 1, true, false, 1.0f, 1.0f},
                                       {17, 1, 1, false, true, 1.0f, 1.0f},  {25, 1, 1, true, true, 1.0f, 1.0f},
                                       {1, 9, 2, false, false, 1.0f, 2.0f},  {17, 9, 1, false, false, 0.0f, 1.0f},
                                       {25, 9, 1, false, false, 1.0f, 2.0f}, {17, 16, 1, true, true, 1.0f, 1.5f}};
    constexpr int kW = 32;
    constexpr int kH = 22;
    framework::DirectionalLight light;
    light.direction = {1.0f, 2.0f};
    light.color = {255, 200, 120, 255};
    light.intensity = 3.0f;
    const std::vector<Half4> pixels =
        DrawRimPlacements(placements, kW, kH, [&] { framework::SetDirectionalLight(light); });

    const float len = std::hypot(light.direction.x, light.direction.y);
    const Vector2 toLight = {-light.direction.x / len, -light.direction.y / len};
    auto lightAt = [&](const RimPlacement&, Vector2 n, Vector2) {
        const float f = std::max(0.0f, n.x * toLight.x + n.y * toLight.y) * light.intensity;
        return std::array<float, 3>{Lin(light.color.r) * f, Lin(light.color.g) * f, Lin(light.color.b) * f};
    };
    int lit = 0;
    if (!CompareRim(pixels, placements, kW, kH, lightAt, lit, error)) {
        return false;
    }
    if (lit == 0) {
        error = "빛을 받은 텍셀이 없다";
        return false;
    }
    return true;
}

// 림 라이트(점광원): 캔버스 픽셀 가운데에서 빛 쪽 방향과 노말의 코사인 × (1 - (d / 반지름)^2)^2 만큼 빛마다 더한다.
// 반지름 밖의 스프라이트는 그대로다. 상한(kMaxPointLights)을 넘는 빛은 가까이 있어도 버린다
bool TestPointLightRim(std::string& error) {
    const RimPlacement placements[] = {{2, 2, 1, false, false, 1.0f, 2.0f},
                                       {12, 2, 1, true, false, 1.0f, 1.0f},
                                       {4, 11, 2, false, true, 1.0f, 1.5f},
                                       {24, 14, 1, false, false, 1.0f, 2.0f},
                                       {38, 4, 1, false, false, 1.0f, 2.0f}};
    constexpr int kW = 48;
    constexpr int kH = 24;
    std::vector<framework::PointLight> lights(static_cast<size_t>(framework::kMaxPointLights) + 1);
    lights[0] = {{10.0f, 6.5f}, 14.0f, {255, 160, 80, 255}, 3.0f};
    lights[1] = {{17.0f, 20.0f}, 16.0f, {120, 200, 255, 255}, 2.0f};
    for (size_t i = 2; i < lights.size() - 1; ++i) {
        lights[i] = {{-50.0f, -50.0f}, 4.0f, WHITE, 5.0f};
    }
    // 상한을 넘는 빛. 오른쪽 위 스프라이트 바로 옆에 있다
    lights.back() = {{36.0f, 7.0f}, 20.0f, WHITE, 5.0f};
    const std::vector<Half4> pixels = DrawRimPlacements(placements, kW, kH, [&] { framework::SetPointLights(lights); });

    auto lightAt = [&](const RimPlacement&, Vector2 n, Vector2 at) {
        std::array<float, 3> sum = {0.0f, 0.0f, 0.0f};
        for (int i = 0; i < framework::kMaxPointLights; ++i) {
            const framework::PointLight& l = lights[static_cast<size_t>(i)];
            const float dx = l.position.x - at.x;
            const float dy = l.position.y - at.y;
            const float d2 = dx * dx + dy * dy;
            const float fall = std::clamp(1.0f - d2 / (l.radius * l.radius), 0.0f, 1.0f);
            const float d = std::sqrt(std::max(d2, 1e-4f));
            const float f = fall * fall * std::max(0.0f, (n.x * dx + n.y * dy) / d) * l.intensity;
            sum[0] += Lin(l.color.r) * f;
            sum[1] += Lin(l.color.g) * f;
            sum[2] += Lin(l.color.b) * f;
        }
        return sum;
    };
    int lit = 0;
    if (!CompareRim(pixels, placements, kW, kH, lightAt, lit, error)) {
        return false;
    }
    if (lit == 0) {
        error = "빛을 받은 텍셀이 없다";
        return false;
    }
    return true;
}

// 점광원 확산: diffuse 를 준 픽셀은 알베도 × (밝기 + diffuse × Σ 빛 색 × 세기 × (1 - (d / 반지름)^2)^2) 이고 방향은 보지 않는다.
// diffuse 가 0 인 픽셀은 빛 반지름 안이어도 알베도 × 밝기 그대로다
bool TestPointLightDiffuse(std::string& error) {
    constexpr int kW = 32;
    constexpr int kH = 16;
    constexpr int kLitW = 24;
    const Color albedo = {150, 110, 70, 255};
    std::vector<Color> texels(4, albedo);
    Texture2D texture = LoadPixels(texels, 2, 2);
    const framework::PointLight lights[] = {{{8.0f, 4.0f}, 12.0f, {255, 160, 80, 255}, 2.0f},
                                            {{22.0f, 13.0f}, 10.0f, {120, 200, 255, 255}, 1.5f}};
    SpriteMaterial litMaterial;
    litMaterial.brightness = 0.5f;
    litMaterial.diffuse = 0.6f;
    SpriteMaterial plainMaterial;
    plainMaterial.brightness = 0.5f;
    Canvas canvas(kW, kH, true);
    canvas.Begin();
    framework::ClearCanvas(BLACK);
    framework::SetPointLights(lights);
    framework::SetSpriteMaterial(litMaterial);
    DrawTexturePro(texture, {0, 0, 2, 2}, {0, 0, kLitW, kH}, {0, 0}, 0.0f, WHITE);
    framework::SetSpriteMaterial(plainMaterial);
    DrawTexturePro(texture, {0, 0, 2, 2}, {kLitW, 0, kW - kLitW, kH}, {0, 0}, 0.0f, WHITE);
    framework::ResetSpriteMaterial();
    canvas.End();
    const std::vector<Half4> pixels = ReadTexture<Half4>(canvas.ColorTexture());
    UnloadTexture(texture);

    int lit = 0;
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            const SpriteMaterial& m = x < kLitW ? litMaterial : plainMaterial;
            float light[3] = {m.brightness, m.brightness, m.brightness};
            for (const framework::PointLight& l : lights) {
                const float dx = l.position.x - (x + 0.5f);
                const float dy = l.position.y - (y + 0.5f);
                const float fall = std::clamp(1.0f - (dx * dx + dy * dy) / (l.radius * l.radius), 0.0f, 1.0f);
                const float k = m.diffuse * l.intensity * fall * fall;
                light[0] += Lin(l.color.r) * k;
                light[1] += Lin(l.color.g) * k;
                light[2] += Lin(l.color.b) * k;
            }
            lit += light[0] > m.brightness ? 1 : 0;
            const float expected[3] = {Lin(albedo.r) * light[0], Lin(albedo.g) * light[1], Lin(albedo.b) * light[2]};
            const Half4& px = pixels[static_cast<size_t>(y) * kW + x];
            const float actual[3] = {HalfToFloat(px.r), HalfToFloat(px.g), HalfToFloat(px.b)};
            for (int ch = 0; ch < 3; ++ch) {
                if (!(std::fabs(actual[ch] - expected[ch]) <= 0.004f + expected[ch] * 0.004f)) {
                    error = "(" + std::to_string(x) + "," + std::to_string(y) + ") 채널 " + std::to_string(ch) + " 기대 " +
                            std::to_string(expected[ch]) + " 실제 " + std::to_string(actual[ch]);
                    return false;
                }
            }
        }
    }
    if (lit == 0) {
        error = "빛을 받은 픽셀이 없다";
        return false;
    }
    return true;
}

// CRT 출력 검사용 LDR 캔버스. 칸마다 다른 색(빨강은 열, 초록은 줄, 파랑은 둘의 섞음)을 칠한다
Color CrtCell(int x, int y) {
    return {static_cast<unsigned char>(x * 7 % 256), static_cast<unsigned char>(y * 13 % 256),
            static_cast<unsigned char>((x * 31 + y * 17) % 256), 255};
}

void PaintCrtCells(Canvas& canvas) {
    canvas.Begin();
    ClearBackground(BLACK);
    for (int y = 0; y < canvas.Height(); ++y) {
        for (int x = 0; x < canvas.Width(); ++x) {
            DrawRectangle(x, y, 1, 1, CrtCell(x, y));
        }
    }
    canvas.End();
}

framework::CrtSettings FlatCrt() {
    framework::CrtSettings crt;
    crt.enabled = true;
    crt.scanline = 0.0f;
    crt.scanlineGain = 1.0f;
    crt.mask = 0.0f;
    crt.curvature = 0.0f;
    crt.vignette = 0.0f;
    crt.sharpness = 1000.0f;
    return crt;
}

// 화면 픽셀 (x, y)가 캔버스 칸 (cx, cy)의 색과 같은지 본다
bool ExpectCell(const std::vector<Color>& pixels, int screenW, int x, int y, int cx, int cy, std::string& error,
                const char* what) {
    const Color expected = CrtCell(cx, cy);
    const Color actual = pixels[static_cast<size_t>(y) * screenW + x];
    if (!SameColor(expected, actual)) {
        error = std::string(what) + " (" + std::to_string(x) + "," + std::to_string(y) + ") 기대 " + ColorText(expected) +
                " 실제 " + ColorText(actual);
        return false;
    }
    return true;
}

// 효과를 모두 끈 CRT 출력은 포인트 확대와 8비트 값까지 같아야 한다. 스캔라인·마스크를 켜도 화면 배율이 2 배면 꺼져야 한다
bool TestCrtIdentity(std::string& error) {
    constexpr int kW = 24;
    constexpr int kH = 12;
    Canvas canvas(kW, kH);
    PaintCrtCells(canvas);
    canvas.SetCrt(FlatCrt());
    for (int scale : {4, 2}) {
        if (scale == 2) {
            framework::CrtSettings crt = FlatCrt();
            crt.scanline = 1.0f;
            crt.mask = 1.0f;
            canvas.SetCrt(crt);
        }
        const std::vector<Color> pixels = PresentedPixels(canvas, scale);
        for (int y = 0; y < kH * scale; ++y) {
            for (int x = 0; x < kW * scale; ++x) {
                if (!ExpectCell(pixels, kW * scale, x, y, x / scale, y / scale, error,
                                scale == 4 ? "효과를 끈 출력" : "2배 출력")) {
                    return false;
                }
            }
        }
    }
    return true;
}

// 스캔라인은 캔버스 한 줄의 가운데가 줄 경계보다 밝고 위아래가 대칭이다. 마스크는 화면 픽셀 세 칸 주기로 빨강·초록·파랑
// 칸이 차례로 가장 밝다
bool TestCrtScanlineMask(std::string& error) {
    constexpr int kW = 8;
    constexpr int kH = 8;
    constexpr int kScale = 6;
    constexpr int kScreenW = kW * kScale;
    const Color gray = {160, 160, 160, 255};
    Canvas canvas(kW, kH);
    canvas.Begin();
    ClearBackground(gray);
    canvas.End();

    framework::CrtSettings crt = FlatCrt();
    crt.scanline = 1.0f;
    canvas.SetCrt(crt);
    std::vector<Color> pixels = PresentedPixels(canvas, kScale);
    const int row = 4 * kScale;
    auto at = [&](int x, int y) { return pixels[static_cast<size_t>(y) * kScreenW + x]; };
    const Color edge = at(20, row);
    const Color center = at(20, row + kScale / 2 - 1);
    const Color mirror = at(20, row + kScale / 2);
    if (center.r < edge.r + 20 || std::abs(center.r - mirror.r) > 1 || std::abs(edge.r - at(20, row + kScale - 1).r) > 1) {
        error = "스캔라인 줄 경계 " + ColorText(edge) + " 가운데 " + ColorText(center) + " 대칭 " + ColorText(mirror);
        return false;
    }

    crt = FlatCrt();
    crt.mask = 0.5f;
    canvas.SetCrt(crt);
    pixels = PresentedPixels(canvas, kScale);
    for (int x = 12; x < 15; ++x) {
        const Color c = at(x, row);
        const int channel[3] = {c.r, c.g, c.b};
        const int lit = x % 3;
        for (int k = 0; k < 3; ++k) {
            if (k != lit && channel[k] >= channel[lit]) {
                error = "마스크 열 " + std::to_string(x) + " 색 " + ColorText(c);
                return false;
            }
        }
    }
    return true;
}

// 화면 휨은 CPU 의 CrtWarp 와 같은 캔버스 위치를 보여야 한다(Canvas::ScreenToCanvas 가 이 식을 쓴다). 칸 경계에서 먼
// 화면 픽셀만 비교하고, 휜 화면 밖인 모서리는 검정이어야 한다
bool TestCrtCurvature(std::string& error) {
    constexpr int kW = 32;
    constexpr int kH = 16;
    constexpr int kScale = 4;
    constexpr int kScreenW = kW * kScale;
    constexpr int kScreenH = kH * kScale;
    constexpr float kCurvature = 0.2f;
    Canvas canvas(kW, kH);
    PaintCrtCells(canvas);
    framework::CrtSettings crt = FlatCrt();
    crt.curvature = kCurvature;
    canvas.SetCrt(crt);
    const std::vector<Color> pixels = PresentedPixels(canvas, kScale);

    const Color corner = pixels[0];
    if (!SameColor(corner, BLACK)) {
        error = "휜 화면 밖 모서리 " + ColorText(corner);
        return false;
    }
    int checked = 0;
    for (int y = 0; y < kScreenH; ++y) {
        for (int x = 0; x < kScreenW; ++x) {
            const Vector2 uv = {(static_cast<float>(x) + 0.5f) / kScreenW, (static_cast<float>(y) + 0.5f) / kScreenH};
            const Vector2 w = framework::CrtWarp(uv, kCurvature);
            const float px = w.x * kW;
            const float py = w.y * kH;
            const float fx = px - std::floor(px);
            const float fy = py - std::floor(py);
            if (px < 1.0f || py < 1.0f || px > kW - 1.0f || py > kH - 1.0f || fx < 0.15f || fx > 0.85f || fy < 0.15f ||
                fy > 0.85f) {
                continue;
            }
            if (!ExpectCell(pixels, kScreenW, x, y, static_cast<int>(px), static_cast<int>(py), error, "휜 화면")) {
                return false;
            }
            ++checked;
        }
    }
    if (checked < kScreenW * kScreenH / 4) {
        error = "비교한 픽셀이 너무 적다: " + std::to_string(checked);
        return false;
    }
    // 가운데는 휘지 않는다
    const Vector2 center = framework::CrtWarp({0.5f, 0.5f}, kCurvature);
    if (std::fabs(center.x - 0.5f) > 1e-6f || std::fabs(center.y - 0.5f) > 1e-6f) {
        error = "CrtWarp 가 가운데를 옮겼다";
        return false;
    }
    return true;
}

// 한글 디버그 글꼴: 아틀라스는 보장 텍스처 크기 안이고, 한글 음절은 정사각형 한 칸(글꼴 크기), ASCII 는 그보다 좁고,
// 싣지 않은 글자는 '?' 로 대체된다.
// 정수 배로 그린 글자는 회색 없이 글자색·투명 두 값뿐이고, 2배 출력은 1배 출력을 픽셀마다 2x2 로 늘린 것과 같다
bool TestDebugFont(std::string& error) {
    if (!framework::LoadDebugFont()) {
        error = "디버그 글꼴을 싣지 못했다";
        return false;
    }
    const Texture2D atlas = framework::GetDebugFont().texture;
    if (atlas.width > framework::kDebugFontAtlasWidth || atlas.height > framework::kDebugFontAtlasWidth) {
        error = "글꼴 아틀라스가 " + std::to_string(atlas.width) + "x" + std::to_string(atlas.height) + " 로 보장 크기를 넘는다";
        framework::UnloadDebugFont();
        return false;
    }
    const int hangul = framework::MeasureDebugText("가");
    const int ascii = framework::MeasureDebugText("A");
    if (hangul != framework::kDebugFontSize || framework::MeasureDebugText("힣") != hangul || ascii <= 0 || ascii >= hangul) {
        error = "글자 폭이 어긋났다: 가 " + std::to_string(hangul) + ", 힣 " + std::to_string(framework::MeasureDebugText("힣")) +
                ", A " + std::to_string(ascii);
        framework::UnloadDebugFont();
        return false;
    }
    if (framework::MeasureDebugText("一") != framework::MeasureDebugText("?") || framework::MeasureDebugText("가", 2) != hangul * 2) {
        error = "'?' 대체나 2배 폭이 어긋났다";
        framework::UnloadDebugFont();
        return false;
    }
    const int w = hangul + ascii;
    const int h = framework::DebugTextHeight();
    std::vector<Color> single;
    for (int scale : {1, 2}) {
        RenderTexture2D target = LoadRenderTexture(w * scale, h * scale);
        BeginTextureMode(target);
        ClearBackground(BLANK);
        framework::DrawDebugText("가A", 0, 0, WHITE, scale);
        EndTextureMode();
        const std::vector<Color> pixels = ReadTexture<Color>(target.texture);
        UnloadRenderTexture(target);
        int litHangul = 0;
        int litAscii = 0;
        for (int y = 0; y < h * scale && error.empty(); ++y) {
            for (int x = 0; x < w * scale; ++x) {
                const Color c = pixels[static_cast<size_t>(y) * w * scale + x];
                if (!SameColor(c, BLANK) && !SameColor(c, WHITE)) {
                    error = std::to_string(scale) + "배 (" + std::to_string(x) + "," + std::to_string(y) + ") 가 " + ColorText(c) +
                            " 다(글자색·투명이 아니다)";
                    break;
                }
                if (SameColor(c, WHITE)) {
                    (x < hangul * scale ? litHangul : litAscii)++;
                }
                if (scale == 2 && !SameColor(c, single[static_cast<size_t>(y / 2) * w + x / 2])) {
                    error = "2배 출력 (" + std::to_string(x) + "," + std::to_string(y) + ") 가 1배를 늘린 것과 다르다";
                    break;
                }
            }
        }
        if (error.empty() && (litHangul == 0 || litAscii == 0)) {
            error = std::to_string(scale) + "배에서 글자가 그려지지 않았다";
        }
        if (!error.empty()) {
            framework::UnloadDebugFont();
            return false;
        }
        single = pixels;
    }
    framework::UnloadDebugFont();
    return true;
}

// Aseprite 가 내보낸 고정 데이터(Tests/SpriteAnim/hero.png·hero.json)를 LoadSpriteAnim 으로 읽어 프레임마다 네 가지 뒤집기로
// 그린다. 그려진 불투명 영역이 AnimFrameDest 자리와 같고, 그 안의 픽셀이 PNG 의 프레임 사각형을 같은 축으로 뒤집은 값인지 본다
bool TestSpriteAnim(std::string& error) {
    const fs::path dir = fs::path(LOOM_TESTS_DIR) / "SpriteAnim";
    framework::SpriteAnimSet set;
    framework::AtlasTexture atlas;
    if (framework::LoadSpriteAnim(dir, "missing.json", BLACK, set, atlas, error) || !set.frames.empty() || atlas.IsLoaded()) {
        error = "없는 JSON 을 읽었다고 했거나 set·atlas 를 바꿨다";
        return false;
    }
    error.clear();
    if (!framework::LoadSpriteAnim(dir, "hero.json", BLACK, set, atlas, error)) {
        return false;
    }
    Image sheet = LoadImage((dir / set.image).string().c_str());
    ImageFormat(&sheet, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    const auto* sheetPixels = static_cast<const Color*>(sheet.data);
    constexpr int kW = 48;
    constexpr int kH = 48;
    const int px = kW / 2;
    const int py = kH / 2 + 6;
    RenderTexture2D target = LoadRenderTexture(kW, kH);
    for (int frame = 0; frame < static_cast<int>(set.frames.size()) && error.empty(); ++frame) {
        for (int flip = 0; flip < 4 && error.empty(); ++flip) {
            const bool flipX = (flip & 1) != 0;
            const bool flipY = (flip & 2) != 0;
            BeginTextureMode(target);
            ClearBackground(BLANK);
            framework::DrawAnimFrame(atlas, set, frame, px, py, flipX, flipY, false, WHITE);
            EndTextureMode();
            const std::vector<Color> pixels = ReadTexture<Color>(target.texture);
            const framework::AnimRect dst = framework::AnimFrameDest(set, frame, px, py, flipX, flipY);
            const framework::AnimRect& src = set.frames[static_cast<size_t>(frame)].src;
            for (int y = 0; y < kH && error.empty(); ++y) {
                for (int x = 0; x < kW; ++x) {
                    const Color got = pixels[static_cast<size_t>(y) * kW + x];
                    const bool inside = x >= dst.x && x < dst.x + dst.w && y >= dst.y && y < dst.y + dst.h;
                    Color want = BLANK;
                    if (inside) {
                        const int sx = src.x + (flipX ? dst.w - 1 - (x - dst.x) : x - dst.x);
                        const int sy = src.y + (flipY ? dst.h - 1 - (y - dst.y) : y - dst.y);
                        want = sheetPixels[static_cast<size_t>(sy) * sheet.width + sx];
                    }
                    if (!SameColor(got, want)) {
                        error = "프레임 " + std::to_string(frame) + " 뒤집기 " + std::to_string(flip) + " (" + std::to_string(x) + "," +
                                std::to_string(y) + ") 가 " + ColorText(got) + " 다(기대 " + ColorText(want) + ")";
                        break;
                    }
                }
            }
        }
    }
    // 재생기의 지금 프레임을 그리는 DrawAnim 은 같은 프레임을 DrawAnimFrame 으로 그린 것과 같다
    if (error.empty()) {
        framework::SpriteAnimator anim(&set);
        anim.Play(set.clips.back().name);
        for (int t = 0; t < 20; ++t) {
            anim.Step();
        }
        std::vector<Color> drawn[2];
        for (int i = 0; i < 2; ++i) {
            BeginTextureMode(target);
            ClearBackground(BLANK);
            if (i == 0) {
                framework::DrawAnim(atlas, anim, px, py, true, false, false, WHITE);
            } else {
                framework::DrawAnimFrame(atlas, set, anim.Frame(), px, py, true, false, false, WHITE);
            }
            EndTextureMode();
            drawn[i] = ReadTexture<Color>(target.texture);
        }
        if (!std::equal(drawn[0].begin(), drawn[0].end(), drawn[1].begin(), drawn[1].end(), SameColor)) {
            error = "DrawAnim 이 재생기의 지금 프레임을 그리지 않았다";
        }
    }
    UnloadRenderTexture(target);
    UnloadImage(sheet);
    return error.empty();
}

// 캔버스를 크기가 배수가 아닌 대상에 출력한다. 정수 배율이면 정수 배, 끄면 화면비를 지킨 채 가득 늘린 크기를 가운데
// (왼쪽 위 내림)에 놓는다. 고른 대상 크기에서는 늘린 크기가 정수 픽셀이다. 사각형 밖은 레터박스이고, 안쪽 화면 픽셀은 가운데가 놓인 캔버스 열의 색이다(열 경계에 걸친 픽셀은 건너뛴다)
bool TestPresentScaling(std::string& error) {
    constexpr int kW = 8;
    constexpr int kH = 4;
    const Color letterbox = {12, 12, 16, 255};
    std::vector<Color> columns;
    for (int x = 0; x < kW; ++x) {
        columns.push_back({static_cast<unsigned char>(40 + x * 25), static_cast<unsigned char>(220 - x * 20),
                           static_cast<unsigned char>(x % 2 == 0 ? 60 : 230), 255});
    }
    Canvas canvas(kW, kH);
    canvas.Begin();
    for (int x = 0; x < kW; ++x) {
        DrawRectangle(x, 0, 1, kH, columns[static_cast<size_t>(x)]);
    }
    canvas.End();

    struct Case {
        int w;
        int h;
        bool integer;
    };
    // 가로 남는 폭이 홀수(31), 세로 남는 폭이 홀수(31), 늘린 배율이 정수가 아닌 경우를 섞는다
    for (const Case c : {Case{31, 13, true}, Case{30, 31, true}, Case{31, 13, false}, Case{12, 30, false}}) {
        const float fit = std::min(static_cast<float>(c.w) / kW, static_cast<float>(c.h) / kH);
        const float scale = c.integer ? std::floor(fit) : fit;
        const int rw = static_cast<int>(kW * scale);
        const int rh = static_cast<int>(kH * scale);
        const int rx = (c.w - rw) / 2;
        const int ry = (c.h - rh) / 2;
        RenderTexture2D out = LoadRenderTexture(c.w, c.h);
        BeginTextureMode(out);
        canvas.PresentTo(c.w, c.h, letterbox, c.integer);
        EndTextureMode();
        const std::vector<Color> pixels = ReadTexture<Color>(out.texture);
        UnloadRenderTexture(out);
        const std::string where = std::to_string(c.w) + "x" + std::to_string(c.h) + (c.integer ? " 정수 배율" : " 늘이기");
        for (int y = 0; y < c.h; ++y) {
            for (int x = 0; x < c.w; ++x) {
                const Color got = pixels[static_cast<size_t>(y) * c.w + x];
                const bool inside = x >= rx && x < rx + rw && y >= ry && y < ry + rh;
                if (!inside) {
                    if (!SameColor(got, letterbox)) {
                        error = where + ": 사각형 밖 (" + std::to_string(x) + ", " + std::to_string(y) + ") 이 레터박스가 아니다 " +
                                ColorText(got);
                        return false;
                    }
                    continue;
                }
                const float u = (static_cast<float>(x - rx) + 0.5f) * kW / static_cast<float>(rw);
                if (std::abs(u - std::round(u)) < 0.02f) {
                    continue;
                }
                const Color want = columns[static_cast<size_t>(std::floor(u))];
                if (!SameColor(got, want)) {
                    error = where + ": (" + std::to_string(x) + ", " + std::to_string(y) + ") 은 캔버스 열 " +
                            std::to_string(static_cast<int>(std::floor(u))) + " " + ColorText(want) + " 이어야 하는데 " +
                            ColorText(got) + " 다";
                    return false;
                }
            }
        }
    }
    return true;
}

// UI 레이어: 캔버스의 2배 해상도로 그린 UI 가 출력할 때 캔버스(LDR 그대로, HDR 최종 패스) 위에 같은 사각형으로 덮인다.
// 투명한 곳은 캔버스 색, 불투명한 곳은 UI 색, 반투명은 캔버스 위에 한 번 알파 블렌딩한 색이다. UI 한 픽셀은 캔버스 반 픽셀이고,
// 다시 그리면 지난 UI 는 지워진다
bool TestUiLayer(std::string& error) {
    constexpr int kW = 8;
    constexpr int kH = 4;
    constexpr int kUi = 2;
    constexpr int kScale = 4;  // 출력은 캔버스 4배라 UI 한 픽셀은 화면 2픽셀이다
    constexpr int kScreenW = kW * kScale;
    const Color base = {40, 90, 160, 255};
    const Color solid = {250, 210, 60, 255};
    const Color glass = {255, 40, 40, 128};
    for (const bool hdr : {false, true}) {
        PostFxSettings noBloom;
        noBloom.bloom = false;
        Canvas canvas(kW, kH, hdr, noBloom);
        canvas.SetUiScale(kUi);
        if (canvas.UiScale() != kUi) {
            error = "UI 배율이 남지 않았다";
            return false;
        }
        canvas.Begin();
        framework::ClearCanvas(base);
        canvas.End();
        // 처음 그린 꽉 찬 UI 는 다음 그리기에서 지워져야 한다
        canvas.BeginUi();
        DrawRectangle(0, 0, kW * kUi, kH * kUi, solid);
        canvas.EndUi();
        canvas.BeginUi();
        DrawRectangle(3, 0, 1, kH * kUi, solid);  // UI 열 3 = 화면 열 6..7
        DrawRectangle(10, 2, 4, 4, glass);        // UI (10..13, 2..5) = 화면 (20..27, 4..11)
        canvas.EndUi();

        const std::vector<Color> pixels = PresentedPixels(canvas, kScale);
        const float a = glass.a / 255.0f;
        const std::string where = hdr ? "HDR" : "LDR";
        for (int y = 0; y < kH * kScale; ++y) {
            for (int x = 0; x < kScreenW; ++x) {
                const Color got = pixels[static_cast<size_t>(y) * kScreenW + x];
                const bool inSolid = x >= 6 && x < 8;
                const bool inGlass = x >= 20 && x < 28 && y >= 4 && y < 12;
                Color want = inSolid ? solid : base;
                int tolerance = 0;
                if (inGlass) {
                    want = {static_cast<unsigned char>(std::lround(glass.r * a + base.r * (1.0f - a))),
                            static_cast<unsigned char>(std::lround(glass.g * a + base.g * (1.0f - a))),
                            static_cast<unsigned char>(std::lround(glass.b * a + base.b * (1.0f - a))), 255};
                    tolerance = 2;  // 레이어의 미리 곱한 8비트 값과 출력 블렌딩의 반올림
                }
                if (std::abs(got.r - want.r) > tolerance || std::abs(got.g - want.g) > tolerance ||
                    std::abs(got.b - want.b) > tolerance) {
                    error = where + " (" + std::to_string(x) + ", " + std::to_string(y) + ") 은 " + ColorText(want) +
                            " 이어야 하는데 " + ColorText(got) + " 다";
                    return false;
                }
            }
        }
    }
    return true;
}

// 데스크톱 첫 창 배율: UI 레이어가 있으면 바라는 배율을 UI 배율의 배수로 올리고, 모니터에 안 들어가면 바라는 배율,
// 그것도 안 들어가면 들어가는 가장 큰 배율(최소 1)이다. 모니터 크기를 모르면(0) 올린 배율 그대로다
bool TestInitialWindowScale(std::string& error) {
    framework::AppConfig config;
    config.virtualWidth = 320;
    config.virtualHeight = 180;
    // 배율 s 창이 들어가고 s + 1 은 안 들어가는 모니터
    auto monitorFor = [&](int s, int& w, int& h) {
        w = static_cast<int>(std::ceil(static_cast<float>(config.virtualWidth * s) / framework::kWindowFitRatio)) + 1;
        h = static_cast<int>(std::ceil(static_cast<float>(config.virtualHeight * s) / framework::kWindowFitRatio)) + 1;
    };
    struct Case {
        int uiScale;
        int initialScale;
        int fitScale;  // 0 이면 모니터 크기를 모른다
        int expected;
        const char* what;
    };
    const Case cases[] = {
        {0, 3, 0, 3, "UI 레이어가 없으면 바라는 배율이다"},
        {2, 3, 0, 4, "UI 2배면 3 을 4 로 올린다"},
        {2, 4, 0, 4, "이미 UI 배율의 배수면 그대로다"},
        {3, 4, 0, 6, "UI 3배면 4 를 6 으로 올린다"},
        {2, 3, 4, 4, "올린 배율이 들어가면 올린 배율이다"},
        {2, 3, 3, 3, "올린 배율이 안 들어가면 바라는 배율이다"},
        {2, 5, 4, 4, "바라는 배율도 안 들어가면 들어가는 가장 큰 배율이다"},
        {0, 3, 1, 1, "UI 레이어가 없어도 모니터에 맞춰 내린다"},
    };
    for (const Case& c : cases) {
        config.uiScale = c.uiScale;
        config.initialScale = c.initialScale;
        int monitorW = 0;
        int monitorH = 0;
        if (c.fitScale > 0) {
            monitorFor(c.fitScale, monitorW, monitorH);
        }
        const int got = framework::InitialWindowScale(config, monitorW, monitorH);
        if (got != c.expected) {
            error = std::string(c.what) + ": " + std::to_string(got) + " (기대 " + std::to_string(c.expected) + ")";
            return false;
        }
    }
    config.uiScale = 2;
    config.initialScale = 3;
    if (const int got = framework::InitialWindowScale(config, 100, 100); got != 1) {
        error = "아무 배율도 들어가지 않는 모니터에서 1 이 아니다: " + std::to_string(got);
        return false;
    }
    return true;
}

// 화면 터치 조작 자리: 이동 스틱의 쉬는 받침은 화면과 잡는 영역 안에 다 들어가고, 잡는 영역은 어느 버튼과도 겹치지 않는다.
// A·B·C·S 는 정사각형 안의 원이고 누르는 자리가 가운데를 덮고 둘레 밖으로 조금 넓다. 누르는 자리(일시정지는 네모 안)는
// 이웃 버튼이나 스틱 영역과 겹치지 않는다
bool TestTouchLayout(std::string& error) {
    struct Screen {
        int w;
        int h;
        float displayScale;
    };
    for (const Screen s : {Screen{1480, 720, 2.0f}, Screen{960, 540, 1.0f}, Screen{2400, 1080, 2.625f}}) {
        const framework::TouchLayout layout = framework::ComputeTouchLayout(s.w, s.h, s.displayScale);
        const framework::TouchStickGeometry& stick = layout.stick;
        const std::string where = std::to_string(s.w) + "x" + std::to_string(s.h) + ": ";
        if (!(stick.radius > 0.0f) || !(stick.deadZone > 0.0f) || !(stick.deadZone < stick.radius)) {
            error = where + "스틱 반지름과 데드존이 0 < 데드존 < 반지름이 아니다";
            return false;
        }
        const float left = stick.rest.x - stick.radius;
        const float right = stick.rest.x + stick.radius;
        const float top = stick.rest.y - stick.radius;
        const float bottom = stick.rest.y + stick.radius;
        if (left < 0.0f || top < 0.0f || right > static_cast<float>(s.w) || bottom > static_cast<float>(s.h)) {
            error = where + "쉬는 받침이 화면 밖으로 나간다";
            return false;
        }
        const framework::TouchRect& zone = stick.zone;
        if (left < zone.x || top < zone.y || right > zone.x + zone.width || bottom > zone.y + zone.height) {
            error = where + "쉬는 받침이 잡는 영역 밖으로 나간다";
            return false;
        }
        const Rectangle zoneRect{zone.x, zone.y, zone.width, zone.height};
        for (const Rectangle r : {layout.action, layout.secondary, layout.roll, layout.skill, layout.pause}) {
            if (CheckCollisionRecs(zoneRect, r)) {
                error = where + "스틱이 잡는 영역이 버튼과 겹친다";
                return false;
            }
            if (r.x < 0.0f || r.y < 0.0f || r.x + r.width > static_cast<float>(s.w) || r.y + r.height > static_cast<float>(s.h)) {
                error = where + "버튼이 화면 밖으로 나간다";
                return false;
            }
        }
        for (const Rectangle r : {layout.action, layout.secondary, layout.roll, layout.skill}) {
            if (std::abs(r.width - r.height) > 1e-3f) {
                error = where + "버튼 자리가 원을 감싸는 정사각형이 아니다";
                return false;
            }
            const Vector2 center{r.x + r.width * 0.5f, r.y + r.height * 0.5f};
            const float radius = r.width * 0.5f;
            if (!framework::TouchButtonContains(r, center) ||
                !framework::TouchButtonContains(r, {center.x + radius * 1.01f, center.y}) ||
                framework::TouchButtonContains(r, {center.x + radius * 2.0f, center.y})) {
                error = where + "버튼을 누르는 자리가 가운데를 덮고 둘레 밖으로 조금 넓은 원이 아니다";
                return false;
            }
        }
        // 화면을 촘촘히 훑어 두 버튼을 함께 누르는 자리나 스틱 영역 안에서 버튼을 누르는 자리가 없는지 본다
        const Rectangle buttons[] = {layout.action, layout.secondary, layout.roll, layout.skill};
        for (int y = 0; y < s.h; y += 2) {
            for (int x = 0; x < s.w; x += 2) {
                const Vector2 p{static_cast<float>(x), static_cast<float>(y)};
                int hits = CheckCollisionPointRec(p, layout.pause) ? 1 : 0;
                for (const Rectangle& b : buttons) {
                    hits += framework::TouchButtonContains(b, p) ? 1 : 0;
                }
                if (hits > 1) {
                    error = where + "두 버튼을 함께 누르는 자리가 있다";
                    return false;
                }
                if (hits > 0 && zone.Contains({p.x, p.y})) {
                    error = where + "스틱 영역 안에서 버튼이 눌린다";
                    return false;
                }
            }
        }
    }
    return true;
}

// 화면 터치 조작 그리기: 숨긴 버튼은 그리지 않고 나머지와 스틱 받침은 그린다. 스틱이 손가락을 잡으면 손잡이가 그 자리에 진하게
// 그려진다. 탭 모드에서는 일시정지 버튼만 그린다(데스크톱의 논리 픽셀 배율은 1 이다)
bool TestTouchOverlayButtons(std::string& error) {
    constexpr int kW = 480;
    constexpr int kH = 270;
    auto draw = [&](const framework::TouchControls& touch, const framework::TouchStick* stick) {
        RenderTexture2D target = LoadRenderTexture(kW, kH);
        BeginTextureMode(target);
        ClearBackground(BLACK);
        framework::DrawTouchOverlay(kW, kH, touch, stick);
        EndTextureMode();
        std::vector<Color> pixels = ReadTexture<Color>(target.texture);
        UnloadRenderTexture(target);
        return pixels;
    };
    auto at = [&](const std::vector<Color>& pixels, float x, float y) {
        return pixels[static_cast<size_t>(static_cast<int>(y)) * kW + static_cast<size_t>(static_cast<int>(x))];
    };
    // 버튼 안쪽(테두리와 가운데 글자를 피한 자리)이 칠해졌는지
    auto painted = [&](const std::vector<Color>& pixels, Rectangle r) {
        return !SameColor(at(pixels, r.x + r.width * 0.2f, r.y + r.height * 0.2f), BLACK);
    };
    const framework::TouchLayout layout = framework::ComputeTouchLayout(kW, kH, 1.0f);
    const framework::TouchStickGeometry& g = layout.stick;
    // 받침 안, 손잡이와 테두리를 피한 자리
    const float sideX = g.rest.x + g.radius * 0.8f;

    const std::vector<Color> all = draw({}, nullptr);
    if (!painted(all, layout.skill) || !painted(all, layout.action) || SameColor(at(all, sideX, g.rest.y), BLACK)) {
        error = "모든 버튼을 그릴 때 S·A 버튼이나 스틱 받침이 칠해지지 않았다";
        return false;
    }
    // 둥근 버튼: 감싸는 정사각형의 구석은 비어 있다
    const Rectangle a = layout.action;
    if (!SameColor(at(all, a.x + a.width * 0.05f, a.y + a.height * 0.05f), BLACK)) {
        error = "A 버튼이 둥글지 않고 정사각형 구석까지 칠했다";
        return false;
    }
    const framework::TouchControls hidden{framework::kTouchButtons & ~framework::Mask(framework::Button::Skill),
                                          framework::TouchStickMode::Horizontal};
    const std::vector<Color> some = draw(hidden, nullptr);
    if (painted(some, layout.skill)) {
        error = "숨긴 S 버튼을 그렸다";
        return false;
    }
    if (!painted(some, layout.action) || !painted(some, layout.pause)) {
        error = "숨기지 않은 버튼(A·일시정지)을 그리지 않았다";
        return false;
    }

    // 받침 원 안에서 닿아 오른쪽으로 끈 손가락: 손잡이가 그 자리에 쉴 때보다 진하게 그려진다
    framework::TouchStick stick;
    const std::vector<framework::TouchPoint> down{{7, {g.rest.x, g.rest.y}}};
    const std::vector<framework::TouchPoint> moved{{7, {sideX, g.rest.y}}};
    stick.Update(g, down, framework::TouchStickMode::EightWay);
    stick.Update(g, moved, framework::TouchStickMode::EightWay);
    const std::vector<Color> held = draw({}, &stick);
    if (!stick.Held() || at(held, sideX, g.rest.y).r <= at(all, sideX, g.rest.y).r) {
        error = "스틱을 잡고 끈 자리에 손잡이를 그리지 않았다";
        return false;
    }

    // 터치 탭 모드: 이동 스틱과 A·B·C·S 는 숨기고 일시정지 버튼만 그린다
    const framework::TouchControls tapMode{framework::kTouchButtons, framework::TouchStickMode::EightWay, true};
    const std::vector<Color> tap = draw(tapMode, nullptr);
    if (painted(tap, layout.action) || painted(tap, layout.skill) || !SameColor(at(tap, sideX, g.rest.y), BLACK)) {
        error = "탭 모드에서 A·S 버튼이나 스틱 받침을 그렸다";
        return false;
    }
    if (!painted(tap, layout.pause)) {
        error = "탭 모드에서 일시정지 버튼을 그리지 않았다";
        return false;
    }
    return true;
}

// BGM 을 Music 으로 틀 때 쓰는 메모리 WAV: raylib 이 같은 샘플레이트·모노·16비트로 읽고 샘플(양 끝 값과 음수 포함)이 그대로다
bool TestWavEncode(std::string& error) {
    namespace synth = framework::synth;
    std::vector<int16_t> pcm;
    for (int i = 0; i < 1000; ++i) {
        pcm.push_back(static_cast<int16_t>((i * 7919) % 65536 - 32768));
    }
    pcm.push_back(INT16_MAX);
    pcm.push_back(INT16_MIN);
    pcm.push_back(0);
    const std::vector<uint8_t> wav = synth::EncodeWavPcm16Mono(pcm);
    Wave wave = LoadWaveFromMemory(".wav", wav.data(), static_cast<int>(wav.size()));
    if (wave.data == nullptr) {
        error = "raylib 이 메모리 WAV 를 읽지 못했다";
        return false;
    }
    bool ok = wave.sampleRate == static_cast<unsigned int>(synth::kSampleRate) && wave.channels == 1 && wave.sampleSize == 16 &&
              wave.frameCount == pcm.size();
    if (!ok) {
        error = "읽은 WAV 의 샘플레이트·채널·비트·길이가 다르다";
    } else {
        const int16_t* samples = static_cast<const int16_t*>(wave.data);
        for (size_t i = 0; i < pcm.size(); ++i) {
            if (samples[i] != pcm[i]) {
                error = "읽은 WAV 의 " + std::to_string(i) + "번 샘플이 다르다";
                ok = false;
                break;
            }
        }
    }
    UnloadWave(wave);
    return ok;
}

bool NoWindow(std::string& error) {
    error = "숨긴 창의 그래픽 컨텍스트를 만들지 못했다";
    return false;
}

bool CheckGraphicsBaseline(std::string& reason) {
    reason = framework::GraphicsBaselineFailure(framework::ProbeGraphics());
    return reason.empty();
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
    if (!framework::GraphicsBaselineFailure(framework::ProbeGraphics()).empty()) {
        RunTest("Render/baseline", CheckGraphicsBaseline, passed, failed);
        CloseWindow();
        return;
    }
    RunTest("Render/palette_roundtrip", TestPaletteRoundtrip, passed, failed);
    RunTest("Render/emissive", TestEmissive, passed, failed);
    RunTest("Render/glow_texel", TestGlowTexel, passed, failed);
    RunTest("Render/outline", TestOutline, passed, failed);
    RunTest("Render/rim_light", TestRimLight, passed, failed);
    RunTest("Render/point_light_rim", TestPointLightRim, passed, failed);
    RunTest("Render/point_light_diffuse", TestPointLightDiffuse, passed, failed);
    RunTest("Render/clamp", TestClamp, passed, failed);
    RunTest("Render/bloom", TestBloom, passed, failed);
    RunTest("Render/vignette", TestVignette, passed, failed);
    RunTest("Render/color_lut_identity", TestColorLutIdentity, passed, failed);
    RunTest("Render/color_lut_grade", TestColorLutGrade, passed, failed);
    RunTest("Render/color_lut_load", TestColorLutLoad, passed, failed);
    RunTest("Render/crt_identity", TestCrtIdentity, passed, failed);
    RunTest("Render/crt_scanline_mask", TestCrtScanlineMask, passed, failed);
    RunTest("Render/crt_curvature", TestCrtCurvature, passed, failed);
    RunTest("Render/debug_font", TestDebugFont, passed, failed);
    RunTest("Render/sprite_anim", TestSpriteAnim, passed, failed);
    RunTest("Render/present_scaling", TestPresentScaling, passed, failed);
    RunTest("Render/ui_layer", TestUiLayer, passed, failed);
    RunTest("Render/initial_window_scale", TestInitialWindowScale, passed, failed);
    RunTest("Render/touch_layout", TestTouchLayout, passed, failed);
    RunTest("Render/touch_overlay_buttons", TestTouchOverlayButtons, passed, failed);
    RunTest("Render/wav_encode", TestWavEncode, passed, failed);
    CloseWindow();
}
