<p align="center"><img src="docs/logo.png" width="96" alt="Juice logo"></p>
<h1 align="center">Juice</h1>
<p align="center">Battery levels of your wireless devices, right in the Windows tray.</p>
<p align="center"><a href="../../releases/latest"><b>Download the latest release</b></a></p>

## Features
- Ring icons in the tray for headphones, mice, keyboards and controllers.
- A glass desktop widget with a glowing level bar per device.
- A Settings window (tray menu > Open Juice): devices, renaming and hiding, widget, look, taskbar icons, alerts.
- Dark, OLED and Light themes picked from preview cards, an accent colour (presets or any colour from the + picker), zoom from 80 to 150%. Minibar's Apply to all apps changes them too.
- Low-battery alerts.
- Small native C++ app that starts with Windows.

**Reads:** Bluetooth devices that show a battery in Windows, AirPods and Beats, Logitech (Unifying, Bolt, Lightspeed), SteelSeries Arctis Nova 5, Attack Shark / Ajazz / ATK / VXE receivers, Xbox and GameSir controllers.

## Install
Get it from [Minibar](https://github.com/iiiPingo/minibar), or download the zip from [Releases](../../releases/latest), unzip it into its own folder and run `Juice.exe`. If SmartScreen warns, click **More info > Run anyway** (the exe is unsigned).

Release notes are on the [Releases](../../releases) page.

## Build
C++17. On Windows with Visual Studio 2022: `build.cmd`. On Linux with MinGW-w64: `./build.sh` builds `out/Juice.exe`.

Checks on Linux (g++ and libgdiplus): `tests/run.sh` runs the look and layout tests and renders the widget, the Settings window and the tray icons to pictures.

## License
PolyForm Noncommercial 1.0.0: free for non-commercial use. See `LICENSE`. The built-in Lexend font is under the SIL Open Font License (`res/fonts/OFL.txt`).
