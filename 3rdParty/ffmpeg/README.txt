LGPL build taken from:
https://github.com/btbn/ffmpeg-builds/releases/tag/autobuild-2026-10-13-13-05
version: "n9.0.2-27-g7e93014c5b-20261013"
ffmpeg-n9.0.2-27-g7e93014c5b-win64-lgpl-shared-9.0.zip

Note for future updates: The .dll and .lib files should be updated together, taken from the same build.
To update:
- Download the new build from https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases
    - Get the win64-lgpl-shared. ensure lpgl, not gpl. ensure shared, not static.
    - Check the release retention policy. As of this writing, only the last build of each month is kept for 2 years. So, try to choose the last build of a month.
- Within `3rdPartyBinaries/ffmpeg/`:
    - Make a new DLL zip containing only avcodec-*.dll, avformat-*.dll, avutil-*.dll, swscale-*.dll and swresample-*.dll
    - Replace the five .lib files.
    - Delete the old DLL files
- Within `3rdParty/ffmpeg/`: replace the header folders
- Update the zip filename in SerialPrograms/CMakeLists.txt (FFMPEG_ZIP)