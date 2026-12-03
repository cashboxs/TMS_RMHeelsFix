# Third-party notices

Dynamic RM Heel Fix original material is GPL-3.0-only; third-party materials retain their own licenses and copyright notices.

## CommonLibSSE-NG
Statically linked v12.1.0, commit `8ffc2b74af015f837de53cc02b0cb470a15678e4`; upstream GPL-3.0-or-later with additional permissions. See `licenses/CommonLibSSE-NG/` for the standard GPL text, upstream exception wording and source reference. Preserve all upstream notices and actual corresponding source.

## SKSE Menu Framework API
`src/SKSEMenuFramework.h` is the supplied SDK header, unmodified in this release preparation. The official API repository declares LGPL-2.1: https://github.com/QTR-Modding/SKSE-Menu-Framework-3-API . Standard LGPLv2.1 text is included in `licenses/SKSEMenuFramework/`. Confirm the actual supplied header's revision, applicable notices and any differences before public distribution; no claim of RHF copyright over this header. Preserve any embedded third-party notices, including those applicable to ImGui-derived definitions. SHA-256: `1404f2846b5979896873b5b0df9897f81a000da6e848be8ae6481b993489ecfc`.

## Runtime interoperability
RaceMenu/SKEE interface declarations and RHF adapters enable communication with an external runtime module. No RaceMenu binary is bundled. Upstream reference: https://github.com/expired6978/SKSE64Plugins . Verify provenance and permissions for any copyrightable external declarations or implementation material if present. Original RHF material only is covered by its license notice. Skyrim, SKSE, RaceMenu and optional scene frameworks are independent runtime components; their names identify compatibility, not endorsement.

## Linked libraries and build dependencies
The imported CMake target links spdlog and DirectXTK; fmt is found through the package configuration. Other dependencies are recorded in `vcpkg.json`. This is not proof of the exact linked closure. The local SDK's actual package versions, copyright notices, sources and patches must accompany or be made available with the corresponding-source distribution as required. Retain notices for all used components, not just GPL code. Do not assume every installed package is linked.

## Release verification
The local SDK archive, vcpkg installed status and build history were not supplied in this project archive. Before publishing, use `BUILD.md` to verify them and supply the actual notices/source.
