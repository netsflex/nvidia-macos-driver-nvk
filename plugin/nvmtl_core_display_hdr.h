#ifndef NVMTL_CORE_DISPLAY_HDR_H
#define NVMTL_CORE_DISPLAY_HDR_H

#include <stdbool.h>
#include <dlfcn.h>
#include <mach/mach_vm.h>
#include <mach-o/loader.h>

static bool nvmtl_core_display_boot_enabled(const char *option)
{
    char args[4096] = {0};
    size_t size = sizeof(args) - 1;
    if (sysctlbyname("kern.bootargs", args, &size, NULL, 0) != 0) return false;
    char *cursor = args;
    const char *arg;
    while ((arg = strsep(&cursor, " \t")) != NULL)
        if (!strcmp(arg, option)) return true;
    return false;
}

static bool nvmtl_core_hdr_target_card(io_service_t accelerator)
{
    if (!IOObjectConformsTo(accelerator, "NVAccel")) return false;
    CFTypeRef device = IORegistryEntrySearchCFProperty(accelerator, kIOServicePlane, CFSTR("device-id"),
        kCFAllocatorDefault, kIORegistryIterateRecursively | kIORegistryIterateParents);
    bool target = false;
    if (device && CFGetTypeID(device) == CFDataGetTypeID() && CFDataGetLength((CFDataRef)device) >= 2) {
        const UInt8 *bytes = CFDataGetBytePtr((CFDataRef)device);
        target = bytes[0] == 0x87 && bytes[1] == 0x2b;
    }
    if (device) CFRelease(device);
    return target;
}

static bool nvmtl_core_hdr_image_matches(const uint8_t *entry)
{
    // macOS 26.7.3 build 25G342, Intel CoreDisplay.
    const uint8_t uuid[] = {0xa9, 0x59, 0xf4, 0x16, 0xcf, 0x8a, 0x3c, 0x15,
                            0x92, 0x50, 0x72, 0x5c, 0x60, 0xfb, 0xd0, 0x9c};
    Dl_info info = {};
    if (!dladdr(entry, &info) || !info.dli_fbase) return false;
    const struct mach_header_64 *header = info.dli_fbase;
    if (header->magic != MH_MAGIC_64) return false;
    const uint8_t *cursor = (const uint8_t *)(header + 1);
    size_t remaining = header->sizeofcmds;
    for (uint32_t i = 0; i < header->ncmds && remaining >= sizeof(struct load_command); i++) {
        const struct load_command *command = (const struct load_command *)cursor;
        if (command->cmdsize < sizeof(*command) || command->cmdsize > remaining) return false;
        if (command->cmd == LC_UUID && command->cmdsize == sizeof(struct uuid_command))
            return memcmp(((const struct uuid_command *)command)->uuid, uuid, sizeof(uuid)) == 0;
        cursor += command->cmdsize;
        remaining -= command->cmdsize;
    }
    return false;
}

static kern_return_t nvmtl_core_hdr_apply(const uint8_t *update)
{
    const uint8_t expectedUpdate[] = {
        0x80, 0x3d, 0xd8, 0x00, 0x6b, 0x3e, 0x01, 0x75, 0x0c,
        0x55, 0x48, 0x89, 0xe5, 0xe8, 0x25, 0xce, 0xff, 0xff,
    };
    const uint8_t expectedSupport[] = {
        0x80, 0x3d, 0x3c, 0x7c, 0x6b, 0x3e, 0x01, 0x75, 0x4d,
        0xff, 0x15, 0x5c, 0x89, 0x6b, 0x3e,
    };
    if (!update || !nvmtl_core_hdr_image_matches(update) ||
        memcmp(update, expectedUpdate, sizeof(expectedUpdate))) return KERN_INVALID_ARGUMENT;
    int32_t callOffset;
    memcpy(&callOffset, update + 14, sizeof(callOffset));
    const uint8_t *support = update + sizeof(expectedUpdate) + callOffset;
    const uint8_t *context = support + 0x55;
    if (memcmp(context, expectedSupport, sizeof(expectedSupport))) return KERN_INVALID_ARGUMENT;

    // Skip the CPU-feature rejection. CoreDisplay still checks the owning accelerator.
    const mach_vm_size_t pageSize = (mach_vm_size_t)getpagesize();
    const mach_vm_address_t branch = (uintptr_t)(context + 7);
    const mach_vm_address_t page = branch & ~(pageSize - 1);
    if (branch & 1) return KERN_INVALID_ADDRESS;
    kern_return_t result = mach_vm_protect(mach_task_self(), page, pageSize, false,
        VM_PROT_READ | VM_PROT_WRITE | VM_PROT_EXECUTE | VM_PROT_COPY);
    if (result != KERN_SUCCESS) return result;
    __atomic_store_n((uint16_t *)(uintptr_t)branch, 0x9090, __ATOMIC_SEQ_CST);
    result = mach_vm_protect(mach_task_self(), page, pageSize, false, VM_PROT_READ | VM_PROT_EXECUTE);
    if (result != KERN_SUCCESS) {
        __atomic_store_n((uint16_t *)(uintptr_t)branch, 0x4d75, __ATOMIC_SEQ_CST);
        (void)mach_vm_protect(mach_task_self(), page, pageSize, false, VM_PROT_READ | VM_PROT_EXECUTE);
    }
    return result;
}

