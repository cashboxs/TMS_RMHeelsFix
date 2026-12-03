# Build — Dynamic RM Heel Fix 4.0 (internal version 4.0.1)

## Existing TMS SDK (validated project configuration)
Windows x64, MSVC 19.51.36256, Windows SDK 10.0.26100.0, Ninja, CMake >=3.24, C++23, /MD, iterator debug level 0. Set user environment variable `TMS_MODERN_ROOT` to the SDK root. Do not replace the legacy global VCPKG_ROOT. Start Visual Studio in x64 mode, open this directory and choose Release or Debug; alternatively `cmake --preset release` then `cmake --build --preset release` in an x64 developer shell. Outputs `build/release/TMS_RMHeelFix.dll` or `build/debug/TMS_RMHeelFix.dll`. Debug also uses release CRT/STL ABI. No automatic deployment or SDK update.

Required SDK paths relative to TMS_MODERN_ROOT:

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

## Reconstruct the SDK from source
The pinned NG commit is `8ffc2b74af015f837de53cc02b0cb470a15678e4`. Obtain the exact checkout and all required submodules: `git clone --recurse-submodules https://github.com/alandtse/CommonLibSSE-NG.git` then `git checkout 8ffc2b74af015f837de53cc02b0cb470a15678e4` and `git submodule update --init --recursive`. Verify local modifications and include any patch used for the distributed binary. The NG configuration is SE=ON, AE=ON, VR=OFF, BUILD_TESTS=OFF, SKSE_SUPPORT_XBYAK=OFF, SKSE_SUPPORT_PATCH_SAFETY=OFF, REX_OPTION_INI/JSON/TOML=OFF, COMMONLIB_PREBUILT=OFF, COMMONLIB_ENABLE_IPO=OFF, Release, /MD, x64-windows-static-md. The original local SDK setup/rebuild procedure (P4.4.1) and actual package resolution are not supplied here. The following is a reference command for an existing matching toolchain and dependency tree, not a verified replacement for that procedure.

```powershell
$root = $env:TMS_MODERN_ROOT
$ng = "$root/SDK/CommonLibSSE-NG/8ffc2b74"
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

After verifying the resulting static library and header ABI, place it at the expected prebuilt location above. Do not overwrite the validated SDK while experimenting. The project's `vcpkg.json` gives baseline and minimum package versions, not the final resolved lock. Recover the exact versions/port revisions, registry settings, toolchain revision and patches from the local SDK. Do not simply upgrade the packages.

## Corresponding-source release checklist
Before distributing the DLL, preserve the exact project source, build/install instructions, NG checkout and submodule revisions, actual local patches, dependency versions and source/port recipes, and all applicable upstream copyright/license notices. Copy actual notices from the SDK source and `vcpkg_installed/x64-windows-static-md/share/<package>/copyright` for used components; inspect link inputs and the generated `modern-target-audit.txt`. Make necessary corresponding source available with the DLL at no extra charge under GPLv3 section 6(d), with clear source directions beside the binary download. Use an immutable release tag/archive; a mutable upstream main branch or an unverified prebuilt library is insufficient by itself. Confirm header provenance. Match the official distribution to the actual compiled revision. Include LICENSE, COPYRIGHT.md, ADDITIONAL_TERMS.md, THIRD_PARTY_NOTICES.md and relevant upstream notices with the binary. No DLL or actual user INI is included in this source archive.

## Tests
`g++ -std=c++17 -O2 tests/RotationCompatTest.cpp -o rotation_test` and `g++ -std=c++17 -O2 tests/PolicyRegressionTest.cpp -o policy_test`; execute both. These standalone tests do not validate the Windows ABI or actual game execution.
