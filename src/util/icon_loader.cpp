// icon_loader.cpp — SVG rasterization via nanosvg.
// nanosvg is zlib-licensed: https://github.com/memononen/nanosvg

#include "icon_loader.h"
#include "embedded_icon_svg.h"

#include <string>

// nanosvg headers are downloaded to ${NANOSVG_DIR} by CMake at configure time.
#if __has_include("nanosvg.h") && __has_include("nanosvgrast.h")

#define NANOSVG_IMPLEMENTATION
#include "nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvgrast.h"

namespace passvault::util {

static RGBAImage rasterize(NSVGimage* svg, int width, int height) {
    RGBAImage result;
    NSVGrasterizer* rast = nsvgCreateRasterizer();
    if (!rast) return result;
    result.pixels.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    nsvgRasterize(rast, svg, 0, 0, static_cast<float>(width) / svg->width,
                  result.pixels.data(), width, height, width * 4);
    result.width = width;
    result.height = height;
    nsvgDeleteRasterizer(rast);
    return result;
}

RGBAImage load_svg_file(const std::string& path, int width, int height) {
    NSVGimage* svg = nsvgParseFromFile(path.c_str(), "px", 96.0f);
    if (!svg) return {};
    auto result = rasterize(svg, width, height);
    nsvgDelete(svg);
    return result;
}

RGBAImage load_embedded_svg(int width, int height) {
    // nanosvg modifies the input, so make a mutable copy.
    std::string copy(kEmbeddedIconSvg);
    NSVGimage* svg = nsvgParse(&copy[0], "px", 96.0f);
    if (!svg) return {};
    auto result = rasterize(svg, width, height);
    nsvgDelete(svg);
    return result;
}

} // namespace passvault::util

#else // nanosvg not available — stub out

namespace passvault::util {

RGBAImage load_svg_file(const std::string& /*path*/, int /*width*/, int /*height*/) {
    return {};
}

RGBAImage load_embedded_svg(int /*width*/, int /*height*/) {
    return {};
}

} // namespace passvault::util

#endif
