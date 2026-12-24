# Set the minimum cmake version required
cmake_minimum_required(VERSION 3.24.0)

# Tell CMake to re-run configuration when these files change (get around Qt issues with stale CMake files)
set(_cmake_files_to_watch
    "${CMAKE_SOURCE_DIR}/CMakeLists.txt"
    "${CMAKE_SOURCE_DIR}/CMakePresets.json"
)

# Watch any helper .cmake files under cmake/
file(GLOB_RECURSE _cmake_helper_files "${CMAKE_SOURCE_DIR}/cmake/*.cmake")
list(APPEND _cmake_files_to_watch ${_cmake_helper_files})

# Append to the directory property so CMake will reconfigure when these change
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_cmake_files_to_watch})
#message(STATUS "CMake will reconfigure when these change: ${_cmake_files_to_watch}")

# Set the project name
project(SerialPrograms)

# Enable C++23
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Produce clang tidy file
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
#set(CMAKE_VERBOSE_MAKEFILE ON)

# Compile through ccache when it is installed. See cmake/Ccache.cmake for the options.
include(cmake/Ccache.cmake)

# Set these three on globally so all intermediate Qt targets can get processed automatically
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

add_custom_target(build-time-make-directory ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory Assembly/)

# Internal repo or not, we're always building from the SerialPrograms folder
set(REPO_ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../")

# Determine environment
if(DEFINED ENV{GITHUB_ACTIONS})
    message(STATUS "Detected CI environment, skipping qt deployment")
    set(QT_DEPLOY_FILES FALSE)
else()
    message(STATUS "Detected local dev environment")
    set(QT_DEPLOY_FILES TRUE)
endif()

if(APPLE)
    set(DEST_DIR "$<TARGET_FILE_DIR:SerialPrograms>/../../..")
elseif(PACKAGE_BUILD)
    set(DEST_DIR "$<TARGET_FILE_DIR:SerialPrograms>/Output")
    set(WIN_DEPLOY_DIR "${DEST_DIR}/Binaries64")
else()
    set(DEST_DIR "$<TARGET_FILE_DIR:SerialPrograms>")
    set(WIN_DEPLOY_DIR "${DEST_DIR}")
endif()

#Find threads library
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

# Define a toggle option (ON by default)
option(COMMAND_LINE_EXE "Build the optional executable" ON)

# Build the _pa_core Python (pybind11) module; see Source/PythonBindings/README.md.
# OFF by default because it needs a Python interpreter with development headers
# and pybind11 (a system package or `pip install pybind11`).
option(PA_PYTHON_BINDINGS "Build the _pa_core Python module (Switch controller)" OFF)

# miniz is a third-party library compiled into every target that uses
# CORE_LIBRARY_SOURCES (CoreLib in both build modes, SerialProgramsLib in the
# full build): compile it with warnings off so its own code (and its header,
# which it includes from its own directory, so no SYSTEM include directory can
# shield it) can never trip -Werror / /WX, regardless of compiler or compiler
# version. Must run before the PA_CORE_ONLY early return below; source
# properties are global, so setting it once covers every target.
if (MSVC)
    set_source_files_properties(
        ../3rdParty-Core/miniz-3.1.2/miniz.c
        PROPERTIES COMPILE_OPTIONS "/W0"
    )
else()
    set_source_files_properties(
        ../3rdParty-Core/miniz-3.1.2/miniz.c
        PROPERTIES COMPILE_OPTIONS "-w"
    )
endif()

# Build only the GUI-free core: CoreLib and SerialProgramsCommandLine. This needs
# no Qt, OpenCV, ONNX Runtime, Tesseract, DPP or Discord SDK, so none of them are
# searched for.
option(PA_CORE_ONLY "Build only the GUI-free core (basic microcontroller functions, no Qt, OpenCV, etc.)" OFF)

# With MSVC or clang-cl, write an assembly listing (/FAs) of every source file to
# Assembly/ in the build folder, to check the code the compiler generates, e.g. for
# the SIMD kernels. CI turns this off: ccache can't cache a compile that writes a
# listing, so every file would be recompiled on every run.
option(PA_ASSEMBLY_LISTINGS "Write an assembly listing of every source file to Assembly/ (MSVC and clang-cl only)" ON)

# Enable SDL by giving -DPA_SDL=ON on the CMake command line
option(PA_SDL "Enable SDL library" OFF)

if(PA_CORE_ONLY)
    message(STATUS "PA_CORE_ONLY: building only the GUI-free core")
    set(CMAKE_AUTOMOC OFF)
    set(CMAKE_AUTORCC OFF)
    set(CMAKE_AUTOUIC OFF)
    include(cmake/SourceFiles.cmake)
    include(cmake/CoreLib.cmake)
    if(COMMAND_LINE_EXE)
        include(Source/CommandLine/CommandLineExecutable.cmake)
    endif()
    if(PA_PYTHON_BINDINGS)
        include(Source/PythonBindings/PythonBindings.cmake)
    endif()
    return()
endif()

# Define the major version of Qt to search for
if(NOT QT_MAJOR)
    set(QT_MAJOR 6)
endif()

# Find Qt and windeployqt.exe relative to the Qt bin dir. If CI, not Windows, or not deploying, just find_package()
if(WIN32 AND QT_DEPLOY_FILES)
    # Define the base Qt installation directory
    if(PREFERRED_QT_DIR AND PREFERRED_QT_VER)
        set(QT_CANDIDATE_DIR "${PREFERRED_QT_DIR}/${PREFERRED_QT_VER}/msvc2022_64/lib/cmake")
    endif()

    # Set default base directory just in case, validate that Qt specified in CMakePresets.json exists
    # Otherwise search out the latest available in the default Qt directory.
    set(QT_BASE_DIR "C:/Qt")
    if(QT_CANDIDATE_DIR AND EXISTS "${QT_CANDIDATE_DIR}")
        message(STATUS "Using preferred Qt directory for Qt${QT_MAJOR} ${PREFERRED_QT_VER}: ${QT_CANDIDATE_DIR}")
        list(APPEND CMAKE_PREFIX_PATH "${QT_CANDIDATE_DIR}")
        find_package(Qt${QT_MAJOR} ${PREFERRED_QT_VER} REQUIRED COMPONENTS
            Widgets
            SerialPort
            Multimedia
            MultimediaWidgets
            OpenGLWidgets
            Qml
            Quick
            QuickWidgets
            Svg
        )
    else()
        # Find all subdirectories in the Qt base directory
        find_package(Qt${QT_MAJOR} REQUIRED COMPONENTS
            Widgets
            SerialPort
            Multimedia
            MultimediaWidgets
            OpenGLWidgets
            Qml
            Quick
            QuickWidgets
            Svg
        )
        file(GLOB QT_SUBDIRS LIST_DIRECTORIES true "${QT_BASE_DIR}/${QT_MAJOR}*")

        # Filter and sort the directories to find the latest version
        list(SORT QT_SUBDIRS)
        list(REVERSE QT_SUBDIRS)

        # Get the first directory in the sorted list (latest version)
        list(GET QT_SUBDIRS 0 QT_LATEST_DIR)

        # Debug message to verify the latest Qt directory
        if(QT_LATEST_DIR)
            message(STATUS "Latest Qt directory for Qt${QT_MAJOR}: ${QT_LATEST_DIR}")
            list(APPEND CMAKE_PREFIX_PATH "${QT_LATEST_DIR}/msvc2022_64/lib/cmake")
        else()
            message(FATAL_ERROR "No Qt${QT_MAJOR} installation found in ${QT_BASE_DIR}")
        endif()
    endif()

    # Find windeployqt.exe for Qt dependency deployment
    get_target_property(qt_core_location Qt${QT_MAJOR}::Core LOCATION)
    get_filename_component(qt_bin_dir "${qt_core_location}" DIRECTORY)
    find_program(WINDEPLOYQT_EXECUTABLE windeployqt
        HINTS "${qt_bin_dir}"
        PATH_SUFFIXES ../bin bin
        REQUIRED
    )
else()
    find_package(Qt${QT_MAJOR} REQUIRED COMPONENTS
        Widgets
        SerialPort
        Multimedia
        MultimediaWidgets
        OpenGLWidgets
        Qml
        Quick
        QuickWidgets
        Svg
    )
endif()

# disable deprecated Qt APIs
add_compile_definitions(QT_DISABLE_DEPRECATED_BEFORE=0x050F00)

# add current directory to find tesseractPA.lib
link_directories(${CMAKE_CURRENT_LIST_DIR})

# add the list of all code file paths as ${CORE_LIBRARY_SOURCES}, ${LIBRARY_SOURCES} and ${EXECUTABLE_SOURCES}
include(cmake/SourceFiles.cmake)

# add extract_discord_sdk(), which unpacks the per-platform Discord Social SDK zips
include(cmake/ExtractDiscordSDK.cmake)

# Organize source files in IDE project view
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}/../../ FILES ${CORE_LIBRARY_SOURCES})
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}/../../ FILES ${LIBRARY_SOURCES})
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}/../../ FILES ${EXECUTABLE_SOURCES})

