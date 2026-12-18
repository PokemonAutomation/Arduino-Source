# How to Build (Qt 6.8.2) - Ubuntu 24.04

Note that our Ubuntu setup does not work. The video display flickers to the point of being unusable.

## Build Tools:

Install the following packages:

```
sudo apt install cmake
sudo apt install libglx-dev libgl1-mesa-dev
sudo apt install libopencv-dev
sudo apt install libavcodec-dev libavformat-dev libavutil-dev libswscale-dev libswresample-dev
```

The FFmpeg packages (`libav*`, `libsw*`) are needed for the stream history (the recent video kept in memory and saved as a video file).

NOTE: The above command to install libavcodec-dev, libavformat-dev, etc. will not work on older distros (e.g. Ubuntu 22.04's ffmpeg 4.4). Ensure that you install ffmpeg >= 5.1.


## Install SDL 3

Install SDL 3.2 or newer with its development headers and CMake package. If available in your distribution, use `sudo apt install libsdl3-dev`; otherwise follow the [SDL installation instructions](https://wiki.libsdl.org/SDL3/Installation).

SDL support is disabled by default. Enable it with `-DPA_SDL=ON` when configuring CMake.

## Install Qt 6.8.2:

1. Download the online installer from here: https://www.qt.io/download-qt-installer
2. Select custom install settings.
3. Select the following options: 
    - Qt 6.8.2
        - MSVC 2022 64-bit
        - Sources
        - Additional Libraries
            - Qt Image Formats
            - Qt Multimedia
            - Qt Serial Port
        - Qt Debug Information Files   

![](Images/Windows-Install-Qt6.7.3-Custom.png)
![](Images/Windows-Install-Qt6.8.2-Components.png)

## Setup:

1. Clone this repo.
2. Clone the [Packages Repo](https://github.com/PokemonAutomation/Packages).
3. In the `Packages` repo, copy the `SerialPrograms/Resources` folder into the root of the `Arduino-Source` repo.

![](Images/Directory.png)

4. Open Qt Creator.
5. Click on `File` -> `Open File or Project`.
6. Navigate to `SerialPrograms` and select `CMakeLists.txt`.
7. Enable parallel build: Build & Run -> Build Steps -> Build -> Details -> CMake arguments: `-j16` (the # of cores you have)
8. At the bottom left corner, click on the little monitor and select `Release with Debug Information`.
9. Still in the bottom left corner, click the upper green arrow to compile and launch the program.

<hr>

**Discord Server:** 


[<img src="https://canary.discordapp.com/api/guilds/695809740428673034/widget.png?style=banner2">](https://discord.gg/cQ4gWxN)

