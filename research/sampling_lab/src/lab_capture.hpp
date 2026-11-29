#pragma once

#include "types.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <climits>
#include <cstdint>
#include <string>
#include <vector>

namespace lab {

struct CapturedImage {
    int width = 0;
    int height = 0;
    // Top-down BGRA pixels (4 bytes/pixel, size = width * height * 4) matching PixelFormat32bppARGB.
    std::vector<uint8_t> bgra;
    bool capturedOk = false;
    bool validContent = false;
    std::string method;
    std::string invalidReason;
    double meanLuminance = 0.0;
    double stdevLuminance = 0.0;
    bool hasPixels() const {
        return width > 0 && height > 0 && width <= INT_MAX / 4 &&
               uint64_t(width) * height * 4 == bgra.size();
    }
    int64_t qpcTimestamp = 0;
    double captureTimeMs = 0.0;
};

struct FrameDiffStats {
    bool comparable = false;
    double meanAbsRgbDiff = 0.0;
    double changedPixelFraction = 0.0;
    double brightIncreaseFraction = 0.0;
};

// Ensures GDI+ is initialized for image saving/loading/rendering (safe idempotent refcounted).
void ensureGdiplusInitialized();

// Captures screen pixels inside `rect` using BitBlt, with PrintWindow fallback if black/failed.
// Validates non-black and non-uniform frame health; never touches focus.
CapturedImage captureScreenRect(const md::ScreenRect& rect, HWND dotaHwnd = nullptr);

// Validates an existing in-memory BGRA buffer (populates meanLuminance, stdevLuminance, validContent).
void evaluateImageValidity(CapturedImage& img);

// Saves/loads lossless PNG via GDI+ (both file path and in-memory buffer).
bool saveImagePngToFile(const CapturedImage& img, const std::wstring& path);
bool encodeImagePngToMemory(const CapturedImage& img, std::vector<uint8_t>& outBytes);
bool loadImagePngFromFile(const std::wstring& path, CapturedImage& outImg);

// Compares two same-dimension images (e.g., contamination check vs clean session baseline).
FrameDiffStats computeFrameDiff(const CapturedImage& baseline,
                                const CapturedImage& current,
                                const md::ScreenRect* subRegionRel = nullptr);

} // namespace lab
