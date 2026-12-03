# Building Dynamic RM Heel Fix

Release 4.0 / build 4.0.1

## Toolchain

| Component | Required configuration |
| --- | --- |
| Platform | Windows x64 |
| Compiler | MSVC 19.51.36256 |
| Windows SDK | 10.0.26100.0 |
| CMake | 3.24 or later |
| Generator | Ninja |
| C++ standard | C++23 |
| CRT / STL ABI | /MD, `_ITERATOR_DEBUG_LEVEL=0` |
| vcpkg target / host | x64-windows-static-md / x64-windows |
| CommonLibSSE-NG | 12.1.0, commit `8ffc2b74af015f837de53cc02b0cb470a15678e4` |

Both Debug and Release use the Release CRT/STL ABI. The project imports a source-built CommonLibSSE static library and uses preinstalled vcpkg dependencies. Automatic dependency installation and SDK rebuilding are disabled in the project presets.

## SDK layout

Set the `TMS_MODERN_ROOT` environment variable to the SDK root. The following paths are relative to that root:

```text
SDK/vcpkg-modern/scripts/buildsystems/vcpkg.cmake
SDK/CommonLibSSE-NG/8ffc2b74/
SDK/CommonLibSSE-NG/prebuilt/8ffc2b74/se-ae-x64-release-md/CommonLibSSE.lib
Dependencies/modern-v12.1.0/probe-release/vcpkg_installed/
Cache/temp/
Cache/downloads/
Cache/registries/
Cache/binary/
```

The presets select the SDK-local vcpkg toolchain; the global `VCPKG_ROOT` does not need to be changed.

## Build the plugin

Open the project folder in Visual Studio and select the Release or Debug preset, or run the following in an x64 MSVC developer shell from the repository root:

```powershell
cmake --preset release
cmake --build --preset release
```

The output is `build/release/TMS_RMHeelFix.dll`. For a Debug build, use the `debug` preset; its output is `build/debug/TMS_RMHeelFix.dll`.

Install the DLL in `Data/SKSE/Plugins/` along with the mod's configuration files. There is no automatic game deployment step.

## CommonLibSSE-NG source and configuration

Obtain the pinned upstream source and submodules:

```powershell
$root = $env:TMS_MODERN_ROOT
$ng = "$root/SDK/CommonLibSSE-NG/8ffc2b74"
git clone https://github.com/alandtse/CommonLibSSE-NG.git $ng
git -C $ng checkout 8ffc2b74af015f837de53cc02b0cb470a15678e4
git -C $ng submodule update --init --recursive
```

The SDK must use SE and AE support, with VR, tests, Xbyak, patch safety, REX INI/JSON/TOML, prebuilt mode and IPO disabled. The following reference commands build CommonLibSSE using an existing matching toolchain and dependency tree:

```powershell
$deps = "$root/Dependencies/modern-v12.1.0/probe-release/vcpkg_installed"
cmake -S $ng -B "$root/Dependencies/modern-v12.1.0/ng-source-build" -G Ninja `
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl.exe `
  -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL `
  -DCMAKE_TOOLCHAIN_FILE="$root/SDK/vcpkg-modern/scripts/buildsystems/vcpkg.cmake" `
  -DVCPKG_TARGET_TRIPLET=x64-windows-static-md -DVCPKG_HOST_TRIPLET=x64-windows `
  -DVCPKG_INSTALLED_DIR=$deps -DVCPKG_MANIFEST_INSTALL=OFF `
  -DENABLE_SKYRIM_SE=ON -DENABLE_SKYRIM_AE=ON -DENABLE_SKYRIM_VR=OFF `
  -DBUILD_TESTS=OFF -DSKSE_SUPPORT_XBYAK=OFF -DSKSE_SUPPORT_PATCH_SAFETY=OFF `
  -DREX_OPTION_INI=OFF -DREX_OPTION_JSON=OFF -DREX_OPTION_TOML=OFF `
  -DCOMMONLIB_PREBUILT=OFF -DCOMMONLIB_ENABLE_IPO=OFF
cmake --build "$root/Dependencies/modern-v12.1.0/ng-source-build" --target CommonLibSSE
```

Place the resulting ABI-compatible static library at the prebuilt path shown in the SDK layout. The plugin CMake configuration checks the compiler, SDK and dependency paths and reports the library SHA-256. It also generates `modern-target-audit.txt` with the imported target's configuration and link inputs.

## Build reproducibility

`vcpkg.json` records a baseline and minimum package versions; it is not a lockfile for the installed SDK. The exact resolved ports, toolchain revision, any local patches and the complete SDK bootstrap procedure are not included in this source tree. The SDK build commands above are a reference for an existing matching environment, not a verified clean-machine build procedure.

For license and corresponding-source information, see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and [CommonLibSSE-NG source information](licenses/CommonLibSSE-NG/SOURCE.md).

## Tests

The standalone rotation and policy tests do not require Skyrim or CommonLibSSE-NG. From the repository root, using a compiler with C++17 support (GCC example):

```sh
g++ -std=c++17 -O2 tests/RotationCompatTest.cpp -o rotation_test
g++ -std=c++17 -O2 tests/PolicyRegressionTest.cpp -o policy_test
./rotation_test
./policy_test
```

These tests exercise mathematical and policy behavior independently of the Windows ABI and game runtime.