# Create GUI-free Controller library, CoreLib
include(cmake/CoreLib.cmake)

# see apply_common_target_properties() for target_include_directories, set_target_properties, target_compile_definitions



# Create the GUI library
add_library(SerialProgramsLib STATIC ${CORE_LIBRARY_SOURCES} ${LIBRARY_SOURCES})


# Create binary target
if (APPLE)
    set(SerialPrograms_ICON ${CMAKE_CURRENT_SOURCE_DIR}/../IconResource/icon.icns)
    # set_source_files_properties(SerialPrograms_ICON PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")

    # Links on how to create a MacOS app bundle with cmake
    # https://stackoverflow.com/questions/53560288/how-to-create-a-macos-app-bundle-with-cmake
    # https://cmake.org/cmake/help/latest/command/add_executable.html
    add_executable(SerialPrograms MACOSX_BUNDLE ${SerialPrograms_ICON} ${EXECUTABLE_SOURCES})
    set_target_properties(SerialPrograms PROPERTIES
        BUNDLE True
        MACOSX_BUNDLE_GUI_IDENTIFIER PokemonAutomation.SerialPrograms
        MACOSX_BUNDLE_BUNDLE_NAME SerialPrograms
        MACOSX_BUNDLE_BUNDLE_VERSION "0.1"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "0.1"
        MACOSX_BUNDLE_ICON_FILE "icon.icns"
        # MacOSXBundleInfo.plist.in is modified from https://github.com/Kitware/CMake/blob/master/Modules/MacOSXBundleInfo.plist.in
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/cmake/MacOSXBundleInfo.plist.in
        RESOURCE ${SerialPrograms_ICON}
    )
else()
    add_executable(SerialPrograms WIN32 ${EXECUTABLE_SOURCES})
    target_sources(SerialPrograms PRIVATE ../IconResource/IconResource.rc)
endif()

target_link_libraries(
    SerialPrograms PRIVATE
    $<LINK_LIBRARY:WHOLE_ARCHIVE,SerialProgramsLib>
)

if (PA_SDL)
    message(STATUS "Compiling with gamepad (via SDL) integration enabled")
    target_compile_definitions(SerialProgramsLib PRIVATE PA_SDL)
    target_compile_definitions(SerialPrograms PRIVATE PA_SDL)
endif()

# Add source code exclusive to the internal repo and add C++ macro of official release
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../Internal/SerialPrograms/Internal0.cpp")
    message(STATUS "Building internal SerialPrograms")
    target_compile_definitions(SerialProgramsLib PRIVATE PA_OFFICIAL)
    target_compile_definitions(SerialPrograms PRIVATE PA_OFFICIAL)
    target_sources(SerialProgramsLib PRIVATE ../../Internal/SerialPrograms/NintendoSwitch_TestPrograms.cpp)
    target_sources(SerialProgramsLib PRIVATE ../../Internal/SerialPrograms/NintendoSwitch_TestPrograms.h)
    target_sources(SerialProgramsLib PRIVATE ../../Internal/SerialPrograms/Internal0.cpp)
    target_sources(SerialProgramsLib PRIVATE ../../Internal/SerialPrograms/Internal1.cpp)
endif()

if (IS_AZURE_BUILD)
    target_compile_definitions(SerialProgramsLib PRIVATE
        PA_VERSION_MAJOR=${VERSION_MAJOR}
        PA_VERSION_MINOR=${VERSION_MINOR}
        PA_VERSION_PATCH=${VERSION_PATCH}
        PA_IS_BETA=${IS_BETA}
    )

    target_compile_definitions(SerialPrograms PRIVATE
        PA_VERSION_MAJOR=${VERSION_MAJOR}
        PA_VERSION_MINOR=${VERSION_MINOR}
        PA_VERSION_PATCH=${VERSION_PATCH}
        PA_IS_BETA=${IS_BETA}
    )
endif()

# Function to apply common properties to both library and executable targets
#   (pa_apply_*_target_properties() are defined in cmake/CoreLib.cmake.)
function(apply_common_target_properties target_name)
    if("NO_GUI" IN_LIST ARGN)
        pa_apply_gui_free_target_properties(${target_name})
        return()
    endif()

    pa_apply_base_target_properties(${target_name})

    # include Qt headers
    target_link_libraries(${target_name} PRIVATE
        Qt${QT_MAJOR}::Widgets
        Qt${QT_MAJOR}::SerialPort
        Qt${QT_MAJOR}::Multimedia
        Qt${QT_MAJOR}::MultimediaWidgets
        Qt${QT_MAJOR}::OpenGLWidgets
        Qt${QT_MAJOR}::Qml
        Qt${QT_MAJOR}::Quick
        Qt${QT_MAJOR}::QuickWidgets
        Qt${QT_MAJOR}::Svg
    )    

    # more include directories
    target_include_directories(${target_name} SYSTEM PRIVATE ../3rdParty/)
    target_link_directories(${target_name} PRIVATE ../3rdPartyBinaries/)

endfunction()

# Apply common properties to both targets
apply_common_target_properties(SerialProgramsLib)
apply_common_target_properties(SerialPrograms)

# REPO_ROOT_DIR: the root folder of the git repository, "Arduino-Source/"
set(PACKAGES_DIR "${REPO_ROOT_DIR}/Packages")
set(FIRMWARE_DIR "${PACKAGES_DIR}/Firmware")
set(SCRIPTS_DIR "${PACKAGES_DIR}/Scripts")
set(RESOURCES_DIR "${PACKAGES_DIR}/Resources")

# Clone Packages repo if not already present
if (NOT EXISTS "${PACKAGES_DIR}")
    message(STATUS "Cloning Packages repo at configure time...")
    execute_process(
        COMMAND git clone --branch master https://github.com/PokemonAutomation/Packages "${PACKAGES_DIR}"
        WORKING_DIRECTORY "${REPO_ROOT_DIR}"
    )
    add_custom_target(clone_packages DEPENDS "${PACKAGES_DIR}")
    add_dependencies(SerialPrograms clone_packages)
else()
    add_custom_target(clone_packages COMMENT "Packages repo already present, skipping clone.")
endif()

# Copy resources if not already present
if(NOT EXISTS "${DEST_DIR}/Resources")
    add_custom_command(
        TARGET SerialPrograms POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E echo "[Deploy] Copying resources ${RESOURCES_DIR} to ${DEST_DIR}/Resources"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${RESOURCES_DIR}" "${DEST_DIR}/Resources"
    )
endif()

# Copy firmware if not already present
if(NOT EXISTS "${DEST_DIR}/Firmware")
    add_custom_command(
        TARGET SerialPrograms POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E echo "[Deploy] Copying firmware"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${FIRMWARE_DIR}" "${DEST_DIR}/Firmware"
    )
endif()

# Copy scripts if not already present
if(NOT EXISTS "${DEST_DIR}/Scripts")
    add_custom_command(
        TARGET SerialPrograms POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E echo "[Deploy] Copying scripts"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${SCRIPTS_DIR}" "${DEST_DIR}/Scripts"
    )
endif()

#  Verify that the ffmpeg headers in FFMPEG_INC_DIRS provide the ffmpeg 5.1
#  API generation: av_channel_layout_default() (the channel layout API,
#  which the stream history ring uses) and swr_alloc_set_opts2(), both
#  introduced in 5.1 with signatures unchanged since. (libswresample isn't 
#  directly used by our code, but the library is required by libavcodec.)
#  libavcodec's major version cannot tell 5.0 from 5.1 (both are libavcodec 59), 
#  so grep the symbols instead of comparing version numbers.
function(pa_check_ffmpeg_51_api FFMPEG_INC_DIRS)
    set(FFMPEG_51_API_OK FALSE)
    foreach (FFMPEG_INC_DIR IN LISTS FFMPEG_INC_DIRS)
        if (EXISTS "${FFMPEG_INC_DIR}/libavutil/channel_layout.h"
                AND EXISTS "${FFMPEG_INC_DIR}/libswresample/swresample.h")
            file(STRINGS "${FFMPEG_INC_DIR}/libavutil/channel_layout.h"
                    FFMPEG_51_LINES REGEX "av_channel_layout_default")
            file(STRINGS "${FFMPEG_INC_DIR}/libswresample/swresample.h"
                    FFMPEG_51_LINES_SWR REGEX "swr_alloc_set_opts2")
            if (NOT FFMPEG_51_LINES STREQUAL ""
                    AND NOT FFMPEG_51_LINES_SWR STREQUAL "")
                set(FFMPEG_51_API_OK TRUE)
                break()
            endif()
        endif()
    endforeach()
    if (NOT FFMPEG_51_API_OK)
        message(FATAL_ERROR
            "We require ffmpeg >= 5.1 "
            "(the channel layout API and swr_alloc_set_opts2()), "
            "but the ffmpeg headers in ${FFMPEG_INC_DIRS} do not "
            "provide the ffmpeg 5.1 API generation.")
    endif()
