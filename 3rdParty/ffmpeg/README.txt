LGPL build taken from:
https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/tag/autobuild-2026-11-30-12-45
build: ffmpeg-n9.1-7-gb19b76de55-win64-lgpl-shared-9.1.zip

To update:
- Download the new build from https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases
    - Get the win64-lgpl-shared. ensure lgpl, not gpl. ensure shared, not static.
    - The major version must differ from the ffmpeg bundled with Qt (Qt Multimedia's ffmpeg backend;
    Qt 6.10 bundles ffmpeg 7.1, i.e. avcodec-61.dll). The DLL names carry the major version, so the same
    major version means the same file names, and our DLLs and Qt's would overwrite each other in the
    deploy folder (CMake stops with an error if it sees this). Check again when updating Qt.
    - Check the release retention policy. As of this writing, only the last build of each month is kept for 2 years. 
    So, try to choose the last build of a month.
- Within `3rdPartyBinaries/ffmpeg/`:
    - From the unzipped ffmpeg build, find the .dll files within `bin`. Make a new DLL zip containing only avcodec-*.dll,
    avformat-*.dll, avutil-*.dll, swscale-*.dll and swresample-*.dll.
    - From the unzipped ffmpeg build, find the .lib files within `lib`. Replace the five .lib files.
    - NOTE: The .dll and .lib files should be updated together, taken from the same build.
- Within `3rdParty/ffmpeg/`: 
    - From the unzipped ffmpeg build, find the header folders within `include`. Replace the header folders. One folder for each of libavcodec, libavformat, libavutil, libswresample, libswscale.
    - Make sure to also add LICENSE.txt (from the top level of the unzipped ffmpeg build).
- Update the zip filename in SerialPrograms/CMakeLists.txt (FFMPEG_ZIP)