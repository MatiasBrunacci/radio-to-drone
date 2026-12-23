# Browser emulator source

The browser build uses the firmware in this tag. From a disposable checkout, run `python3 tools/browser-emulator/build.py .` with a Clang WASI toolchain and Pillow. Set `WASI_CC` and `WASI_SYSROOT` if needed. The build prepares `app/app.c` for browser transport in that checkout and writes the bundle to `tools/dist/emulator/`.

The public site loads the recorded demo from the website. The native firmware has its own synthesized example.
The 1.2.2 web build uses WASI SDK 35. Pass an absolute checkout path as the source directory.