endfunction()

if (WIN32)
    if (PA_SDL)
        add_library(SDL3_lib IMPORTED UNKNOWN)
        set_target_properties(SDL3_lib PROPERTIES
            IMPORTED_LOCATION ${CMAKE_CURRENT_SOURCE_DIR}/../3rdPartyBinaries/SDL3.lib
        )
        target_link_libraries(SerialProgramsLib PRIVATE SDL3_lib)
    endif()

    add_library(OpenCV_lib IMPORTED UNKNOWN)
    target_include_directories(SerialProgramsLib SYSTEM PRIVATE ../3rdParty/opencv-4.12.0/)
    set_target_properties(OpenCV_lib PROPERTIES
        IMPORTED_LOCATION_RELEASE           ${CMAKE_CURRENT_SOURCE_DIR}/../3rdPartyBinaries/opencv_world4120.lib
        IMPORTED_LOCATION_DEBUG             ${CMAKE_CURRENT_SOURCE_DIR}/../3rdPartyBinaries/opencv_world4120d.lib
        MAP_IMPORTED_CONFIG_DEBUG           DEBUG
        MAP_IMPORTED_CONFIG_RELEASE         RELEASE
        MAP_IMPORTED_CONFIG_RELWITHDEBINFO  RELEASE
        MAP_IMPORTED_CONFIG_MINSIZEREL      RELEASE
    )

    add_library(ONNX_lib IMPORTED UNKNOWN)
    target_include_directories(SerialProgramsLib SYSTEM PRIVATE ../3rdParty/ONNX/)
    set_target_properties(ONNX_lib PROPERTIES
        IMPORTED_LOCATION   ${CMAKE_CURRENT_SOURCE_DIR}/../3rdPartyBinaries/onnxruntime.lib
    )

    add_library(ONNX_Providers_lib IMPORTED UNKNOWN)
    set_target_properties(ONNX_Providers_lib PROPERTIES
        IMPORTED_LOCATION   ${CMAKE_CURRENT_SOURCE_DIR}/../3rdPartyBinaries/onnxruntime_providers_shared.lib
    )

    add_library(dpp_lib IMPORTED UNKNOWN)
    set_target_properties(dpp_lib PROPERTIES
        IMPORTED_LOCATION   ${CMAKE_CURRENT_SOURCE_DIR}/../3rdPartyBinaries/dpp.lib
    )

    add_library(discord_lib IMPORTED UNKNOWN)
    target_include_directories(SerialProgramsLib SYSTEM PRIVATE ../3rdParty/discord_social_sdk/)
    set_target_properties(discord_lib PROPERTIES
        IMPORTED_LOCATION_RELEASE           ${CMAKE_CURRENT_SOURCE_DIR}/../3rdPartyBinaries/discord_social_sdk_win/lib/release/discord_partner_sdk.lib
        IMPORTED_LOCATION_DEBUG             ${CMAKE_CURRENT_SOURCE_DIR}/../3rdPartyBinaries/discord_social_sdk_win/lib/debug/discord_partner_sdk.lib
        MAP_IMPORTED_CONFIG_DEBUG           DEBUG
        MAP_IMPORTED_CONFIG_RELEASE         RELEASE
        MAP_IMPORTED_CONFIG_RELWITHDEBINFO  RELEASE
        MAP_IMPORTED_CONFIG_MINSIZEREL      RELEASE
    )

    #  ffmpeg import libraries for the in-memory stream history ring.
    #  The .lib files are checked in unzipped under
    #  3rdPartyBinaries/ffmpeg/ (LGPL shared build - see the README there), and
    #  the matching .dll files start zipped in
    #  3rdPartyBinaries/ffmpeg/ffmpeg-nX.X-win64-lgpl-shared-X.X-dll-subset.zip and are
    #  extracted + deployed by the step at the bottom of this file.
    #  The ffmpeg >= 5.1 API-generation check and the include dir are applied
    #  in the shared block after the WIN32/else() split, via FFMPEG_INC_DIRS.
    set(FFMPEG_INC_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/../3rdParty/ffmpeg)
    foreach(FFMPEG_LIB IN ITEMS avcodec avformat avutil swscale swresample)
        add_library(ffmpeg_${FFMPEG_LIB}_lib IMPORTED UNKNOWN)
        set_target_properties(ffmpeg_${FFMPEG_LIB}_lib PROPERTIES
            IMPORTED_LOCATION ${CMAKE_CURRENT_SOURCE_DIR}/../3rdPartyBinaries/ffmpeg/${FFMPEG_LIB}.lib
        )
        target_link_libraries(SerialProgramsLib PRIVATE ffmpeg_${FFMPEG_LIB}_lib)
    endforeach()

    target_link_libraries(
        SerialProgramsLib PRIVATE
        tesseractPA.lib
        OpenCV_lib
        ONNX_lib
        ONNX_Providers_lib
        dpp_lib
        discord_lib
    )

    target_compile_definitions(
        SerialProgramsLib PUBLIC
        _CRT_SECURE_NO_WARNINGS
        _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR
        PA_TESSERACT
        PA_DPP
        PA_SOCIAL_SDK
    )

    if(PA_ASSEMBLY_LISTINGS)
        target_compile_options(SerialProgramsLib PRIVATE /FAs /FaAssembly/)
    endif()
    target_compile_options(SerialProgramsLib PRIVATE /W4 /WX /external:W0 /utf-8)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        # cl only: clang-cl ignores these, and /WX turns its unused-argument warning into an
        # error. (Visual Studio's ClangCL toolset never passed them on to clang-cl.)
        target_compile_options(SerialProgramsLib PRIVATE /MP /external:anglebrackets)
    endif()
    target_compile_options(SerialProgramsLib PRIVATE /wd5054)  # Deprecated enum arithmetic
    target_compile_options(SerialProgramsLib PRIVATE /wd4505)  # unreferenced local function has been removed

    set(ARCH_FLAGS_09_Nehalem       /W4)    # Dummy parameter
    set(ARCH_FLAGS_13_Haswell       /arch:AVX2)
    set(ARCH_FLAGS_17_Skylake       /arch:AVX512)
    set(ARCH_FLAGS_19_IceLake       /arch:AVX512)

    # clang-cl, whether from Visual Studio's ClangCL toolset (-T ClangCL) or from another
    # generator such as Ninja, where CMAKE_GENERATOR_TOOLSET is empty.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        target_compile_options(SerialProgramsLib PRIVATE -Wno-unused-function)
        target_compile_options(SerialProgramsLib PRIVATE -march=nehalem)
        set(ARCH_FLAGS_09_Nehalem       -march=nehalem)
        set(ARCH_FLAGS_13_Haswell       -march=haswell)
        set(ARCH_FLAGS_17_Skylake       -march=skylake-avx512)
        set(ARCH_FLAGS_19_IceLake       -march=icelake-client)
    endif()

    #   Run-time ISA dispatching
    target_compile_definitions(SerialProgramsLib PRIVATE PA_AutoDispatch_x64_08_Nehalem)
    target_compile_definitions(SerialProgramsLib PRIVATE PA_AutoDispatch_x64_13_Haswell)
    target_compile_definitions(SerialProgramsLib PRIVATE PA_AutoDispatch_x64_17_Skylake)
    target_compile_definitions(SerialProgramsLib PRIVATE PA_AutoDispatch_x64_19_IceLake)

