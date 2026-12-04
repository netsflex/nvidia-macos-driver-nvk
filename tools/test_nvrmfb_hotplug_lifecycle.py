#!/usr/bin/env python3
'''Compile and exercise production NVRMFB connection and DDC methods.'''
import pathlib, subprocess, sys, tempfile
here = pathlib.Path(__file__).resolve()
roots = [pathlib.Path(sys.argv[1]).resolve()] if len(sys.argv) > 1 else [here.parent.parent, here.parent.parent.parent]
root = next((p for p in roots if (p / 'kexts/NVRMFB/fb/nvrm-fb.cpp').exists() or (p / 'source.cpp').exists()), None)
if root is None: raise SystemExit('source.cpp or kexts/NVRMFB/fb/nvrm-fb.cpp not found')
srcpath = root / 'kexts/NVRMFB/fb/nvrm-fb.cpp'
if not srcpath.exists(): srcpath = root / 'source.cpp'
src = srcpath.read_text(encoding='utf-8')
def extract(text, marker):
    start = text.index(marker); opening = text.index('{', start); depth = 0
    for pos in range(opening, len(text)):
        if text[pos] == '{': depth += 1
        elif text[pos] == '}':
            depth -= 1
            if not depth: return text[start:pos + 1]
    raise AssertionError(f'unclosed production function: {marker}')
attrs = extract(src, 'IOReturn NVRMNVDAFramebuffer::getAttributeForConnection(')
ddc = extract(src, 'IOReturn NVRMNVDAFramebuffer::getDDCBlock(')
notify = extract(src, 'void NVRMNVDAFramebuffer::notifyConnectionChanged(')
callback = extract(src, 'void NVRMNVDAFramebuffer::connectNotifyFire(')
assert 'scheduleCall(fConnectNotify, deadline)' in notify and 'thread_call_enter' not in notify and 'startLock()' not in notify
assert 'NVRMCallReference callReference(me)' in callback and 'me->fConnect.proc(me->fConnect.target, me->fConnect.ref)' in callback
assert '&fConnectNotify' in extract(src, 'void NVRMNVDAFramebuffer::stop(')
assert src.index('fConnectNotify = nvrmfbCall(connectNotifyFire, this)') < src.index('super::start(provider)')
assert 'return !fDpyLost && !fHidden && fEdidSize >= 128;' in src
hotplug = extract(src, 'void NVRMNVDAFramebuffer::hotplugFire(')
missing = hotplug[hotplug.index('for (int k = 0; k < gNDpy; k++'):]
missing = missing[:missing.index('const unsigned displayCount')]
assert 'if (!kms->getDynamicDisplayInfo(gDev, dd) || dd->connected) continue;' in missing
assert 'fb->fDpyLost = true;' in missing and 'fb->fEdidSize = 0;' in missing and 'fb->clearDisplayAudioProperties();' in missing
assert hotplug.count('fb->invalidateDdc();') == 3, 'disconnect, missing display and replacement must invalidate DDC replies'
unlocked = hotplug.index('IORecursiveLockUnlock(sl);', hotplug.index('const unsigned displayCount'))
assert unlocked < hotplug.index('notify[f]->notifyConnectionChanged(500);')
assert unlocked < hotplug.index('fb->reflip()')
assert 'fb->fDpyLost = false;' in hotplug and 'fb->notifyConnectionChanged(500);' in hotplug
assert 'fb->fSurf =' not in hotplug and 'fb->fSize =' not in hotplug
assert 'fb->invalidateAgdcTiming();' in missing
assert 'fb->invalidateAgdcTiming();' in hotplug[:hotplug.index('} else if (fb->fDpyLost || swapped)')]
assert 'if (swapped) fb->invalidateAgdcTiming();' in hotplug
assert 'invalidateAgdcTiming();' in extract(src, 'void NVRMNVDAFramebuffer::stop(')
for marker in ('bool NVRMNVDAFramebuffer::reflip(', 'bool NVRMNVDAFramebuffer::applyMode(',
               'IOReturn NVRMNVDAFramebuffer::switchMode('):
    modeset = extract(src, marker)
    assert (modeset.index('const unsigned agdcConnection = fAgdcConnectionGeneration')
            < modeset.index('submitConfig(') < modeset.index('publishAgdcTiming(true, agdcConnection)'))
