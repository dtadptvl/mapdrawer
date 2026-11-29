#include "lab_capture.hpp"

#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <mutex>

namespace fs = std::filesystem;

namespace lab {

namespace {

std::once_flag g_gdiOnce;
ULONG_PTR g_gdiToken = 0;

bool getPngEncoderClsid(CLSID& outClsid) {
    UINT num = 0;
    UINT size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0 || num == 0) return false;
    std::vector<uint8_t> buf(size);
    auto* info = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
    if (Gdiplus::GetImageEncoders(num, size, info) != Gdiplus::Ok) return false;
    for (UINT i = 0; i < num; ++i) {
        if (info[i].MimeType && std::wcscmp(info[i].MimeType, L"image/png") == 0) {
            outClsid = info[i].Clsid;
            return true;
        }
    }
    return false;
}

double pixelLuma(uint8_t b, uint8_t g, uint8_t r) {
    return 0.2126 * static_cast<double>(r) +
           0.7152 * static_cast<double>(g) +
           0.0722 * static_cast<double>(b);
}

bool readBitmapBitsFromDc(HDC srcDc, int srcX, int srcY, int w, int h, bool usePrintWindow, HWND targetHwnd, std::vector<uint8_t>& outBgra) {
    if (w <= 0 || h <= 0) return false;

    HDC memDc = CreateCompatibleDC(srcDc);
    if (!memDc) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(srcDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib || !bits) {
        if (dib) DeleteObject(dib);
        DeleteDC(memDc);
        return false;
    }

    HGDIOBJ old = SelectObject(memDc, dib);
    bool ok = false;
    if (!usePrintWindow) {
        ok = (BitBlt(memDc, 0, 0, w, h, srcDc, srcX, srcY, SRCCOPY) != FALSE);
    } else if (targetHwnd) {
        RECT wr{};
        if (GetWindowRect(targetHwnd, &wr)) {
            const int ww = std::max(1L, wr.right - wr.left);
            const int wh = std::max(1L, wr.bottom - wr.top);
            HDC wndDc = CreateCompatibleDC(srcDc);
            BITMAPINFO wbmi = bmi;
            wbmi.bmiHeader.biWidth = ww;
            wbmi.bmiHeader.biHeight = -wh;
            void* wbits = nullptr;
            HBITMAP wdib = CreateDIBSection(srcDc, &wbmi, DIB_RGB_COLORS, &wbits, nullptr, 0);
            if (wndDc && wdib && wbits) {
                HGDIOBJ wold = SelectObject(wndDc, wdib);
                constexpr UINT kPwRenderFullContent = 0x00000002;
                const int ox = srcX - wr.left;
                const int oy = srcY - wr.top;
                if (ox >= 0 && oy >= 0 && w <= ww - ox && h <= wh - oy &&
                    (PrintWindow(targetHwnd, wndDc, kPwRenderFullContent) || PrintWindow(targetHwnd, wndDc, 0))) {
                    ok = (BitBlt(memDc, 0, 0, w, h, wndDc, ox, oy, SRCCOPY) != FALSE);
                }
                SelectObject(wndDc, wold);
            }
            if (wdib) DeleteObject(wdib);
            if (wndDc) DeleteDC(wndDc);
        }
    }

    if (ok) {
        ok = GdiFlush() != FALSE;
    }
    if (ok) {
        const size_t bytes = static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
        outBgra.resize(bytes);
        std::memcpy(outBgra.data(), bits, bytes);
        // Ensure opaque alpha for saved PNG visibility
        for (size_t i = 3; i < bytes; i += 4) {
            outBgra[i] = 255;
        }
    }

    SelectObject(memDc, old);
    DeleteObject(dib);
    DeleteDC(memDc);
    return ok;
}

} // namespace

void ensureGdiplusInitialized() {
    std::call_once(g_gdiOnce, []() {
        Gdiplus::GdiplusStartupInput in;
        Gdiplus::GdiplusStartup(&g_gdiToken, &in, nullptr);
    });
}

