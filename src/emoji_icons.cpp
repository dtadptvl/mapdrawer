#include "emoji_icons.hpp"
#include "emoji.hpp"

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <cwchar>
#include <memory>

namespace md {
namespace {
using Microsoft::WRL::ComPtr;
constexpr int kSize = 52;
constexpr int kStride = kSize*4;
struct Icon {
    std::array<BYTE, kStride*kSize> pixels{};
    bool ready = false;
    bool attempted = false;
};
struct Renderer {
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ComPtr<IWICImagingFactory> imaging;
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> write;
    ComPtr<IDWriteTextFormat> format;
    std::array<Icon,kEmojiCount> icons;
    Renderer() {
        if (FAILED(com) && com != RPC_E_CHANGED_MODE) return;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(imaging.GetAddressOf())))) return;
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf()))) return;
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                       reinterpret_cast<IUnknown**>(write.GetAddressOf())))) return;
        if (FAILED(write->CreateTextFormat(L"Segoe UI Emoji", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                    DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 36.f, L"en-US",
                    format.GetAddressOf()))) return;
        format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    ~Renderer() {
        format.Reset(); write.Reset(); d2d.Reset(); imaging.Reset();
        if (SUCCEEDED(com)) CoUninitialize();
    }
    Icon& get(int emoji) {
        auto& icon = icons[static_cast<size_t>(emoji)];
        if (icon.attempted) return icon;
        icon.attempted = true;
        if (!format) return icon;
        ComPtr<IWICBitmap> bitmap;
        if (FAILED(imaging->CreateBitmap(kSize,kSize,GUID_WICPixelFormat32bppPBGRA,
                                        WICBitmapCacheOnLoad,bitmap.GetAddressOf()))) return icon;
        ComPtr<ID2D1RenderTarget> target;
        const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f);
        if (FAILED(d2d->CreateWicBitmapRenderTarget(bitmap.Get(),props,target.GetAddressOf()))) return icon;
        ComPtr<ID2D1SolidColorBrush> brush;
        if (FAILED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White),brush.GetAddressOf()))) return icon;
        const auto* str = emojiCatalog()[static_cast<size_t>(emoji)].icon;
        target->BeginDraw();
        target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        target->Clear(D2D1::ColorF(0,0.f));
        target->DrawText(str,static_cast<UINT32>(std::wcslen(str)),format.Get(),D2D1::RectF(0,0,kSize,kSize),
                         brush.Get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        if (FAILED(target->EndDraw())) return icon;
        icon.ready = SUCCEEDED(bitmap->CopyPixels(nullptr,kStride,static_cast<UINT>(icon.pixels.size()),icon.pixels.data()));
        return icon;
    }
};
std::unique_ptr<Renderer> renderer;
Icon* iconFor(int emoji) {
    if (emoji<0 || emoji>=kEmojiCount) return nullptr;
    if (!renderer) renderer = std::make_unique<Renderer>();
    return &renderer->get(emoji);
}
} // namespace

bool drawEmojiIcon(Gdiplus::Graphics& g, int emoji, int x, int y, int size) {
    auto* icon=iconFor(emoji);
    if (!icon || !icon->ready) return false;
    Gdiplus::Bitmap bitmap(kSize,kSize,kStride,PixelFormat32bppPARGB,icon->pixels.data());
    return g.DrawImage(&bitmap,x,y,size,size)==Gdiplus::Ok;
}
bool emojiIconHasColor(int emoji) {
    const auto* icon=iconFor(emoji);
    if (!icon || !icon->ready) return false;
    for (size_t i=0;i<icon->pixels.size();i+=4) {
        const auto b=icon->pixels[i], g=icon->pixels[i+1], r=icon->pixels[i+2], a=icon->pixels[i+3];
        if (a>128 && std::abs(int(r)-int(g))+std::abs(int(g)-int(b))>35) return true;
    }
    return false;
}
bool emojiIconHasInk(int emoji) {
    const auto* icon=iconFor(emoji);
    if (!icon || !icon->ready) return false;
    for (size_t i=3;i<icon->pixels.size();i+=4) if (icon->pixels[i]>128) return true;
    return false;
}
void shutdownEmojiIcons() { renderer.reset(); }
} // namespace md