invalidate_agdc = extract(src, 'void NVRMNVDAFramebuffer::invalidateAgdcTiming(')
publish_agdc = extract(src, 'void NVRMNVDAFramebuffer::publishAgdcTiming(')
fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
using IOIndex=unsigned; using IOSelect=unsigned; using IOByteCount=unsigned long; using IOOptionBits=unsigned;
using UInt32=unsigned; using UInt8=unsigned char; using IOReturn=int; using thread_call_param_t=void*; using thread_call_t=void*;
enum { kIOReturnSuccess=0,kIOReturnUnsupported=-1,kIOReturnBadArgument=-2,kConnectionEnable=1,kConnectionFlags=2,
kConnectionColorModesSupported=3,kConnectionColorDepthsSupported=4,kConnectionControllerColorDepth=5,
kConnectionControllerDepthsSupported=6,kConnectionColorMode=7,kConnectionCheckEnable=8,kConnectionDisplayFlags=9,
kConnectionSupportsHLDDCSense=10,kConnectionSupportsAppleSense=11,kConnectionSupportsLLDDCSense=12,
kConnectionDisplayParameterCount=13,kConnectionDisplayParameters=14,kIOConnectionBuiltIn=1,kIODDCBlockTypeEDID=1 };
enum { kIOBitsPerColorComponent8=2,kIOBitsPerColorComponent10=4 };
#define FBSEL(a) char _s[5]={(char)((a)>>24),(char)((a)>>16),(char)((a)>>8),(char)(a),0}
#define FBLOG(...) ((void)0)
static void nvu_copy(void*d,const void*s,size_t n){std::memcpy(d,s,n);}
static void clock_interval_to_deadline(unsigned ms,int,std::uint64_t*d){*d=ms;} static int kMillisecondScale=1;
struct OSObject{int refs=1;void retain(){++refs;}void release(){--refs;}};
class Base{public:IOReturn getAttributeForConnection(IOIndex,IOSelect,std::uintptr_t*){return 77;}};
struct NVRMNVDAFramebuffer:OSObject,Base{
volatile int fConnectOwed=0;
using super=Base; bool fDpyLost=false,fHidden=false,fInternal=false,fConnectFired=false,fRotationEnabled=false; unsigned fEdidSize=0,fIndex=0; UInt8 fEdid[256]={};
volatile int fStopping=0; thread_call_t fConnectNotify=reinterpret_cast<void*>(1);
bool fScan30=false, tenBit=false, hdr=false;
int maxDepth() const { return tenBit ? 1 : 0; }
bool hdrAllowed() const { return hdr; }
struct{void(*proc)(void*,void*);void*target;void*ref;}fConnect{}; unsigned scheduled=0;std::uint64_t deadline=0;
void scheduleCall(thread_call_t,std::uint64_t d){++scheduled;deadline=d;retain();}
IOReturn getAttributeForConnection(IOIndex,IOSelect,std::uintptr_t*); IOReturn getDDCBlock(IOIndex,UInt32,IOSelect,IOOptionBits,UInt8*,IOByteCount*);
void notifyConnectionChanged(unsigned); static void connectNotifyFire(thread_call_param_t,thread_call_param_t);
};
class NVRMCallReference{OSObject*p;public:explicit NVRMCallReference(OSObject*v):p(v){}~NVRMCallReference(){p->release();}};
static int OSAddAtomic(int,volatile int*v){return *v;}
static bool OSCompareAndSwap(int o,int n,volatile int*v){if(*v!=o)return false;*v=n;return true;}
'''
checks = r'''
int main(){NVRMNVDAFramebuffer f;std::uintptr_t v=0;f.fEdidSize=128;
assert(f.getAttributeForConnection(0,kConnectionEnable,&v)==kIOReturnSuccess&&v==1);
assert(f.getAttributeForConnection(0,kConnectionCheckEnable,&v)==kIOReturnSuccess&&v==1);
assert(f.getAttributeForConnection(0,kConnectionColorDepthsSupported,&v)==kIOReturnSuccess&&v==kIOBitsPerColorComponent8);
f.hdr=true;
assert(f.getAttributeForConnection(0,kConnectionControllerDepthsSupported,&v)==kIOReturnSuccess&&v==(kIOBitsPerColorComponent8|kIOBitsPerColorComponent10));
assert(f.getAttributeForConnection(0,kConnectionControllerColorDepth,&v)==kIOReturnSuccess&&v==kIOBitsPerColorComponent8);
f.fScan30=true;
assert(f.getAttributeForConnection(0,kConnectionControllerColorDepth,&v)==kIOReturnSuccess&&v==kIOBitsPerColorComponent10);
assert(f.getAttributeForConnection(0,99,&v)==77);f.fDpyLost=true;f.fEdidSize=0;
assert(f.getAttributeForConnection(0,kConnectionEnable,&v)==kIOReturnSuccess&&v==0);
assert(f.getAttributeForConnection(0,kConnectionCheckEnable,&v)==kIOReturnSuccess&&v==0);
assert(f.getAttributeForConnection(0,kConnectionSupportsHLDDCSense,&v)==kIOReturnUnsupported);
UInt8 out[128]={};IOByteCount n=128;assert(f.getDDCBlock(0,1,kIODDCBlockTypeEDID,0,out,&n)==kIOReturnUnsupported);
f.fDpyLost=false;f.fEdidSize=128;for(unsigned i=0;i<128;i++)f.fEdid[i]=(UInt8)i;n=128;
assert(f.getDDCBlock(0,1,kIODDCBlockTypeEDID,0,out,&n)==kIOReturnSuccess&&n==128&&out[127]==127);
f.fHidden=true;
assert(f.getAttributeForConnection(0,kConnectionCheckEnable,&v)==kIOReturnSuccess&&v==0);
assert(f.getDDCBlock(0,1,kIODDCBlockTypeEDID,0,out,&n)==kIOReturnUnsupported);
f.fHidden=false;
assert(f.getDDCBlock(0,1u<<25,kIODDCBlockTypeEDID,0,out,&n)==kIOReturnUnsupported);
n=127;assert(f.getDDCBlock(0,1,kIODDCBlockTypeEDID,0,out,&n)==kIOReturnBadArgument);
assert(f.getDDCBlock(0,0,kIODDCBlockTypeEDID,0,out,&n)==kIOReturnUnsupported);
assert(f.getDDCBlock(0,1,99,0,out,&n)==kIOReturnUnsupported);f.notifyConnectionChanged(500);
assert(f.scheduled==1&&f.deadline==500&&f.refs==2);unsigned calls=0;
f.fConnect.proc=[](void*t,void*r){++*static_cast<unsigned*>(t);assert(r==reinterpret_cast<void*>(7));};
f.fConnect.target=&calls;f.fConnect.ref=reinterpret_cast<void*>(7);NVRMNVDAFramebuffer::connectNotifyFire(&f,nullptr);
assert(calls==1&&f.fConnectFired&&f.refs==1);puts("PASS: extracted production connection, DDC, scheduling, callback methods");}
'''
with tempfile.TemporaryDirectory() as td:
    temp=pathlib.Path(td); cpp=temp/'check.cpp'; cpp.write_text(fixture+'\n'+attrs+'\n'+ddc+'\n'+notify+'\n'+callback+'\n'+checks,encoding='utf-8')
    subprocess.run(['clang++','-std=c++17','-Wall','-Wextra',str(cpp),'-o',str(temp/'check')],check=True)
    subprocess.run([str(temp/'check')],check=True)
print('PASS: hotplug transition path; omitted handles require successful offline query; callback and relight run outside display gate; scanout stays allocated')

agdc_fixture = r'''
#include <cassert>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "nvrm-agdc-k5.h"
#include "nvrm_output_color_abi.h"

