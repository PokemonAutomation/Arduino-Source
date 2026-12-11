# Windows Tesseract wrapper

SerialPrograms links the x64 import library and deploys the matching DLL from
`3rdPartyBinaries/`. Both artifacts are built from Tesseract 5.5.5 and
Leptonica 1.85.0. The DLL exports the C interface in `TesseractPA.h`. Windows
File Properties shows the engine version under **Details → Product version**.

## Rebuilding the prebuilt DLL

From an x64 Visual Studio developer prompt, use the extracted upstream
Tesseract source and a CMake installation prefix containing static Release
builds of Leptonica, libjpeg-turbo, libtiff, libpng, and zlib. Build those
libraries with the static MSVC runtime (`/MT`). Enable JPEG, TIFF, PNG, and
zlib in Leptonica. Its embedded bitmap fonts require both JPEG and TIFF
support even when the application supplies decoded pixels.

Run these commands from the Arduino-Source root, substituting your source and
dependency paths. The resulting DLL includes Tesseract and its dependencies.

```bat
cmake -S 3rdParty/TesseractPA -B build/tesseract-5.5.5 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TRY_COMPILE_CONFIGURATION=Release -DTESSERACT_SOURCE_DIR=C:/src/tesseract-5.5.5 -DCMAKE_PREFIX_PATH=C:/deps/leptonica
cmake --build build/tesseract-5.5.5 --target tesseractPA
copy /Y build\tesseract-5.5.5\tesseractPA.dll 3rdPartyBinaries\
copy /Y build\tesseract-5.5.5\tesseractPA.lib 3rdPartyBinaries\
```

The app loads its language files from `DownloadedResources/Tesseract/`.
Select **Tesseract** under **Global Settings → OCR library** to exercise this
backend in the Unit Test Runner. Third-party notices are included in
[NOTICE.txt](NOTICE.txt) and in the DLL's resources.
