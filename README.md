# no_dark_edges

An SHVI plugin that removes the dark gradient the game draws over the top, bottom and sides of the picture, for a brighter, clearer image.

> **⬇️ Download:** this plugin is in **[GTA6-FOV-Wheel.zip](https://github.com/ChuangHoward902/gta6-fov-wheel/releases/latest)** (with the patched `victory.exe` and the other FOV / wheel plugins). See [gta6-fov-wheel](https://github.com/ChuangHoward902/gta6-fov-wheel#what-to-copy-for-what-you-want) for what to copy.

> **This repository contains no game files.** You must supply your own copy of the game. Nothing here downloads, extracts or redistributes game content.

> **For GTA VI, story mode only.** Made for the Xbox Series build of Grand Theft Auto VI (version 1.0.2.1) running on PC through ReVIctory (with the SHVI patch from [gta6-fov-wheel](https://github.com/ChuangHoward902/gta6-fov-wheel)). Single-player story mode only: do not use it online.

## Requirements

- Your own copy of the supported Xbox Series build of the game (PE timestamp `1794606036`). The plugin checks the exact code it relies on at startup. With any other build it logs a message and changes nothing.
- ReVIctory with SHVI hosted start (the `VICTORY_SCRIPTHOOK=1` adapter), such as the `victory.exe` in GTA6-FOV-Wheel.zip. Stock ReVIctory, VIctory, victory-amd and Darner do not have it.
- The SHVI core (`shvi_core.dll`) built from the SHVI SDK by [modpapi](https://github.com/modpapi), installed with its `shvi\plugins\` folder.

## Tested with

| Component | Version |
|---|---|
| Runtime | [eikkapine/victory-amd](https://github.com/eikkapine/victory-amd) v2026.11.30.8, rebuilt with the SHVI hosted-start adapter from [Keel62155/VIctoryTrainer](https://github.com/Keel62155/VIctoryTrainer) |
| SHVI core | Built from the SDK revision pinned by VIctoryTrainer |
| GPU | AMD Radeon RX 9070 XT |

The released victory-amd build does not include the SHVI adapter. To add it to victory-amd or any other VIctory fork, follow the "Integrate a VIctory fork" section of the [VIctoryTrainer README](https://github.com/Keel62155/VIctoryTrainer#integrate-a-victory-fork). The adapter is GPL-3.0 and is not included in this repository.

## Install

1. Copy `no_dark_edges.asi` into your `shvi\plugins\` folder.
2. Start the game as usual through your VIctory runtime with SHVI enabled.
3. Check `shvi\shvi.log` for this line:

   ```
   no_dark_edges: dark screen edges removed
   ```

## Settings

`no_dark_edges.ini` is created next to the plugin on first start. It is read again every few seconds, so you can switch while the game runs:

```ini
[screen]
enabled=1   ; 0 = the game's original look
```

## How it works

Every frame, the game's post-processing setup copies two screen-gradient parameter blocks from globals into the frame constants (code at RVA `0x162FA9A` to `0x162FBC6`).

1. At startup the plugin finds the game image by its PE timestamp and checks that each of the seven loads it changes still points at the expected global.
2. It allocates a small table just past the game image (within reach of the code) and points those loads at it, changing only each instruction's 4-byte displacement. The other game threads are paused for a moment while the bytes are written.
3. Every frame it copies the globals into the table and sets the gradient strengths to zero. Everything else the game computes stays as it is.

Switching off writes the original displacements back.

## Build

You need Visual Studio 2022 or newer with the C++ desktop workload, CMake 3.24+, and a checkout of the SHVI SDK. Use the same checkout you built `shvi_core.dll` from.

```powershell
$env:SHVI_SDK = "D:\src\shvi-sdk"   # your SHVI SDK checkout
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release     # loads the plugin in the SDK simulator
```

The plugin is written to `build\shvi\plugins\no_dark_edges.asi`.

## Known limits

- Only one game build is supported. Other builds are detected and left alone.
- This does not remove the separate darkening of the corners when driving fast or aiming.
- The plugin writes to the game's memory and code. Use it offline only, at your own risk.

## Credits

- **OverkillLabs3** ([github.com/OverkillLabs3](https://github.com/OverkillLabs3)) researched the dark screen edges on a console build. This plugin ports that idea to the Xbox Series build. It contains no code from that project.
- **modpapi** ([github.com/modpapi](https://github.com/modpapi)) for the SHVI SDK and core.
- The VIctory project for the compatibility runtime.

## License

MIT. See [LICENSE](LICENSE).

This project is not affiliated with or endorsed by the game's publisher or developer.

Grand Theft Auto and GTA VI are trademarks of their respective owners. This project only names the game to say what it works with.
