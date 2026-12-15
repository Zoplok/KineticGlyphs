#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "AEConfig.h"
#include "AE_Effect.h"
#include "stb_truetype.h"

namespace KineticGlyphs {

enum class AnimPreset : int {
    SlideUpFade   = 1,
    ScalePop      = 2,
    RandomScatter = 3,
    WaveBounce    = 4
};

enum class PixelDepth {
    Depth8,
    Depth16,
    Depth32F
};

struct ColorRGB {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
};

struct RenderParams {
    std::string textUtf8;
    std::string fontPathUtf8;
    float       progressPct  = 100.0f;
    float       stagger      = 0.08f;
    AnimPreset  preset       = AnimPreset::SlideUpFade;
    float       fontSizePx   = 96.0f;
    float       trackingPx   = 0.0f;
    ColorRGB    fillColor    = {1.0f, 1.0f, 1.0f};
    float       anchorX      = 0.0f;
    float       anchorY      = 0.0f;
    float       downsampleX  = 1.0f;
    float       downsampleY  = 1.0f;
};

struct GlyphBitmap {
    int   width            = 0;
    int   height           = 0;
    int   xOffset          = 0;
    int   yOffset          = 0;
    float advanceWidth     = 0.0f;
    float leftSideBearing  = 0.0f;
    std::vector<uint8_t> coverage;
};

struct GlyphCacheKey {
    int      sizeTenths = 0; // quantized pixel size (0.1 px)
    uint32_t codepoint  = 0;

    bool operator==(const GlyphCacheKey& other) const noexcept {
        return sizeTenths == other.sizeTenths && codepoint == other.codepoint;
    }
};

struct GlyphCacheKeyHash {
    size_t operator()(const GlyphCacheKey& k) const noexcept {
        const uint64_t packed =
            (static_cast<uint64_t>(static_cast<uint32_t>(k.sizeTenths)) << 32) |
            static_cast<uint64_t>(k.codepoint);
        return std::hash<uint64_t>{}(packed);
    }
};

struct FontFaceEntry {
    static constexpr size_t kMaxGlyphsPerFace = 4096;

    std::string          resolvedPath;
    std::vector<uint8_t> fontBytes; // Immutable after creation
    stbtt_fontinfo       info{};    // Immutable after creation
    int                  ascent   = 0;
    int                  descent  = 0;
    int                  lineGap  = 0;

    mutable std::mutex glyphMutex;
    std::unordered_map<GlyphCacheKey, std::shared_ptr<const GlyphBitmap>, GlyphCacheKeyHash> glyphCache;
};

/**
 * Thread-safe (MFR-safe) font & glyph cache.
 * No mutable raw global state: owns a single C++17 thread-safe Meyer's singleton
 * guarded by std::mutex and returning immutable std::shared_ptr handles.
 */
class FontCache {
public:
    static FontCache& Instance();

    FontCache(const FontCache&)            = delete;
    FontCache& operator=(const FontCache&) = delete;

    std::shared_ptr<FontFaceEntry> GetFont(const std::string& fontPathUtf8);

    std::shared_ptr<const GlyphBitmap> GetGlyph(
        const std::shared_ptr<FontFaceEntry>& face,
        float pixelSize,
        uint32_t codepoint);

private:
    FontCache() = default;

    std::shared_ptr<FontFaceEntry> LoadFontFromDisk(const std::string& fontPathUtf8);

    std::mutex faceMutex_;
    std::unordered_map<std::string, std::shared_ptr<FontFaceEntry>> faceCache_;
};

class FontRenderer {
public:
    /**
     * Decodes a UTF-8 byte sequence into Unicode codepoints (normalizing CRLF -> LF).
     */
    static std::vector<uint32_t> DecodeUtf8(const std::string& utf8);

    /**
     * Clears outputWorld to transparent black and procedurally renders the animated
     * glyphs using premultiplied alpha compositing for 8-bit, 16-bit, or 32-bit float.
     */
    static PF_Err RenderToWorld(
        PF_EffectWorld* outputWorld,
        PixelDepth depth,
        const RenderParams& params);
};

} // namespace KineticGlyphs