void evaluateImageValidity(CapturedImage& img) {
    img.validContent = false;
    img.invalidReason.clear();
    img.meanLuminance = 0.0;
    img.stdevLuminance = 0.0;

    if (!img.hasPixels()) {
        img.invalidReason = img.width <= 0 || img.height <= 0 ? "zero_dimensions" : "invalid_buffer_size";
        return;
    }
    const size_t nPix = img.bgra.size() / 4;

    double sum = 0.0;
    double sumSq = 0.0;
    uint8_t maxCh = 0;
    int maxSpatialDelta = 0;
    for (size_t i = 0; i < nPix; ++i) {
        const size_t off = i * 4;
        const uint8_t b = img.bgra[off + 0];
        const uint8_t g = img.bgra[off + 1];
        const uint8_t r = img.bgra[off + 2];
        maxCh = std::max({maxCh, b, g, r});
        maxSpatialDelta = std::max({maxSpatialDelta, std::abs(b - img.bgra[0]),
                                    std::abs(g - img.bgra[1]), std::abs(r - img.bgra[2])});
        const double l = pixelLuma(b, g, r);
        sum += l;
        sumSq += l * l;
    }

    const double mean = sum / static_cast<double>(nPix);
    const double var = std::max(0.0, (sumSq / static_cast<double>(nPix)) - mean * mean);
    img.meanLuminance = mean;
    img.stdevLuminance = std::sqrt(var);

    if (maxCh <= 2) {
        img.invalidReason = "all_black_frame";
        return;
    }
    if (img.stdevLuminance < 0.75 && maxSpatialDelta < 3) {
        img.invalidReason = "uniform_solid_frame";
        return;
    }

    img.validContent = true;
}

CapturedImage captureScreenRect(const md::ScreenRect& rect, HWND dotaHwnd) {
    CapturedImage img;
    if (!rect.isValid(8)) {
        img.invalidReason = "invalid_target_rect";
        return img;
    }

    img.width = rect.width();
    img.height = rect.height();

    auto stamp = [](CapturedImage& frame) {
        LARGE_INTEGER now{}, hz{};
        if (QueryPerformanceCounter(&now) && QueryPerformanceFrequency(&hz)) {
            frame.qpcTimestamp = now.QuadPart;
            frame.captureTimeMs = 1000.0 * static_cast<double>(now.QuadPart) / static_cast<double>(hz.QuadPart);
        }
    };

    HDC screenDc = GetDC(nullptr);
    if (!screenDc) {
        img.invalidReason = "getdc_failed";
        return img;
    }

    if (readBitmapBitsFromDc(screenDc, rect.left, rect.top, img.width, img.height, false, nullptr, img.bgra)) {
        img.capturedOk = true;
        stamp(img);
        img.method = "BitBlt";
        evaluateImageValidity(img);
    }

    // Fallback to PrintWindow when BitBlt yielded a black/solid frame (e.g., certain GPU flip paths)
    if ((!img.capturedOk || !img.validContent) && dotaHwnd != nullptr) {
        std::vector<uint8_t> pwBits;
        if (readBitmapBitsFromDc(screenDc, rect.left, rect.top, img.width, img.height, true, dotaHwnd, pwBits)) {
            CapturedImage alt = img;
            alt.bgra = std::move(pwBits);
            alt.capturedOk = true;
            stamp(alt);
            alt.method = "PrintWindow";
            evaluateImageValidity(alt);
            if (alt.validContent || !img.capturedOk) {
                img = std::move(alt);
            }
        }
    }

    ReleaseDC(nullptr, screenDc);

    if (!img.capturedOk && img.invalidReason.empty()) {
        img.invalidReason = "capture_api_failed";
    }
    return img;
}

bool saveImagePngToFile(const CapturedImage& img, const std::wstring& path) {
    if (!img.hasPixels()) {
        return false;
    }
    ensureGdiplusInitialized();
    CLSID pngClsid{};
    if (!getPngEncoderClsid(pngClsid)) return false;

    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);

    std::vector<uint8_t> mutableBuf = img.bgra;
    Gdiplus::Bitmap bmp(img.width, img.height, img.width * 4, PixelFormat32bppARGB, mutableBuf.data());
    return bmp.Save(path.c_str(), &pngClsid, nullptr) == Gdiplus::Ok;
}

bool encodeImagePngToMemory(const CapturedImage& img, std::vector<uint8_t>& outBytes) {
    outBytes.clear();
    if (!img.hasPixels()) {
        return false;
    }
    ensureGdiplusInitialized();
    CLSID pngClsid{};
    if (!getPngEncoderClsid(pngClsid)) return false;

    IStream* stream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) || !stream) {
        return false;
    }

    std::vector<uint8_t> mutableBuf = img.bgra;
    Gdiplus::Bitmap bmp(img.width, img.height, img.width * 4, PixelFormat32bppARGB, mutableBuf.data());
    bool ok = (bmp.Save(stream, &pngClsid, nullptr) == Gdiplus::Ok);
    if (ok) {
        STATSTG st{};
        if (SUCCEEDED(stream->Stat(&st, STATFLAG_NONAME)) && st.cbSize.QuadPart > 0 && st.cbSize.QuadPart <= ULONG_MAX) {
            const ULONG len = static_cast<ULONG>(st.cbSize.QuadPart);
            LARGE_INTEGER zero{};
            outBytes.resize(len);
            ULONG got = 0;
            ok = SUCCEEDED(stream->Seek(zero, STREAM_SEEK_SET, nullptr)) &&
                 SUCCEEDED(stream->Read(outBytes.data(), len, &got)) && got == len;
        } else {
            ok = false;
        }
    }
    stream->Release();
    if (!ok) outBytes.clear();
    return ok;
}