static int nvmtl_core_depth_policy(io_service_t service, int force8)
{
    if (!force8 || !service) return force8;
    IOObjectRetain(service);
    for (unsigned level = 0; service && level < 8; ++level) {
        if (IOObjectConformsTo(service, "NVRMNVDAFramebuffer")) {
            CFTypeRef device = IORegistryEntrySearchCFProperty(service, kIOServicePlane, CFSTR("device-id"),
                kCFAllocatorDefault, kIORegistryIterateRecursively | kIORegistryIterateParents);
            bool matches = device && CFGetTypeID(device) == CFDataGetTypeID() &&
                CFDataGetLength((CFDataRef)device) >= 2 &&
                !memcmp(CFDataGetBytePtr((CFDataRef)device), "\x87\x2b", 2);
            if (device) CFRelease(device);
            IOObjectRelease(service);
            return matches ? 0 : force8;
        }
        io_service_t parent = IO_OBJECT_NULL;
        IORegistryEntryGetParentEntry(service, kIOServicePlane, &parent);
        IOObjectRelease(service);
        service = parent;
    }
    if (service) IOObjectRelease(service);
    return force8;
}

static kern_return_t nvmtl_core_depth_apply(const uint8_t *update)
{
    static const uint8_t expected[] = {
        0x75, 0x03,                   // jne decision
        0x41, 0xb6, 0x01,             // mov $1, %r14b
        0x41, 0x0f, 0xb6, 0xc6,       // decision: movzbl %r14b, %eax
        0x89, 0xc1,                   // mov %eax, %ecx
        0xc1, 0xe1, 0x15,             // shl $21, %ecx
        0xba, 0xff,                   // start of mov $0xffdfffff, %edx
    };
    if (!update || !nvmtl_core_hdr_image_matches(update)) return KERN_INVALID_ARGUMENT;
    Dl_info info = {};
    if (!dladdr(update, &info)) return KERN_INVALID_ARGUMENT;
    // Intel CoreDisplay 25G342, get_display_device_info.
    const uintptr_t window = (uintptr_t)info.dli_fbase + (0x7ff8053eb590ULL - 0x7ff805348000ULL);
    if (memcmp((const void *)window, expected, sizeof(expected))) return KERN_INVALID_ARGUMENT;
    const uintptr_t decision = window + 5;
    const mach_vm_size_t pageSize = (mach_vm_size_t)getpagesize();
    const mach_vm_address_t page = window & ~(pageSize - 1);
    const vm_map_t task = mach_task_self();
    mach_vm_address_t trampoline = 0;
    for (int step = 1; step <= 120 && !trampoline; ++step) {
        for (int direction = -1; direction <= 1; direction += 2) {
            mach_vm_address_t candidate = page + (int64_t)direction * step * 0x1000000;
            if (mach_vm_allocate(task, &candidate, pageSize, VM_FLAGS_FIXED) == KERN_SUCCESS) {
                trampoline = candidate;
                break;
            }
        }
    }
    if (!trampoline) return KERN_NO_SPACE;

    uint8_t stub[] = {
        0x48, 0x8b, 0x85, 0x70, 0xff, 0xff, 0xff, // mov -0x90(%rbp), %rax (display device)
        0x48, 0x8b, 0x80, 0x60, 0x01, 0x00, 0x00, // mov 0x160(%rax), %rax (private state)
        0x8b, 0x78, 0x58,                         // mov 0x58(%rax), %edi (IOService)
        0x41, 0x0f, 0xb6, 0xf6,                   // movzbl %r14b, %esi (original policy)
        0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0,       // movabs helper, %rax
        0xff, 0xd0,                               // call *%rax
        0x41, 0x88, 0xc6,                         // mov %al, %r14b
        0x89, 0xc1,                               // mov %eax, %ecx
        0xe9, 0, 0, 0, 0,                        // jmp decision + 6
    };
    const uintptr_t helper = (uintptr_t)nvmtl_core_depth_policy;
    const int32_t resume = (int64_t)(decision + 6) - (int64_t)(trampoline + sizeof(stub));
    memcpy(stub + 23, &helper, sizeof(helper));
    memcpy(stub + sizeof(stub) - 4, &resume, sizeof(resume));
    memcpy((void *)trampoline, stub, sizeof(stub));
    kern_return_t result = mach_vm_protect(task, trampoline, pageSize, false, VM_PROT_READ | VM_PROT_EXECUTE);
    if (result != KERN_SUCCESS) {
        mach_vm_deallocate(task, trampoline, pageSize);
        return result;
    }

    uint8_t replacement[sizeof(expected)];
    memcpy(replacement, expected, sizeof(expected));
    replacement[5] = 0xe9;
    const int32_t displacement = (int64_t)trampoline - (int64_t)(decision + 5);
    memcpy(replacement + 6, &displacement, sizeof(displacement));
    replacement[10] = 0x90;
    unsigned __int128 before, after;
    memcpy(&before, expected, sizeof(before));
    memcpy(&after, replacement, sizeof(after));
    result = mach_vm_protect(task, page, pageSize, false,
        VM_PROT_READ | VM_PROT_WRITE | VM_PROT_EXECUTE | VM_PROT_COPY);
    if (result != KERN_SUCCESS) {
        mach_vm_deallocate(task, trampoline, pageSize);
        return result;
    }
    // Replace both instructions together while preserving the incoming branch.
    bool applied = __sync_bool_compare_and_swap((unsigned __int128 *)window, before, after);
    result = mach_vm_protect(task, page, pageSize, false, VM_PROT_READ | VM_PROT_EXECUTE);
    if (!applied || result != KERN_SUCCESS) {
        if (applied) {
            // Another thread could already have entered the trampoline.
            __sync_bool_compare_and_swap((unsigned __int128 *)window, after, before);
            (void)mach_vm_protect(task, page, pageSize, false, VM_PROT_READ | VM_PROT_EXECUTE);
        } else {
            mach_vm_deallocate(task, trampoline, pageSize);
        }
        return applied ? result : KERN_INVALID_ARGUMENT;
    }
    return KERN_SUCCESS;
}

