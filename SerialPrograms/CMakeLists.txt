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

# SDL is enabled by default. Disable it with -DPA_SDL=OFF on the CMake command line.
option(PA_SDL "Enable SDL library" ON)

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

# Resolve the preferred Qt installation from CMakePresets.json before calling
# find_package(). PREFERRED_QT_DIR is the installation root, and
# PREFERRED_QT_VER is the version directory beneath it.
if(WIN32 AND PREFERRED_QT_DIR AND PREFERRED_QT_VER)
    set(QT_INSTALL_DIR "${PREFERRED_QT_DIR}/${PREFERRED_QT_VER}/msvc2022_64")
    set(QT_CMAKE_DIR "${QT_INSTALL_DIR}/lib/cmake/Qt${QT_MAJOR}")

    if(NOT EXISTS "${QT_CMAKE_DIR}/Qt${QT_MAJOR}Config.cmake")
        message(FATAL_ERROR
            "Could not find Qt${QT_MAJOR}Config.cmake in: ${QT_CMAKE_DIR}\n"
            "Check PREFERRED_QT_DIR and PREFERRED_QT_VER in CMakePresets.json."
        )
    endif()

    message(STATUS "Using preferred Qt installation: ${QT_INSTALL_DIR}")

    # A previous configure of this build directory may have cached the locations
    # of Qt package files from a different Qt installation (e.g. after changing
    # PREFERRED_QT_VER in CMakePresets.json). Qt6's umbrella config accepts any
    # compatible version for its component packages, so stale cached component
    # directories would silently mix Qt versions. Drop them so every Qt package
    # resolves within the selected installation.
    get_cmake_property(_qt_cached_variables CACHE_VARIABLES)
    foreach(_qt_cached_variable ${_qt_cached_variables})
        if(_qt_cached_variable MATCHES "^Qt${QT_MAJOR}[A-Za-z]*_DIR$")
            unset(${_qt_cached_variable} CACHE)
        endif()
    endforeach()

    set(Qt${QT_MAJOR}_DIR "${QT_CMAKE_DIR}")
    # Also prefer this installation over other Qt installs on CMAKE_PREFIX_PATH
    # and the system registry for all Qt component packages.
    list(PREPEND CMAKE_PREFIX_PATH "${QT_INSTALL_DIR}/lib/cmake")
endif()

# Find Qt components. This must happen after Qt${QT_MAJOR}_DIR is set.
if(WIN32 AND PREFERRED_QT_DIR AND PREFERRED_QT_VER)
    find_package(Qt${QT_MAJOR} ${PREFERRED_QT_VER} REQUIRED COMPONENTS
        Widgets
        SerialPort
        Multimedia
        MultimediaWidgets
        OpenGLWidgets
        Qml
        Quick
        QuickWidgets
        GuiPrivate
        Svg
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
        GuiPrivate
        Svg
    )
endif()

