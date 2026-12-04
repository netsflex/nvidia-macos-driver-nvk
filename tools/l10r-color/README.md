# HDR compositor profile publisher

The framebuffer applies its hardware PQ and CSC path only while a fresh
profile matches the active framebuffer and its EDID. The publisher reads
the main display in the active console session and uses the verified
CoreDisplay image to obtain its conversion matrix.

Build the publisher from the repository root:

```sh
xcrun clang++ -arch x86_64 -std=c++17 -Wno-deprecated-declarations \
  tools/l10r-color/publish-profile.cc -framework ApplicationServices \
  -framework IOKit -o publish-profile
```

The launch daemon expects the binary and the console-session wrapper in
`/Library/NullMoth/l10r-color/`. The helper's `--show` option prints the
profile without submitting it. The hardware desktop path also requires
`nvfbhdr=1 nvfbl10rflip=1 nvfbl10rhdr=1`.
