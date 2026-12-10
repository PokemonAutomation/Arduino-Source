LGPL build taken from:
https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/tag/autobuild-2026-11-30-12-45
build: ffmpeg-n9.1-7-gb19b76de55-win64-lgpl-shared-9.1.zip

To update:
- Download the new build from https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases
    - Get the win64-lgpl-shared. ensure lgpl, not gpl. ensure shared, not static.
    - Check the release retention policy. As of this writing, only the last build of each month is kept for 2 years. 
    So, try to choose the last build of a month.
- Within `3rdPartyBinaries/ffmpeg/`:
    - From the unzipped ffmpeg build, find the .dll files within `bin`. Make a new DLL zip containing only avcodec-*.dll,
    avformat-*.dll, avutil-*.dll, swscale-*.dll and swresample-*.dll.
    - From the unzipped ffmpeg build, find the .lib files within `lib`. Replace the five .lib files.
    - NOTE: The .dll and .lib files should be updated together, taken from the same build.
- Within `3rdParty/ffmpeg/`: 
    - replace the header folders. One folder for each of libavcodec, libavformat, libavutil, libswresample, libswscale.
    - Make sure to also add LICENSE.txt (from the top level of the unzipped ffmpeg build).
From the unzipped ffmpeg build, find the header folders within `include`. 
- Update the zip filename in SerialPrograms/CMakeLists.txt (FFMPEG_ZIP)