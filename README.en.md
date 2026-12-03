# Open-HKey

[Tiếng Việt](README.md) | [English](README.en.md)

> [!WARNING]
> This input method runs with the highest system privileges. The application is distributed exclusively through [apps.vnapps.com](https://apps.vnapps.com/?q=windows.hkey), and its source code is available on [GitHub](https://github.com/ng-huyy/Open-HKey). We accept no responsibility for security issues with copies distributed through other websites.

A Vietnamese input method for Windows.

Requires Windows 7 SP1 or later (x86/x64) and the Visual C++ v14 Runtime. On Windows 7/8/8.1, use [Visual C++ 2015 Update 3](https://www.microsoft.com/en-us/download/details.aspx?id=53587); the installer links to this version when needed.

Download a prebuilt version of HKey for Windows: [https://apps.vnapps.com/?q=windows.hkey](https://apps.vnapps.com/?q=windows.hkey).

If you fork this project, please disable updates from the HKey server: open `HKey/AppConfig.h`, change `HKEY_ENABLE_UPDATES` from `1` to `0`, and rebuild. This disables update checks and downloads and hides the update item in the tray menu.

We *only* support:

- Telex input.
- Precomposed Unicode.
- Simple Telex input.
- A tray icon with no settings window. There is already enough clutter.

*We just want an input tool that keeps working, without unnecessary extras or features left over from ten years ago.*

Android version:
https://play.google.com/store/apps/details?id=huynguyen.hkey

## Usage

Run `HKey.exe`. The **V** tray icon means Telex is enabled; **E** means it is off.

- Left-click the icon or press **Ctrl + Shift** to switch between VI and EN.
- Right-click to switch the interface language between English and Vietnamese, toggle the badge animation, start with Windows, check for updates, or exit.
- HKey remembers your preferences. On the first launch, the interface uses the language selected during installation.

When mixing English and Vietnamese, repeat a Telex modifier key to restore the original letters: `uss` → `us`, `usser` → `user`, `aaa` → `aa`.

When a new version is available, select **Download update**. HKey downloads the installer to `%TEMP%\HKey\update`, opens the setup wizard, and exits so the update can proceed. If the download fails or you cancel opening the installer, HKey keeps running. Temporary update files are cleaned up when HKey starts; files still in use by the installer are left for a later launch.

## Installation

Run the installer and choose **English** or **Tiếng Việt**. It automatically selects the x86 or x64 binary for your Windows installation. If the Visual C++ Runtime is missing, the installer directs you to Microsoft's download page.

## Build

To build the application, you need Visual Studio 2015 (VC++ v140, Windows SDK 8.1). To build the installer, you also need **Inno Setup 6**.

**Gradle is optional** and is only needed for the automated tasks. Run `gradle windows-deploy` in the directory containing `HKey.sln` to increment the version, build both x64 and x86 Release binaries, and create a combined installer in `dist`.
Gradle automatically updates `ManifestVersion.h` from the manifest before building.

## Screenshots

Input mode switch animations:

![Input mode switch animation](screenshot/badge.jpg)

![Second input mode switch animation](screenshot/badge2.jpg)

System tray menu:

![HKey system tray menu](screenshot/tray.jpg)
