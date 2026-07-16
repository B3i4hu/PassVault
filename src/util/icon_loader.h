#pragma once

#include <string>
#include <vector>

namespace passvault::util {

struct RGBAImage {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> pixels; // row-major RGBA, straight alpha
};

// Rasterize an SVG file to a fixed-size RGBA image.
// Returns an empty image on failure.
RGBAImage load_svg_file(const std::string& path, int width, int height);

// Rasterize the embedded icon SVG (built from assets/icon.svg at configure time).
RGBAImage load_embedded_svg(int width, int height);

} // namespace passvault::util
