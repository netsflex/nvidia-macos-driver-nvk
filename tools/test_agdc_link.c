#include <assert.h>
#include <string.h>
#include "nvrm-agdc-k5.h"

int main(void)
{
    struct nvk5_link_state output = {
        {NVK5_TIMING_TAG, 2291120000u, 3840, 3888, 3920, 4064, 2160, 2163, 2168, 2349, 240000, 1, 0},
        {1, 4, 0x0200, 2},
    };
    struct nvk5_head heads[] = {
        {output.timing, sizeof(output.timing), 0},
        {output.timing, sizeof(output.timing), &output.wire},
    };
    struct NVAGDCLinkConfig request = {0};
    struct NVAGDCLinkConfig reply = {0};
    int why = 0;
    int32_t index = -1;
    assert(nvk5_answer_heads(NVK5_CMD_LINKCONFIG, &request, sizeof(request), &reply, sizeof(reply),
                           heads, 2, &why, &index) == NVK5_R_LINK);
    assert(index == 0 && reply.port == 1 && reply.timing.colorimetry == 1 &&
           reply.timing.dynamicRange == 1 && reply.timing.bitsPerColorComponent == 2);
    request.id = 1;
    assert(nvk5_answer_heads(NVK5_CMD_LINKCONFIG, &request, sizeof(request), &reply, sizeof(reply),
                           heads, 2, &why, &index) == NVK5_R_LINK);
    assert(index == 1 && reply.port == 2 && reply.timing.pixelClock == 2291120000u &&
           reply.timing.pixelEncoding == 1 && reply.timing.colorimetry == 0x200 &&
           reply.timing.dynamicRange == 2 && reply.timing.bitsPerColorComponent == 4);
    struct NVAGDCFBExtCap scaler = {.fbIndex = 1, .type = NVK5_CAP_PLANESCALER};
    struct NVAGDCFBExtCap before;
    assert(nvk5_answer_heads(NVK5_CMD_FBCAPEX, &scaler, sizeof(scaler), &before, sizeof(before),
                           heads, 2, &why, &index) == NVK5_R_CAPS);
    output.wire = (struct nvk5_wire_color){2, 4, 1, 1};
    assert(nvk5_answer_heads(NVK5_CMD_LINKCONFIG, &request, sizeof(request), &reply, sizeof(reply),
                           heads, 2, &why, &index) == NVK5_R_LINK);
    assert(reply.timing.pixelEncoding == 2 && reply.timing.colorimetry == 1 &&
           reply.timing.dynamicRange == 1 && reply.timing.bitsPerColorComponent == 4);
    struct NVAGDCFBExtCap after;
    assert(nvk5_answer_heads(NVK5_CMD_FBCAPEX, &scaler, sizeof(scaler), &after, sizeof(after),
                           heads, 2, &why, &index) == NVK5_R_CAPS);
    assert(memcmp(&before, &after, sizeof(before)) == 0);
    heads[1].tBytes = 4;
    assert(nvk5_answer_heads(NVK5_CMD_LINKCONFIG, &request, sizeof(request), &reply, sizeof(reply),
                           heads, 2, &why, &index) == NVK5_R_NOTFOUND);
    return 0;
}
