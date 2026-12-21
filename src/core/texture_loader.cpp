#include "texture_loader.h"
#include "addresses.h"

#include <windows.h>
#include <gdiplus.h>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace projectwmd {

namespace {

using GetResMgrFn  = void*(__cdecl*)();
using CreateResFn  = void*(__thiscall*)(void* resMgr, uint32_t typeTag, int fixedIdx);
using UploadRgbaFn = uint8_t(__thiscall*)(void* tex, const void* rgba, int w, int h, int bpp, const char* name);
using GetResIdFn   = uint32_t*(__thiscall*)(void* res);

static ULONG_PTR g_gdiplusToken = 0;
static bool g_gdiplusReady = false;
static uint32_t g_texCounter = 1;

struct CachedTexture {
    uint32_t resId = 0;
    void* crmTex = nullptr;
    int width = 0;
    int height = 0;
};

static std::unordered_map<std::string, CachedTexture> g_cache;
static std::unordered_map<std::string, uint32_t> g_rowIconCache;
static uint32_t g_coreIconResId = 0;
static uint32_t g_defaultIconResId = 0;
static uint32_t g_settingBoxResId = 0;
static uint32_t g_scrollTrackResId = 0;
static uint32_t g_scrollThumbResId = 0;

bool EnsureGdiplus() {
    if (g_gdiplusReady) return true;
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&g_gdiplusToken, &input, nullptr) == Gdiplus::Ok) {
        g_gdiplusReady = true;
        return true;
    }
    return false;
}

uint32_t UploadRgbaBuffer(const uint8_t* rgba, int w, int h, const char* debugTag, void** outCrmTex = nullptr) {
    if (!rgba || w <= 0 || h <= 0) return 0;
    const auto& a = projectwmd::addr::Get();
    if (!a.fn_get_resmgr || !a.fn_create_res || !a.fn_upload_rgba || !a.g_tex_type_tag) return 0;
    auto getResMgr  = reinterpret_cast<GetResMgrFn>(a.fn_get_resmgr);
    auto createRes  = reinterpret_cast<CreateResFn>(a.fn_create_res);
    auto uploadRgba = reinterpret_cast<UploadRgbaFn>(a.fn_upload_rgba);
    void* resMgr = getResMgr();
    if (!resMgr) return 0;

    // IMPORTANT (Ghidra-verified in FUN_006e4bd0):
    // Team17's preloaded texture uploader sets BOTH XImage.m_Width and XImage.m_Height
    // to cRM_Texture.m_Width (+0x70) and memcpy's (m_Width * m_Width * 4) bytes!
    // Always upload a square (sq x sq) buffer and crop UV sub-rect (+0xC0..+0xCC) for non-square images.
    int sq = (w >= h) ? w : h;
    std::vector<uint8_t> squareBuf;
    const uint8_t* uploadPtr = rgba;
    if (w != h) {
        squareBuf.assign(static_cast<size_t>(sq) * static_cast<size_t>(sq) * 4u, 0u);
        for (int y = 0; y < h; ++y) {
            memcpy(squareBuf.data() + static_cast<size_t>(y) * static_cast<size_t>(sq) * 4u,
                   rgba + static_cast<size_t>(y) * static_cast<size_t>(w) * 4u,
                   static_cast<size_t>(w) * 4u);
        }
        uploadPtr = squareBuf.data();
    }

    uint32_t typeTag = *reinterpret_cast<uint16_t*>(a.g_tex_type_tag);
    void* tex = createRes(resMgr, typeTag, -1);
    if (!tex) return 0;

    char uniqueName[128] = {};
    snprintf(uniqueName, sizeof(uniqueName), "ProjectWMD_%s_%u", debugTag, g_texCounter++);

    if (!uploadRgba(tex, uploadPtr, sq, sq, 4, uniqueName)) {
        return 0;
    }

    // For non-square images, configure native cRM_Texture sub-texture UVs (read by FUN_00499ef0 & FUN_00499e50)
    if (w != h) {
        auto* t = reinterpret_cast<char*>(tex);
        float uMax = static_cast<float>(w) / static_cast<float>(sq);
        float vMax = static_cast<float>(h) / static_cast<float>(sq);
        *reinterpret_cast<uint8_t*>(t + 0x65) = 1; // m_bIsSubTex
        *reinterpret_cast<float*>(t + 0x98) = 0.0f;
        *reinterpret_cast<float*>(t + 0x9C) = 0.0f;
        *reinterpret_cast<float*>(t + 0xA0) = static_cast<float>(w);
        *reinterpret_cast<float*>(t + 0xA4) = static_cast<float>(h);
        *reinterpret_cast<float*>(t + 0xC0) = 0.0f;
        *reinterpret_cast<float*>(t + 0xC4) = 0.0f;
        *reinterpret_cast<float*>(t + 0xC8) = uMax;
        *reinterpret_cast<float*>(t + 0xCC) = vMax;
    }

    if (outCrmTex) *outCrmTex = tex;
    auto* vtbl = *reinterpret_cast<void***>(tex);
    auto getId = reinterpret_cast<GetResIdFn>(vtbl[0x20 / 4]);
    uint32_t* pId = getId(tex);
    return pId ? *pId : 0;
}

