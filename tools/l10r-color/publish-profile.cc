#include <ApplicationServices/ApplicationServices.h>
#include <IOKit/IOKitLib.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <mach-o/loader.h>
#include <sys/sysctl.h>
#include "../../kexts/NVRMFB/fb/nvrm-l10r-color.h"

struct Matrix { float rgb[3][4]; };
using GetMatrix = Matrix (*)(CGColorSpaceRef, CGColorSpaceRef);

static bool matchingCoreDisplay(const void *symbol)
{
    const unsigned char expected[16] = {
        0xa9, 0x59, 0xf4, 0x16, 0xcf, 0x8a, 0x3c, 0x15, 0x92, 0x50, 0x72, 0x5c, 0x60, 0xfb, 0xd0, 0x9c
    };
    Dl_info info = {};
    if (!dladdr(symbol, &info) || !info.dli_fbase) return false;
    const auto *header = static_cast<const mach_header_64 *>(info.dli_fbase);
    if (header->magic != MH_MAGIC_64) return false;
    const auto *entry = reinterpret_cast<const unsigned char *>(header + 1);
    size_t remaining = header->sizeofcmds;
    for (uint32_t i = 0; i < header->ncmds && remaining >= sizeof(load_command); ++i) {
        const auto *cmd = reinterpret_cast<const load_command *>(entry);
        if (cmd->cmdsize < sizeof(load_command) || cmd->cmdsize > remaining) return false;
        if (cmd->cmd == LC_UUID && cmd->cmdsize == sizeof(uuid_command))
            return !memcmp(reinterpret_cast<const uuid_command *>(cmd)->uuid, expected, sizeof expected);
        entry += cmd->cmdsize;
        remaining -= cmd->cmdsize;
    }
    return false;
}

static bool activeProfile(NVRML10rColorProfile &result)
{
    char build[32] = {};
    size_t length = sizeof build;
    if (sysctlbyname("kern.osversion", build, &length, nullptr, 0) || strcmp(build, "25G342")) return false;
    const auto display = CGMainDisplayID();
    const auto fb = CGDisplayIOServicePort(display);
    if (!fb || !IOObjectConformsTo(fb, "NVRMNVDAFramebuffer")) return false;

    uint64_t registry = 0;
    if (IORegistryEntryGetRegistryEntryID(fb, &registry) != KERN_SUCCESS) return false;
    CFTypeRef edidProperty = IORegistryEntryCreateCFProperty(fb, CFSTR("IODisplayEDID"), kCFAllocatorDefault, 0);
    if (!edidProperty) return false;
    uint64_t edid = 0;
    if (CFGetTypeID(edidProperty) == CFDataGetTypeID()) {
        auto data = static_cast<CFDataRef>(edidProperty);
        const auto size = CFDataGetLength(data);
        if (size >= 128 && size <= 4096)
            edid = nvrmL10rEdidHash(CFDataGetBytePtr(data), static_cast<unsigned long>(size));
    }
    CFRelease(edidProperty);
    if (!edid) return false;

    void *core = dlopen("/System/Library/Frameworks/CoreDisplay.framework/CoreDisplay", RTLD_LAZY | RTLD_LOCAL);
    const auto anchor = core ? dlsym(core, "WSUpdateHDRState") : nullptr;
    if (!anchor || !matchingCoreDisplay(anchor)) {
        if (core) dlclose(core);
        return false;
    }
    const auto *entry = static_cast<const unsigned char *>(anchor) - (0x7ff8054239a9ULL - 0x7ff80535d108ULL);
    const uint8_t expected[] = {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56};
    if (memcmp(entry, expected, sizeof expected)) {
        dlclose(core);
        return false;
    }

    const auto profile = CGDisplayCopyColorSpace(display);
    const auto bt2020 = CGColorSpaceCreateWithName(kCGColorSpaceITUR_2020);
    Matrix matrix = {};
    if (profile && bt2020 && CGColorSpaceGetModel(profile) == kCGColorSpaceModelRGB)
        matrix = reinterpret_cast<GetMatrix>(reinterpret_cast<uintptr_t>(entry))(profile, bt2020);
    if (profile) CFRelease(profile);
    if (bt2020) CFRelease(bt2020);
    dlclose(core);

    for (unsigned row = 0; row < 3; ++row) {
        double white = 0;
        if (matrix.rgb[row][3] != 0) return false;
        for (unsigned col = 0; col < 3; ++col) {
            const double value = matrix.rgb[row][col];
            if (!std::isfinite(value) || value < -2 || value > 2) return false;
            white += value;
            result.matrix[row][col] = static_cast<int32_t>(std::lround(value * 65536));
        }
        if (white < 0.8 || white > 1.2) return false;
    }
    result.framebuffer = registry;
    result.edid = edid;
    return true;
}

int main(int argc, char **argv)
{
    NVRML10rColorProfile result = {};
    result.version = NVRM_L10R_COLOR_VERSION;
    const bool valid = activeProfile(result);
    if (argc == 2 && !strcmp(argv[1], "--show")) {
        if (!valid) return EXIT_FAILURE;
        printf("Framebuffer 0x%llx EDID 0x%llx\n",
               static_cast<unsigned long long>(result.framebuffer), static_cast<unsigned long long>(result.edid));
        for (const auto &row : result.matrix)
            printf("%d %d %d %d\n", row[0], row[1], row[2], row[3]);
        return EXIT_SUCCESS;
    }
    if (argc != 1) return EXIT_FAILURE;
    if (!valid) {
        // Clear a previous valid profile atomically when the session or monitor changes.
        memset(&result, 0, sizeof result);
        result.version = NVRM_L10R_COLOR_VERSION;
    }
    return sysctlbyname(NVRM_L10R_COLOR_SYSCTL, nullptr, nullptr, &result, sizeof result) ?
           EXIT_FAILURE : EXIT_SUCCESS;
}
