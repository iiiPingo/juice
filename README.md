<p align="center"><img src="docs/logo.png" width="96" alt="Juice logo"></p>
<h1 align="center">Juice</h1>
<p align="center">Battery levels of your wireless devices, right in the Windows tray.</p>
<p align="center"><a href="../../releases/latest"><b>Download the latest release</b></a></p>

## Features
- Ring icons in the tray for headphones, mice, keyboards and controllers.
- A flyout with a bar per device, plus a desktop widget.
- Low-battery alerts, device renaming and hiding.
- Dark, OLED and Light widget themes.
- Small native C++ app that starts with Windows.

**Reads:** Bluetooth devices that show a battery in Windows, AirPods and Beats, Logitech (Unifying, Bolt, Lightspeed), SteelSeries Arctis Nova 5, Attack Shark / Ajazz / ATK / VXE receivers, Xbox and GameSir controllers.

## Install
Get it from [Minibar](https://github.com/iiiPingo/minibar), or download the zip from [Releases](../../releases/latest), unzip it into its own folder and run `Juice.exe`. If SmartScreen warns, click **More info > Run anyway** (the exe is unsigned).

Release notes are on the [Releases](../../releases) page.

## Build
C++17. On Windows with Visual Studio 2022: `build.cmd`. On Linux with MinGW-w64: `./build.sh` builds `out/Juice.exe`.

## License
PolyForm Noncommercial 1.0.0: free for non-commercial use. See `LICENSE`.
