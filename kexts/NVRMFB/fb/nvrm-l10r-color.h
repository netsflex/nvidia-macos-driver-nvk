#ifndef NVRM_L10R_COLOR_H
#define NVRM_L10R_COLOR_H
#include <stdint.h>

#define NVRM_L10R_COLOR_SYSCTL "debug.nvrmfb_l10r_color_profile"
#define NVRM_L10R_COLOR_VERSION 1u

struct NVRML10rColorProfile {
    uint64_t framebuffer;
    uint64_t edid;
    uint32_t version;
    uint32_t reserved;
    int32_t matrix[3][4];
};

static inline uint64_t nvrmL10rEdidHash(const void *data, unsigned long size)
{
    const uint8_t *bytes = (const uint8_t *)data;
    uint64_t hash = 14695981039346656037ULL;
    for (unsigned long i = 0; i < size; ++i)
        hash = (hash ^ bytes[i]) * 1099511628211ULL;
    return hash;
}
#endif