bool loadImagePngFromFile(const std::wstring& path, CapturedImage& outImg) {
    ensureGdiplusInitialized();
    Gdiplus::Bitmap bmp(path.c_str());
    if (bmp.GetLastStatus() != Gdiplus::Ok) return false;

    const UINT w = bmp.GetWidth();
    const UINT h = bmp.GetHeight();
    if (w == 0 || h == 0 || w > INT_MAX / 4 || h > INT_MAX || uint64_t(w) * h * 4 > outImg.bgra.max_size()) return false;

    Gdiplus::Rect rc(0, 0, static_cast<INT>(w), static_cast<INT>(h));
    Gdiplus::BitmapData bd{};
    if (bmp.LockBits(&rc, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) != Gdiplus::Ok) {
        return false;
    }

    outImg = CapturedImage{};
    outImg.width = static_cast<int>(w);
    outImg.height = static_cast<int>(h);
    outImg.bgra.resize(static_cast<size_t>(w) * h * 4);
    const auto* src = reinterpret_cast<const uint8_t*>(bd.Scan0);
    for (UINT y = 0; y < h; ++y) {
        std::memcpy(&outImg.bgra[static_cast<size_t>(y) * w * 4],
                    src + static_cast<std::ptrdiff_t>(y) * bd.Stride,
                    static_cast<size_t>(w) * 4);
    }
    bmp.UnlockBits(&bd);
    outImg.capturedOk = true;
    outImg.method = "FileLoad";
    evaluateImageValidity(outImg);
    return true;
}

FrameDiffStats computeFrameDiff(const CapturedImage& baseline,
                                const CapturedImage& current,
                                const md::ScreenRect* subRegionRel) {
    FrameDiffStats stats;
    if (!baseline.hasPixels() || !current.hasPixels() || !baseline.validContent || !current.validContent ||
        !baseline.capturedOk || !current.capturedOk ||
        baseline.width != current.width || baseline.height != current.height ||
        baseline.width <= 0 || baseline.height <= 0) {
        return stats;
    }

    int x0 = 0, y0 = 0, x1 = baseline.width, y1 = baseline.height;
    if (subRegionRel != nullptr) {
        x0 = std::max(0, subRegionRel->left);
        y0 = std::max(0, subRegionRel->top);
        x1 = std::min(baseline.width, subRegionRel->right);
        y1 = std::min(baseline.height, subRegionRel->bottom);
    }
    if (x1 <= x0 || y1 <= y0) return stats;

    stats.comparable = true;
    uint64_t count = 0;
    double absSum = 0.0;
    uint64_t changedCount = 0;
    uint64_t brightIncCount = 0;

    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const size_t off = (static_cast<size_t>(y) * baseline.width + x) * 4;
            const int db = std::abs(static_cast<int>(current.bgra[off + 0]) - static_cast<int>(baseline.bgra[off + 0]));
            const int dg = std::abs(static_cast<int>(current.bgra[off + 1]) - static_cast<int>(baseline.bgra[off + 1]));
            const int dr = std::abs(static_cast<int>(current.bgra[off + 2]) - static_cast<int>(baseline.bgra[off + 2]));
            const double avgD = (db + dg + dr) / 3.0;
            absSum += avgD;
            if (std::max({db, dg, dr}) >= 28) {
                ++changedCount;
            }
            const double l0 = pixelLuma(baseline.bgra[off + 0], baseline.bgra[off + 1], baseline.bgra[off + 2]);
            const double l1 = pixelLuma(current.bgra[off + 0], current.bgra[off + 1], current.bgra[off + 2]);
            if (l1 - l0 >= 28.0 && l1 >= 130.0) {
                ++brightIncCount;
            }
            ++count;
        }
    }

    if (count > 0) {
        stats.meanAbsRgbDiff = absSum / static_cast<double>(count);
        stats.changedPixelFraction = static_cast<double>(changedCount) / static_cast<double>(count);
        stats.brightIncreaseFraction = static_cast<double>(brightIncCount) / static_cast<double>(count);
    }
    return stats;
}

} // namespace lab
