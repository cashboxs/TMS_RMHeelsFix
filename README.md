# Dynamic RM Heel Fix

Dynamic RM Heel Fix is a native SKSE plugin for Skyrim Special Edition and Anniversary Edition. It corrects high-heel-related alignment issues using runtime footwear calibration, furniture surface detection and dynamic contact solving.

**Release:** 4.0 · **Build:** 4.0.1

## Features

- Automatic heel footwear calibration and session caching.
- Dynamic player foot-to-ground and pelvis-to-seat correction while seated.
- Dynamic standing furniture alignment based on detected contact surfaces.
- Equipment change recovery and furniture exit restoration.
- NPC heel correction using race presets.
- Integrated knee correction.
- A single DLL for all supported game runtimes.

## Compatibility

| Steam runtime | Minimum SKSE | RaceMenu rotation convention |
| --- | --- | --- |
| SE 1.5.97 | 2.0.20 | Legacy |
| AE 1.6.1170 | 2.2.6 | Legacy |
| AE 1.7.104 | 2.3.1 | XYZ (RaceMenu 0.50 convention) |

GOG and VR are not supported. The XYZ adapter targets the RaceMenu 0.50 rotation convention on 1.7.104.

## Requirements

- SKSE64 matching the game runtime.
- Address Library for SKSE Plugins matching the game runtime.
- RaceMenu matching the game runtime.
- SKSE Menu Framework (optional, for the in-game settings interface).

## Installation

Install the mod package using a mod manager, or install the compiled `TMS_RMHeelFix.dll` and its configuration files in `Data/SKSE/Plugins/`.

## Build from source

See [BUILD.md](BUILD.md) for the toolchain, SDK layout, pinned CommonLibSSE-NG revision and build commands.

## License

Copyright (c) 2026 cashboxs (original project material).

The original project material is licensed under the GNU General Public License, version 3 only (GPL-3.0-only), with additional terms under GPLv3 Section 7. See [LICENSE](LICENSE), [COPYRIGHT.md](COPYRIGHT.md) and [ADDITIONAL_TERMS.md](ADDITIONAL_TERMS.md).

Third-party components retain their respective licenses and copyright notices. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
