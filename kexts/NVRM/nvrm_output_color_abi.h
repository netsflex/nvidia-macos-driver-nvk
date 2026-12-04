#pragma once
#include <stdint.h>

#define NVRM_OUTPUT_COLOR_FN "NVRMReadOutputColor"

// NVKMS CURRENT_COLOR_FORMAT reply values. Failed readbacks return -1.
enum {
    NVRM_OUTPUT_RGB = 0,
    NVRM_OUTPUT_YCBCR422 = 1,
    NVRM_OUTPUT_YCBCR444 = 2,
    NVRM_OUTPUT_YCBCR420 = 3,
};

struct NVRMOutputColorRequest {
    void *device;
    uint32_t display;
    int32_t format;
    int32_t bpc;
    int32_t range;
};
