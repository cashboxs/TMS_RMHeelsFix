# Third-party notices

Dynamic RM Heel Fix original project material is licensed under GPL-3.0-only. Third-party materials retain their own copyright notices, licenses and applicable additional permissions.

## CommonLibSSE-NG

- Version: 12.1.0
- Revision: `8ffc2b74af015f837de53cc02b0cb470a15678e4`
- Integration: static linking
- License: GPL-3.0-or-later with upstream additional permissions
- Source: https://github.com/alandtse/CommonLibSSE-NG/tree/8ffc2b74af015f837de53cc02b0cb470a15678e4

See [COPYING.txt](licenses/CommonLibSSE-NG/COPYING.txt), [EXCEPTIONS.md](licenses/CommonLibSSE-NG/EXCEPTIONS.md) and [SOURCE.md](licenses/CommonLibSSE-NG/SOURCE.md). The upstream license and exceptions are not changed by the license of original Dynamic RM Heel Fix material.

## SKSE Menu Framework API

- Header: `src/SKSEMenuFramework.h`
- Upstream API repository: https://github.com/QTR-Modding/SKSE-Menu-Framework-3-API
- Upstream API license: LGPL-2.1 (see [license text](licenses/SKSEMenuFramework/LGPL-2.1.txt))

The header is included without claiming project copyright over third-party material. The exact upstream revision and provenance of the bundled header have not been established. Its SHA-256 is `1404f2846b5979896873b5b0df9897f81a000da6e848be8ae6481b993489ecfc`. Any applicable embedded third-party notices, including those for ImGui-derived definitions, remain in effect.

## Runtime interoperability

RaceMenu/SKEE interface declarations and adapters provide interoperability with an external runtime module. Reference: https://github.com/expired6978/SKSE64Plugins. RaceMenu binaries are not included. No third-party material is relicensed by the project's copyright notice; permissions for any copyrightable external declarations remain subject to their respective owners' terms.

Skyrim, SKSE, RaceMenu and optional scene frameworks are independent runtime components. Their names identify compatibility and do not imply endorsement.

## Build dependencies and corresponding source

The CMake configuration imports CommonLibSSE-NG and links spdlog and DirectXTK, with fmt resolved through the package configuration. The dependency manifest is [vcpkg.json](vcpkg.json). Exact linked components and resolved versions depend on the SDK used for the build.

Corresponding source for a distributed binary must include the applicable project and dependency source, required build and installation scripts, local modifications, and applicable license and copyright notices, in accordance with their respective terms and GPLv3. See [BUILD.md](BUILD.md) for the SDK configuration and current reproducibility limits. The exact resolved SDK dependency notices and complete bootstrap records are not included in this source tree.
