#include "fs_window_icon.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

#include "fs_app_icon.h"
#include "runtime_log.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace FsWindowIcon {
namespace {
#if defined(_WIN32)
// SDL makes one icon of 32 pixels and lets Windows stretch it, which is blurry. So make each size that is shown.
// Windows keeps using the icons until the window closes, so they are never destroyed.
bool Set(SDL_Window* window) {
    const auto hwnd = static_cast<HWND>(
        SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (hwnd == nullptr) return false;
    const float scale = std::max(SDL_GetWindowDisplayScale(window), 1.0f);
    const auto make = [&](float side) -> HICON {
        FsIconArt::Picture picture = FsAppIcon::Draw(static_cast<int>(side * scale + 0.5f));
        if (picture.width == 0) return nullptr;
        BITMAPV5HEADER header{};
        header.bV5Size = sizeof header;
        header.bV5Width = picture.width;
        header.bV5Height = -picture.height;    // from the top down
        header.bV5Planes = 1;
        header.bV5BitCount = 32;
        header.bV5Compression = BI_BITFIELDS;
        // Blue first: with any other order Windows drops the transparency when it makes the icon.
        header.bV5RedMask = 0x00FF0000, header.bV5GreenMask = 0x0000FF00, header.bV5BlueMask = 0x000000FF;
        header.bV5AlphaMask = 0xFF000000;
        for (size_t i = 0; i + 3 < picture.rgba.size(); i += 4) std::swap(picture.rgba[i], picture.rgba[i + 2]);
        void* bits = nullptr;
        const HDC screen = GetDC(nullptr);
        ICONINFO info{};
        info.fIcon = TRUE;
        info.hbmColor = CreateDIBSection(screen, reinterpret_cast<BITMAPINFO*>(&header), DIB_RGB_COLORS, &bits, nullptr, 0);
        ReleaseDC(nullptr, screen);
        const std::vector<uint8_t> mask(static_cast<size_t>((picture.width + 15) / 16 * 2 * picture.height));
        info.hbmMask = CreateBitmap(picture.width, picture.height, 1, 1, mask.data());
        if (bits != nullptr) std::memcpy(bits, picture.rgba.data(), picture.rgba.size());
        const HICON icon = bits != nullptr && info.hbmMask != nullptr ? CreateIconIndirect(&info) : nullptr;
        if (info.hbmColor != nullptr) DeleteObject(info.hbmColor);
        if (info.hbmMask != nullptr) DeleteObject(info.hbmMask);
        return icon;
    };
    const HICON title = make(16), big = make(32);
    if (title == nullptr || big == nullptr) return false;
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(title));
    SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(big));
    return true;
}
#else
bool Set(SDL_Window* window) {
    FsIconArt::Picture icon = FsAppIcon::Draw(256);
    if (icon.width == 0) return false;
    SDL_Surface* surface =
        SDL_CreateSurfaceFrom(icon.width, icon.height, SDL_PIXELFORMAT_RGBA32, icon.rgba.data(), icon.width * 4);
    const bool shown = surface != nullptr && SDL_SetWindowIcon(window, surface);
    SDL_DestroySurface(surface);
    return shown;
}
#endif
} // namespace

void Show(SDL_Window* window) {
    if (window == nullptr || !Set(window)) RT_LOG(RT_TAG_RUNTIME) << "the window's icon could not be set" << std::endl;
}
} // namespace FsWindowIcon
