# Dynamic RM Heel Fix

Release 4.0 (internal version 4.0.1) — public edition.

Native SKSE plugin for Skyrim SE/AE. Automatically calibrates heel footwear, corrects player seated ground/seat contact and standing furniture alignment, retains NPC race presets, and restores furniture transforms on exit. Integrated knee correction is retained.

| Steam runtime | Minimum SKSE | RaceMenu rotation path |
|---|---|---|
| 1.5.97 | 2.0.20 | Legacy |
| 1.6.1170 | 2.2.6 | Legacy |
| 1.7.104 | 2.3.1 | XYZ (RM 0.50 convention) |

The author reported RC1 successful in all three runtimes. This cleanup source has not yet been compiled or tested in-game. GOG and VR are not supported. Use matching RaceMenu, SKSE and Address Library. SKSE Menu Framework is optional. The XYZ path is selected for 1.7.104, not a claim of compatibility with every future RaceMenu build.

## Build and installation
See [BUILD.md](BUILD.md). The DLL filename, INI paths, menu section key, and existing RaceMenu transform keys are unchanged. The internal version is 4.0.1. Install the compiled DLL in `Data/SKSE/Plugins/` with matching dependencies and existing configuration files. Normal use: `bEnableLog=true`, `bDebugLog=false`, `bVerboseDebugLog=false`.

## License
Copyright (c) 2026 cashboxs for original material. GPL-3.0-only; see [LICENSE](LICENSE), [COPYRIGHT.md](COPYRIGHT.md), [ADDITIONAL_TERMS.md](ADDITIONAL_TERMS.md) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Third-party terms remain intact. No warranty or promise of support.

This source archive is a release-preparation candidate. Verify the build, dependency provenance, corresponding source and notices before publishing binaries.
