#include "FontRenderer.h"
#include "PlatformDialog.h"

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <utility>

#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
#endif

namespace KineticGlyphs {

namespace {

// ---------------------------------------------------------------------------
// File Loading (UTF-8 path safe on Windows & macOS)
// ---------------------------------------------------------------------------
bool ReadBinaryFile(const std::string& pathUtf8, std::vector<uint8_t>& outBytes) {
    if (pathUtf8.empty()) {
        return false;
    }

#ifdef _WIN32
    const int wideLen = MultiByteToWideChar(
        CP_UTF8, 0, pathUtf8.data(), static_cast<int>(pathUtf8.size()), nullptr, 0);
    if (wideLen <= 0) {
        return false;
    }
    std::wstring widePath(static_cast<size_t>(wideLen), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, pathUtf8.data(), static_cast<int>(pathUtf8.size()), widePath.data(), wideLen);
    std::ifstream file(widePath, std::ios::binary | std::ios::ate);
#else
    std::ifstream file(pathUtf8, std::ios::binary | std::ios::ate);
#endif

    if (!file.is_open()) {
        return false;
    }

    const std::streamsize fileSize = file.tellg();
    if (fileSize <= 0) {
        return false;
    }

    outBytes.resize(static_cast<size_t>(fileSize));
    file.seekg(0, std::ios::beg);
    if (!file.read(reinterpret_cast<char*>(outBytes.data()), fileSize)) {
        outBytes.clear();
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Easing & Deterministic Hash Helpers
// ---------------------------------------------------------------------------
float Clamp01(float v) noexcept {
    return std::max(0.0f, std::min(1.0f, v));
}

float EaseOutCubic(float t) noexcept {
    t = Clamp01(t);
    const float inv = 1.0f - t;
    return 1.0f - inv * inv * inv;
}

float EaseOutBack(float t) noexcept {
    t = Clamp01(t);
    constexpr float c1 = 1.70158f;
    constexpr float c3 = c1 + 1.0f;
    const float u = t - 1.0f;
    return 1.0f + c3 * u * u * u + c1 * u * u;
}

float EaseOutBounce(float t) noexcept {
    t = Clamp01(t);
    constexpr float n1 = 7.5625f;
    constexpr float d1 = 2.75f;
    if (t < 1.0f / d1) {
        return n1 * t * t;
    } else if (t < 2.0f / d1) {
        t -= 1.5f / d1;
        return n1 * t * t + 0.75f;
    } else if (t < 2.5f / d1) {
        t -= 2.25f / d1;
        return n1 * t * t + 0.9375f;
    } else {
        t -= 2.625f / d1;
        return n1 * t * t + 0.984375f;
    }
}

uint32_t HashIndex(uint32_t x) noexcept {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float HashSignedFloat(uint32_t seed) noexcept {
    const uint32_t h = HashIndex(seed);
    return (static_cast<float>(h & 0x00FFFFFFu) / static_cast<float>(0x00800000u)) - 1.0f;
}

struct CharAnimTransform {
    float offsetX = 0.0f;
    float offsetY = 0.0f;
    float scale   = 1.0f;
    float opacity = 1.0f;
};

CharAnimTransform ComputeCharacterTransform(
    AnimPreset preset,
    float progress01,
    float stagger,
    int charIndex,
    int totalChars,
    float fontSizePx) noexcept {
    CharAnimTransform xform;

    const float clampedStagger = std::max(0.0f, stagger);
    float localT = progress01;

    if (totalChars > 1 && clampedStagger > 0.0f) {
        const float totalSpan = 1.0f + clampedStagger * static_cast<float>(totalChars - 1);
        const float start     = static_cast<float>(charIndex) * clampedStagger;
        localT = Clamp01((progress01 * totalSpan) - start);
    }

    switch (preset) {
        case AnimPreset::SlideUpFade: {
            const float eased = EaseOutCubic(localT);
            xform.offsetX = 0.0f;
            xform.offsetY = (1.0f - eased) * (fontSizePx * 0.65f);
            xform.scale   = 1.0f;
            xform.opacity = eased;
            break;
        }
        case AnimPreset::ScalePop: {
            const float eased = EaseOutBack(localT);
            xform.offsetX = 0.0f;
            xform.offsetY = 0.0f;
            xform.scale   = std::max(0.0f, eased);
            xform.opacity = Clamp01(localT * 2.5f);
            break;
        }
        case AnimPreset::RandomScatter: {
            const float eased = EaseOutCubic(localT);
            const float rx = HashSignedFloat(static_cast<uint32_t>(charIndex) * 2u + 17u);
            const float ry = HashSignedFloat(static_cast<uint32_t>(charIndex) * 2u + 53u);
            const float radius = fontSizePx * 1.8f;
            xform.offsetX = (1.0f - eased) * rx * radius;
            xform.offsetY = (1.0f - eased) * ry * radius;
            xform.scale   = 0.35f + 0.65f * eased;
            xform.opacity = eased;
            break;
        }
        case AnimPreset::WaveBounce: {
            const float easedBounce = EaseOutBounce(localT);
            constexpr float kTwoPi = 6.2831853f;
            const float wavePhase = progress01 * kTwoPi * 2.0f + static_cast<float>(charIndex) * 0.55f;
            const float residualWave = (1.0f - progress01) * std::sin(wavePhase) * (fontSizePx * 0.14f);
            xform.offsetX = 0.0f;
            xform.offsetY = -(1.0f - easedBounce) * (fontSizePx * 0.75f) + residualWave;
            xform.scale   = 1.0f;
            xform.opacity = Clamp01(localT * 3.0f);
            break;
        }
    }

    return xform;
}

// ---------------------------------------------------------------------------
// Templated Premultiplied Pixel Compositor (8-bit, 16-bit, 32-bit float)
// ---------------------------------------------------------------------------
template <typename PixelT>
struct PixelTraits;

template <>
struct PixelTraits<PF_Pixel8> {
    static constexpr float kMaxChannel = static_cast<float>(PF_MAX_CHAN8); // 255.0f
    static PF_Pixel8 Pack(float a, float r, float g, float b) noexcept {
        PF_Pixel8 out;
        out.alpha = static_cast<A_u_char>(std::lround(Clamp01(a) * kMaxChannel));
        out.red   = static_cast<A_u_char>(std::lround(Clamp01(r) * kMaxChannel));
        out.green = static_cast<A_u_char>(std::lround(Clamp01(g) * kMaxChannel));
        out.blue  = static_cast<A_u_char>(std::lround(Clamp01(b) * kMaxChannel));
        return out;
    }
    static void Unpack(const PF_Pixel8& p, float& a, float& r, float& g, float& b) noexcept {
        constexpr float inv = 1.0f / kMaxChannel;
        a = static_cast<float>(p.alpha) * inv;
        r = static_cast<float>(p.red)   * inv;
        g = static_cast<float>(p.green) * inv;
        b = static_cast<float>(p.blue)  * inv;
    }
};

template <>
struct PixelTraits<PF_Pixel16> {
    static constexpr float kMaxChannel = static_cast<float>(PF_MAX_CHAN16); // 32768.0f
    static PF_Pixel16 Pack(float a, float r, float g, float b) noexcept {
        PF_Pixel16 out;
        out.alpha = static_cast<A_u_short>(std::lround(Clamp01(a) * kMaxChannel));
        out.red   = static_cast<A_u_short>(std::lround(Clamp01(r) * kMaxChannel));
        out.green = static_cast<A_u_short>(std::lround(Clamp01(g) * kMaxChannel));
        out.blue  = static_cast<A_u_short>(std::lround(Clamp01(b) * kMaxChannel));
        return out;
    }
    static void Unpack(const PF_Pixel16& p, float& a, float& r, float& g, float& b) noexcept {
        constexpr float inv = 1.0f / kMaxChannel;
        a = static_cast<float>(p.alpha) * inv;
        r = static_cast<float>(p.red)   * inv;
        g = static_cast<float>(p.green) * inv;
        b = static_cast<float>(p.blue)  * inv;
    }
};

template <>
struct PixelTraits<PF_PixelFloat> {
    static PF_PixelFloat Pack(float a, float r, float g, float b) noexcept {
        PF_PixelFloat out;
        out.alpha = Clamp01(a);
        out.red   = r;
        out.green = g;
        out.blue  = b;
        return out;
    }
    static void Unpack(const PF_PixelFloat& p, float& a, float& r, float& g, float& b) noexcept {
        a = static_cast<float>(p.alpha);
        r = static_cast<float>(p.red);
        g = static_cast<float>(p.green);
        b = static_cast<float>(p.blue);
    }
};

void ClearWorld(PF_EffectWorld* world, size_t bytesPerPixel) noexcept {
    if (!world || !world->data || world->width <= 0 || world->height <= 0) {
        return;
    }
    const size_t rowBytesToZero = static_cast<size_t>(world->width) * bytesPerPixel;
    auto* basePtr = reinterpret_cast<uint8_t*>(world->data);
    for (A_long y = 0; y < world->height; ++y) {
        std::memset(basePtr + static_cast<ptrdiff_t>(y) * world->rowbytes, 0, rowBytesToZero);
    }
}

float SampleCoverageBilinear(const GlyphBitmap& bmp, float sx, float sy) noexcept {
    if (sx < -0.5f || sy < -0.5f ||
        sx > static_cast<float>(bmp.width) - 0.5f ||
        sy > static_cast<float>(bmp.height) - 0.5f) {
        return 0.0f;
    }

    const int x0 = static_cast<int>(std::floor(sx));
    const int y0 = static_cast<int>(std::floor(sy));
    const int x1 = x0 + 1;
    const int y1 = y0 + 1;

    const float fx = sx - static_cast<float>(x0);
    const float fy = sy - static_cast<float>(y0);

    auto fetch = [&](int x, int y) noexcept -> float {
        if (x < 0 || y < 0 || x >= bmp.width || y >= bmp.height) {
            return 0.0f;
        }
        return static_cast<float>(bmp.coverage[static_cast<size_t>(y) * static_cast<size_t>(bmp.width) +
                                               static_cast<size_t>(x)]) * (1.0f / 255.0f);
    };

    const float c00 = fetch(x0, y0);
    const float c10 = fetch(x1, y0);
    const float c01 = fetch(x0, y1);
    const float c11 = fetch(x1, y1);

    const float top    = c00 + (c10 - c00) * fx;
    const float bottom = c01 + (c11 - c01) * fx;
    return top + (bottom - top) * fy;
}

template <typename PixelT>
void CompositeGlyph(
    PF_EffectWorld* world,
    const GlyphBitmap& bmp,
    float glyphLayerX,
    float glyphLayerY,
    float charScale,
    float charOpacity,
    const ColorRGB& fillColor) noexcept {
    if (!world || !world->data || bmp.width <= 0 || bmp.height <= 0 ||
        charScale <= 0.001f || charOpacity <= 0.0005f) {
        return;
    }

    // Buffer-local top-left of unscaled glyph
    const float localX0 = glyphLayerX - static_cast<float>(world->origin_x);
    const float localY0 = glyphLayerY - static_cast<float>(world->origin_y);

    const bool isUnscaled = std::abs(charScale - 1.0f) < 1e-4f;

    if (isUnscaled) {
        const int dstStartX = static_cast<int>(std::lround(localX0));
        const int dstStartY = static_cast<int>(std::lround(localY0));

        const int minX = std::max(0, dstStartX);
        const int minY = std::max(0, dstStartY);
        const int maxX = std::min(static_cast<int>(world->width),  dstStartX + bmp.width);
        const int maxY = std::min(static_cast<int>(world->height), dstStartY + bmp.height);

        if (minX >= maxX || minY >= maxY) {
            return;
        }

        auto* baseBytes = reinterpret_cast<uint8_t*>(world->data);
        for (int dy = minY; dy < maxY; ++dy) {
            const int sy = dy - dstStartY;
            const uint8_t* srcRow = bmp.coverage.data() + static_cast<size_t>(sy) * static_cast<size_t>(bmp.width);
            auto* dstRow = reinterpret_cast<PixelT*>(baseBytes + static_cast<ptrdiff_t>(dy) * world->rowbytes);

            for (int dx = minX; dx < maxX; ++dx) {
                const int sx = dx - dstStartX;
                const uint8_t covByte = srcRow[sx];
                if (covByte == 0) {
                    continue;
                }

                const float srcA = (static_cast<float>(covByte) * (1.0f / 255.0f)) * charOpacity;
                if (srcA <= 0.0f) {
                    continue;
                }

                const float srcR = fillColor.r * srcA;
                const float srcG = fillColor.g * srcA;
                const float srcB = fillColor.b * srcA;

                float dstA = 0.0f, dstR = 0.0f, dstG = 0.0f, dstB = 0.0f;
                PixelTraits<PixelT>::Unpack(dstRow[dx], dstA, dstR, dstG, dstB);

                const float invSrcA = 1.0f - srcA;
                dstRow[dx] = PixelTraits<PixelT>::Pack(
                    srcA + dstA * invSrcA,
                    srcR + dstR * invSrcA,
                    srcG + dstG * invSrcA,
                    srcB + dstB * invSrcA
                );
            }
        }
        return;
    }

    // Scaled path: scale around the glyph bitmap center with bilinear coverage sampling
    const float halfW = static_cast<float>(bmp.width) * 0.5f;
    const float halfH = static_cast<float>(bmp.height) * 0.5f;
    const float centerX = localX0 + halfW;
    const float centerY = localY0 + halfH;

    const float scaledHalfW = halfW * charScale + 1.0f;
    const float scaledHalfH = halfH * charScale + 1.0f;

    const int minX = std::max(0, static_cast<int>(std::floor(centerX - scaledHalfW)));
    const int minY = std::max(0, static_cast<int>(std::floor(centerY - scaledHalfH)));
    const int maxX = std::min(static_cast<int>(world->width),  static_cast<int>(std::ceil(centerX + scaledHalfW)));
    const int maxY = std::min(static_cast<int>(world->height), static_cast<int>(std::ceil(centerY + scaledHalfH)));

    if (minX >= maxX || minY >= maxY) {
        return;
    }

    const float invScale = 1.0f / charScale;
    auto* baseBytes = reinterpret_cast<uint8_t*>(world->data);

    for (int dy = minY; dy < maxY; ++dy) {
        const float sy = ((static_cast<float>(dy) + 0.5f) - centerY) * invScale + halfH - 0.5f;
        auto* dstRow = reinterpret_cast<PixelT*>(baseBytes + static_cast<ptrdiff_t>(dy) * world->rowbytes);

        for (int dx = minX; dx < maxX; ++dx) {
            const float sx = ((static_cast<float>(dx) + 0.5f) - centerX) * invScale + halfW - 0.5f;
            const float cov = SampleCoverageBilinear(bmp, sx, sy);
            if (cov <= 0.0005f) {
                continue;
            }

            const float srcA = cov * charOpacity;
            const float srcR = fillColor.r * srcA;
            const float srcG = fillColor.g * srcA;
            const float srcB = fillColor.b * srcA;

            float dstA = 0.0f, dstR = 0.0f, dstG = 0.0f, dstB = 0.0f;
            PixelTraits<PixelT>::Unpack(dstRow[dx], dstA, dstR, dstG, dstB);

            const float invSrcA = 1.0f - srcA;
            dstRow[dx] = PixelTraits<PixelT>::Pack(
                srcA + dstA * invSrcA,
                srcR + dstR * invSrcA,
                srcG + dstG * invSrcA,
                srcB + dstB * invSrcA
            );
        }
    }
}

struct PositionedGlyph {
    std::shared_ptr<const GlyphBitmap> bitmap;
    float layerX  = 0.0f;
    float layerY  = 0.0f;
    float scale   = 1.0f;
    float opacity = 1.0f;
};

template <typename PixelT>
void RenderPositionedGlyphs(
    PF_EffectWorld* outputWorld,
    const std::vector<PositionedGlyph>& glyphs,
    const ColorRGB& fillColor) noexcept {
    ClearWorld(outputWorld, sizeof(PixelT));
    for (const auto& item : glyphs) {
        if (item.bitmap) {
            CompositeGlyph<PixelT>(
                outputWorld,
                *item.bitmap,
                item.layerX,
                item.layerY,
                item.scale,
                item.opacity,
                fillColor
            );
        }
    }
}

} // namespace

// ---------------------------------------------------------------------------
// FontCache Implementation
// ---------------------------------------------------------------------------
FontCache& FontCache::Instance() {
    static FontCache instance;
    return instance;
}

std::shared_ptr<FontFaceEntry> FontCache::LoadFontFromDisk(const std::string& fontPathUtf8) {
    auto entry = std::make_shared<FontFaceEntry>();
    entry->resolvedPath = fontPathUtf8;

    if (!ReadBinaryFile(fontPathUtf8, entry->fontBytes)) {
        return nullptr;
    }

    const int fontOffset = stbtt_GetFontOffsetForIndex(entry->fontBytes.data(), 0);
    if (fontOffset < 0) {
        return nullptr;
    }

    if (!stbtt_InitFont(&entry->info, entry->fontBytes.data(), fontOffset)) {
        return nullptr;
    }

    stbtt_GetFontVMetrics(&entry->info, &entry->ascent, &entry->descent, &entry->lineGap);
    return entry;
}

std::shared_ptr<FontFaceEntry> FontCache::GetFont(const std::string& fontPathUtf8) {
    const std::string effectivePath =
        fontPathUtf8.empty() ? GetDefaultSystemFontPath() : fontPathUtf8;

    {
        std::lock_guard<std::mutex> lock(faceMutex_);
        auto it = faceCache_.find(effectivePath);
        if (it != faceCache_.end()) {
            return it->second;
        }
    }

    // Load and parse outside the lock so concurrent MFR threads don't stall on disk I/O
    std::shared_ptr<FontFaceEntry> loaded = LoadFontFromDisk(effectivePath);
    std::string cacheKey = effectivePath;

    if (!loaded) {
        const std::string fallbackPath = GetDefaultSystemFontPath();
        if (fallbackPath != effectivePath) {
            {
                std::lock_guard<std::mutex> lock(faceMutex_);
                auto it = faceCache_.find(fallbackPath);
                if (it != faceCache_.end()) {
                    return it->second;
                }
            }
            loaded = LoadFontFromDisk(fallbackPath);
            cacheKey = fallbackPath;
        }
    }

    if (!loaded) {
        return nullptr;
    }

    std::lock_guard<std::mutex> lock(faceMutex_);
    auto [it, inserted] = faceCache_.try_emplace(cacheKey, loaded);
    return it->second;
}

std::shared_ptr<const GlyphBitmap> FontCache::GetGlyph(
    const std::shared_ptr<FontFaceEntry>& face,
    float pixelSize,
    uint32_t codepoint) {
    if (!face) {
        return nullptr;
    }

    const float clampedPx = std::max(1.0f, pixelSize);
    const GlyphCacheKey key{
        static_cast<int>(std::lround(clampedPx * 10.0f)),
        codepoint
    };

    {
        std::lock_guard<std::mutex> lock(face->glyphMutex);
        auto it = face->glyphCache.find(key);
        if (it != face->glyphCache.end()) {
            return it->second;
        }
    }

    // Rasterize outside lock (stbtt_fontinfo & fontBytes are strictly read-only)
    const float quantizedPx = static_cast<float>(key.sizeTenths) * 0.1f;
    const float scale = stbtt_ScaleForPixelHeight(&face->info, quantizedPx);

    int advWidth = 0;
    int lsb = 0;
    stbtt_GetCodepointHMetrics(&face->info, static_cast<int>(codepoint), &advWidth, &lsb);

    int ix0 = 0, iy0 = 0, ix1 = 0, iy1 = 0;
    stbtt_GetCodepointBitmapBox(
        &face->info, static_cast<int>(codepoint), scale, scale, &ix0, &iy0, &ix1, &iy1);

    auto glyph = std::make_shared<GlyphBitmap>();
    glyph->advanceWidth    = static_cast<float>(advWidth) * scale;
    glyph->leftSideBearing = static_cast<float>(lsb) * scale;
    glyph->xOffset         = ix0;
    glyph->yOffset         = iy0;
    glyph->width           = std::max(0, ix1 - ix0);
    glyph->height          = std::max(0, iy1 - iy0);

    if (glyph->width > 0 && glyph->height > 0) {
        glyph->coverage.resize(
            static_cast<size_t>(glyph->width) * static_cast<size_t>(glyph->height), 0);
        stbtt_MakeCodepointBitmap(
            &face->info,
            glyph->coverage.data(),
            glyph->width,
            glyph->height,
            glyph->width,
            scale,
            scale,
            static_cast<int>(codepoint)
        );
    }

    std::lock_guard<std::mutex> lock(face->glyphMutex);
    if (face->glyphCache.size() >= FontFaceEntry::kMaxGlyphsPerFace) {
        face->glyphCache.clear();
    }
    auto [it, inserted] = face->glyphCache.try_emplace(key, glyph);
    return it->second;
}

// ---------------------------------------------------------------------------
// FontRenderer Implementation
// ---------------------------------------------------------------------------
std::vector<uint32_t> FontRenderer::DecodeUtf8(const std::string& utf8) {
    std::vector<uint32_t> codepoints;
    codepoints.reserve(utf8.size());

    const size_t n = utf8.size();
    size_t i = 0;

    while (i < n) {
        const uint8_t b0 = static_cast<uint8_t>(utf8[i]);

        // Normalize CRLF -> LF
        if (b0 == '\r') {
            if (i + 1 < n && utf8[i + 1] == '\n') {
                ++i;
            }
            codepoints.push_back(static_cast<uint32_t>('\n'));
            ++i;
            continue;
        }

        if ((b0 & 0x80u) == 0) {
            codepoints.push_back(b0);
            ++i;
        } else if ((b0 & 0xE0u) == 0xC0u && i + 1 < n) {
            const uint8_t b1 = static_cast<uint8_t>(utf8[i + 1]);
            if ((b1 & 0xC0u) == 0x80u) {
                const uint32_t cp = (static_cast<uint32_t>(b0 & 0x1Fu) << 6) |
                                    static_cast<uint32_t>(b1 & 0x3Fu);
                codepoints.push_back(cp >= 0x80u ? cp : 0xFFFDu);
                i += 2;
            } else {
                codepoints.push_back(0xFFFDu);
                ++i;
            }
        } else if ((b0 & 0xF0u) == 0xE0u && i + 2 < n) {
            const uint8_t b1 = static_cast<uint8_t>(utf8[i + 1]);
            const uint8_t b2 = static_cast<uint8_t>(utf8[i + 2]);
            if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
                const uint32_t cp = (static_cast<uint32_t>(b0 & 0x0Fu) << 12) |
                                    (static_cast<uint32_t>(b1 & 0x3Fu) << 6)  |
                                    static_cast<uint32_t>(b2 & 0x3Fu);
                const bool invalid = (cp < 0x800u) || (cp >= 0xD800u && cp <= 0xDFFFu);
                codepoints.push_back(invalid ? 0xFFFDu : cp);
                i += 3;
            } else {
                codepoints.push_back(0xFFFDu);
                ++i;
            }
        } else if ((b0 & 0xF8u) == 0xF0u && i + 3 < n) {
            const uint8_t b1 = static_cast<uint8_t>(utf8[i + 1]);
            const uint8_t b2 = static_cast<uint8_t>(utf8[i + 2]);
            const uint8_t b3 = static_cast<uint8_t>(utf8[i + 3]);
            if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && (b3 & 0xC0u) == 0x80u) {
                const uint32_t cp = (static_cast<uint32_t>(b0 & 0x07u) << 18) |
                                    (static_cast<uint32_t>(b1 & 0x3Fu) << 12) |
                                    (static_cast<uint32_t>(b2 & 0x3Fu) << 6)  |
                                    static_cast<uint32_t>(b3 & 0x3Fu);
                const bool invalid = (cp < 0x10000u) || (cp > 0x10FFFFu);
                codepoints.push_back(invalid ? 0xFFFDu : cp);
                i += 4;
            } else {
                codepoints.push_back(0xFFFDu);
                ++i;
            }
        } else {
            codepoints.push_back(0xFFFDu);
            ++i;
        }
    }

    return codepoints;
}

PF_Err FontRenderer::RenderToWorld(
    PF_EffectWorld* outputWorld,
    PixelDepth depth,
    const RenderParams& params) {
    if (!outputWorld) {
        return PF_Err_BAD_CALLBACK_PARAM;
    }
    if (!outputWorld->data || outputWorld->width <= 0 || outputWorld->height <= 0) {
        return PF_Err_NONE;
    }

    auto clearOnly = [&]() -> PF_Err {
        switch (depth) {
            case PixelDepth::Depth8:   ClearWorld(outputWorld, sizeof(PF_Pixel8));     break;
            case PixelDepth::Depth16:  ClearWorld(outputWorld, sizeof(PF_Pixel16));    break;
            case PixelDepth::Depth32F: ClearWorld(outputWorld, sizeof(PF_PixelFloat)); break;
        }
        return PF_Err_NONE;
    };

    const std::vector<uint32_t> codepoints = DecodeUtf8(params.textUtf8);
    if (codepoints.empty()) {
        return clearOnly();
    }

    FontCache& cache = FontCache::Instance();
    std::shared_ptr<FontFaceEntry> face = cache.GetFont(params.fontPathUtf8);
    if (!face) {
        return clearOnly();
    }

    const float dsScale = std::max(0.01f, (params.downsampleX + params.downsampleY) * 0.5f);
    const float pixelHeight = std::max(4.0f, params.fontSizePx * dsScale);
    const float tracking    = params.trackingPx * dsScale;
    const float metricScale = stbtt_ScaleForPixelHeight(&face->info, pixelHeight);
    const float lineAdvance =
        static_cast<float>(face->ascent - face->descent + face->lineGap) * metricScale;

    int animatableCount = 0;
    for (uint32_t cp : codepoints) {
        if (cp != '\n') {
            ++animatableCount;
        }
    }

    if (animatableCount == 0) {
        return clearOnly();
    }

    const float progress01 = Clamp01(params.progressPct * 0.01f);

    std::vector<PositionedGlyph> positioned;
    positioned.reserve(codepoints.size());

    float penX = params.anchorX;
    float penY = params.anchorY;
    uint32_t prevCodepoint = 0;
    int visibleCharIndex = 0;

    for (uint32_t cp : codepoints) {
        if (cp == '\n') {
            penX = params.anchorX;
            penY += lineAdvance;
            prevCodepoint = 0;
            continue;
        }

        if (prevCodepoint != 0) {
            const int kern = stbtt_GetCodepointKernAdvance(
                &face->info, static_cast<int>(prevCodepoint), static_cast<int>(cp));
            penX += static_cast<float>(kern) * metricScale;
        }

        std::shared_ptr<const GlyphBitmap> glyph = cache.GetGlyph(face, pixelHeight, cp);
        if (glyph) {
            const CharAnimTransform xform = ComputeCharacterTransform(
                params.preset,
                progress01,
                params.stagger,
                visibleCharIndex,
                animatableCount,
                pixelHeight
            );

            if (glyph->width > 0 && glyph->height > 0 && xform.opacity > 0.0005f) {
                PositionedGlyph item;
                item.bitmap  = glyph;
                item.layerX  = penX + static_cast<float>(glyph->xOffset) + xform.offsetX;
                item.layerY  = penY + static_cast<float>(glyph->yOffset) + xform.offsetY;
                item.scale   = xform.scale;
                item.opacity = xform.opacity;
                positioned.push_back(std::move(item));
            }

            penX += glyph->advanceWidth + tracking;
        }

        prevCodepoint = cp;
        ++visibleCharIndex;
    }

    switch (depth) {
        case PixelDepth::Depth8:
            RenderPositionedGlyphs<PF_Pixel8>(outputWorld, positioned, params.fillColor);
            break;
        case PixelDepth::Depth16:
            RenderPositionedGlyphs<PF_Pixel16>(outputWorld, positioned, params.fillColor);
            break;
        case PixelDepth::Depth32F:
            RenderPositionedGlyphs<PF_PixelFloat>(outputWorld, positioned, params.fillColor);
            break;
    }

    return PF_Err_NONE;
}

} // namespace KineticGlyphs
