# How to Build (Qt 6.12.1) - Windows

(Note: This has not been fully tested start-to-finish from a fresh Windows installation.)

## Build Tools:

The installation order here is important. While other orderings may work, this is the specific order that we have tested. And the Qt installation must be the last thing installed.

1. Install Visual Studio 2022:
    1. [Download Page](https://docs.microsoft.com/en-us/visualstudio/releases/2022/release-notes)
    2. Make sure you select the C++ development tools.
2. Install Windows Development SDK:
    1. [Download Page](https://developer.microsoft.com/en-us/windows/downloads/windows-sdk/)
3. Install CMake:
    1. [Download Page](https://cmake.org/download/)
    2. When prompted select, "Add CMake to the system PATH for all users".

## Install Qt 6.12.1:

Unlike with Qt 5.12, there is no offline installer for it. So you have two options here, use the online installer, or use a copy of an installation.

### Official Online Installer:

If you are ok with creating an account with Qt and using their online installer, then use this method.

1. Download the online installer from here: [https://www.qt.io/development/download-qt-installer-oss](https://www.qt.io/development/download-qt-installer-oss)
3. Select the following options: 
    - Qt 6.12.1
        - MSVC 2022 64-bit
        - Sources
        - Additional Libraries
            - Qt Image Formats
            - Qt Multimedia
            - Qt Serial Port
        - Qt Debug Information Files
    - Qt Creator
        - Qt Creator 21.0.1
        - CDB Debugger Support
        - Debugging Tools for Windows
        - Debug Symbols

![](Images/Windows-Install-Qt6.12.1-Custom.png)
![](Images/Windows-Install-Qt6.12.1-Components0.png)
![](Images/Windows-Install-Qt6.12.1-Components1.png)


### Unofficial Installation Copy: (not available yet)

If you are unable or unwilling to use the online installer, the alternative is to copy an installation directly into your system. To do this, you will need to download the installation from us, and copy it into your C drive.

1. Join our [Discord server](https://discord.gg/cQ4gWxN) and ask for the link to the Qt6 standalone. Someone will DM you with a link*.
2. Download `Qt6.12.1.7z` and decompress it. You can use [7-zip](https://www.7-zip.org/) to decompress it. This will create a folder with the same name.
3. Move this folder to `C:\`. It will probably ask you for permissions to do it.
4. Navigate to: `C:\Qt6.12.1\Tools\QtCreator\bin\` and create a shortcut to `qtcreator.exe`. Copy this shortcut to somewhere convenient. (By default this shortcut is named, `Qt Creator 21.0.1 (Community)`)

*This Qt6 standalone file is 2GB in size and is being hosted by our staff for our own developers. We don't want the entire world converging here and overrunning the server.

## Optional SDL support

SDL support is disabled by default. Enable it with `-DPA_SDL=ON` when configuring CMake.

## Setup:

1. Clone this repo.

TODO

![](Images/Windows-Install-Qt6.12.1-Configure.png)
![](Images/Windows-Install-Qt6.12.1-Run.png)


## Troubleshooting

If you get an error like this:
```
[ 11%] Building CXX object CMakeFiles/SerialProgramsLib.dir/C_/Users/Hikari/Desktop/qt6121/Public/Common/Qt/Options/IntegerRangeWidget.cpp.obj
C:\Users\Hikari\Desktop\qt6121\Public\Common\PABotBase2\ReliableConnectionLayer\PABotBase2CC_ReliableStreamConnection.cpp : fatal error C1083: Cannot open compiler generated file: '': Invalid argument
jom: C:\Users\Hikari\Desktop\qt6121\Public\SerialPrograms\build\Desktop_Qt_6_12_1_MSVC2022_64bit_RelWithDebInfo\CMakeFiles\SerialProgramsLib.dir\build.make [CMakeFiles\SerialProgramsLib.dir\d3fa2b3e0bd46e7c77c17c4b11f6ad1d\Common\PABotBase2\ReliableConnectionLayer\PABotBase2CC_ReliableStreamConnection.cpp.obj] Error 1
```
It means the paths are too long (exceeded the 260 character Windows limit).

You can shorten it by changing the Build Directory to: `.\build\%{FileSystemFriendly:%{BuildConfig:Name}}`


## Upgrading Qt components

TODO

<hr>

**Discord Server:** 


[<img src="https://canary.discordapp.com/api/guilds/695809740428673034/widget.png?style=banner2">](https://discord.gg/cQ4gWxN)