static void nvmtl_core_hdr_install(io_service_t accelerator)
{
    static const char server[] = "/System/Library/PrivateFrameworks/SkyLight.framework/Resources/WindowServer";
    static const char versionedServer[] = "/System/Library/PrivateFrameworks/SkyLight.framework/Versions/A/Resources/WindowServer";
    char path[256];
    uint32_t pathSize = sizeof(path);
    if (strcmp(getprogname(), "WindowServer") || _NSGetExecutablePath(path, &pathSize) ||
        (strcmp(path, server) && strcmp(path, versionedServer))) return;
    const bool hdrEnabled = nvmtl_core_display_boot_enabled("nvfbcorehdr=1");
    const bool depthEnabled = nvmtl_core_display_boot_enabled("nvfbcoredepth=1");
    if (!hdrEnabled && !depthEnabled) return;

    char build[32] = {0};
    size_t buildSize = sizeof(build) - 1;
    if (sysctlbyname("kern.osversion", build, &buildSize, NULL, 0) != 0 || strcmp(build, "25G342") ||
        !nvmtl_core_hdr_target_card(accelerator)) return;

    static dispatch_once_t once;
    dispatch_once(&once, ^{
        void *core = dlopen("/System/Library/Frameworks/CoreDisplay.framework/CoreDisplay", RTLD_LOCAL | RTLD_NOW);
        const uint8_t *update = core ? dlsym(core, "WSUpdateHDRState") : NULL;
        if (hdrEnabled) {
            kern_return_t result = nvmtl_core_hdr_apply(update);
            os_log_with_type(OS_LOG_DEFAULT, result == KERN_SUCCESS ? OS_LOG_TYPE_DEFAULT : OS_LOG_TYPE_ERROR,
                             "NVMTL CoreDisplay HDR compatibility: %{public}s (%d)",
                             result == KERN_SUCCESS ? "CPU gate adjusted" : "original check retained", result);
        }
        if (depthEnabled) {
            kern_return_t result = nvmtl_core_depth_apply(update);
            os_log_with_type(OS_LOG_DEFAULT, result == KERN_SUCCESS ? OS_LOG_TYPE_DEFAULT : OS_LOG_TYPE_ERROR,
                             "NVMTL CoreDisplay depth policy: %{public}s (%d)",
                             result == KERN_SUCCESS ? "NVIDIA mode selection enabled" : "original check retained", result);
        }
        if (core) dlclose(core);
    });
}

#endif
