#pragma once

#include <stdint.h>
#include "nvrm-hdr-cursor-tables.h"

static bool nvrmPackHdrCursor(uint32_t *dst, unsigned dim, const uint32_t *src,
                              unsigned width, unsigned height)
{
    if (!dst || !src || !width || !height || width > dim || height > dim || dim > 256)
        return false;

    constexpr unsigned pqEntries = sizeof(kNvrmCursorPqLinear) / sizeof(kNvrmCursorPqLinear[0]);
    for (unsigned i = 0; i < width * height; ++i) {
        const uint32_t pixel = src[i];
        if ((pixel >> 24) && (((pixel >> 16) & 255) >= pqEntries ||
            ((pixel >> 8) & 255) >= pqEntries || (pixel & 255) >= pqEntries))
            return false;
    }

    nvu_zero(dst, dim * dim * sizeof(*dst));
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            const uint32_t pixel = src[y * width + x];
            const unsigned alpha = kNvrmCursorLinearAlpha[pixel >> 24];
            if (!alpha) continue;

            // Convert straight PQ to premultiplied linear RGB in a single rounding step.
            const unsigned r = (kNvrmCursorPqLinear[(pixel >> 16) & 255] * alpha + 32767) / 65535;
            const unsigned g = (kNvrmCursorPqLinear[(pixel >> 8) & 255] * alpha + 32767) / 65535;
            const unsigned b = (kNvrmCursorPqLinear[pixel & 255] * alpha + 32767) / 65535;
            dst[y * dim + x] = (alpha << 24) | (r << 16) | (g << 8) | b;
        }
    }
    return true;
}