// Crisp procedural 64x64 icon generator into an RGBA buffer
void FillProceduralBadgeRgba(std::vector<uint8_t>& buf, bool isCore) {
    constexpr int W = 64, H = 64;
    buf.assign(W * H * 4, 0);

    auto setPx = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        if (x < 0 || x >= W || y < 0 || y >= H) return;
        size_t off = static_cast<size_t>((y * W + x) * 4);
        buf[off + 0] = r;
        buf[off + 1] = g;
        buf[off + 2] = b;
        buf[off + 3] = a;
    };

    // Rounded badge background + crisp border
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            int dx = (x < 8) ? (8 - x) : (x >= W - 8 ? x - (W - 9) : 0);
            int dy = (y < 8) ? (8 - y) : (y >= H - 8 ? y - (H - 9) : 0);
            if (dx * dx + dy * dy > 64) continue;

            bool border = (x < 3 || x >= W - 3 || y < 3 || y >= H - 3 || dx * dx + dy * dy > 36);
            if (isCore) {
                if (border) {
                    setPx(x, y, 120, 225, 255, 255);
                } else {
                    uint8_t grad = static_cast<uint8_t>(26 + (H - y) * 28 / H);
                    setPx(x, y, 18, static_cast<uint8_t>(grad + 48), static_cast<uint8_t>(grad + 76), 255);
                }
            } else {
                if (border) {
                    setPx(x, y, 255, 195, 70, 255);
                } else {
                    uint8_t grad = static_cast<uint8_t>(38 + (H - y) * 32 / H);
                    setPx(x, y, static_cast<uint8_t>(grad + 90), static_cast<uint8_t>(grad + 25), 25, 255);
                }
            }
        }
    }

    // Draw bold geometric "W" (for ProjectWMD Core) or crosshair (for generic mods)
    if (isCore) {
        for (int y = 18; y < 48; ++y) {
            for (int x = 12; x < 52; ++x) {
                float fy = static_cast<float>(y - 18) / 30.0f;
                float leftStem   = 15.0f + fy * 5.0f;
                float midLeft    = 32.0f - fy * 12.0f;
                float midRight   = 32.0f + fy * 12.0f;
                float rightStem  = 49.0f - fy * 5.0f;
                bool hit = (x >= leftStem - 2.5f && x <= leftStem + 2.5f) ||
                           (x >= rightStem - 2.5f && x <= rightStem + 2.5f) ||
                           (fy > 0.35f && x >= midLeft - 2.5f && x <= midLeft + 2.5f) ||
                           (fy > 0.35f && x >= midRight - 2.5f && x <= midRight + 2.5f);
                if (hit) {
                    setPx(x, y, 245, 252, 255, 255);
                }
            }
        }
    } else {
        for (int y = 14; y < 50; ++y) {
            for (int x = 14; x < 50; ++x) {
                int cx = x - 32, cy = y - 32;
                int d2 = cx * cx + cy * cy;
                bool ring = (d2 >= 160 && d2 <= 256);
                bool cross = ((cx >= -2 && cx <= 2) || (cy >= -2 && cy <= 2)) && d2 <= 324;
                if (ring || cross) {
                    setPx(x, y, 255, 245, 220, 255);
                }
            }
        }
    }
}

