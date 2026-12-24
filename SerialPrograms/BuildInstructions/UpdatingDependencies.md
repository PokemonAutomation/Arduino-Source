# Updating Dependencies

Which dependency updates work from a PR alone, and which ones need someone to install something on the build machines first.

## Who builds what

| Build | Defined in | Where dependencies come from |
| --- | --- | --- |
| **GitHub CI** (every PR) | `.github/workflows/` | This repo, plus whatever the workflow installs on a fresh machine. Any PR can change it. |
| **Azure** (official releases, and an Intel Mac build of `main`) | `.azure-pipelines/` | This repo, plus whatever is **already installed on the build agents**. Koi maintains these machines. |

The Azure pipelines don't install any libraries. They also don't run on PRs, so **a green PR doesn't prove that the release build works**.

## Quick reference

- **No**: the files are in this repo (or CMake downloads them), so merging the PR is enough.
- **Koi**: the new version must be installed on that Azure agent.

| Dependency | Windows | Linux | macOS |
| --- | --- | --- | --- |
| [Qt](#qt) | **Koi** | **Koi** | **Koi** |
| [D++ (DPP)](#d-dpp) | No | **Koi** | **Koi** |
| [OpenCV](#opencv) | No | **Koi** | **Koi** |
| [Tesseract](#tesseract) | No | **Koi** | **Koi** |
| [SDL3](#sdl3) | No | **Koi** (once enabled) | **Koi** (once enabled) |
| [ONNX Runtime](#onnx-runtime) | No | No | No |
| Discord Social SDK | No | No | No |
| sdbus-c++ | - | No | - |
| miniz, nlohmann json, QDarkStyleSheet, Qt Wav Reader | No | No | No |
| `dpp-cacert.pem` | No | No | No |
| Compiler, CMake, Ninja, packaging tools | **Koi** | **Koi** | **Koi** |

For OpenCV, Tesseract and SDL3 on Linux and macOS, the agents don't have to match the version bundled for Windows. Koi only has to act if the code starts to need a newer version than the one installed.

## When an update needs Koi

1. Open the PR, and say in its description what has to be installed on which agents.
2. Ask Koi before merging, and agree on the order. Qt versions can be installed side by side, so Qt can be prepared in advance. D++ is pinned to one exact version, so the agents and `main` have to switch together.
3. After merging, ask for an Azure build of each affected platform. A `Commit` build is enough: it doesn't publish a release.

**Missing D++ or Tesseract doesn't fail the build.** On Linux and macOS, CMake silently leaves the feature out if it can't find the library. After updating either one, check the "Configure CMake" step of the Azure log for `Compiling with DPP integration enabled`, and test Discord and OCR in the built program.

## Details per dependency

### Qt

- **Koi:** install the new version, with `qtmultimedia` and `qtserialport`, in `C:/Qt/<version>` (Windows), `/opt/Qt/<version>` (Linux and ARM Mac) and `/usr/local/Qt/<version>` (Intel Mac).
- **Azure files**, only once it is installed: every `qt_version` and `macos_path` in `azure-pipelines.yml`, and `macos_path` in `intel-mac-ci.yml`.
- **Other files:** `version` in `cpp-ci-serial-programs-base.yml`, `AGENTS.md`, `SerialPrograms/README.md` and the build instructions.
- GitHub CI and Azure can use different Qt versions for a while, so the two can be updated in separate PRs.
- GitHub CI installs Qt with `aqtinstall`, which must support the new version.

### D++ (DPP)

- **Koi:** install the exact version that `CMakeLists.txt` asks for (`dpp=<version>`): `libdpp-<version>-linux-x64.deb` on Linux, and the `libdpp@<version>.rb` Homebrew formula on both Macs. Both files are in `3rdPartyBinaries/`.
- **Windows files:** the headers in `3rdParty/dpp/` (used on all platforms), `dpp.lib`, `dpp_release/`, `dpp_debug/`, and the DLLs shipped with it (OpenSSL, zlib, opus).
- **Other files:** the `.deb` and `.rb` files, `CMakeLists.txt`, `cpp-ci-serial-programs-base.yml` and `CompilingForMac.md`.

### OpenCV

- **Windows files:** `3rdParty/opencv-<version>/`, the `opencv_world*` `.lib` and `.zip` files, and their names in `CMakeLists.txt`, `.gitignore` and `azure-pipelines.yml` (which removes the debug DLL from the release).
- **Linux and macOS** use the installed package, OpenCV 4 or 5. GitHub CI gets it from `apt` and Homebrew, so its version can differ from the one on the agents. If the code needs a newer version, Koi has to update the agents.

### Tesseract

- **Windows files:** `tesseractPA.dll` and `tesseractPA.lib`, our own build of [Tesseract for Windows](https://github.com/peirick/Tesseract-OCR_for_Windows), and `3rdParty/TesseractPA/`.
- **Linux and macOS** use the installed Tesseract and Leptonica.

### SDL3

- **Windows files:** `3rdParty/SDL3/`, `SDL3.dll` and `SDL3.lib`.
- **Linux and macOS** use the installed package, 3.2 or newer.
- SDL is only compiled in with `-DPA_SDL=ON`. GitHub CI passes it, but the Azure pipelines don't yet. To enable it there, Koi must first install SDL3 on the Linux and Mac agents, otherwise configuring fails.

### ONNX Runtime

- **Windows files:** `3rdParty/ONNX/` (keep our own `OnnxToolsPA.h`), and the `onnxruntime*` `.dll` and `.lib` files.
- **macOS files:** `onnxruntime-osx-<arch>-<version>.tgz`. The version in `CMakeLists.txt` and `ONNX_VERSION` in `macos-build.yml` must match, otherwise the library is not copied into the app and the log only shows a warning. Intel Macs stay on 1.23.2, the last version published for them.
- **Linux:** change `ONNXRUNTIME_VERSION` in `CMakeLists.txt`, and CMake downloads it. If the agent has its own `libonnxruntime` that `pkg-config` can find, CMake uses that one instead, and Koi has to update it.
- On Linux, a reused build folder keeps the old version, because CMake caches its path. Start from a clean build folder.

### Dependencies fully in this repo

- **Discord Social SDK:** `3rdParty/discord_social_sdk/` and the three `discord_social_sdk_*.zip` files. Keep the folder layout inside the zips: `CMakeLists.txt` and `azure-pipelines.yml` use paths in it.
- **sdbus-c++:** `3rdParty/sdbus-cpp/`. No binaries are published, so build the two static libraries (`x86_64` and `aarch64`) yourself. Use an old enough distribution, such as Ubuntu 24.04, so that they still link on the Linux agent. The agent only needs `libsystemd-dev`.
- **miniz:** `3rdParty-Core/miniz-<version>/`. The folder name is also in `CMakeLists.txt`, `SourceFiles.cmake` and `FileUnzip.cpp`.
- **nlohmann json, QDarkStyleSheet, Qt Wav Reader:** replace the files in `3rdParty-Core/nlohmann/`, `3rdParty/qdarkstyle/` or `3rdParty/QtWavFile/`.
- **`dpp-cacert.pem`:** see `3rdPartyBinaries/dpp-cacert.md`.

### Compiler and tools

GitHub CI uses the compilers of the GitHub runner images. The Azure agents have their own, which can be older. Ask Koi before relying on a new C++ feature, a newer minimum CMake version or a newer Visual Studio (its path is written in `azure-pipelines.yml`).

## Keeping this page up to date

Update this page when a dependency is added, or when it moves between "in this repo" and "installed on the agents".