#    target_compile_options(SerialProgramsLib PRIVATE /arch:AVX2   /DPA_Arch_x64_AVX2)
#    target_compile_options(SerialProgramsLib PRIVATE /arch:AVX512 /DPA_Arch_x64_AVX512)
#    target_compile_options(SerialProgramsLib PRIVATE /arch:AVX512 /DPA_Arch_x64_AVX512GF)
else() # macOS and Linux
    find_package(PkgConfig REQUIRED)  # required to execute `pkg_search_module()` below
    if (PA_SDL)
        # Resolve Homebrew's config symlinks so SDL uses its own include directory,
        # not the shared include root that also exposes incompatible Qt headers.
        set(PA_SAVED_FIND_PACKAGE_RESOLVE_SYMLINKS "${CMAKE_FIND_PACKAGE_RESOLVE_SYMLINKS}")
        set(CMAKE_FIND_PACKAGE_RESOLVE_SYMLINKS TRUE)
        find_package(SDL3 3.2 REQUIRED CONFIG)
        set(CMAKE_FIND_PACKAGE_RESOLVE_SYMLINKS "${PA_SAVED_FIND_PACKAGE_RESOLVE_SYMLINKS}")
        get_target_property(SDL3_INCLUDE_DIRS SDL3::Headers INTERFACE_INCLUDE_DIRECTORIES)
        # BEFORE to prefer the packaged SDL headers over the bundled Windows headers.
        target_include_directories(SerialProgramsLib SYSTEM BEFORE PRIVATE ${SDL3_INCLUDE_DIRS})
        target_link_libraries(SerialProgramsLib PRIVATE SDL3::SDL3)
    endif()
    if (APPLE)
        # prepare onnxruntime if needed
        set(ONNXRUNTIME_WORK_DIR "${REPO_ROOT_DIR}/3rdPartyBinaries")
        if(${CMAKE_SYSTEM_PROCESSOR} MATCHES "arm")
            set(ONNXRUNTIME_ARCH "arm64")
            set(ONNXRUNTIME_VERSION "1.32.0")
        else()
            set(ONNXRUNTIME_ARCH "x86_64")
            # ONNX Runtime stopped publishing Intel macOS builds after 1.23.
            set(ONNXRUNTIME_VERSION "1.23.2")
        endif()
        set(ONNXRUNTIME_LIB_DIR "${ONNXRUNTIME_WORK_DIR}/onnxruntime-osx-${ONNXRUNTIME_ARCH}-${ONNXRUNTIME_VERSION}")
        set(ONNXRUNTIME_LIB_TAR "${ONNXRUNTIME_LIB_DIR}.tgz")
        set(ONNXRUNTIME_DYLIB   "${ONNXRUNTIME_LIB_DIR}/lib/libonnxruntime.dylib")
        if (NOT EXISTS "${ONNXRUNTIME_LIB_DIR}")
            message(STATUS "ONNXRUNTIME not found, extracting from tgz...")
            execute_process(
                COMMAND ${CMAKE_COMMAND} -E tar xf "${ONNXRUNTIME_LIB_TAR}"
                WORKING_DIRECTORY "${ONNXRUNTIME_WORK_DIR}"
            )
        endif()
        target_include_directories(SerialProgramsLib SYSTEM PRIVATE "${ONNXRUNTIME_LIB_DIR}/include")
        target_link_libraries(SerialProgramsLib PRIVATE "${ONNXRUNTIME_DYLIB}")
    else() # Linux
        # ONNX RUNTIME LINUX CONFIG
        # NOTE: users can specify their own ONNX_ROOT_PATH (this is the base folder for ONNX) on the command line when evoking cmake.
        # this can be done via -DONNX_ROOT_PATH=/path/to/onnx

        # If the path isn't provided, it'll automatically download the 1.32.0 release to the build folder,
        # extract it, and then link it up

        # Set the ONNXRUNTIME version and arch, allows for quick updates
        pkg_check_modules(ONNXRUNTIME QUIET libonnxruntime)

        if(ONNXRUNTIME_FOUND)
            message(STATUS "Found system installed ONNX Runtime")

            message(STATUS "Found ONNX Include Dirs: ${ONNXRUNTIME_INCLUDE_DIRS}")
            message(STATUS "Found ONNX Library: ${ONNXRUNTIME_LIBRARIES}")

            target_include_directories(SerialProgramsLib PUBLIC ${ONNXRUNTIME_INCLUDE_DIRS})
            target_link_libraries(SerialProgramsLib PUBLIC ${ONNXRUNTIME_LIBRARIES})

        else() # linux, download onnxruntime
            set(ONNXRUNTIME_VERSION "1.32.0")
            if(${CMAKE_SYSTEM_PROCESSOR} MATCHES "^(arm|arm64|aarch64)")
                set(ONNXRUNTIME_ARCH "aarch64")
            else()
                set(ONNXRUNTIME_ARCH "x64")
            endif()
            set(ONNXRUNTIME_DIR_NAME "onnxruntime-linux-${ONNXRUNTIME_ARCH}-${ONNXRUNTIME_VERSION}")
            set(ONNXRUNTIME_TGZ_NAME "${ONNXRUNTIME_DIR_NAME}.tgz")
            # build up the URL based on the version and name
            set(ONNXRUNTIME_URL "https://github.com/microsoft/onnxruntime/releases/download/v${ONNXRUNTIME_VERSION}/${ONNXRUNTIME_TGZ_NAME}")

            # Cache variable is editable by users *and* is properly stored
            set(ONNX_ROOT_PATH "" CACHE PATH "Path to the root of a pre-installed ONNX Runtime (e.g., /path/to/onnxruntime-linux-x64-1.32.0)")

            # Download the onnxruntime if it doesn't exist or if the path is bad
            if(NOT ONNX_ROOT_PATH OR NOT EXISTS "${ONNX_ROOT_PATH}/include/onnxruntime_cxx_api.h")
                set(EXTRACTED_ONNX_PATH "${CMAKE_BINARY_DIR}/${ONNXRUNTIME_DIR_NAME}")

                if(NOT IS_DIRECTORY ${EXTRACTED_ONNX_PATH})
                    message(STATUS "ONNX_ROOT_PATH not found. Downloading ONNX Runtime v${ONNXRUNTIME_VERSION}...")

                    # logic for downloading...
                    set(DOWNLOAD_LOCATION "${CMAKE_BINARY_DIR}/${ONNXRUNTIME_TGZ_NAME}")
                    file(DOWNLOAD
                        ${ONNXRUNTIME_URL}
                        ${DOWNLOAD_LOCATION}
                        SHOW_PROGRESS
                        STATUS download_status
                    )
                    list(GET download_status 0 error_code)
                    if(error_code EQUAL 0)
                        # logic for extracting the tarball to our working directory
                        message(STATUS "Extracting ONNX Runtime...")
                        execute_process(
                            COMMAND ${CMAKE_COMMAND} -E tar xzf "${DOWNLOAD_LOCATION}"
                            WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
                        )
                    else()
                        # The GitHub release is not reachable: the same build is on NuGet
                        # (Microsoft.ML.OnnxRuntime, a zip), laid out as include/ + runtimes/<rid>/native/.
                        list(GET download_status 1 error_message)
                        message(STATUS "GitHub download failed (${error_message}); trying NuGet...")
                        if(ONNXRUNTIME_ARCH STREQUAL "aarch64")
                            set(ONNXRUNTIME_NUGET_RID "linux-arm64")
                        else()
                            set(ONNXRUNTIME_NUGET_RID "linux-x64")
                        endif()
                        set(NUGET_LOCATION "${CMAKE_BINARY_DIR}/onnxruntime-${ONNXRUNTIME_VERSION}.nupkg")
                        file(DOWNLOAD
                            "https://www.nuget.org/api/v2/package/Microsoft.ML.OnnxRuntime/${ONNXRUNTIME_VERSION}"
                            ${NUGET_LOCATION}
                            STATUS nuget_status
                        )
                        list(GET nuget_status 0 nuget_error_code)
                        if(NOT nuget_error_code EQUAL 0)
                            list(GET nuget_status 1 nuget_error_message)
                            message(FATAL_ERROR "Failed to download ONNX Runtime from GitHub (${error_message}) and NuGet (${nuget_error_message})")
                        endif()
                        set(NUGET_EXTRACT_DIR "${CMAKE_BINARY_DIR}/onnxruntime-nuget-${ONNXRUNTIME_VERSION}")
                        file(MAKE_DIRECTORY "${NUGET_EXTRACT_DIR}")
                        execute_process(
                            COMMAND ${CMAKE_COMMAND} -E tar xf "${NUGET_LOCATION}"
                            WORKING_DIRECTORY "${NUGET_EXTRACT_DIR}"
                        )
                        file(COPY "${NUGET_EXTRACT_DIR}/build/native/include/" DESTINATION "${EXTRACTED_ONNX_PATH}/include")
                        file(COPY "${NUGET_EXTRACT_DIR}/runtimes/${ONNXRUNTIME_NUGET_RID}/native/" DESTINATION "${EXTRACTED_ONNX_PATH}/lib")
                        # The library's SONAME is libonnxruntime.so.1, which the release tarball ships as a link.
                        file(COPY_FILE "${EXTRACTED_ONNX_PATH}/lib/libonnxruntime.so" "${EXTRACTED_ONNX_PATH}/lib/libonnxruntime.so.1")
                    endif()
                endif()

                # Update the ONNX_ROOT_PATH to point to our downloaded version, force ensures we update it
                set(ONNX_ROOT_PATH "${EXTRACTED_ONNX_PATH}" CACHE PATH "Path to the downloaded ONNX Runtime" FORCE)
                message(STATUS "Using downloaded ONNX Runtime at: ${ONNX_ROOT_PATH}")
            else()
                message(STATUS "Using user-provided ONNX Runtime at: ${ONNX_ROOT_PATH}")
            endif()

            # configure and find headers from the onnxruntime
            find_path(ONNX_INCLUDE_DIRS
                NAMES onnxruntime_cxx_api.h
                HINTS "${ONNX_ROOT_PATH}/include"
                REQUIRED
            )

            find_library(ONNX_RUNTIME_LIB
                NAMES onnxruntime
                HINTS "${ONNX_ROOT_PATH}/lib"
                REQUIRED
            )

            if(ONNX_INCLUDE_DIRS AND ONNX_RUNTIME_LIB)
                # only link if it was found, otherwise we error out
                message(STATUS "Found ONNX Include Dirs: ${ONNX_INCLUDE_DIRS}")
                message(STATUS "Found ONNX Library: ${ONNX_RUNTIME_LIB}")
                target_include_directories(SerialProgramsLib PUBLIC "${ONNX_INCLUDE_DIRS}")
                target_link_libraries(SerialProgramsLib PUBLIC "${ONNX_RUNTIME_LIB}")
            else()
                message(FATAL_ERROR "Could not find ONNX Runtime headers or library.")
            endif()
        endif () # end searching or downloading onnx runtime

        # Systemd DBus Library
	# Used for different programs on the same computer to communicate with each other.
        # The bundled archive is prebuilt native object code, so it must be picked per-arch
        # (a single .a cannot serve both x86_64 and aarch64 Linux).
        if(${CMAKE_SYSTEM_PROCESSOR} MATCHES "^(arm|arm64|aarch64)")
            set(SDBUS_CPP_LIB "${REPO_ROOT_DIR}/3rdParty/sdbus-cpp/lib/libsdbus-c++-aarch64.a")
        else()
            set(SDBUS_CPP_LIB "${REPO_ROOT_DIR}/3rdParty/sdbus-cpp/lib/libsdbus-c++-x86_64.a")
        endif()
        message(STATUS "Using bundled sdbus-c++ library: ${SDBUS_CPP_LIB}")

        target_include_directories(SerialProgramsLib PRIVATE
            ${REPO_ROOT_DIR}/3rdParty/sdbus-cpp/include
        )
        target_link_libraries(SerialProgramsLib PRIVATE
            ${SDBUS_CPP_LIB}
            systemd #sdbus-c++ relies on libsystemd, almost all distros should have this
        )

        target_include_directories(CoreLib PRIVATE
            ${REPO_ROOT_DIR}/3rdParty/sdbus-cpp/include
        )
        target_link_libraries(CoreLib PRIVATE
            ${SDBUS_CPP_LIB}
            systemd #sdbus-c++ relies on libsystemd, almost all distros should have this
        )
    endif() # end Linux

    # Find OpenCV
    pkg_search_module(OpenCV REQUIRED opencv4 opencv5 opencv)
    target_include_directories(SerialProgramsLib SYSTEM PRIVATE ${OpenCV_INCLUDE_DIRS}) # "SYSTEM" to suppress warnings
    target_link_directories(SerialProgramsLib PUBLIC ${OpenCV_LIBRARY_DIRS})
    target_link_libraries(SerialProgramsLib PUBLIC ${OpenCV_LINK_LIBRARIES})

    #  ffmpeg for the in-memory stream history ring (requires ffmpeg >= 5.1 -
    #  the API-generation check and the include dir are applied in the shared
    #  block after the WIN32/else() split, via FFMPEG_INC_DIRS).
    #  Ubuntu:  sudo apt install libavcodec-dev libavformat-dev libavutil-dev
    #           libswscale-dev libswresample-dev
    #  macOS:   brew install ffmpeg
    #  The pkg-config module names are not consistent across platforms:
    #  Homebrew ships avcodec.pc, avformat.pc, ... while Debian/Ubuntu ship
    #  libavcodec.pc, libavformat.pc, ... - so try both namings.
    pkg_check_modules(FFMPEG_SHORT_NAMES avcodec avformat avutil swscale swresample)
    pkg_check_modules(FFMPEG_LIB_NAMES libavcodec libavformat libavutil libswscale libswresample)
    if (FFMPEG_SHORT_NAMES_FOUND)
        set(FFMPEG_PC FFMPEG_SHORT_NAMES)
        set(FFMPEG_AVCODEC_MODULE avcodec)
    elseif (FFMPEG_LIB_NAMES_FOUND)
        set(FFMPEG_PC FFMPEG_LIB_NAMES)
        set(FFMPEG_AVCODEC_MODULE libavcodec)
    else ()
        message(FATAL_ERROR
            "No ffmpeg development packages were found via pkg-config "
            "(neither 'avcodec avformat avutil swscale swresample' nor 'libavcodec libavformat libavutil libswscale libswresample'). "
            "Ubuntu: sudo apt install libavcodec-dev libavformat-dev libavutil-dev libswscale-dev libswresample-dev. "
            "macOS: brew install ffmpeg.")
    endif()
    #  With several modules, pkg_check_modules() sets a version per module
    #  (<prefix>_<module>_VERSION) and leaves <prefix>_VERSION empty.
    message(STATUS "PA stream-history ring: ffmpeg found via pkg-config module set '${FFMPEG_PC}' (libavcodec ${${FFMPEG_PC}_${FFMPEG_AVCODEC_MODULE}_VERSION}).")
    set(FFMPEG_INC_DIRS ${${FFMPEG_PC}_INCLUDE_DIRS})
    target_link_directories(SerialProgramsLib PUBLIC ${${FFMPEG_PC}_LIBRARY_DIRS})
    target_link_libraries(SerialProgramsLib PRIVATE ${${FFMPEG_PC}_LIBRARIES})

    #  The official Qt builds bundle their own ffmpeg in Qt's lib folder (Qt
    #  Multimedia's ffmpeg backend). If it has the same libavcodec major
    #  version as the ffmpeg linked here, it has the same library name, so
    #  only one of the two is loaded on Linux and both sides use it, and on
    #  macOS the two collide when copied into an app bundle. Either way one
    #  side may be missing functions or encoders it needs. A Qt that uses the
    #  system ffmpeg (distro or Homebrew Qt) is the same copy: no warning.
    string(REGEX MATCH "^[0-9]+" FFMPEG_AVCODEC_MAJOR "${${FFMPEG_PC}_${FFMPEG_AVCODEC_MODULE}_VERSION}")
    if (APPLE)
        set(FFMPEG_QT_AVCODEC "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_LIBS}/libavcodec.${FFMPEG_AVCODEC_MAJOR}.dylib")
    else()
        set(FFMPEG_QT_AVCODEC "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_LIBS}/libavcodec.so.${FFMPEG_AVCODEC_MAJOR}")
    endif()
    set(FFMPEG_OUR_AVCODEC "")
    foreach (FFMPEG_LIB IN LISTS ${FFMPEG_PC}_LINK_LIBRARIES)
        if (FFMPEG_LIB MATCHES "/libavcodec\\.")
            set(FFMPEG_OUR_AVCODEC "${FFMPEG_LIB}")
        endif()
    endforeach()
    if (FFMPEG_AVCODEC_MAJOR AND EXISTS "${FFMPEG_QT_AVCODEC}")
        get_filename_component(FFMPEG_QT_AVCODEC_DIR "${FFMPEG_QT_AVCODEC}" DIRECTORY)
        get_filename_component(FFMPEG_QT_AVCODEC_DIR "${FFMPEG_QT_AVCODEC_DIR}" REALPATH)
        get_filename_component(FFMPEG_OUR_AVCODEC_DIR "${FFMPEG_OUR_AVCODEC}" DIRECTORY)
        get_filename_component(FFMPEG_OUR_AVCODEC_DIR "${FFMPEG_OUR_AVCODEC_DIR}" REALPATH)
        if (NOT FFMPEG_QT_AVCODEC_DIR STREQUAL FFMPEG_OUR_AVCODEC_DIR)
            message(WARNING
                "The ffmpeg found via pkg-config (libavcodec ${FFMPEG_AVCODEC_MAJOR}, "
                "${FFMPEG_OUR_AVCODEC}) has the same major version as the ffmpeg "
                "bundled with Qt (${FFMPEG_QT_AVCODEC}). Only one copy can be used, "
                "so Qt Multimedia or the stream history may be missing functions or "
                "encoders. Use an ffmpeg with a different libavcodec major version, "
                "or a Qt that uses the system ffmpeg.")
        endif()
    endif()

    #we hope to use our own Tesseract build in future so we can rid that dependency
    #but right now to run on Linux and Mac we need to use external Tesseract library
    pkg_search_module(TESSERACT tesseract)
    pkg_search_module(LEPTONICA lept)
    if (TESSERACT_FOUND AND LEPTONICA_FOUND)
        target_compile_definitions(SerialProgramsLib PRIVATE PA_TESSERACT UNIX_LINK_TESSERACT)
        target_include_directories(SerialProgramsLib SYSTEM PRIVATE ${TESSERACT_INCLUDE_DIRS})
        target_include_directories(SerialProgramsLib SYSTEM PRIVATE ${LEPTONICA_INCLUDE_DIRS})
        target_link_directories(SerialProgramsLib PUBLIC ${TESSERACT_LIBRARY_DIRS})
        target_link_directories(SerialProgramsLib PUBLIC ${LEPTONICA_LIBRARY_DIRS})
        target_link_libraries(SerialProgramsLib PUBLIC ${TESSERACT_LINK_LIBRARIES})
        target_link_libraries(SerialProgramsLib PUBLIC ${LEPTONICA_LINK_LIBRARIES})
    endif()

    pkg_search_module(DPP dpp=10.1.7)
    if (DPP_FOUND) # enable dpp integration
        message(STATUS "Compiling with DPP integration enabled")
        target_compile_definitions(SerialProgramsLib PUBLIC PA_DPP)
        ## to build against headers within this repo and properly set flags ##
        ## don't enable the following line ##
        # target_include_directories(SerialProgramsLib PRIVATE ${DPP_INCLUDE_DIRS})
        target_link_directories(SerialProgramsLib PUBLIC ${DPP_LIBRARY_DIRS})
        target_link_libraries(SerialProgramsLib PUBLIC ${DPP_LIBRARIES})
    else()
        message(NOTICE "Compiling with DPP integration disabled")
    endif()

    # Discord's Social SDK does not offer a Linux ARM64 build as of 2026 Sep 5, so we set
    # CMake option PA_SOCIAL_SDK_DEFAULT to off on ARM64 Linux and on for all other platforms.
    # For future development, you can still force on/off explicitly on any platform via
    # -DPA_SOCIAL_SDK=ON/OFF.
    if (NOT APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm|arm64|aarch64)")
        set(PA_SOCIAL_SDK_DEFAULT OFF)
    else()
        set(PA_SOCIAL_SDK_DEFAULT ON)
    endif()
    option(PA_SOCIAL_SDK "Enable Discord social SDK integration" ${PA_SOCIAL_SDK_DEFAULT})
    if (PA_SOCIAL_SDK)
        if (APPLE)
            set(DISCORD_ZIP "${REPO_ROOT_DIR}/3rdPartyBinaries/discord_social_sdk_mac.zip")
            set(DISCORD_DIR "${REPO_ROOT_DIR}/3rdPartyBinaries/discord_social_sdk_mac")
            set(DISCORD_LIB_RELEASE "${REPO_ROOT_DIR}/3rdPartyBinaries/discord_social_sdk_mac/lib/release/libdiscord_partner_sdk.dylib")
        else()
            set(DISCORD_ZIP "${REPO_ROOT_DIR}/3rdPartyBinaries/discord_social_sdk_linux.zip")
            set(DISCORD_DIR "${REPO_ROOT_DIR}/3rdPartyBinaries/discord_social_sdk_linux")
            set(DISCORD_LIB_RELEASE "${REPO_ROOT_DIR}/3rdPartyBinaries/discord_social_sdk_linux/lib/release/libdiscord_partner_sdk.so")
        endif()

        extract_discord_sdk("${DISCORD_ZIP}" "${DISCORD_DIR}")

        target_compile_definitions(SerialProgramsLib PUBLIC PA_SOCIAL_SDK)
        target_include_directories(SerialProgramsLib SYSTEM PRIVATE ../3rdParty/discord_social_sdk/)
        target_link_libraries(SerialProgramsLib PRIVATE ${DISCORD_LIB_RELEASE})
    else()
        message(NOTICE "Compiling with Discord social SDK integration disabled")
    endif()

    if(APPLE)
        target_compile_options(SerialProgramsLib PRIVATE -Wall -Wextra -Wpedantic -Werror -Wshorten-64-to-32)
        # on macOS, need these frameworks to query OS APIs: IOKit to control display sleep and system
        # sleep behavior, CoreAudio to read the formats audio devices natively run in
        target_link_libraries(SerialProgramsLib PRIVATE "-framework IOKit -framework CoreFoundation -framework CoreAudio")
    else() # Linux
        # Assume GCC
        target_compile_options(SerialProgramsLib PRIVATE -Wall -Wextra -Wpedantic -Werror -fno-strict-aliasing)
    endif()

    if(${CMAKE_SYSTEM_PROCESSOR} MATCHES "^(arm|arm64|aarch64)")
        # Arm CPU (arm64 on macOS, aarch64 on Linux)
        #   Run-time ISA dispatching
        target_compile_definitions(SerialProgramsLib PRIVATE PA_AutoDispatch_arm64_13_NEON)
        target_compile_definitions(SerialProgramsLib PRIVATE PA_AutoDispatch_arm64_18_DotProd)
        if(NOT APPLE)
            # macOS compilers turn UDOT on for every file, since every Apple Silicon CPU has
            # it. Linux compilers don't, and ARMv8.0 CPUs (e.g. Raspberry Pi 4) lack it. So
            # Linux builds turn UDOT on only for the DotProd files.
            set(ARCH_FLAGS_arm64_18_DotProd -march=armv8-a+dotprod)
        endif()
    else()
        # Intel CPU
        target_compile_options(SerialProgramsLib PRIVATE -march=nehalem)
        set(ARCH_FLAGS_09_Nehalem       -march=nehalem)
        set(ARCH_FLAGS_13_Haswell       -march=haswell)
        set(ARCH_FLAGS_17_Skylake       -march=skylake-avx512)
        set(ARCH_FLAGS_19_IceLake       -march=icelake-client)

        #   Run-time ISA dispatching
        target_compile_definitions(SerialProgramsLib PRIVATE PA_AutoDispatch_x64_08_Nehalem)
        target_compile_definitions(SerialProgramsLib PRIVATE PA_AutoDispatch_x64_13_Haswell)
        target_compile_definitions(SerialProgramsLib PRIVATE PA_AutoDispatch_x64_17_Skylake)
        target_compile_definitions(SerialProgramsLib PRIVATE PA_AutoDispatch_x64_19_IceLake)

    endif()
