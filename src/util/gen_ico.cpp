// gen_ico.cpp — standalone tool: rasterizes an SVG to multiple sizes and writes a .ico file.
// Usage: gen_ico <input.svg> <output.ico>
//
// This is compiled and invoked by CMake at build time. nanosvg headers are
// downloaded to ${NANOSVG_DIR} during CMake configure.

#define NANOSVG_IMPLEMENTATION
#include "nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvgrast.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#pragma pack(push, 1)
struct IcoHeader { uint16_t reserved, type, count; };
struct IcoEntry  { uint8_t w, h, colors, reserved; uint16_t planes, bpp; uint32_t size, offset; };
struct BmpInfoHd { uint32_t size; int32_t w, h; uint16_t planes, bpp; uint32_t comp, imgSize, xPpm, yPpm, clrUsed, clrImportant; };
#pragma pack(pop)

static std::vector<uint8_t> rasterize(NSVGimage* svg, int size) {
    std::vector<uint8_t> pixels(static_cast<size_t>(size) * size * 4, 0);
    NSVGrasterizer* rast = nsvgCreateRasterizer();
    if (!rast) return {};
    nsvgRasterize(rast, svg, 0, 0, static_cast<float>(size) / svg->width,
                  pixels.data(), size, size, size * 4);
    nsvgDeleteRasterizer(rast);
    return pixels;
}

static std::vector<uint8_t> make_dib(const std::vector<uint8_t>& rgba, int size) {
    size_t row_bytes  = static_cast<size_t>(size) * 4;
    size_t mask_stride = ((static_cast<size_t>(size) + 31) / 32) * 4; // 1-bit mask, 4-byte aligned
    size_t dib_size   = 40 + row_bytes * size + mask_stride * size;

    std::vector<uint8_t> dib(dib_size, 0);

    // BITMAPINFOHEADER
    BmpInfoHd bih{};
    bih.size    = 40;
    bih.w       = size;
    bih.h       = size * 2;   // XOR bitmap + AND mask
    bih.planes  = 1;
    bih.bpp     = 32;
    std::memcpy(dib.data(), &bih, 40);

    // XOR data: BGRA, bottom-up (row 0 in file = bottom of image).
    auto* xor_data = dib.data() + 40;
    for (int y = 0; y < size; ++y) {
        int src_y = size - 1 - y;          // bottom-up
        for (int x = 0; x < size; ++x) {
            int src = (src_y * size + x) * 4;
            int dst = static_cast<int>(y * row_bytes + x * 4);
            xor_data[dst + 0] = rgba[src + 2]; // B
            xor_data[dst + 1] = rgba[src + 1]; // G
            xor_data[dst + 2] = rgba[src + 0]; // R
            xor_data[dst + 3] = rgba[src + 3]; // A
        }
    }

    // AND mask at offset 40 + row_bytes * size. Already zeroed (opaque mask;
    // real transparency is handled by the 32-bit alpha channel).
    return dib;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "Usage: gen_ico <input.svg> <output.ico>\n");
        return 1;
    }
    NSVGimage* svg = nsvgParseFromFile(argv[1], "px", 96.0f);
    if (!svg) { std::fprintf(stderr, "Failed to parse SVG: %s\n", argv[1]); return 1; }

    const int sizes[] = { 16, 32, 48 };
    const int count = 3;
    std::vector<std::vector<uint8_t>> dibs;
    std::vector<uint32_t> offsets;
    uint32_t total = sizeof(IcoHeader) + count * sizeof(IcoEntry);

    for (int i = 0; i < count; ++i) {
        auto rgba = rasterize(svg, sizes[i]);
        if (rgba.empty()) { nsvgDelete(svg); return 1; }
        dibs.push_back(make_dib(rgba, sizes[i]));
        offsets.push_back(total);
        total += static_cast<uint32_t>(dibs.back().size());
    }

    FILE* f = std::fopen(argv[2], "wb");
    if (!f) { std::fprintf(stderr, "Failed to open output: %s\n", argv[2]); nsvgDelete(svg); return 1; }
    IcoHeader hdr = { 0, 1, static_cast<uint16_t>(count) };
    std::fwrite(&hdr, sizeof(hdr), 1, f);
    for (int i = 0; i < count; ++i) {
        IcoEntry e{};
        e.w  = (sizes[i] >= 256) ? 0 : static_cast<uint8_t>(sizes[i]);
        e.h  = (sizes[i] >= 256) ? 0 : static_cast<uint8_t>(sizes[i]);
        e.bpp = 32;
        e.size   = static_cast<uint32_t>(dibs[i].size());
        e.offset = offsets[i];
        std::fwrite(&e, sizeof(e), 1, f);
    }
    for (auto& dib : dibs) std::fwrite(dib.data(), 1, dib.size(), f);
    std::fclose(f);
    nsvgDelete(svg);
    return 0;
}
