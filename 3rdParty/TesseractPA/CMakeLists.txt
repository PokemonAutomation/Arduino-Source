cmake_minimum_required(VERSION 3.24)
project(TesseractPA LANGUAGES C CXX RC)

# Standalone build of the Windows artifacts shipped in 3rdPartyBinaries.
set(TESSERACT_SOURCE_DIR "" CACHE PATH "Path to the upstream Tesseract source tree")
if(NOT EXISTS "${TESSERACT_SOURCE_DIR}/src/api/baseapi.cpp")
    message(FATAL_ERROR "Set TESSERACT_SOURCE_DIR to the extracted Tesseract release.")
endif()

# Tesseract probes the installed Leptonica libraries at configure time. Build
# them first, then configure this same project with the resulting prefix.
if(NOT CMAKE_PREFIX_PATH AND NOT Leptonica_DIR)
    include(ExternalProject)
    set_directory_properties(PROPERTIES EP_BASE "${CMAKE_CURRENT_BINARY_DIR}/deps")
    set(prefix "${CMAKE_CURRENT_BINARY_DIR}/install")
    set(release_args
        -DCMAKE_BUILD_TYPE=Release
        -DCMAKE_TRY_COMPILE_CONFIGURATION=Release
        "-DCMAKE_PREFIX_PATH:PATH=${prefix}"
    )
    set(dependency_args
        ${release_args}
        "-DCMAKE_INSTALL_PREFIX:PATH=${prefix}"
        -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
        -DBUILD_SHARED_LIBS=OFF
    )

    ExternalProject_Add(zlib
        URL https://codeload.github.com/madler/zlib/tar.gz/refs/tags/v1.4
        URL_HASH SHA256=4331355048e286908260fdbeaa0b8cf75ceaf2907c75855a093a6487c7032aaa
        CMAKE_ARGS ${dependency_args}
            -DZLIB_BUILD_SHARED=OFF -DZLIB_BUILD_TESTING=OFF
    )
    # Older FindZLIB modules do not recognize the static MSVC library name.
    set(zlib_arg "-DZLIB_LIBRARY:FILEPATH=${prefix}/lib/libzs.lib")

    ExternalProject_Add(jpeg
        URL https://codeload.github.com/libjpeg-turbo/libjpeg-turbo/tar.gz/refs/tags/3.2.2
        URL_HASH SHA256=4472c52069c5e42ceb073ecf56cfb88c832227c7e04a6d2b53fe32cd47c7e4d9
        CMAKE_ARGS ${dependency_args}
            -DENABLE_SHARED=OFF -DWITH_CRT_DLL=OFF -DWITH_JPEG8=ON
            -DWITH_SIMD=OFF -DWITH_TURBOJPEG=OFF -DWITH_TOOLS=OFF -DWITH_TESTS=OFF
    )

    ExternalProject_Add(png
        DEPENDS zlib
        URL https://codeload.github.com/pnggroup/libpng/tar.gz/refs/tags/v1.6.59
        URL_HASH SHA256=2540302a1844ad2b2b501977abecfa850f265f97b78f065a712ab4074a89f5b5
        CMAKE_ARGS ${dependency_args} "${zlib_arg}"
            -DPNG_SHARED=OFF -DPNG_TESTS=OFF -DPNG_TOOLS=OFF
    )

    ExternalProject_Add(tiff
        DEPENDS zlib jpeg
        URL https://download.osgeo.org/libtiff/tiff-4.7.2.tar.xz
        URL_HASH SHA256=4996f0c4f93094719b1ca5c6279b20e588773ba8a247533e486416fb662ddb88
        CMAKE_ARGS ${dependency_args} "${zlib_arg}"
            -DCMAKE_POLICY_DEFAULT_CMP0091=NEW
            -Dtiff-tools=OFF -Dtiff-tests=OFF -Dtiff-contrib=OFF -Dtiff-docs=OFF
            -Dtiff-cxx=OFF -Dlibdeflate=OFF -Djbig=OFF -Dlerc=OFF
            -Dlzma=OFF -Dzstd=OFF -Dwebp=OFF
    )

    # Use FindTIFF to export the static library path. The Tiff config exports
    # JPEG::JPEG and ZLIB::ZLIB targets that Tesseract's TIFF probe cannot see.
    set(tiff_arg -DCMAKE_DISABLE_FIND_PACKAGE_Tiff=ON)
    ExternalProject_Add(leptonica
        DEPENDS jpeg png tiff zlib
        URL https://codeload.github.com/DanBloomberg/leptonica/tar.gz/refs/tags/1.85.0
        URL_HASH SHA256=c01376bce0379d4ea4bc2ec5d5cbddaa49e2f06f88242619ab8c059e21adf233
        CMAKE_ARGS ${dependency_args} "${zlib_arg}" ${tiff_arg}
            -DCMAKE_POLICY_DEFAULT_CMP0091=NEW
            -DSW_BUILD=OFF -DBUILD_PROG=OFF -DSTRICT_CONF=ON
            -DENABLE_GIF=OFF -DENABLE_WEBP=OFF -DENABLE_OPENJPEG=OFF
    )

    ExternalProject_Add(tesseractPA
        DEPENDS leptonica
        SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}"
        CMAKE_ARGS ${release_args} ${tiff_arg}
            "-DTESSERACT_SOURCE_DIR:PATH=${TESSERACT_SOURCE_DIR}"
            "-DCMAKE_RUNTIME_OUTPUT_DIRECTORY:PATH=${CMAKE_CURRENT_BINARY_DIR}"
            "-DCMAKE_ARCHIVE_OUTPUT_DIRECTORY:PATH=${CMAKE_CURRENT_BINARY_DIR}"
        BUILD_ALWAYS TRUE
        INSTALL_COMMAND ""
    )
    return()
endif()

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(BUILD_SHARED_LIBS OFF)
set(BUILD_TRAINING_TOOLS OFF)
set(BUILD_TESTS OFF)
set(OPENMP_BUILD OFF)
set(GRAPHICS_DISABLED ON)
set(DISABLE_CURL ON)
set(DISABLE_ARCHIVE ON)
add_subdirectory("${TESSERACT_SOURCE_DIR}" tesseract EXCLUDE_FROM_ALL)

add_library(tesseractPA SHARED TesseractPA.cpp TesseractPA.rc)
set_target_properties(tesseractPA PROPERTIES DEFINE_SYMBOL PA_BUILD_TESSERACT_DLL)
set_property(SOURCE TesseractPA.rc PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/NOTICE.txt")
target_compile_features(tesseractPA PRIVATE cxx_std_17)
target_compile_definitions(tesseractPA PRIVATE PA_TESSERACT)
target_include_directories(tesseractPA PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/tesseract/include")
target_link_libraries(tesseractPA PRIVATE libtesseract)
