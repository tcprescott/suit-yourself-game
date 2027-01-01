#include "fs_app_icon.h"

#include <cstdio>    // NanoSVG's headers need it
#include <string>

// fs_map_art.cpp has their code.
#include "../third_party/nanosvg/nanosvg.h"
#include "../third_party/nanosvg/nanosvgrast.h"

namespace FsAppIcon {
namespace {
// The same shapes as in recomp/icon/icon.svg; tests/app_icon.sh compares them.
constexpr const char* kShapes = R"svg(
  <rect width="64" height="64" rx="12" fill="#1f2a5a"/>
  <path d="M31 4v27H4V12a8 8 0 0 1 8-8z" fill="#2f8fd0"/>
  <path d="M33 4h19a8 8 0 0 1 8 8v19H33z" fill="#e23b4e"/>
  <path d="M4 33h27v27H12a8 8 0 0 1-8-8z" fill="#ffc83d"/>
  <path d="M33 33h27v19a8 8 0 0 1-8 8H33z" fill="#3f9d4a"/>
  <g fill="#ffffff" stroke="#1f2a5a" stroke-width="1.600" stroke-linejoin="round">
    <path d="M18 8c-2 4-9 7-9 12a4.700 4.700 0 0 0 7.700 3.600c0 2-1 3.400-2.200 4.400h7c-1.200-1-2.200-2.400-2.200-4.400A4.700 4.700 0 0 0 27 20c0-5-7-8-9-12z"/>
    <path d="M46 27c-3-3.200-9.500-7-9.500-12.500a5 5 0 0 1 9.500-2.200 5 5 0 0 1 9.500 2.200C55.500 20 49 23.800 46 27z"/>
    <path d="M18 36l9 10.500-9 10.500-9-10.500z"/>
    <path d="M46 36a4.700 4.700 0 0 1 4.400 6.500 4.700 4.700 0 1 1-2.700 8.300c.2 2 1 3.700 2.300 5.200h-8c1.300-1.500 2.100-3.200 2.300-5.200a4.700 4.700 0 1 1-2.700-8.300A4.700 4.700 0 0 1 46 36z"/>
  </g>
)svg";
} // namespace

FsIconArt::Picture Draw(int size) {
    if (size <= 0) return {};
    std::string text = R"(<svg xmlns="http://www.w3.org/2000/svg" width="64" height="64">)" + std::string(kShapes) + "</svg>";
    NSVGimage* image = nsvgParse(text.data(), "px", 96.0f);    // changes the text
    NSVGrasterizer* raster = nsvgCreateRasterizer();
    FsIconArt::Picture out;
    if (image != nullptr && raster != nullptr) {
        out = FsIconArt::Picture(size, size);
        nsvgRasterize(raster, image, 0, 0, static_cast<float>(size) / 64.0f, out.rgba.data(), size, size, size * 4);
    }
    if (raster != nullptr) nsvgDeleteRasterizer(raster);
    if (image != nullptr) nsvgDelete(image);
    return out;
}
} // namespace FsAppIcon