uint32_t CreateProceduralBadge(bool isCore) {
    std::vector<uint8_t> buf;
    FillProceduralBadgeRgba(buf, isCore);
    return UploadRgbaBuffer(buf.data(), 64, 64, isCore ? "CoreBadge" : "DefaultBadge");
}

void ApplyRowStatusOverlay(std::vector<uint8_t>& buf, int W, int H, bool enabled) {
    // Dim & desaturate disabled mod icons so OFF state is unmistakable at a glance
    if (!enabled) {
        for (int i = 0; i < W * H; ++i) {
            uint8_t r = buf[i * 4 + 0];
            uint8_t g = buf[i * 4 + 1];
            uint8_t b = buf[i * 4 + 2];
            uint8_t a = buf[i * 4 + 3];
            uint8_t lum = static_cast<uint8_t>((r * 77u + g * 150u + b * 29u) >> 8);
            uint8_t dim = static_cast<uint8_t>(lum * 42u / 100u);
            buf[i * 4 + 0] = dim;
            buf[i * 4 + 1] = static_cast<uint8_t>(dim + 3u);
            buf[i * 4 + 2] = static_cast<uint8_t>(dim + 6u);
            buf[i * 4 + 3] = static_cast<uint8_t>(a * 78u / 100u);
        }
    }

    // Draw crisp bottom-right status indicator dot (bright green = ON, crimson red = OFF)
    const int cx = W - 12;
    const int cy = H - 12;
    const int outerR2 = 10 * 10;
    const int innerR2 = 7 * 7;
    for (int y = cy - 11; y <= cy + 11; ++y) {
        if (y < 0 || y >= H) continue;
        for (int x = cx - 11; x <= cx + 11; ++x) {
            if (x < 0 || x >= W) continue;
            int dx = x - cx;
            int dy = y - cy;
            int d2 = dx * dx + dy * dy;
            if (d2 > outerR2) continue;
            size_t off = static_cast<size_t>((y * W + x) * 4);
            if (d2 <= innerR2) {
                if (enabled) {
                    buf[off + 0] = 60;  // #3CE878 vibrant green
                    buf[off + 1] = 232;
                    buf[off + 2] = 120;
                    buf[off + 3] = 255;
                } else {
                    buf[off + 0] = 217; // #D94444 crisp red-off
                    buf[off + 1] = 68;
                    buf[off + 2] = 68;
                    buf[off + 3] = 255;
                }
            } else {
                // Dark high-contrast ring around status dot
                buf[off + 0] = 16;
                buf[off + 1] = 28;
                buf[off + 2] = 36;
                buf[off + 3] = 255;
            }
        }
    }
}

} // namespace

uint32_t GetBlankTexResId() {
    uintptr_t tagAddr = projectwmd::addr::Get().g_tex_type_tag;
    if (!tagAddr) return 0;
    uint32_t typeTag = *reinterpret_cast<uint16_t*>(tagAddr);
    return (typeTag << 16) | 0x008Du;
}

uint32_t GetCoreIconResId() {
    if (g_coreIconResId == 0) {
        g_coreIconResId = CreateProceduralBadge(true);
    }
    return g_coreIconResId ? g_coreIconResId : GetBlankTexResId();
}

uint32_t GetDefaultModIconResId() {
    if (g_defaultIconResId == 0) {
        g_defaultIconResId = CreateProceduralBadge(false);
    }
    return g_defaultIconResId ? g_defaultIconResId : GetBlankTexResId();
}

