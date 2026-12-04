#include <cassert>
#include <cstddef>
#include <cstring>

static void nvu_zero(void *data, std::size_t count) { std::memset(data, 0, count); }

#include "nvrm-hdr-cursor.h"

int main()
{
    uint32_t dst[16];
    const uint32_t image[] = {0x00ffffffU, 0xff939393, 0x616c6c6c, 0xff0030a0};
    assert(nvrmPackHdrCursor(dst, 4, image, 2, 2));
    assert(dst[0] == 0 && dst[1] == 0xff9b9b9b && dst[2] == 0);
    assert(dst[4] == 0x80111111);
    assert((dst[5] & 0xffff00ff) == 0xff0000fc);
    assert(dst[15] == 0);

    const uint32_t outsideRange[] = {0xffa10000};
    const uint32_t previous = dst[1];
    assert(!nvrmPackHdrCursor(dst, 4, outsideRange, 1, 1));
    assert(dst[1] == previous);
    assert(!nvrmPackHdrCursor(dst, 4, image, 5, 1));
    assert(!nvrmPackHdrCursor(dst, 4, image, 0, 1));
}
