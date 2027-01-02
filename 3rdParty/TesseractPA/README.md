# Windows Tesseract wrapper

SerialPrograms links the x64 import library and deploys the matching DLL from
`3rdPartyBinaries/`. Both artifacts are built from Tesseract 5.5.6 and
Leptonica 1.85.0. The DLL exports the C interface in `TesseractPA.h`. Windows
File Properties shows the engine version under **Details → Product version**.

## Rebuilding the prebuilt DLL

The normal SerialPrograms build uses the checked-in binaries. To rebuild them,
extract the upstream Tesseract 5.5.6 source and open an x64 Visual Studio
developer prompt with CMake 3.24 or newer and Ninja on PATH.

Run these commands from the Arduino-Source root, adjusting `TESSERACT_SOURCE_DIR`
to your source path. Start with a fresh build directory if you previously set
`CMAKE_PREFIX_PATH` or `Leptonica_DIR` there.

```bat
cmake -S 3rdParty/TesseractPA -B build/tesseractPA -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TRY_COMPILE_CONFIGURATION=Release -DTESSERACT_SOURCE_DIR=C:/src/tesseract-5.5.6
cmake --build build/tesseractPA --target tesseractPA
```

On the first build, CMake downloads SHA-256-verified source archives for
Leptonica, libjpeg-turbo, libtiff, libpng, and zlib. It builds static Release
libraries with the static MSVC runtime (`/MT`) and installs them inside the
build directory. Tesseract checks Leptonica's TIFF support during configuration,
so CMake configures Tesseract after that install. Subsequent builds reuse the
dependencies.

To use an existing static installation instead, add
`-DCMAKE_PREFIX_PATH=C:/deps/leptonica` to the configure command. The prefix
must include all five libraries. Leptonica's embedded bitmap fonts need JPEG
and TIFF support even when the application supplies decoded pixels.

To replace the prebuilt binaries, run the following commands.

```bat
copy /Y build\tesseractPA\tesseractPA.dll 3rdPartyBinaries\
copy /Y build\tesseractPA\tesseractPA.lib 3rdPartyBinaries\
```

The app loads its language files from `DownloadedResources/Tesseract/`.
Select **Tesseract** under **Global Settings → OCR library** to exercise this
backend in the Unit Test Runner. Third-party notices are included in
[NOTICE.txt](NOTICE.txt) and in the DLL's resources.