endif()



# Enable the ffmpeg-based stream history tracker (StreamHistoryTracker_Ring).
target_include_directories(SerialProgramsLib SYSTEM PRIVATE ${FFMPEG_INC_DIRS})
pa_check_ffmpeg_51_api(${FFMPEG_INC_DIRS})


#   Run-time CPU dispatching.

if (ARCH_FLAGS_09_Nehalem)
SET_SOURCE_FILES_PROPERTIES(
    Source/Kernels/AudioChannelInterleave/Kernels_AudioChannelInterleave_x64_SSE.cpp
    Source/Kernels/AudioChannelMixer/Kernels_AudioChannelMixer_x64_SSE.cpp
    Source/Kernels/AudioResampler/Kernels_AudioResampler_BlockKernel_x64_SSE2.cpp
    Source/Kernels/AudioStreamConversion/AudioStreamConversion_Core_x86_SSE41.cpp
    Source/Kernels/AudioStreamConverter/Kernels_AudioStreamConverter_Kernels_x64_SSE41.cpp
    Source/Kernels/AbsFFT/Kernels_AbsFFT_Core_x86_SSE41.cpp
    Source/Kernels/ImageFilters/RGB32_Brightness/Kernels_ImageFilter_RGB32_Brightness_x64_SSE42.cpp
    Source/Kernels/ImageFilters/RGB32_Range/Kernels_ImageFilter_RGB32_Range_x64_SSE42.cpp
    Source/Kernels/ImageFilters/RGB32_EuclideanDistance/Kernels_ImageFilter_RGB32_Euclidean_x64_SSE42.cpp
    Source/Kernels/YUVConversion/Kernels_YUVConversion_x64_SSE41.cpp
    Source/Kernels/ImageScaleBrightness/Kernels_ImageScaleBrightness_x64_SSE41.cpp
    Source/Kernels/ImageStats/Kernels_ImagePixelSumSqr_x64_SSE41.cpp
    Source/Kernels/ImageStats/Kernels_ImagePixelSumSqrDev_x64_SSE41.cpp
    Source/Kernels/ScaleInvariantMatrixMatch/Kernels_ScaleInvariantMatrixMatch_Core_x86_SSE.cpp
    Source/Kernels/SpikeConvolution/Kernels_SpikeConvolution_Core_x86_SSE41.cpp
    Source/Kernels/BinaryMatrix/Kernels_BinaryMatrix_Core_64x8_x64_SSE42.cpp
    Source/Kernels/BinaryImageFilters/Kernels_BinaryImage_BasicFilters_Core_64x8_x64_SSE42.cpp
    Source/Kernels/Waterfill/Kernels_Waterfill_Core_64x8_x64_SSE42.cpp
    PROPERTIES COMPILE_FLAGS ${ARCH_FLAGS_09_Nehalem}
)
endif()
if (ARCH_FLAGS_13_Haswell)
SET_SOURCE_FILES_PROPERTIES(
    Source/Kernels/AbsFFT/Kernels_AbsFFT_Core_x86_AVX2.cpp
    Source/Kernels/AudioChannelInterleave/Kernels_AudioChannelInterleave_x64_AVX2.cpp
    Source/Kernels/AudioChannelMixer/Kernels_AudioChannelMixer_x64_FMA3.cpp
    Source/Kernels/AudioResampler/Kernels_AudioResampler_BlockKernel_x64_FMA3.cpp
    Source/Kernels/AudioStreamConverter/Kernels_AudioStreamConverter_Kernels_x64_AVX2.cpp
    Source/Kernels/ImageFilters/RGB32_Brightness/Kernels_ImageFilter_RGB32_Brightness_x64_AVX2.cpp
    Source/Kernels/ImageFilters/RGB32_Range/Kernels_ImageFilter_RGB32_Range_x64_AVX2.cpp
    Source/Kernels/ImageFilters/RGB32_EuclideanDistance/Kernels_ImageFilter_RGB32_Euclidean_x64_AVX2.cpp
    Source/Kernels/YUVConversion/Kernels_YUVConversion_x64_AVX2.cpp
    Source/Kernels/ImageScaleBrightness/Kernels_ImageScaleBrightness_x64_AVX2.cpp
    Source/Kernels/ImageStats/Kernels_ImagePixelSumSqr_x64_AVX2.cpp
    Source/Kernels/ImageStats/Kernels_ImagePixelSumSqrDev_x64_AVX2.cpp
    Source/Kernels/ScaleInvariantMatrixMatch/Kernels_ScaleInvariantMatrixMatch_Core_x86_AVX2.cpp
    Source/Kernels/SpikeConvolution/Kernels_SpikeConvolution_Core_x86_AVX2.cpp
    Source/Kernels/BinaryMatrix/Kernels_BinaryMatrix_Core_64x16_x64_AVX2.cpp
    Source/Kernels/BinaryImageFilters/Kernels_BinaryImage_BasicFilters_Core_64x16_x64_AVX2.cpp
    Source/Kernels/Waterfill/Kernels_Waterfill_Core_64x16_x64_AVX2.cpp
    PROPERTIES COMPILE_FLAGS ${ARCH_FLAGS_13_Haswell}
)
endif()
if (ARCH_FLAGS_17_Skylake)
SET_SOURCE_FILES_PROPERTIES(
    Source/Kernels/AbsFFT/Kernels_AbsFFT_Core_x86_AVX512.cpp
    Source/Kernels/AudioChannelInterleave/Kernels_AudioChannelInterleave_x64_AVX512.cpp
    Source/Kernels/AudioChannelMixer/Kernels_AudioChannelMixer_x64_AVX512.cpp
    Source/Kernels/AudioResampler/Kernels_AudioResampler_BlockKernel_x64_AVX512.cpp
    Source/Kernels/AudioStreamConverter/Kernels_AudioStreamConverter_Kernels_x64_AVX512.cpp
    Source/Kernels/ImageFilters/RGB32_Range/Kernels_ImageFilter_RGB32_Range_x64_AVX512.cpp
    Source/Kernels/ImageFilters/RGB32_EuclideanDistance/Kernels_ImageFilter_RGB32_Euclidean_x64_AVX512.cpp
    Source/Kernels/ImageScaleBrightness/Kernels_ImageScaleBrightness_x64_AVX512.cpp
    Source/Kernels/ImageStats/Kernels_ImagePixelSumSqr_x64_AVX512.cpp
    Source/Kernels/ImageStats/Kernels_ImagePixelSumSqrDev_x64_AVX512.cpp
    Source/Kernels/ScaleInvariantMatrixMatch/Kernels_ScaleInvariantMatrixMatch_Core_x86_AVX512.cpp
    Source/Kernels/SpikeConvolution/Kernels_SpikeConvolution_Core_x86_AVX512.cpp
    Source/Kernels/BinaryMatrix/Kernels_BinaryMatrix_Core_64x32_x64_AVX512.cpp
    Source/Kernels/BinaryMatrix/Kernels_BinaryMatrix_Core_64x64_x64_AVX512.cpp
    Source/Kernels/BinaryImageFilters/Kernels_BinaryImage_BasicFilters_Core_64x32_x64_AVX512.cpp
    Source/Kernels/BinaryImageFilters/Kernels_BinaryImage_BasicFilters_Core_64x64_x64_AVX512.cpp
    Source/Kernels/Waterfill/Kernels_Waterfill_Core_64x32_x64_AVX512.cpp
    Source/Kernels/Waterfill/Kernels_Waterfill_Core_64x64_x64_AVX512.cpp
    PROPERTIES COMPILE_FLAGS ${ARCH_FLAGS_17_Skylake}
)
endif()
if (ARCH_FLAGS_19_IceLake)
SET_SOURCE_FILES_PROPERTIES(
    Source/Kernels/ImageFilters/RGB32_Brightness/Kernels_ImageFilter_RGB32_Brightness_x64_AVX512-VNNI.cpp
    Source/Kernels/YUVConversion/Kernels_YUVConversion_x64_AVX512-VBMI.cpp
    Source/Kernels/Waterfill/Kernels_Waterfill_Core_64x32_x64_AVX512-GF.cpp
    Source/Kernels/Waterfill/Kernels_Waterfill_Core_64x64_x64_AVX512-GF.cpp
    PROPERTIES COMPILE_FLAGS ${ARCH_FLAGS_19_IceLake}
)
endif()
if (ARCH_FLAGS_arm64_18_DotProd)
SET_SOURCE_FILES_PROPERTIES(
    Source/Kernels/BinaryImageFilters/Kernels_BinaryImage_BasicFilters_Core_64x8_arm64_NEON_DotProd.cpp
    Source/Kernels/ImageFilters/RGB32_EuclideanDistance/Kernels_ImageFilter_RGB32_Euclidean_ARM64_NEON_DotProd.cpp
    Source/Kernels/ImageStats/Kernels_ImagePixelSumSqr_arm64_NEON_DotProd.cpp
    Source/Kernels/ImageStats/Kernels_ImagePixelSumSqrDev_arm64_NEON_DotProd.cpp
    Source/Kernels/Waterfill/Kernels_Waterfill_Core_64x8_arm64_NEON_DotProd.cpp
    PROPERTIES COMPILE_FLAGS ${ARCH_FLAGS_arm64_18_DotProd}
)
endif()