uint32_t GetModRowIconResId(const std::string& modId, const std::string& iconPath, bool isCore, bool enabled) {
    // Key by modId + enabled so every mod has a unique ResID for instant live toggle swap
    std::string cacheKey = modId + "|" + iconPath + (isCore ? "|C|" : "|M|") + (enabled ? "1" : "0");
    auto it = g_rowIconCache.find(cacheKey);
    if (it != g_rowIconCache.end()) {
        return it->second ? it->second : GetBlankTexResId();
    }

    constexpr int W = 64, H = 64;
    std::vector<uint8_t> rgba(W * H * 4, 0);
    bool loadedFromFile = false;

    if (!iconPath.empty() && EnsureGdiplus()) {
        int wlen = MultiByteToWideChar(CP_UTF8, 0, iconPath.c_str(), -1, nullptr, 0);
        if (wlen > 1) {
            std::wstring wpath(static_cast<size_t>(wlen), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, iconPath.c_str(), -1, wpath.data(), wlen);
            Gdiplus::Bitmap srcBmp(wpath.c_str());
            if (srcBmp.GetLastStatus() == Gdiplus::Ok) {
                Gdiplus::Bitmap scaled(W, H, PixelFormat32bppARGB);
                Gdiplus::Graphics gfx(&scaled);
                gfx.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                gfx.DrawImage(&srcBmp, 0, 0, W, H);

                Gdiplus::Rect rc(0, 0, W, H);
                Gdiplus::BitmapData bd{};
                if (scaled.LockBits(&rc, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) == Gdiplus::Ok) {
                    const auto* src = static_cast<const uint8_t*>(bd.Scan0);
                    for (int y = 0; y < H; ++y) {
                        const uint8_t* row = src + y * bd.Stride;
                        for (int x = 0; x < W; ++x) {
                            size_t dst = static_cast<size_t>((y * W + x) * 4);
                            rgba[dst + 0] = row[x * 4 + 2]; // R
                            rgba[dst + 1] = row[x * 4 + 1]; // G
                            rgba[dst + 2] = row[x * 4 + 0]; // B
                            rgba[dst + 3] = row[x * 4 + 3]; // A
                        }
                    }
                    scaled.UnlockBits(&bd);
                    loadedFromFile = true;
                }
            }
        }
    }

    if (!loadedFromFile) {
        FillProceduralBadgeRgba(rgba, isCore);
    }

    ApplyRowStatusOverlay(rgba, W, H, enabled);
    uint32_t resId = UploadRgbaBuffer(rgba.data(), W, H, enabled ? "ModRowOn" : "ModRowOff");
    g_rowIconCache[cacheKey] = resId;
    return resId ? resId : GetBlankTexResId();
}

uint32_t GetSettingBoxTexResId() {
    if (g_settingBoxResId == 0) {
        constexpr int W = 160, H = 36;
        std::vector<uint8_t> buf(W * H * 4, 0);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                bool edge = (x == 0 || x == W - 1 || y == 0 || y == H - 1);
                size_t off = static_cast<size_t>((y * W + x) * 4);
                if (edge) {
                    buf[off + 0] = 88;
                    buf[off + 1] = 168;
                    buf[off + 2] = 192;
                    buf[off + 3] = 200;
                } else {
                    buf[off + 0] = 24;
                    buf[off + 1] = 52;
                    buf[off + 2] = 66;
                    buf[off + 3] = 225;
                }
            }
        }
        g_settingBoxResId = UploadRgbaBuffer(buf.data(), W, H, "SettingBox");
    }
    return g_settingBoxResId ? g_settingBoxResId : GetBlankTexResId();
}

static uint32_t CreateSolidSquareTex(uint8_t r, uint8_t g, uint8_t b, uint8_t a, const char* tag) {
    constexpr int S = 8;
    std::vector<uint8_t> buf(S * S * 4);
    for (int i = 0; i < S * S; ++i) {
        buf[i * 4 + 0] = r;
        buf[i * 4 + 1] = g;
        buf[i * 4 + 2] = b;
        buf[i * 4 + 3] = a;
    }
    return UploadRgbaBuffer(buf.data(), S, S, tag);
}

