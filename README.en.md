# EDF6HealCap

[日本語](README.md) | English

A field health crate cap plugin for **Earth Defense Force 6 (PC / Steam)**.  
Drop the files into `EDFModLoader`'s `Mods\Plugins` folder and play.

## Features

- Caps the maximum number of simultaneous **Health crates (small + large combined)** on the field (default: **120**, leaving 8 slots under the vanilla 128-crate cap for weapon and armor crates).
- Configurable overflow behavior via `EDF6HealCap.ini`:
  - **Mode 1 (`BlockSpawn`)**: Stops additional health crates from spawning once the cap is reached (weapon and armor crates continue to spawn normally).
  - **Mode 2 (`AutoCollect`)**: Automatically collects the oldest health crates beyond the cap to keep the field count within the limit.
- Uses completely separated hook sites and pattern regions from [EDF6AutoLoot](https://github.com/Shunta-Yachi/edf6-autoloot) and `Patcher.dll` (`ChangePickupLimits.txt`), ensuring conflict-free operation regardless of load order.

## Requirements

- Earth Defense Force 6 (PC / Steam)
- `EDFModLoader` (`winmm.dll` / `ModLoader.ini`)

## Installation

1. Download the latest ZIP archive from the [Releases](https://github.com/Shunta-Yachi/edf6-healcap/releases) page (or build from source).
2. Extract the archive and merge its `Mods` folder into your EDF 6 installation folder.  
   If copying manually, place the following files in `<EDF6 Install Folder>\Mods\Plugins\`:
   - `EDF6HealCap.dll` (required)
   - `EDF6HealCap.ini` (optional; defaults to `MaxHealOnField=120`, `OverflowMode=1`)

> If `EDF6HealCap.ini` is not found in `Mods\Plugins\`, the plugin falls back to checking the EDF 6 installation root folder.

## Verification

After launching the game, **`EDF6HealCap.log`** is created in your EDF 6 installation folder.  
If the log contains `hook installed successfully!` and `Initialization succeeded.`, the plugin is active.

## Configuration (`EDF6HealCap.ini`)

```ini
[HealCap]
Enabled=1
MaxHealOnField=120
OverflowMode=1
```

| Key | Default | Description |
| :--- | :---: | :--- |
| `Enabled` | `1` | Enable (`1`) or disable (`0`) the plugin |
| `MaxHealOnField` | `120` | Maximum number of simultaneous health crates (small + large combined) allowed on the field |
| `OverflowMode` | `1` | Behavior when the cap is reached (accepts numeric or string values):<br>- `0` / `Disabled`: Disabled (do nothing)<br>- `1` / `BlockSpawn`: Prevent additional health crates from spawning<br>- `2` / `AutoCollect`: Automatically collect the oldest excess health crates |

## Building from Source

### Prerequisites

- Windows (x64)
- Visual Studio (Desktop development with C++ / MSVC C++17)
- PowerShell

### Build

```powershell
.\build.ps1
```

This compiles the DLL, copies `EDF6HealCap.dll` and `EDF6HealCap.ini` into `dist\Mods\Plugins\`, runs the unit tests (`build\test_codecave.exe`), and verifies the `EML6_Load` DLL export.

## Uninstallation

Remove `Mods\Plugins\EDF6HealCap.dll` and `Mods\Plugins\EDF6HealCap.ini`.

## Notes

- For online multiplayer, use only in private lobbies where the host and all players share the same mod setup.
- Pair with [EDF6AutoLoot](https://github.com/Shunta-Yachi/edf6-autoloot) if you also want automatic collection of weapon and armor crates.
- Use at your own risk.

## License

[MIT License](LICENSE)