if (WIN32)
    set(OPENCV_DEBUG_ZIP "${REPO_ROOT_DIR}/3rdPartyBinaries/opencv_world4120d.zip")
    set(OPENCV_DEBUG_DLL "${REPO_ROOT_DIR}/3rdPartyBinaries/opencv_world4120d.dll")
    set(OPENCV_RELEASE_ZIP "${REPO_ROOT_DIR}/3rdPartyBinaries/opencv_world4120.zip")
    set(OPENCV_RELEASE_DLL "${REPO_ROOT_DIR}/3rdPartyBinaries/opencv_world4120.dll")

    set(DISCORD_ZIP "${REPO_ROOT_DIR}/3rdPartyBinaries/discord_social_sdk_win.zip")
    set(DISCORD_DIR "${REPO_ROOT_DIR}/3rdPartyBinaries/discord_social_sdk_win")
    set(DISCORD_DLL_DEBUG "${REPO_ROOT_DIR}/3rdPartyBinaries/discord_social_sdk_win/bin/debug/discord_partner_sdk.dll")
    set(DISCORD_DLL_RELEASE "${REPO_ROOT_DIR}/3rdPartyBinaries/discord_social_sdk_win/bin/release/discord_partner_sdk.dll")

    set(DPP_DEBUG_DLL "${REPO_ROOT_DIR}/3rdPartyBinaries/dpp_debug/dpp.dll")
    set(DPP_RELEASE_DLL "${REPO_ROOT_DIR}/3rdPartyBinaries/dpp_release/dpp.dll")

    set(FFMPEG_ZIP "${REPO_ROOT_DIR}/3rdPartyBinaries/ffmpeg/ffmpeg-n9.1-7-gb19b76de55-win64-lgpl-shared-9.1-dll-subset.zip")
    #  Unpack into a folder named after the zip, so a new zip unpacks fresh
    #  instead of being skipped because an older build's DLLs are present.
    #  NAME_WLE, not NAME_WE: NAME_WE cuts at the first dot ("ffmpeg-n9").
    get_filename_component(FFMPEG_ZIP_STEM "${FFMPEG_ZIP}" NAME_WLE)
    set(FFMPEG_DLL_DIR "${REPO_ROOT_DIR}/3rdPartyBinaries/ffmpeg/${FFMPEG_ZIP_STEM}")

    # Copy QML library dependencies.
    get_target_property(_qt_widgets_location Qt6::Widgets LOCATION)
    get_filename_component(_qt_bin_dir "${_qt_widgets_location}" DIRECTORY)
    set(_qt_qml_source_dir "${_qt_bin_dir}/../qml/QtMultimedia")
    set(_local_qml_dest_dir "${WIN_DEPLOY_DIR}/qml/QtMultimedia")
    add_custom_command(
        TARGET SerialPrograms POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E echo "[Deploy-Local] Auto-copying QML Multimedia modules from ${_qt_qml_source_dir}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${_local_qml_dest_dir}"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${_qt_qml_source_dir}" "${_local_qml_dest_dir}"
        COMMENT "Syncing local dev environment QML bindings..."
    )

    if(QT_DEPLOY_FILES)
        # Run windeployqt if Qt DLLs are missing
        if(WINDEPLOYQT_EXECUTABLE AND NOT EXISTS "${WIN_DEPLOY_DIR}/Qt6Core.dll")
            add_custom_command(
                TARGET SerialPrograms POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E echo "[Deploy] Running windeployqt"
                COMMAND "${WINDEPLOYQT_EXECUTABLE}"
                    --dir "${WIN_DEPLOY_DIR}"
                    $<IF:$<CONFIG:Debug>,--debug,--release>
                    $<TARGET_FILE:SerialPrograms>
            )
            add_custom_target(run_windeployqt DEPENDS $<TARGET_FILE:SerialPrograms> COMMENT "Running windeployqt")
        else()
            add_custom_target(run_windeployqt COMMENT "Skipping windeployqt (not found)")
        endif()
    else()
        add_custom_target(run_windeployqt COMMENT "Skipping windeployqt (CI environment)")

    endif()

    # Copy Discord SDK DLL
    add_custom_command(
        TARGET SerialPrograms POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E echo "[Deploy] Copying Discord SDK DLL"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<IF:$<CONFIG:Debug>,${DISCORD_DLL_DEBUG},${DISCORD_DLL_RELEASE}>"
            "${WIN_DEPLOY_DIR}/discord_partner_sdk.dll"
    )

    # Move built .exe and .pdb to deploy folder, print if pdb is missing
    add_custom_command(
        TARGET SerialPrograms POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E echo "[Deploy] Moving built exe and pdb"
        COMMAND ${CMAKE_COMMAND} -E rename $<TARGET_FILE:SerialPrograms> "${WIN_DEPLOY_DIR}/$<TARGET_FILE_NAME:SerialPrograms>"
        COMMAND cmd /c "if exist \"$<TARGET_PDB_FILE:SerialPrograms>\" ( \"${CMAKE_COMMAND}\" -E rename \"$<TARGET_PDB_FILE:SerialPrograms>\" \"${WIN_DEPLOY_DIR}/$<TARGET_PDB_FILE_NAME:SerialPrograms>\" ) else ( echo [Deploy] PDB file missing: $<TARGET_PDB_FILE:SerialPrograms> )"
    )

    extract_discord_sdk("${DISCORD_ZIP}" "${DISCORD_DIR}")

    # Copy dpp dll
    add_custom_command(
        TARGET SerialPrograms POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E echo "[Deploy] Copying dpp DLL"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<IF:$<CONFIG:Debug>,${DPP_DEBUG_DLL},${DPP_RELEASE_DLL}>"
            "${WIN_DEPLOY_DIR}/dpp.dll"
    )

    # Extract OpenCV debug DLL if missing
    if (NOT EXISTS "${OPENCV_DEBUG_DLL}")
        message(STATUS "OpenCV debug DLL not found, extracting from zip...")
        execute_process(
            COMMAND ${CMAKE_COMMAND} -E tar xf "${OPENCV_DEBUG_ZIP}"
            WORKING_DIRECTORY "${REPO_ROOT_DIR}/3rdPartyBinaries"
        )
    endif()

    # Extract OpenCV release DLL if missing
    if (NOT EXISTS "${OPENCV_RELEASE_DLL}")
        message(STATUS "OpenCV release DLL not found, extracting from zip...")
        execute_process(
            COMMAND ${CMAKE_COMMAND} -E tar xf "${OPENCV_RELEASE_ZIP}"
            WORKING_DIRECTORY "${REPO_ROOT_DIR}/3rdPartyBinaries"
        )
    endif()

    # Extract the ffmpeg shared DLLs if missing (only the .dll files start
    # zipped; the .lib files are checked in unzipped). FFMPEG_DLL_DIR is
    # specific to FFMPEG_ZIP, so updating the zip triggers a fresh extraction.
    file(GLOB FFMPEG_DLLS_EXTRACTED "${FFMPEG_DLL_DIR}/*.dll")
    if (NOT FFMPEG_DLLS_EXTRACTED)
        message(STATUS "ffmpeg shared DLLs not found, extracting from ${FFMPEG_ZIP}...")
        file(MAKE_DIRECTORY "${FFMPEG_DLL_DIR}")
        execute_process(
            COMMAND ${CMAKE_COMMAND} -E tar xf "${FFMPEG_ZIP}"
            WORKING_DIRECTORY "${FFMPEG_DLL_DIR}"
        )
    endif()

    # Copy the ffmpeg shared DLLs to WIN_DEPLOY_DIR if missing/different
    # The top-level THIRD_PARTY_DLLS glob doesn't see the dlls within this subfolder,
    # so we need to do this separately.
    file(GLOB FFMPEG_DLLS "${FFMPEG_DLL_DIR}/*.dll")
    foreach(DLL IN LISTS FFMPEG_DLLS)
        get_filename_component(DLL_NAME "${DLL}" NAME)
        #  Qt bundles its own ffmpeg (Qt Multimedia's ffmpeg backend). A DLL
        #  of the same name (same major version) would overwrite ours or Qt's
        #  in WIN_DEPLOY_DIR, leaving one side on the other's build.
        if (EXISTS "${_qt_bin_dir}/${DLL_NAME}")
            message(FATAL_ERROR
                "${DLL_NAME} from ${FFMPEG_ZIP} has the same name as the ffmpeg DLL "
                "bundled with Qt (${_qt_bin_dir}/${DLL_NAME}): both would be deployed "
                "to the same folder. Use an ffmpeg build with a different major "
                "version than Qt's (see 3rdParty/ffmpeg/README.txt).")
        endif()
        add_custom_command(
            TARGET SerialPrograms POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${DLL}" "${WIN_DEPLOY_DIR}/${DLL_NAME}"
        )
    endforeach()

    # Ship ffmpeg's license (LGPL) next to its DLLs.
    add_custom_command(
        TARGET SerialPrograms POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${REPO_ROOT_DIR}/3rdParty/ffmpeg/LICENSE.txt"
            "${WIN_DEPLOY_DIR}/ffmpeg-LICENSE.txt"
    )

    # Copy 3rd party DLLs if missing/different
    file(GLOB THIRD_PARTY_DLLS "${REPO_ROOT_DIR}/3rdPartyBinaries/*.dll")
    if (NOT PA_SDL)
        list(REMOVE_ITEM THIRD_PARTY_DLLS "${REPO_ROOT_DIR}/3rdPartyBinaries/SDL3.dll")
    endif()
    foreach(DLL IN LISTS THIRD_PARTY_DLLS)
        get_filename_component(DLL_NAME "${DLL}" NAME)
        add_custom_command(
            TARGET SerialPrograms POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${DLL}" "${WIN_DEPLOY_DIR}/${DLL_NAME}"
        )
    endforeach()

    # Final target that depends on all deployment steps
    add_custom_target(DeployRuntime ALL
        DEPENDS SerialPrograms clone_packages run_windeployqt
        COMMENT "Deploying runtime (Qt, packages, DLLs) to ${WIN_DEPLOY_DIR}"
        VERBATIM
    )
endif() # end WIN32

if (WIN32 OR DPP_FOUND)
    # Deploy the CA bundle beside the executable for DPP certificate verification.
    if (WIN32)
        set(DPP_CERT_DIR "${WIN_DEPLOY_DIR}")
    else()
        set(DPP_CERT_DIR "$<TARGET_FILE_DIR:SerialPrograms>")
    endif()
    add_custom_command(
        TARGET SerialPrograms POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${REPO_ROOT_DIR}/3rdPartyBinaries/dpp-cacert.pem"
            "${DPP_CERT_DIR}/dpp-cacert.pem"
        VERBATIM
    )
endif()

set_target_properties(SerialPrograms PROPERTIES QT_QML_IMPORT_DEPENDENCIES "QtMultimedia")

if (QT_MAJOR GREATER_EQUAL 6)
    qt_finalize_target(SerialPrograms)
endif()


if(COMMAND_LINE_EXE)
    # Add command-line executable (GUI-free) from subdirectory
    include(Source/CommandLine/CommandLineExecutable.cmake)
endif()

if(PA_PYTHON_BINDINGS)
    # Python bindings (GUI-free) from subdirectory
    include(Source/PythonBindings/PythonBindings.cmake)
endif()