uint32_t GetScrollTrackTexResId() {
    if (g_scrollTrackResId == 0) {
        g_scrollTrackResId = CreateSolidSquareTex(14, 42, 56, 170, "ScrollTrack");
    }
    return g_scrollTrackResId ? g_scrollTrackResId : GetBlankTexResId();
}

uint32_t GetScrollThumbTexResId() {
    if (g_scrollThumbResId == 0) {
        g_scrollThumbResId = CreateSolidSquareTex(216, 240, 248, 235, "ScrollThumb");
    }
    return g_scrollThumbResId ? g_scrollThumbResId : GetBlankTexResId();
}

uint32_t LoadImageFileAsResId(const std::string& filePath, int* outW, int* outH) {
    if (outW) *outW = 0;
    if (outH) *outH = 0;
    if (filePath.empty()) return 0;
    auto it = g_cache.find(filePath);
    if (it != g_cache.end()) {
        if (outW) *outW = it->second.width;
        if (outH) *outH = it->second.height;
        return it->second.resId;
    }

    if (!EnsureGdiplus()) return 0;

    int wlen = MultiByteToWideChar(CP_UTF8, 0, filePath.c_str(), -1, nullptr, 0);
    if (wlen <= 1) return 0;
    std::wstring wpath(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, filePath.c_str(), -1, wpath.data(), wlen);

    Gdiplus::Bitmap bmp(wpath.c_str());
    if (bmp.GetLastStatus() != Gdiplus::Ok) {
        g_cache[filePath] = { 0, 0, 0 };
        return 0;
    }

    int w = static_cast<int>(bmp.GetWidth());
    int h = static_cast<int>(bmp.GetHeight());
    if (w <= 0 || h <= 0 || w > 2048 || h > 2048) {
        g_cache[filePath] = { 0, 0, 0 };
        return 0;
    }

    Gdiplus::Rect rect(0, 0, w, h);
    Gdiplus::BitmapData bd = {};
    if (bmp.LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) != Gdiplus::Ok) {
        g_cache[filePath] = { 0, 0, 0 };
        return 0;
    }

    std::vector<uint8_t> rgba(static_cast<size_t>(w * h * 4));
    const auto* srcBase = static_cast<const uint8_t*>(bd.Scan0);
    for (int y = 0; y < h; ++y) {
        const uint8_t* srcRow = srcBase + y * bd.Stride;
        uint8_t* dstRow = rgba.data() + static_cast<size_t>(y * w * 4);
        for (int x = 0; x < w; ++x) {
            // PixelFormat32bppARGB is B, G, R, A in little-endian memory -> convert to R, G, B, A
            dstRow[x * 4 + 0] = srcRow[x * 4 + 2];
            dstRow[x * 4 + 1] = srcRow[x * 4 + 1];
            dstRow[x * 4 + 2] = srcRow[x * 4 + 0];
            dstRow[x * 4 + 3] = srcRow[x * 4 + 3];
        }
    }
    bmp.UnlockBits(&bd);

    void* crmTex = nullptr;
    uint32_t resId = UploadRgbaBuffer(rgba.data(), w, h, "Img", &crmTex);
    g_cache[filePath] = { resId, crmTex, w, h };
    if (outW) *outW = w;
    if (outH) *outH = h;
    return resId;
}

void* LoadImageFileAsCrmTexture(const std::string& filePath, int* outW, int* outH) {
    LoadImageFileAsResId(filePath, outW, outH);
    auto it = g_cache.find(filePath);
    return (it != g_cache.end()) ? it->second.crmTex : nullptr;
}

void ShutdownTextureLoader() {
    if (g_gdiplusReady) {
        Gdiplus::GdiplusShutdown(g_gdiplusToken);
        g_gdiplusReady = false;
        g_gdiplusToken = 0;
    }
}

} // namespace projectwmd
