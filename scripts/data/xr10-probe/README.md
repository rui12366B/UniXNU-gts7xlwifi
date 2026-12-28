# Rebuild the XR10 Metal probe

From this directory on macOS, use the Metal toolchain and the iPhoneOS SDK. Compile from standard input so the AIR bitcode does not record an absolute source path:

```sh
xcrun --sdk iphoneos metal -x metal -c -mios-version-min=17.0 -fdebug-compilation-dir=. -o xr10_probe.air - < xr10_probe.metal
xcrun --sdk iphoneos metallib xr10_probe.air -o xr10_probe.metallib
```

The sanitized AIR was rebuilt with Apple metal 32023.922, targeting iOS 17.0. The rebuilt Metal library was byte-for-byte identical to the existing library. Before committing future artifacts, check their raw bytes for local usernames and absolute home-directory paths, not just text source files.