enum {
    kIOPixelEncodingRGB444 = 1, kIOPixelEncodingYCbCr444 = 2,
    kIOPixelEncodingYCbCr422 = 4, kIOPixelEncodingYCbCr420 = 8,
    kIOBitsPerColorComponent6 = 1, kIOBitsPerColorComponent8 = 2,
    kIOBitsPerColorComponent10 = 4, kIOBitsPerColorComponent12 = 8,
    kIOColorimetryBT2100 = 0x200, kIOColorimetryNativeRGB = 1,
    kIODynamicRangeHDR10 = 2, kIODynamicRangeSDR = 1
};
struct OSData {
    std::vector<unsigned char> bytes;
    static OSData *withBytes(const void *p, size_t n) {
        auto b = static_cast<const unsigned char *>(p);
        return new OSData{{b, b + n}};
    }
    void release() { delete this; }
};
struct OSSymbol {
    static const OSSymbol *withCStringNoCopy(const char *) {
        static OSSymbol symbol;
        return &symbol;
    }
    void release() const {}
};
#define OSSafeReleaseNULL(o) do { if (o) (o)->release(); (o) = nullptr; } while (0)
static int OSAddAtomic(int, volatile int *v) { return *v; }

struct IOService {
    int format = NVRM_OUTPUT_RGB, bpc = 10;
    const IOService *getMetaClass() const { return this; }
    const char *getClassName() const { return "NVRM"; }
    IOService *getProvider() { return nullptr; }
    void callPlatformFunction(const OSSymbol *, bool, NVRMOutputColorRequest *out,
                              void *, void *, void *) {
        out->format = format;
        out->bpc = bpc;
    }
};
struct NVRMNVDAFramebuffer {
    unsigned fAgdcConnectionGeneration = 0;
    bool fDpyLost = false, fHdrActive = true;
    volatile int fStopping = 0;
    struct {
        struct {
            uint32_t pixelClockHz = 594000000, hVisible = 3840, hSyncStart = 4000,
                     hSyncEnd = 4050, hTotal = 4400, vVisible = 2160, vSyncStart = 2168,
                     vSyncEnd = 2178, vTotal = 2250, refreshRate = 60000;
            struct { bool hSyncNeg = false, vSyncNeg = false; } flags;
        } timings;
    } fMode;
    IOService rm;
    void *fDev = &rm;
    uint32_t fDisplay = 1;
    std::map<std::string, std::vector<unsigned char>> properties;
    IOService *getProvider() { return &rm; }
    bool setProperty(const char *key, const OSData *data) {
        properties[key] = data->bytes;
        return true;
    }
    void removeProperty(const char *key) { properties.erase(key); }
    void invalidateAgdcTiming();
    void publishAgdcTiming(bool, unsigned);
};
'''
agdc_checks = r'''
int main() {
    NVRMNVDAFramebuffer fb;
    fb.publishAgdcTiming(false, 0);
    assert(fb.properties.count("NVRMTiming") && !fb.properties.count(NVK5_LINK_STATE_KEY));
    fb.publishAgdcTiming(true, 0);
    assert(fb.properties.count(NVK5_LINK_STATE_KEY));

    fb.fDpyLost = true;
    fb.invalidateAgdcTiming();
    fb.publishAgdcTiming(true, fb.fAgdcConnectionGeneration);
    assert(fb.properties.empty());

    fb.fDpyLost = false;
    fb.publishAgdcTiming(true, 0); // An old modeset completes after reconnect.
    assert(fb.properties.empty());
    fb.rm.format = NVRM_OUTPUT_YCBCR422;
    fb.rm.bpc = 8;
    fb.fHdrActive = false;
    fb.publishAgdcTiming(true, fb.fAgdcConnectionGeneration);
    nvk5_link_state state{};
    const auto &bytes = fb.properties.at(NVK5_LINK_STATE_KEY);
    assert(bytes.size() == sizeof(state));
    std::memcpy(&state, bytes.data(), bytes.size());
    assert(state.wire.pixelEncoding == kIOPixelEncodingYCbCr422);
    assert(state.wire.bitsPerColorComponent == kIOBitsPerColorComponent8);
    assert(state.wire.dynamicRange == kIODynamicRangeSDR);

    const unsigned beforeSwap = fb.fAgdcConnectionGeneration;
    fb.invalidateAgdcTiming(); // Same handle, new EDID, still connected.
    fb.publishAgdcTiming(true, beforeSwap);
    assert(fb.properties.empty());
    fb.publishAgdcTiming(true, fb.fAgdcConnectionGeneration);
    assert(fb.properties.count(NVK5_LINK_STATE_KEY));
    fb.rm.bpc = -1;
    fb.publishAgdcTiming(true, fb.fAgdcConnectionGeneration);
    assert(fb.properties.empty());

    fb.rm.bpc = 8;
    fb.fStopping = 1;
    fb.publishAgdcTiming(true, fb.fAgdcConnectionGeneration);
    assert(fb.properties.empty());
}
'''
with tempfile.TemporaryDirectory() as td:
    temp = pathlib.Path(td)
    cpp = temp / 'agdc.cpp'
    cpp.write_text('\n'.join((agdc_fixture, invalidate_agdc, publish_agdc, agdc_checks)), encoding='utf-8')
    subprocess.run(['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                    '-I', str(root / 'kexts/NVRMAGDC'), '-I', str(root / 'kexts/NVRM'),
                    str(cpp), '-o', str(temp / 'agdc')], check=True)
    subprocess.run([str(temp / 'agdc')], check=True)
print('PASS: AGDC clears obsolete and unavailable link snapshots and publishes fresh reconnect data')
