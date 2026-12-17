# EDF6HealCap

[日本語](README.md) | English

A **field health crate cap plugin** for **Earth Defense Force 6** (PC / Steam).  
Simply drop the files into `EDFModLoader`'s `Mods\Plugins` folder to use.

## Features

- Limits the maximum number of simultaneous **Health crates (small + large combined)** on the field (default: **120**, leaving 8 slots under the vanilla 128-crate cap for weapon and armor crates).
- Choose how overflow is handled via `EDF6HealCap.ini`:
  - **Mode 1 (`BlockSpawn`)**: Stops additional health crates from spawning once the cap is reached (weapon and armor crates continue to spawn normally).
  - **Mode 2 (`AutoCollect`)**: Automatically collects the oldest health crates beyond the cap to keep the field count within the limit.
- **Completely separated hook sites and pattern regions** from `EDF6AutoLoot.dll` and `Patcher.dll` (`ChangePickupLimits.txt`), ensuring conflict-free operation regardless of load order.

## Requirements

- Earth Defense Force 6 (PC / Steam)
- `EDFModLoader` (`winmm.dll` / `ModLoader.ini`)

## Installation

1. Download and extract the latest ZIP from the **Releases** page (or build from source).
2. Copy the following files into your EDF 6 `Mods\Plugins` folder:
   - `EDF6HealCap.dll` (required)
   - `EDF6HealCap.ini` (optional; defaults to `MaxHealOnField=120`, `OverflowMode=1`)
   - Destination: `<EDF6 Install Folder>\Mods\Plugins\`

> If `EDF6HealCap.ini` is not found in `Mods\Plugins\`, the plugin also checks the EDF 6 root folder as a fallback.

## Verification

After launching the game, **`EDF6HealCap.log`** is created in the EDF 6 root folder.  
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

Remove `Mods\Plugins\EDF6HealCap.dll` (and `EDF6HealCap.ini` if present).

## Notes

- For online multiplayer, use only in private lobbies where the host and all players share the same mod setup.
- Pairs well with the companion plugin `EDF6AutoLoot` for automatic weapon and armor crate collection.

## License

[MIT License](LICENSE)