# Find windeployqt.exe only when deploying. Qt discovery above is independent
# of deployment, so CI and non-deployment builds use the same preferred Qt.
if(WIN32 AND QT_DEPLOY_FILES)
    if(QT_INSTALL_DIR)
        set(QT_WINDEPLOYQ_HINT_DIR "${QT_INSTALL_DIR}/bin")
    else()
        # No preferred Qt from CMakePresets.json: derive the bin dir from the Qt install that find_package() picked
        get_target_property(qt_core_location Qt${QT_MAJOR}::Core LOCATION)
        get_filename_component(qt_core_bin_dir "${qt_core_location}" DIRECTORY)
        set(QT_WINDEPLOYQ_HINT_DIR "${qt_core_bin_dir}")
    endif()
    find_program(WINDEPLOYQT_EXECUTABLE windeployqt
        HINTS "${QT_WINDEPLOYQ_HINT_DIR}"
        PATH_SUFFIXES ../bin bin
        REQUIRED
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


# Azure passes -DVERSION_MAJOR/VERSION_MINOR/VERSION_PATCH via cmake_version_params;
# local and GitHub CI builds don't. Default them so the macOS bundle version
# (CFBundleVersion) is always a valid "major.minor.patch" string.
foreach(_version_var VERSION_MAJOR VERSION_MINOR VERSION_PATCH)
    if (NOT DEFINED ${_version_var})
        set(${_version_var} 0)
    endif()
endforeach()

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
        MACOSX_BUNDLE_BUNDLE_VERSION "${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH}"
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
        Qt${QT_MAJOR}::GuiPrivate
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

# Configurable tag for the Packages repo (CMakePresets.json or -DPACKAGES_TAG=...)
if (NOT DEFINED PACKAGES_TAG)
    set(PACKAGES_TAG "master")
endif()

# Clone Packages repo if not already present.
# Clone the default branch first, then checkout the requested ref: `git clone --branch`
# rejects commit SHAs, while `git checkout` accepts branch names, tags and SHAs.
# An existing Packages/ folder is reused untouched (some builds share or symlink one
# folder; see AGENTS.md), so PACKAGES_TAG only applies to fresh clones.
if (NOT EXISTS "${PACKAGES_DIR}")
    message(STATUS "Cloning Packages repo at ${PACKAGES_TAG}...")
    execute_process(
        COMMAND git clone https://github.com/PokemonAutomation/Packages "${PACKAGES_DIR}"
        WORKING_DIRECTORY "${REPO_ROOT_DIR}"
        COMMAND_ERROR_IS_FATAL ANY
    )
    execute_process(
        COMMAND git checkout ${PACKAGES_TAG}
        WORKING_DIRECTORY "${PACKAGES_DIR}"
        COMMAND_ERROR_IS_FATAL ANY
    )
    add_custom_target(clone_packages DEPENDS "${PACKAGES_DIR}")
    add_dependencies(SerialPrograms clone_packages)
else()
    message(STATUS "Packages repo already present at ${PACKAGES_DIR}; reusing it as-is (PACKAGES_TAG=${PACKAGES_TAG} only applies to fresh clones).")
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

if (WIN32)
    if (PA_SDL)
        add_library(SDL3_lib IMPORTED UNKNOWN)
        set_target_properties(SDL3_lib PROPERTIES
            IMPORTED_LOCATION ${CMAKE_CURRENT_SOURCE_DIR}/../3rdPartyBinaries/SDL3.lib
        )
        target_link_libraries(SerialProgramsLib PRIVATE SDL3_lib)
    endif()

    add_library(OpenCV_lib IMPORTED UNKNOWN)
    target_include_directories(SerialProgramsLib SYSTEM PRIVATE ../3rdParty/opencv-5.1.0/)
    set_target_properties(OpenCV_lib PROPERTIES
        IMPORTED_LOCATION_RELEASE           ${CMAKE_CURRENT_SOURCE_DIR}/../3rdPartyBinaries/opencv_world510.lib
        IMPORTED_LOCATION_DEBUG             ${CMAKE_CURRENT_SOURCE_DIR}/../3rdPartyBinaries/opencv_world510d.lib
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
        find_package(SDL3 3.2 QUIET CONFIG)
        set(CMAKE_FIND_PACKAGE_RESOLVE_SYMLINKS "${PA_SAVED_FIND_PACKAGE_RESOLVE_SYMLINKS}")
        if (NOT SDL3_FOUND)
            message(FATAL_ERROR "SDL3 3.2 or newer was not found, but PA_SDL is enabled. "
                "Install it (e.g. 'sudo apt install libsdl3-dev' on Ubuntu or 'brew install sdl3' on "
                "macOS, see SerialPrograms/BuildInstructions/CompilingForMac.md), or configure with "
                "-DPA_SDL=OFF to build without SDL support.")
        endif()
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

set_target_properties(SerialPrograms PROPERTIES
    QT_QML_IMPORT_DEPENDENCIES "QtMultimedia"
    QT_QML_ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Source/CommonFramework/VideoPipeline/Backends"
)

if (QT_MAJOR GREATER_EQUAL 6)
    qt_finalize_target(SerialPrograms)
    get_filename_component(_qt_prefix "${Qt6_DIR}/../../.." ABSOLUTE)
    set(_qt_qml_source_root "${_qt_prefix}/qml")

    if (NOT EXISTS "${_qt_qml_source_root}")
        message(FATAL_ERROR "Qt QML source directory not found: ${_qt_qml_source_root}")
    endif()

    # Where the app looks for QML modules at runtime.
    # macOS:   SerialPrograms.app/Contents/MacOS/qml
    # Windows: ${WIN_DEPLOY_DIR}/qml (next to SerialPrograms.exe)
    # Linux:   <build-dir>/qml (next to the SerialPrograms binary)
    if (APPLE)
        set(_local_qml_root_dir "${CMAKE_BINARY_DIR}/SerialPrograms.app/Contents/MacOS/qml")
    elseif(WIN32)
        set(_local_qml_root_dir "${WIN_DEPLOY_DIR}/qml")
    else()
        set(_local_qml_root_dir "${CMAKE_BINARY_DIR}/qml")
    endif()

    set(_qml_deploy_debug_variants FALSE)
    if (WIN32 AND CMAKE_BUILD_TYPE STREQUAL "Debug")
        set(_qml_deploy_debug_variants TRUE)
    endif()

    set(_qt_qml_modules_to_deploy QtQml QtQuick QtMultimedia)
    set(_qml_deploy_commands
        COMMAND ${CMAKE_COMMAND} -E remove_directory "${_local_qml_root_dir}"
    )

    foreach(_qt_qml_module IN LISTS _qt_qml_modules_to_deploy)
        if (NOT EXISTS "${_qt_qml_source_root}/${_qt_qml_module}")
            message(FATAL_ERROR "Qt QML module not found: ${_qt_qml_source_root}/${_qt_qml_module}")
        endif()

        file(GLOB _module_entries "${_qt_qml_source_root}/${_qt_qml_module}/*")
        set(_module_files "")
        foreach(_entry IN LISTS _module_entries)
            if(IS_DIRECTORY "${_entry}")
                continue()
            endif()

            get_filename_component(_entry_name "${_entry}" NAME)
            if(_entry_name MATCHES "\\.pdb$")
                continue()
            endif()

            if(WIN32 AND _entry_name MATCHES "\\.dll$")
                if(_qml_deploy_debug_variants AND NOT _entry_name MATCHES "d\\.dll$")
                    continue()
                endif()

                if(NOT _qml_deploy_debug_variants AND _entry_name MATCHES "d\\.dll$")
                    continue()
                endif()
            endif()
            list(APPEND _module_files "${_entry}")
        endforeach()
        list(APPEND _qml_deploy_commands
            COMMAND ${CMAKE_COMMAND} -E echo "[Deploy-Local] Copying Qt QML module ${_qt_qml_module} (base files only) to ${_local_qml_root_dir}/${_qt_qml_module}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${_local_qml_root_dir}/${_qt_qml_module}"
            COMMAND ${CMAKE_COMMAND} -E copy ${_module_files} "${_local_qml_root_dir}/${_qt_qml_module}/"
        )
    endforeach()

    add_custom_target(deploy_local_qml_modules ALL
        COMMENT "Deploying Qt QML modules (base files only) to ${_local_qml_root_dir}"
    )

    add_custom_command(
        TARGET deploy_local_qml_modules
        PRE_BUILD
        COMMAND ${_qml_deploy_commands}
        COMMENT "Deploying Qt QML modules..."
        VERBATIM
    )

    add_dependencies(deploy_local_qml_modules SerialPrograms run_windeployqt)
endif()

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

if (WIN32)
    set(OPENCV_DEBUG_ZIP "${REPO_ROOT_DIR}/3rdPartyBinaries/opencv_world510d.zip")
    set(OPENCV_DEBUG_DLL "${REPO_ROOT_DIR}/3rdPartyBinaries/opencv_world510d.dll")
    set(OPENCV_RELEASE_ZIP "${REPO_ROOT_DIR}/3rdPartyBinaries/opencv_world510.zip")
    set(OPENCV_RELEASE_DLL "${REPO_ROOT_DIR}/3rdPartyBinaries/opencv_world510.dll")

    set(DISCORD_ZIP "${REPO_ROOT_DIR}/3rdPartyBinaries/discord_social_sdk_win.zip")
    set(DISCORD_DIR "${REPO_ROOT_DIR}/3rdPartyBinaries/discord_social_sdk_win")
    set(DISCORD_DLL_DEBUG "${REPO_ROOT_DIR}/3rdPartyBinaries/discord_social_sdk_win/bin/debug/discord_partner_sdk.dll")
    set(DISCORD_DLL_RELEASE "${REPO_ROOT_DIR}/3rdPartyBinaries/discord_social_sdk_win/bin/release/discord_partner_sdk.dll")

    set(DPP_DEBUG_DLL "${REPO_ROOT_DIR}/3rdPartyBinaries/dpp_debug/dpp.dll")
    set(DPP_RELEASE_DLL "${REPO_ROOT_DIR}/3rdPartyBinaries/dpp_release/dpp.dll")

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

    # Copy Qt6MultimediaQuick.dll if it exists (needed for QML multimedia support)
    if(_qml_deploy_debug_variants)
        set(QML_PLUGIN_EXTRA_DLL "${_qt_prefix}/bin/Qt6MultimediaQuickd.dll")
    else()
        set(QML_PLUGIN_EXTRA_DLL "${_qt_prefix}/bin/Qt6MultimediaQuick.dll")
    endif()
    if (EXISTS "${QML_PLUGIN_EXTRA_DLL}")
        get_filename_component(QML_PLUGIN_EXTRA_DLL_NAME "${QML_PLUGIN_EXTRA_DLL}" NAME)
        add_custom_command(
            TARGET SerialPrograms POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E echo "[Deploy] Copying Qt QML plugin dependency ${QML_PLUGIN_EXTRA_DLL_NAME}"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${QML_PLUGIN_EXTRA_DLL}" "${WIN_DEPLOY_DIR}/${QML_PLUGIN_EXTRA_DLL_NAME}"
        )
    else()
        message(STATUS "Qt6MultimediaQuick not found at ${QML_PLUGIN_EXTRA_DLL}. QtMultimedia QML module may fail to load")
    endif()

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

if(COMMAND_LINE_EXE)
    # Add command-line executable (GUI-free) from subdirectory
    include(Source/CommandLine/CommandLineExecutable.cmake)
endif()

if(PA_PYTHON_BINDINGS)
    # Python bindings (GUI-free) from subdirectory
    include(Source/PythonBindings/PythonBindings.cmake)
endif()
