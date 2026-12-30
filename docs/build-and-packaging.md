# Building and packaging Bimeron Desktop

This document is the canonical description of building and packaging Bimeron Desktop. Update it in the same commit when CMake presets, dependencies, package structure, installer behavior, or packaging scripts change.

## Supported results

The project produces four system packages:

| Platform | Architecture | CMake-preset | Result |
|---|---|---|---|
| Windows | amd64 | `windows-amd64-release` | `bimeron-desktop-<version>-windows-amd64.msi` |
| Windows | ARM64 | `windows-arm64-release` | `bimeron-desktop-<version>-windows-arm64.msi` |
| Debian/Ubuntu | amd64 | `linux-amd64-release` | `bimeron-desktop-<version>-linux-amd64.deb` |
| Debian/Ubuntu | arm64 | `linux-arm64-release` | `bimeron-desktop-<version>-linux-arm64.deb` |

The release version comes from `desktop_version` in `CMakeLists.txt`. Rebuild all four packages and verify their names and metadata after changing it. Windows uses `amd64` in project-owned names and `x64` for Visual Studio and WiX.

This branch pins the four Core `v0.6.1` archives from commit `45ec5fbe262c9e1edef7f260e1a48398196cbe2b`. Published Desktop `0.5.0` bundled Core `v0.6.0`. The new stable manifest requires GUI >= 0.3.1 and < 0.5.1-0. Before publication, verify the signed stable manifest against the pinned keys, the four archive hashes and the Windows executable hashes. Check compatibility with GUI versions 0.3.1, 0.4.0, 0.4.1 and 0.5.0, IPC 1 and profile format 1.

The Windows amd64 `0.2.0` VM package, its Core payload, signed GUI-driven update, installed-service rollback, IPC `hello`, and automatic VM profile reconnection results are recorded in [the VM check](dev/vm-core-0.2.0-beta.1-check.md). The positive signed GUI path was repeated with the final Core assets through a local release-list override in the test build. Tampering and direct-helper rollback with those final bytes passed; the other installed package targets remain untested. The normal installed GUI discovered and installed the published Core through GitHub Releases in the Windows amd64 VM; see the VM check.

For isolated GUI update testing, configure a separate build with `-DBIMERON_LOCAL_UPDATE_TESTING=ON`. With `BUILD_TESTING=ON`, also provide `-DBIMERON_LOCAL_UPDATE_TEST_PUBLIC_KEY=<ephemeral-test-public-key>` for the optional feed fixture executable; its private seed stays in ignored local build state and never enters the MSI. Its MSI name carries `-local-update-test`, and it reads only the local release list named by `BIMERON_TEST_RELEASES_JSON`; it accepts only local assets beneath that list's directory. Never use this test build for release packaging. The normal configuration keeps GitHub Releases and the pinned production public key. The Windows amd64 test MSI hash and VM results are in [the VM check](dev/vm-core-0.2.0-beta.1-check.md). See [the signed update specification](core-updates.md) for acceptance criteria.

The normal `0.2.0` build pinned the published `v0.2.0-beta.1` archives and produced both MSI and both DEB packages. Windows amd64 and Linux amd64 `core-update-test` and `profile-vless-test` passed; both ARM64 targets compiled and packaged without runtime testing. The staged Windows amd64 Core SHA-256 is `174c288a5771d55c48e446fce3deef1f6fc7092d615f8277b5cc2aac75486f0f`, matching the verified release archive. A normal installed-GUI update through GitHub Releases passed in the Windows amd64 VM. The detailed outcome text was tested from a protected install; all four packages were then rebuilt and checked, and the clean Windows amd64 MSI was installed in the VM. The later profile-list changes require another package build before release.

The local `0.1.5` build produced all four packages with `scripts/package-all.ps1`. Windows amd64 and Linux amd64 tests passed; Windows and Linux ARM64 packages compiled without runtime testing. MSI metadata reports ProductVersion `0.1.5`; both DEBs report Version `0.1.5` and their target architecture. Visual validation of the 720 by 600 minimum client area at 150% scaling and a live MSI upgrade from `0.1.4` remain outstanding.

After pinning published core `v0.1.0-beta.5`, the full four-package script completed again. Windows amd64 and Linux amd64 `core-update-test` passed; both ARM64 targets compiled and packaged without runtime testing. The published manifest signature verified with the pinned key, and its four ZIP hashes agreed with `SHA256SUMS`. Extracted MSI and DEB core payload hashes match the verified archives for each architecture. Both MSI files report ProductVersion `0.1.5` and retain the Bimeron UpgradeCode; both DEBs report Version `0.1.5` and the correct architecture. A live GUI-driven update to `beta.5`, GUI visual validation, installer upgrade testing, and ARM64 runtime checks remain outstanding.

The local `0.1.4` build produced all four packages with `scripts/package-all.ps1`. Windows amd64 and Linux amd64 tests passed; Windows and Linux ARM64 packages compiled without runtime testing. MSI metadata reports ProductVersion `0.1.4`; both DEBs report Version `0.1.4` and their target architecture. Visual checks at 100% and 150% scaling and a live MSI upgrade from `0.1.3` remain outstanding.

The local `0.1.3` build produced all four packages with `scripts/package-all.ps1`. Windows amd64 and Linux amd64 tests passed; both ARM64 targets compiled and packaged without runtime testing. Both DEBs report Version `0.1.3` and their target architectures. Windows MSI upgrade and theme appearance on a Windows 11 device still require manual validation.

The local `0.1.2` build produced all four packages. Windows amd64 and Linux amd64 tests passed; Windows and Linux ARM64 packages compiled without ARM64 runtime testing. MSI metadata reports ProductVersion `0.1.2` and the unchanged UpgradeCode `{E93DE42D-1F4F-4227-8056-1086581CCE51}`. Both DEBs report Version `0.1.2` and their target architecture. A live `0.1.1` → `0.1.2` MSI upgrade on the Windows test VM replaced the GUI executable, preserved the installed core service executable and running service, and left VPN connected. The unattended install closed the GUI; reopen it for visual confirmation. DEB upgrade behavior and ARM64 runtime remain untested.

AppImage, `setup.exe`, WinGet manifests and APT repositories are not currently supported. They should not be considered part of the release process.

## Purpose of directories

All directories are generated locally and excluded from Git:

- `build/<platform>-<architecture>` - CMake cache, object files and intermediate compilation results;
- `stage/<platform>-<architecture>` - the exact file tree that is installed by the corresponding package;
- `dist` - only ready-made `.msi` and `.deb` intended for publication;
- `.tools/wix` - automatically downloaded portable WiX Toolset;
- `.tools/core` - downloaded and verified core release archives and extracted payloads;
- `.tools/geodata` - downloaded and verified default country and site databases (`<tag>/geoip.dat`, `geosite.dat`, generated `release.json` and `SOURCE.txt`);
- `/tmp/bimeron-desktop-packages` inside WSL/Linux - temporary CPack platform for DEB.

`build` and `stage` are not published and should not be included in the installer as separate directories. `dist` should not contain `_CPack_Packages`, unpacked payloads or old Bimeron packages. The full Windows script clears old Bimeron packages before building. `-WindowsOnly` also clears them and leaves two MSI files. The Linux script replaces old Linux DEBs but leaves any existing MSI files; check their versions before publishing a combined set.

## Core release inputs

Both packaging scripts use the pinned Bimeron Core version in `cmake/core-release.cmake`. Core `v0.6.1` includes the required `-source` helper. Verify cached candidates again against the published assets before tagging Desktop. The executable hashes also pin the corresponding repair broker copies. `scripts/fetch-core.cmake` verifies the pinned archives on Windows and Linux, including cached release ZIPs. A sibling core checkout is not required. The version, its full commit (`BIMERON_CORE_REVISION`) and the hashes must be updated together when upgrading core. About uses the pinned version and commit to tell the bundled release from development Core builds; see [Core build identity](dev/core-identity.md).

Acceptance criteria: a clean checkout can build the two DEBs on native Linux without PowerShell or WSL; Windows with WSL can build all four packages; Windows without WSL can build two MSI packages with `-WindowsOnly`; an archive that fails the pinned hash check cannot be packaged. Each installed core binary must match the verified published archive for its architecture.

Expected input files:

| Build | Bimeron Core | Additional files |
|---|---|---|
| Windows amd64 | `.tools/core/windows-amd64/bimeron.exe` | `wintun.dll`, licenses |
| Windows ARM64 | `.tools/core/windows-arm64/bimeron.exe` | ARM64 `wintun.dll`, licenses |
| Linux amd64 | `.tools/core/linux-amd64/bimeron` | third-party notices |
| Linux arm64 | `.tools/core/linux-arm64/bimeron` | third-party notices |

When core is present, the build bundles it as `bimeron-core.exe` on Windows or `bimeron-core` on Linux. The GUI looks for this exact name. GUI-only builds can omit core; package builds use `BIMERON_REQUIRE_CORE=ON` and fail if any required payload file is missing.

The fetch script checks cached archive hashes on every run, downloads missing or changed archives, verifies the pinned SHA-256, extracts them, and checks required files. A clean checkout needs access to GitHub. With verified archives already in `.tools/core`, the fetch step can run offline. The installer does not download core. Separately, a GUI built with a trusted production release key can download signed core updates at runtime; see [Signed core service updates](core-updates.md).

## Third-party notices

`THIRD_PARTY_NOTICES.txt` combines the bundled Core notices (when available) with
the full flag-icons v7.3.2 MIT license and copyright. The file is beside the GUI
in the Windows MSI and portable build output and under
`/usr/share/doc/bimeron-desktop/` in the DEB. The flags have no separate license
file in the distributed payload.

## Default country and site databases

Packages ship Loyalsoldier's `v2ray-rules-dat` `geoip.dat` and `geosite.dat` as the default selection. Bimeron does not author them; they are GPL-3.0 data used unmodified. `cmake/geodata-release.cmake` pins the release tag and one SHA-256 per file; update the tag and both values together from the release's `*.dat.sha256sum` assets, never from a floating `latest` URL. `scripts/fetch-geodata.cmake` downloads both files into `.tools/geodata/<tag>/`, verifies them against the pins (a verified cache works offline), and writes `release.json` (`{"tag":"<tag>"}`) and `SOURCE.txt` (author, release, source URL and license). The upstream `LICENSE` is vendored in `third_party/loyalsoldier-v2ray-rules-dat/LICENSE` from commit `9a1fbf47e0a1f673eac87ebe90178db5ecd7d21c` (Git blob `f288702d2fa16d3cdf0035b15a9fcbc552cd88e7`).

The packaging scripts run the fetch step and configure with `BIMERON_REQUIRE_GEODATA=ON` and an explicit `BIMERON_GEODATA_ROOT=.tools/geodata`; configuration then fails on a missing file or a hash mismatch. Without the files (CI, GUI-only builds) the databases are simply not installed. The files are installed explicitly, never copied into the shared build output directory: `<install>\geodata\` on Windows and `/usr/share/bimeron/geodata/` in the DEB, each with `LICENSE.txt` beside them. The application reads them from that directory (overridable with `BIMERON_BUNDLED_GEODATA` for tests) and, while it runs, checks Loyalsoldier for newer releases once a day; downloaded releases go to the per-user application data directory as before. The installer itself downloads nothing.

### Updating the bundled core version

1. Inspect the desired published release of `bimeron/bimeron-core` and its `SHA256SUMS` file. Confirm it contains Windows and Linux archives for amd64 and arm64 with the expected binaries, Wintun files and licenses.
2. Update the executable pins together with the archive pins after verified extraction (including candidate re-freezes). Change the tag, its full 40-character lowercase commit in `BIMERON_CORE_REVISION` and four matching SHA-256 values in `cmake/core-release.cmake`. The commit is the `revision` reported by the release binary's `version` command and must equal the tag's commit. Verify that the published helper supports `-source`, then set `BIMERON_CORE_RELEASE_SUPPORTS_SOURCE_UPDATE` to `TRUE`. Update the repository URL, target lists or filenames there only if the release format changed. Do not use a floating `latest` URL; prereleases may not be returned by GitHub's latest-release endpoint.
3. Fetch on both platforms, or run the full package scripts. Check that the extracted core binaries and Wintun DLLs match their target architectures. A package configuration with the default core root runs the pinned binary's `version` command when it can execute on the build host (Windows amd64 and Linux amd64 on the usual hosts) and fails if the reported revision differs from `BIMERON_CORE_REVISION`; ARM64 payloads that cannot run there rely on the archive hashes. Local candidate roots skip this check.
4. Build all four packages and verify their payloads and metadata using the review steps below. Record the chosen core tag in the release notes. A core release does not change an already installed desktop package automatically. Outside package installation, the installed service can be updated independently from a compatible signed release after the user confirms installation.

### Signed service updates

The GUI trusts the Ed25519 public keys for `bimeron/bimeron-core` update manifests that `cmake/core-update-keys.cmake` pins in `BIMERON_CORE_UPDATE_PINNED_KEYS`. Each entry is `<key_id>:<standard-base64 32-byte public key>`. Desktop 0.3.1 pins three keys: the software key published with `v0.1.0-beta.3` (`bk6SfABmDG88uhUupYT+ia6dtSrpHbnGaBCfYvihJF0=`, key ID `7370a2d8cf890e5e`), YubiKey A (`e6fb20d55656904a`, primary signer from Core `v0.4.0-beta.3`) and YubiKey B (`095d295f5fe9a4e2`, backup signer). See [the trust set and signing policy](core-updates.md#desktop-031-trust-set-and-signing-policy). Private keys are never included. Configuration derives every key ID exactly as Core does: lowercase hex of the first 8 bytes of SHA-256 over the raw 32-byte key. It fails when a recorded ID differs, so a configured key ID is never trusted on its own. It also fails on a malformed entry (anything other than canonical standard base64 of exactly 32 bytes, a malformed ID, an empty entry), a duplicate key or a duplicate key ID, and prints the trusted key IDs. During a signing key rotation the list holds the current key and one or more successors; see [the rotation procedure](core-updates.md#signing-key-rotation).

Cache behaviour: the pinned list is never written to the CMake cache, so an existing build directory always follows the pinned list of its checkout, including keys added later. `BIMERON_CORE_UPDATE_PUBLIC_KEYS` is an optional override, a CMake list of `[<key_id>:]<public key>` entries validated the same way. It exists only when passed explicitly with `-D` or `-C`, stays cached until removed with `-U BIMERON_CORE_UPDATE_PUBLIC_KEYS`, and configuration warns while it is in effect. An empty override disables signed updates. The former single-key cache string `BIMERON_CORE_UPDATE_PUBLIC_KEY` is no longer read: a cached value equal to its former default is removed automatically; any other cached value, including an old empty override, fails configuration until it is removed with `-U BIMERON_CORE_UPDATE_PUBLIC_KEY` (pass a list override as well to keep a non-pinned choice). A stale single key therefore cannot silently replace the list. Package configuration (`BIMERON_REQUIRE_CORE=ON`) requires exactly the pinned list unless `BIMERON_LOCAL_UPDATE_TESTING=ON`, so neither an empty nor a leftover override can enter a release package. `core-update-keys-test` runs `tests/CoreUpdateKeysTest.cmake`: key ID vectors, malformed and duplicate entries, ID mismatches, and real cache transitions in fixture build directories under the build tree, including a directory configured with the former single-key entry. `core-update-test` checks that the verifier derives the same IDs as configuration for the configured keys.

Desktop 0.3.2 package scripts pinned Core `v0.4.0` from commit `67a7ad97c0740dd4b2903ba58abe491de81ef95c`, with `-source` support. Published Desktop `0.3.0` packages used Core `v0.4.0-beta.1` at `5fcadd7129613afef557a0cc4c9fffcb856203e8`. An older installed service can be replaced by the new bundled helper. The GUI refuses direct updates when its bundled helper lacks `-source` or its package path is writable by ordinary users. Published Desktop `0.2.0` packages used Core `v0.3.0-beta.2` at `66d84d8f4dcfc6ada625eb11894b19feea51b7ba`; earlier `0.2.0` candidates used published Core `v0.2.0-beta.1` at `6e0c171505be8e349d5f42570f7ceb3e50ac6697`; earlier local packages bundled `v0.1.0-beta.3` at `ff489b8ee0a0f4394f381d5273d6a3d92dab48c1`, whose service-update compatibility excludes GUI `0.1.5`.

The `ff489b8` prepared files were published without rebuilding. The downloaded GitHub assets matched the prepared bytes, the signed manifest, and `SHA256SUMS`. The GUI verified the exact manifest signature and extracted all four desktop archives. At that time, `cmake/core-release.cmake` pinned the four hashes of those published ZIPs. A normal package build must reset `BIMERON_CORE_ROOT` to `.tools/core` so a cached local override cannot package an older candidate. The four GUI `0.1.1` packages built after this correction contain core `ff489b8`; MSI and DEB payload hashes match the published binaries.

Local verification on Windows with WSL: the full four-package script completed; Windows amd64 and Linux amd64 `core-update-test` passed; both ARM64 targets compiled but were not run on ARM64 hardware. MSI extraction and DEB payload inspection matched the published core binaries. The package key was present in all four CMake caches, an empty-key package configuration failed, and the clean staging trees contained no test executable or library. A separate Windows 10 VM successfully updated a running old service to published `v0.1.0-beta.3` through GUI `0.1.1`; see `docs/core-updates.md`. Installer UI, a live GUI package upgrade, wrong-digest rejection, and IPC-failure rollback still require separate manual checks.

The GUI checks GitHub Releases, verifies `update-manifest.json.sig` against the exact bytes of `update-manifest.json`, checks release compatibility, then verifies and extracts the selected archive. It elevates only the protected core binary from the installed MSI/DEB and passes the downloaded executable as data with `service update -source <absolute-path> -version <version> -sha256 <executable-sha256>` using UAC or `pkexec`/WSL. The bundled core copies and verifies it before replacing the service. This update does not replace Wintun. The GUI reconnects the same active VPN profile after a successful service update and verified IPC hello. `docs/core-updates.md` defines the selection and failure policy. The GUI vendors Monocypher 4.0.2 for Ed25519 and miniz 3.0.2 for ZIP extraction; their licenses are included in each package.

## Environment requirements

### Windows

Current presets are designed for:

- Windows 10/11;
- PowerShell 7 or Windows PowerShell with support for the script used;
- CMake 3.25 or later for the schema-6 presets (manual configuration requires 3.21);
- Visual Studio Build Tools 2026 with C++ toolchain installed in `C:/Program Files (x86)/Microsoft Visual Studio/18/BuildTools`;
- Qt 6.8.3:
  - x64: `C:/Qt/6.8.3/msvc2022_64`;
  - ARM64: `C:/Qt/6.8.3/msvc2022_arm64`;
- host tools for ARM64: `C:/Qt/6.8.3/msvc2022_64`;
- WSL with a Debian/Ubuntu-compatible distribution for the four-package Windows script;
- access to GitHub when the pinned core archives or WiX 3.14.1 are not cached locally.

WiX does not need to be installed globally. `scripts/package-all.ps1` downloads the official WiX 3.14.1 archive in `.tools/wix` and adds it to `PATH` for the current process only.

If Visual Studio/Qt versions or paths change, you must first update and check `CMakePresets.json`, then this document.

### Linux/WSL

Linux release DEBs use Ubuntu 22.04 with system Qt 6.2 and GCC 11 as the runtime ABI baseline. The Linux presets are designed for an amd64 build host at that baseline. They build amd64 natively and cross-compile arm64. For this host you need at least:

```bash
sudo apt update
sudo apt install cmake ninja-build g++ qt6-base-dev qt6-base-dev-tools \
  qt6-translations-l10n qt6-qpa-plugins libgl1-mesa-dev pkg-config libsecret-1-dev dpkg-dev fakeroot
```

For ARM64 cross-compilation you additionally need:

```bash
sudo dpkg --add-architecture arm64
sudo apt update
sudo apt install gcc-aarch64-linux-gnu g++-aarch64-linux-gnu \
  qt6-base-dev:arm64 libsecret-1-dev:arm64
```

The specific set of Qt multiarch packages may differ between Debian/Ubuntu versions. The main requirement of the preset: the ARM64 CMake configuration of Qt must be located through `/usr/lib/aarch64-linux-gnu/cmake`, and the `aarch64-linux-gnu-gcc` and `aarch64-linux-gnu-g++` compilers must be available in `PATH`.

Shell scripts are checked out with LF line endings through `.gitattributes`, including on Windows hosts configured with `core.autocrlf=true`; WSL Bash requires this for `scripts/package-linux.sh`.

The two-DEB script has not been configured for a native arm64 host. On that host, use a suitable toolchain and adjust the presets before relying on the result.

## Choose a build command

Run these commands from the repository root:

| Host and result | Command | Expected `dist` contents on a clean checkout |
|---|---|---|
| Windows with WSL, four packages | `./scripts/package-all.ps1` in PowerShell | Two MSI and two DEB |
| Windows without WSL, Windows packages | `./scripts/package-all.ps1 -WindowsOnly` in PowerShell | Two MSI |
| amd64 Debian/Ubuntu, Linux packages | `bash scripts/package-linux.sh` | Two DEB |

The scripts fetch core, explicitly configure CMake with `BIMERON_CORE_ROOT=.tools/core` and `BIMERON_REQUIRE_CORE=ON`, build, clear the target staging tree, stage and package. Explicitly setting the root prevents an earlier local candidate override cached in a build directory from entering a normal package; clearing the staging tree removes stale files from earlier manual installs. Package configuration rejects a cached Core update key override, including an empty one; remove it with `-U BIMERON_CORE_UPDATE_PUBLIC_KEYS`. For local candidate testing, configure the four presets manually with `BIMERON_CORE_ROOT` pointing to the verified payload. Run `cmake --preset <preset>` and `cmake --build --preset <preset>` without fetching core only when you want a GUI-only development build. If the same build directory was previously configured for packaging, pass `-DBIMERON_REQUIRE_CORE=OFF` to reconfigure it for GUI-only work.

## Complete build of all packages

From the repository root in PowerShell:

```powershell
./scripts/package-all.ps1
```

The default Windows script requires WSL and a working Linux distribution. It checks that requirement before touching `dist`. Without WSL, run `./scripts/package-all.ps1 -WindowsOnly` to build the two MSI packages. That mode fetches only the Windows core archives and leaves only the two MSI packages in `dist`. Build the DEBs on a Linux machine with `scripts/package-linux.sh`; if publishing all four together, copy its two finished DEBs into the Windows `dist` directory and verify that all four packages have the intended desktop and core versions.

The script performs the following process:

1. checks WSL unless `-WindowsOnly` was requested, then fetches and verifies the required core archives;
2. creates `dist` and removes old Bimeron `.msi`, `.exe` and `.deb` packages;
3. downloads portable WiX if necessary;
4. configures, builds and stages Windows amd64 and ARM64 with `BIMERON_REQUIRE_CORE=ON`, rejects any staged EXE/DLL with a mismatched PE architecture, then packages;
5. unless `-WindowsOnly` was requested, runs `scripts/package-linux.sh` in WSL for the two DEBs;
6. removes temporary `dist/_CPack_Packages` and displays the finished packages.

On native Linux, build both DEBs from the repository root with:

```bash
bash scripts/package-linux.sh
```

This fetches and verifies only the Linux core archives, builds both architectures and copies the final DEBs from `/tmp/bimeron-desktop-packages` into `dist`. It requires the Linux toolchains and Qt packages listed above; it does not require PowerShell or WSL. The script replaces old Linux DEBs in `dist` after both new packages are built.

If there is any error, the script ends and should not be considered a successful release. The full Windows script checks WSL and core downloads before clearing `dist`; later failures can leave only some new packages. The Linux script keeps existing `dist` files until both DEBs have been built, but a failure can still leave temporary packages under `/tmp`.

## Building one configuration

Fetch core first with `cmake -DBIMERON_CORE_PLATFORM=windows -P scripts/fetch-core.cmake` on Windows or `cmake -DBIMERON_CORE_PLATFORM=linux -P scripts/fetch-core.cmake` on Linux. Add `-DBIMERON_REQUIRE_CORE=ON` to the `cmake --preset` configure command for package builds. The commands below assume the core files have already been fetched. Each package configure also requires explicit `-DBIMERON_REPAIR_BROKER=<absolute .tools/core/target/bimeron(.exe)>` and `-DBIMERON_REPAIR_BROKER_SHA256=<SHA-256 of that executable>` arguments; append both to the configure commands below. The scripts supply these automatically.

The default payload directory is `.tools/core`. If it must be elsewhere, pass the same absolute `-DBIMERON_CORE_ROOT=<path>` to the fetch command and the CMake configure command. The automated package scripts use the default directory.

For offline package-content verification with a local Xray candidate, verify its manifest before configuring. Pass its absolute root as `BIMERON_CORE_ROOT`, supply a reviewed target-architecture repair broker and its hash, and use fresh build, stage and CPack output directories. An unpublished candidate whose broker differs from the release pin uses `BIMERON_REQUIRE_CORE=OFF` for this assembly check. Use a candidate-specific CPack filename and verify the extracted files against the manifest. Keep `BIMERON_REQUIRE_CORE=ON` for release packaging.

Core payloads with embedded Xray supply the Xray license in the bundled third-party notices or in `XRAY-LICENSE.txt`. The service launches the Core executable in a restricted process. If the standalone license is present, the MSI installs it beside the bundled Core CLI and the DEB installs it in `/usr/share/doc/bimeron-desktop`. Verify the exact Core binary and notice or license bytes in the extracted package. Embedded Xray uses the same Core executable for the repair broker and needs no separate worker. Legacy payloads may supply an external worker with the standalone license, in which case CMake stages the worker beside Core. See the [Desktop #103 qualification contract](dev/xray-json-subscriptions.md#desktop-adapter-acceptance) for separately attested local package inputs and runtime checks.

### Windows amd64

```powershell
cmake --preset windows-amd64-release -DBIMERON_REQUIRE_CORE=ON
cmake --build --preset windows-amd64-release
cmake --install build/windows-amd64 --config Release
cpack --preset windows-amd64-release -C Release
```

### Windows ARM64

```powershell
cmake --preset windows-arm64-release -DBIMERON_REQUIRE_CORE=ON
cmake --build --preset windows-arm64-release
cmake --install build/windows-arm64 --config Release
cpack --preset windows-arm64-release -C Release
```

To manually launch `cpack`, WiX 3 must be available in `PATH`. Run `package-all.ps1 -WindowsOnly` to prepare it without WSL, or temporarily add `.tools/wix` to `PATH` of the current PowerShell session.

### Linux amd64

```bash
cmake --preset linux-amd64-release -DBIMERON_REQUIRE_CORE=ON
cmake --build --preset linux-amd64-release
cmake --install build/linux-amd64
cmake -DBIMERON_LINUX_EXECUTABLE="$PWD/build/linux-amd64/bimeron-desktop" -P scripts/verify-linux-abi.cmake
cpack --preset linux-amd64-release
```

### Linux ARM64

```bash
cmake --preset linux-arm64-release -DBIMERON_REQUIRE_CORE=ON
cmake --build --preset linux-arm64-release
cmake --install build/linux-arm64
cmake -DBIMERON_LINUX_EXECUTABLE="$PWD/build/linux-arm64/bimeron-desktop" -P scripts/verify-linux-abi.cmake
cpack --preset linux-arm64-release
```

The manual Linux `cpack` commands create packages in `/tmp/bimeron-desktop-packages`, not directly in `dist`. Copy the finished DEB to `dist` after inspecting it, or use `scripts/package-linux.sh` to do that automatically. Staging on the Linux filesystem prevents a Windows filesystem mounted in WSL from reporting `0777` permissions for DEB contents.

## Windows MSI content

The Windows-only `BIMERON_EXPERIMENTAL_RECOVERY_PROOF` build option is off
by default. It selects the service-assisted v3 path for local integration.
Enabling it alone cannot authorize recovery. The independent recovery pair
pin is intentionally absent until an approved working pair exists. Do not
use a diagnostic broker pin as a recovery pin. See [guarded repair](guarded-repair.md).

The CI-only `local-socks-store-smoke.exe` shares the GUI output directory but
must stay out of both MSI packages. The install rule excludes it explicitly.
Exclude the `retained-image-*` directories left by installer identity tests
as well. Before CPack runs, the Windows packaging script permits only
`bimeron-desktop.exe`, `bimeron-core.exe` and `repair/bimeron-repair.exe`
as staged executables. Keep the smoke target available to CI on both platforms.

The `stage/windows-amd64` or `stage/windows-arm64` tree is the source of the MSI content. Next to `bimeron-desktop.exe` are installed:

- `bimeron-core.exe` of the same architecture;
- `repair/bimeron-repair.exe`, with adjacent architecture-matched `wintun.dll` and `WINTUN-LICENSE.txt`;
- `wintun.dll` of the same architecture;
- necessary DLLs and Qt plugins;
- architecture-matched MSVC redistributable DLLs, copied from the installed Visual Studio toolchain (`VCRUNTIME140_1.dll` is x64-only; the ARM64 redist directory's unused x64 compatibility copy is excluded);
- `translations/qt_ru.qm` for localized Qt buttons and dialogs;
- `WINTUN-LICENSE.txt`;
- `CORE-LICENSE.txt`;
- `THIRD_PARTY_NOTICES.txt`.
- `MONOCYPHER-LICENSE.txt` and `MINIZ-LICENSE.txt`;
- `QT-NOTICE.txt`, `QT-LGPL-3.0.txt` and `QT-GPL-3.0.txt` for the deployed Qt libraries (LGPL-3.0; see `third_party/README.md`);
- `geodata\geoip.dat`, `geodata\geosite.dat`, `geodata\release.json`, `geodata\SOURCE.txt` and `geodata\LICENSE.txt` (pinned Loyalsoldier databases, GPL-3.0).

The install rule excludes linker .lib and .exp files and every file matching `*-test*` (all test executables, such as `core-update-test.exe`, `developer-mode-test.exe`, `profile-vless-test.exe`, `geodata-download-test.exe`, `geodata-selection-test.exe` and `offline-ikev2-failure-test.exe`, plus any linker byproducts) from the MSI even though they share the Visual Studio output directory with the GUI. Name every new test target `*-test` so this rule covers it; no shipped file may match that pattern. Use a fresh `stage/upgrade-windows-*` prefix for local upgrade-test packages so previously staged test artifacts cannot survive an incremental install.

Wintun is not downloaded during installation or application launch: the required `wintun.dll` is included in the MSI in advance. ARM64 MSI uses the DLL from the ARM64 core release archive.

Installer:

- has an English interface;
- registers the product under the name `Bimeron`;
- offers installation directory;
- shows page `Additional options`;
- by default creates a shortcut in the Start menu;
- by default does not create a shortcut on the desktop;
- by default launches Bimeron after successful installation;
- uses the Bimeron-specific persistent `CPACK_WIX_UPGRADE_GUID` needed to update an existing Bimeron installation.

The MSI must default to `C:\Program Files\Bimeron\` and must not detect an unrelated RouteLine installation as an upgrade. An older local MSI accidentally reused RouteLine's upgrade GUID and offered `C:\Program Files\RouteLine\`; do not install that package. Bimeron has no published desktop releases, so the GUID was replaced before its first release. Do not change the new GUID after release: a different GUID makes Windows treat the package as a different product. A disposable Windows Sandbox test confirmed that the specific local `0.1.0` MSI replaces the bundled core when installed over the cached installed `0.1.0` MSI. GUI `0.1.1` also replaces it and has a higher ProductVersion, providing a clear package upgrade on Windows and Debian.

Package removal does not own the Core service. Uninstalling the MSI or removing the DEB leaves the installed `BimeronCore` service (Windows: `C:\Program Files\Bimeron Core`) running and keeps user profiles and settings; this matches 0.2.0 and was observed on Windows ARM64 during 0.3.0 acceptance. To remove the service, run `bimeron-core service uninstall` elevated before removing the package. Release notes state this.

The `v0.1.5` GitHub pre-release distributes unsigned MSI packages with an explicit warning that Windows may show an unknown-publisher prompt. A future signed release requires a code signing certificate and a separate secure `signtool` step; the certificate and private key must not be stored in the repository.

## Linux DEB contents

DEB installs:

```text
/usr/bin/bimeron-desktop
/usr/bin/bimeron-core
/usr/libexec/bimeron/repair/bimeron-repair
/usr/share/applications/bimeron.desktop
/usr/share/icons/hicolor/64x64/apps/bimeron.png
/usr/share/doc/bimeron-desktop/THIRD_PARTY_NOTICES.txt
/usr/share/doc/bimeron-desktop/CORE-LICENSE.txt
/usr/share/doc/bimeron-desktop/MONOCYPHER-LICENSE.txt
/usr/share/doc/bimeron-desktop/MINIZ-LICENSE.txt
/usr/share/doc/bimeron-desktop/LOYALSOLDIER-GEODATA-LICENSE.txt
/usr/share/bimeron/geodata/geoip.dat
/usr/share/bimeron/geodata/geosite.dat
/usr/share/bimeron/geodata/release.json
/usr/share/bimeron/geodata/SOURCE.txt
/usr/share/bimeron/geodata/LICENSE.txt
```

The Linux window uses the bundled PNG icon (Qt's system ICO image plugin is not guaranteed to be installed) and declares the `bimeron` desktop file name so the dock can match the window to `bimeron.desktop`.

In Settings, `Start Bimeron with Linux` enables application launch at user login by writing `bimeron.desktop` to the user's XDG autostart directory (`~/.config/autostart` by default). Disabling it removes that file. The checkbox reflects the file's presence and reports write errors. Autostart launches the GUI with `--autostart`, which keeps the window hidden when a system tray is available; clicking the tray icon opens it. If the configured startup profile exists, the normal auto-connect flow still connects it. A manual launch opens the window, including when the application is already running. Existing Bimeron autostart entries are updated to the quiet launch command when Settings opens. This is separate from the system service boot setting.

Qt does not nest in DEB. The package declares system dependencies:

```text
libqt6widgets6 (>= 6.2)
libqt6network6 (>= 6.2)
qt6-translations-l10n
iproute2
nftables
pkexec
systemd
```

Because of this, the package is designed for Debian/Ubuntu-like systems with Qt 6, systemd and `pkexec` available. Depend on `pkexec` directly: Ubuntu 25.04 has it but no installable `policykit-1` package. Core is included inside DEB and is not downloaded after installation. The default databases are included as well; only the application's daily update check may replace them later, per user.

Acceptance criterion: `apt-get -s install ./bimeron-desktop-<version>-linux-amd64.deb` resolves dependencies on Ubuntu 25.04, and installation leaves both desktop and core executables available.

Installation and update:

```bash
sudo apt install ./bimeron-desktop-<version>-linux-amd64.deb
```

or:

```bash
sudo dpkg -i bimeron-desktop-<version>-linux-amd64.deb
sudo apt-get install -f
```

A package with a higher version upgrades the installed package `bimeron-desktop`. User settings are located outside `/usr` and are not deleted during a regular update.

DEB is not yet subscribed or published to the APT repository. A typical APT signature refers to the repository's metadata; it should be designed in conjunction with the future publication process.

## Review before publishing

The separate `native-arm64-050.yml` workflow runs once per push to `release/desktop-0.5.0`. It checks the public 0.4.1 ARM64 packages and installed GUI and CLI against the reviewed release hashes on Ubuntu 22.04 ARM and Windows 11 ARM. It checks executable architecture, starts the CLI and the GUI in visual-check mode, then builds and runs CTest for the branch. These source tests do not establish acceptance of the final 0.5.0 package bytes. The workflow has read-only repository access and publishes no artifacts.

GitHub Actions `Desktop CI` runs on pushes, pull requests and manual dispatch. It configures and compiles the GUI for Windows amd64 and ARM64 (MSVC 2022 and Qt 6.8.3; ARM64 cross-compiles on an x64 runner) and Linux amd64 and arm64 (Ubuntu 24.04 and system Qt 6). CI does not download core, create installation packages or publish them. It also runs CTest on native Windows x64 and both native Linux runners. Windows ARM64 remains cross-compile-only. On Windows ARM64, CI sets `BIMERON_DEPLOY_QT=OFF` because the ARM64 deployment tool cannot run on the x64 runner. Local package builds use the default `ON`. Deployment passes the selected target Qt installation through `--qtpaths`, so an x64 host tool deploys ARM64 Qt for an ARM64 build. `--no-compiler-runtime` leaves MSVC runtime installation to CMake's architecture-specific redistributable rule. After correcting an earlier deployment architecture, remove stale DLLs from that configuration's generated output and clear its staging tree before rebuilding; inspecting only the GUI executable is insufficient. Without downloaded core, CMake uses CPack's default license text while configuring CI; package builds require the actual core notices and licenses.

`ctest` runs `profile-vless-test`, covering profile preservation, atomic replacement, permissions/DACLs, relative-reference import refusal, and secret redaction as well as existing protocol round trips. It uses Qt's offscreen platform on Linux and the Windows platform plugin on Windows. Running a Windows test executable with `QT_QPA_PLATFORM=offscreen` outside CTest requires `QT_QPA_PLATFORM_PLUGIN_PATH`; see [the offline native IKEv2 section](#offline-native-ikev2-build-integration). Set `BIMERON_VLESS_CORE` to a VLESS-capable core CLI path to additionally validate each generated profile against the core. Set `BIMERON_HYSTERIA2_CORE` for Hysteria2 validation and `BIMERON_PRESERVATION_CORE` to the exact reviewed newer CLI for SS2022, plugin, wrapper, and opaque-source preservation fixtures. Set `BIMERON_PROBLEMS_CORE` to a Core implementing `docs/ERRORS.MD` to check the error catalog and structured validation problems against it; without it, the problem presentation fixtures use an injected catalog. These variables are for local contract testing and do not affect packages.

`core-identity-test` covers the About classification of release, development and unknown Core builds against the pinned version and commit, including the validation CLI suffix. It needs only Qt Core and no Core executable.

`core-updater-staging-test` covers postponed Core updates ([Postponed updates](core-updates.md#postponed-updates)): keeping a verified staged executable, installing it without another download, its SHA-256 re-check, each invalidation, and the postpone/discard decision table in `src/CoreUpdateStaging.h`. It compiles `CoreUpdater` with `BIMERON_CORE_UPDATER_TESTING`, which adds an in-memory fetcher, platform override and runtime trust list, and signs fixtures with an ephemeral key generated at test runtime. It uses no network, Core executable, service or elevation, and the production build has no such hooks.

`control-identity-test` covers the [control server identity](control-server-identity.md) decisions: endpoint classification, service and console daemon pipe policies, and the Unix runtime directory, socket and peer credential checks. It also observes a pipe or socket it creates itself, so it needs Qt Core (plus `advapi32` on Windows) and no Core executable or service. Only `developer-mode-test` defines `BIMERON_CONTROL_FIXTURE_ENDPOINTS`, which lets private fixture endpoints bypass the production endpoint allowlist; the GUI target has no such switch. That target's `--control-probe`, `--control-squat` and Windows `--control-hold` options are manual VM helpers and are not registered with CTest.

`developer-mode-test` checks session activation/restart, local IPC routing and peer-process rejection, canceled requests, and invalid executable handling. It uses isolated settings and the offscreen platform on Linux, never elevates or changes the installed service. On Windows its Add-profile Paste fixture writes the real session clipboard: it retries the write for up to 5 seconds, restores the previous clipboard content, and fails with `Fixture could not write the system clipboard` when another process keeps the clipboard open, separately from a dialog that does not react. Real elevated daemon switching still requires integration checks. The session-only Development tab accepts a local Core executable at runtime without changing the bundled package payload; see [developer mode](developer-mode.md).

MSVC builds `developer-mode-test` with `/bigobj` to accommodate the combined
connection, profile and subscription fixtures on ARM64.
The same executable includes `ConnectionManagementTest.h` fixtures for authoritative
startup state, profile stop/cleanup/start ordering, ambiguous start and stop
timeouts, instance and session changes, dropped events, cursor recovery, monotonic
speed resets, asynchronous CLI cancellation/rejection, update restoration and
explicit quit policy. Transport fixtures cover fragmented/malformed/oversized
responses, correlation/version failures and the 16 KiB request bound. They use
private local endpoints and the test executable as a validation CLI, not the
installed Core or system network. Test extensions require no additional build
target or package payload. See [connection management](connection-management.md)
for the runtime and separately authorized live-check boundaries.

`offline-ikev2-failure-test` links only Qt Core and runs the disconnected
header-only parser from [the offline failure parser](dev/ikev2-offline-error-parser.md)
against `tests/fixtures/ikev2-error-draft-v1.json` and
`tests/fixtures/ikev2-error-raw-addendum-v1.json`, passed as absolute source-tree
paths. It verifies both fixture SHA-256 values, so `.gitattributes` marks them
`-text` to keep checkout bytes exact under `core.autocrlf=true`. It needs no
platform plugin, network, Core or native API and adds no package payload; the
parser is not wired into Transport, Session, UI or capabilities.

`msi-inventory-test` runs the standard-library unit tests for
`scripts/msi_inventory.py` against saved projection fixtures. It needs a Python 3
interpreter found by CMake (GitHub's Ubuntu 24.04 and Windows runners provide one;
CI requires it with `BIMERON_REQUIRE_PYTHON_TESTS=ON`),
opens no MSI database and adds no package payload; see
[Optional offline MSI inventory](#optional-offline-msi-inventory).

After the complete script, `dist` should have exactly four current files:

```text
bimeron-desktop-<version>-linux-amd64.deb
bimeron-desktop-<version>-linux-arm64.deb
bimeron-desktop-<version>-windows-arm64.msi
bimeron-desktop-<version>-windows-amd64.msi
```

Minimal Git and name checking:

```powershell
git status --short
Get-ChildItem dist -File | Sort-Object Name | Select-Object Name, Length
```

Validate DEB metadata on Linux or in WSL:

```bash
dpkg-deb -I dist/bimeron-desktop-<version>-linux-amd64.deb
dpkg-deb -c dist/bimeron-desktop-<version>-linux-amd64.deb
dpkg-deb -I dist/bimeron-desktop-<version>-linux-arm64.deb
dpkg-deb -c dist/bimeron-desktop-<version>-linux-arm64.deb
```

Check the DEB architecture (`amd64` or `arm64`), desktop version, dependencies, paths and executable rights of both binaries. Compare each staged core binary, Wintun DLL and license with the extracted file under `.tools/core/<platform>-<architecture>`. Compare the staged `geodata` files with `.tools/geodata/<tag>/` and their SHA-256 with `cmake/geodata-release.cmake`. For MSI, manually check a clean install and an upgrade from a previous version on the appropriate architecture, all three `Additional options` page options, launching the application, closing the installer, and uninstalling the program. MSI creation alone does not validate installer behavior.

The user performs GUI checks separately; successful compilation does not in itself confirm the correctness of the interface or VPN session.

## Cleaning and reassembly

A normal rerun does not require deleting `build`: CMake updates the changed files. If the toolchain, Qt path, generator or architecture has changed, remove only the specific problematic directory, for example `build/windows-arm64`, then re-run the corresponding preset.

Do not delete the entire working directory or use `git clean -fdx` as a standard cleanup method: this may remove local tools and other untracked data.

## Common errors

### CMake does not find Qt

Check for the path from `CMAKE_PREFIX_PATH` of the corresponding preset. For Windows ARM64 you need both target Qt ARM64 and x64 host tools. For Linux ARM64, check multiarch packages and `/usr/lib/aarch64-linux-gnu/cmake`.

### Core or Wintun not found

Run `cmake -DBIMERON_CORE_PLATFORM=linux -P scripts/fetch-core.cmake` on Linux or use `windows` on Windows, then check the input paths from the table above. Do not replace ARM64 files with x64 versions. Packaging requires all payload files. A GUI-only build can omit core.

### Default databases not found

Run `cmake -P scripts/fetch-geodata.cmake` and check `.tools/geodata/<tag>/`. A hash mismatch means the pinned tag and SHA-256 values in `cmake/geodata-release.cmake` disagree with the downloaded files; update them together. A GUI-only build can omit the databases; reconfigure with `-DBIMERON_REQUIRE_GEODATA=OFF` if the build directory was configured for packaging.

### WSL is not installed

The default `scripts/package-all.ps1` exits before clearing `dist`. Run `./scripts/package-all.ps1 -WindowsOnly` for both MSI packages, and run `scripts/package-linux.sh` on a Linux machine for DEBs.

### WiX or CPack does not create MSI

Run `scripts/package-all.ps1` or `scripts/package-all.ps1 -WindowsOnly` so that WiX is loaded and added to `PATH`. When manually packing, make sure that `candle.exe` and `light.exe` are accessible from the current session.

### Linux files in DEB have permissions `0777`

Do not create DEB directly in the directory on `/mnt/c`. The current configuration specifically uses `/tmp/bimeron-desktop-packages` on the Linux filesystem.

### During Windows build the old GUI is running

Before linking, the script refuses to terminate the GUI if its adjacent local
Core is running (or its path cannot be inspected). Return to the system backend
and quit Development normally before rebuilding; this preserves daemon cleanup.
Otherwise, `scripts/stop-build-app.ps1` completes only the `bimeron-desktop.exe` instance launched from the build directory being updated. The installed application and core service should not terminate with this script.

### Only some of the packages remain in `dist`

The complete script cleans up old packages before building begins. If one of the following steps fails, correct the error and repeat the entire `package-all.ps1`; Don't publish a mixed set of packages from different runs.

## Files defining the process

- `CMakePresets.json` - architectures, toolchain and build directories;
- `CMakeLists.txt` - assembly, install tree, CPack, dependencies and package names;
- `scripts/package-all.ps1` - full orchestration of four packages;
- `scripts/package-linux.sh` - native Linux orchestration of two DEBs;
- `scripts/fetch-core.cmake` - portable core release download and SHA-256 verification;
- `cmake/core-release.cmake` - core release URL, tag, commit, hashes and payload filenames;
- `cmake/core-update-keys.cmake` - pinned Core update public keys and their configure-time validation;
- `scripts/fetch-geodata.cmake` - download and SHA-256 verification of the default databases;
- `cmake/geodata-release.cmake` - default database release tag, hashes and license path;
- `scripts/stop-build-app.ps1` - safe completion of the GUI from a specific build directory;
- `cmake/linux-arm64-toolchain.cmake` — Linux ARM64 cross-toolchain;
- `packaging/windows/options.wxs` - MSI interface and behavior;
- `packaging/linux/bimeron.desktop` — desktop entry Linux;
- `.gitignore` - exclusion of generated directories and local secrets.

SSH profile fixtures can additionally use `BIMERON_SSH_CORE` pointing to Core
`v0.3.0-beta.1` built from `9f527efe0a4959786084675f1ff795edb8a0d910`.
This optional validation path does not change the bundled Core. The existing
connection test executable also covers transient SSH challenge UI and private IPC.
Protocol URI import tests use `BIMERON_PRESERVATION_CORE` targeting Core
`v0.3.0-beta.1` revision `9f527efe0a4959786084675f1ff795edb8a0d910`.
The current bundle pin is not evidence of support for these new protocols.
WireGuard/AmneziaWG fixtures in `profile-vless-test` use a fake `bimeron wireguard`
bridge; set `BIMERON_WIREGUARD_CORE` to a Core built from `feat/wireguard-awg` at
`f902ecd375fea45ca5887a00eb6080250560cd33` to repeat them against the real bridge. This optional path does not change the
bundled Core; see [WireGuard and AmneziaWG profiles](wireguard-profiles.md#verification).

## Foreground installer feasibility prototype (not enabled)

Step 4 [consumer Windows decision proposal](dev/ikev2-installation-contract.md#step-4-decision-proposal-consumer-windows-lifecycle)
recommends evaluating offline MSI payload servicing separated from Core runtime
ownership/recovery. It supersedes the disconnected-codec-first recommendation below.
No mandatory managed policy, installer restructuring or security-scope change is
accepted yet. Supported packaging, bundle pins and native disablement are unchanged;
ordinary-user cached maintenance and recovery-before-deletion are explicit gates.

The [Step 2 unified installation contract](dev/ikev2-installation-contract.md) is a
review-pending proposal for Core-owned installation, enrollment, participating-host
admission and terminal settlement. It supplies dependencies and acceptance for
first Windows amd64 GUI IKEv2 use, not a new supported packaging flow. The current
bundle pin, fail-closed prototype exports and production disablement stay unchanged.
Future package integration must prevent old/cached ungated routes, prove protected
action/preload authority and preserve rollback/service restoration before enablement.

Step 3 [concrete decisions](dev/ikev2-installation-contract.md#step-3-concrete-decisions-and-remaining-feasibility-boundaries)
select a separate ProgramData authority/WAL and bounded paired wire/plan contract.
Future artifact approval is detached: freeze final Core/Desktop/DLL/MSI bytes,
inspect the effective package and evidence, then independently sign approval of
that exact pair. Do not embed approval into the MSI whose digest it covers, and
do not substitute the current signed-update manifest for installation authority.
The proposed `scripts/prepare-installation-approval.py` does not exist yet and is
not part of supported packaging. Historical-route prevention, action/session
attestation and surviving restoration remain explicit feasibility blockers; a
managed-host policy prerequisite requires a separate product/security decision.
No package pin, command, dependency, installer sequence or supported target changes
in this documentation stage. Only disconnected codec/history work is recommended
next, subject to the next authorization; GUI and production MSI integration stay off.

Historical status: the trusted-invocation procedure was selected for specification
review only. It is superseded by the [proposed Core controller](ikev2-profiles.md#proposed-core-installation-controller-selected-architecture-review-pending),
which remains review pending and not production accepted.
This docs-only revision changes no supported build, packaging or installer flow.

Specification and acceptance for this isolated prototype: follow stage 8
`e4e6d05` and Core `66d84d8f4dcfc6ada625eb11894b19feea51b7ba`'s complete
`docs/IKEV2_FOREGROUND_CONTROL.MD` and internal `windowsnet` transaction guard.
Before production registration, demonstrate a dedicated OS thread retaining the
connect mutex through destructive actions, final policy publication, and settled
commit/rollback, with DLL lifetime pinned. Offline acceptance covers competing
threads/processes, abandoned ownership, strict owner/DACL and marker decisions,
flushed create-new journal refusal and preserved rollback metadata. Test journals
and Local objects are isolated surrogates, never installed policy or Global locks.
Generated WiX must embed an architecture-matched Binary, schedule admission before
RemoveExistingProducts/InstallFiles and settlement after all mutations, and fail
closed without approved final Core/GUI inputs. Sequence inspection alone cannot
prove execution order across nested transactions or callback process lifetimes.

The prototype must not register in production CMake/CPack. Its MSI entry point
always refuses: secure cross-process callback routing, MSI server lifetime through
rollback/commit and nested major-upgrade uninstall are unresolved prerequisites.
No installed helper, policy writer, reboot replacement, process termination or
network operation is authorized. A successful offline test is not MSI acceptance.

Offline result (2026-10-30): the standalone project at
`packaging/windows/foreground-prototype` builds with MSVC for x64 and ARM64.
Native x64 CTest exercises descriptor fixtures, actual user-owned object refusal,
absent/present/wrong-type markers, different callback threads and child-process
exclusion, nested-worker refusal, completed commit/rollback, incomplete settlement,
teardown, process crash, journal preservation and abandonment refusal. The generated
WiX fixture and five invalid variants are checked for both architectures; cached
WiX 3 candle accepts both generated sources. This is syntax/sequence inspection,
not a linked or executed MSI transaction. ARM64 runtime is untested. The default
VS Insiders instance lacked ARM64 configuration; explicit installed Build Tools
selection compiled it successfully. Linux targets are unaffected: no production
CMake, install rules, packet updater or package flow changed. No full GUI/package
matrix, performance benchmark, network operation or release was run for this
standalone Windows-only experiment.

Blocker established by the experiment: a second independent worker/process cannot
acquire the mutex while the transaction worker owns it; creating another static
handle does not route a callback to that owner. In particular the nested-worker
uninstall fixture refuses admission. DLL pinning prevents unload but cannot keep
an MSI server process alive; deliberate child-process death leaves a flushed
journal and abandoned mutex and subsequent admission refuses even after abandonment
is consumed. There is no authenticated cross-process transport or demonstrated
MSI host lifetime. Production integration therefore remains blocked.

The worker accepts only test fixture handles and writes opaque rollback metadata
into a private temporary journal with CREATE_NEW, write-through and FlushFileBuffers.
It does not claim protected journal durability across power loss, validate protected
Program Files ancestors/reparse points/effective ACLs, retain real image handles,
parse/publish schema 1 policy, generate an installation ID, compute the final GUI
hash, or restore installed bytes. These security requirements cannot be replaced
by the temporary fixture. Settlement is an explicit simulated completion signal,
not evidence that MSI completed rollback. Module pinning lasts until process exit.
Do not wire this DLL into production: its sole MSI export always returns failure.

Integration instructions and remaining acceptance are in
`packaging/windows/foreground-prototype/foreground-README.md`. Final artifacts and
approved architecture-specific Core digests are still absent; future GUI approval
must bind final installed GUI bytes, preserve the random public 16-byte installation
ID and previous exact policy/rollback metadata through repair/upgrade. Keep existing
signed packet installation/update behavior. Do not enable native packaging by
default until the live transaction and trust prerequisites above are satisfied.

## Offline native IKEv2 build integration

The GUI source list includes `NativeIKEv2Transport` and `NativeIKEv2Session`,
including unsupported Linux stubs. Compiling these sources does not instantiate
or approve a native controller, enable IKEv2, or supply a default approval digest.
Windows targets compiling them link `ole32` alongside `advapi32` and `shell32`.

The existing `developer-mode-test` target includes both native fixture headers
and runs their transport and session fixtures before the connection-management
suite. Only this test target defines `NATIVE_IKEV2_TRANSPORT_TESTING`, for both
transport and fixture compilation; the session seam remains a private friend.
No additional executable or package payload is introduced; existing install
exclusions still apply. Run offline fixtures with Qt 6.8.3 and
`QT_QPA_PLATFORM=offscreen` explicitly, without native-platform fallback. On
Windows, `windeployqt` copies only `platforms/qwindows.dll` beside the test
executables, so also set `QT_QPA_PLATFORM_PLUGIN_PATH` to the target Qt
`plugins/platforms` directory (for example `C:/Qt/6.8.3/msvc2022_64/plugins/platforms`).
Without a findable plugin a release Qt build shows a modal "no Qt platform plugin"
message box when the process has no console window, which blocks a headless run
indefinitely; `developer-mode-test` and `profile-vless-test` therefore check the
requested plugin before creating `QApplication` and exit 1 with the searched
directories instead. Do not copy `qoffscreen.dll` into the build output: the
Windows install rule packages that directory. Its
clipboard is process-local and provides no native clipboard acceptance evidence.
Clear optional `BIMERON_*CORE` validation variables for offline-only runs.

`BIMERON_IKEV2_CORE` is an optional exact reviewed Core CLI validation input for
native profile fixtures when those fixtures are integrated. It does not select
or change the bundled Core. This build registration alone does not establish
integrated profile-test coverage. Protected executable/peer authentication,
same-user elevation, architecture-specific final executable approvals, MSI
transaction safety and live native networking remain separate acceptance gates.

## Bounded elevated-client prototype follow-up

The standalone foreground prototype now targets the accepted 2183b74 offline
contract. Its owned README records acceptance and evidence limits before code.
It remains outside production CMake/CPack; all MSI exports fail closed. No registry
reader/writer, enrollment, helper or Core admission change is authorized. Linked
MSI/table and token-descriptor fixture evidence is separate from actual initiating
MSI client correlation, outer completion, protected journal durability and VM gates.

Follow-up offline evidence: MSVC x64/ARM64 standalone compilation and cached WiX 3
candle/light linking completed. x64 CTest passed 3/3; ARM64 host-side WiX/MSI/PE
checks passed 2/2 (no ARM64 execution). ICE emitted ICE71 for the empty Media table;
it was not suppressed. Read-only table reports live in each build's
`Release/fixture.tables.json`, beside `fixture.msi`. The completion boolean was
removed; only bounded PostFinalize fixture evidence can acknowledge a temporary
journal. Commit callbacks cannot settle. Current-client correlation remains
Unknown; the current-token reader and privileged positive AccessCheck are not
actual MSI callback proof. Both MSI exports always refuse. Core does not read
this fixture journal, so durable host exclusion and native enrollment remain
unimplemented. See the owned README for commands and remaining VM gates.

The standalone offline foreground prototype now authors a single empty-payload
Media row and verifies the linked WiX MajorUpgrade and downgrade condition rows.
Its two architecture fixtures passed normal ICE validation without warning or
error diagnostics; ICE09 could not check the absent Component table. This does
not change or validate production packaging. See the prototype README for hashes
and remaining authorization and runtime gates.

## Separate offline foreground trace lab (not a release package)

The standalone foreground project has a default-OFF `FOREGROUND_LAB_TRACE`
option. With explicitly supplied cached WiX, build only the explicit
`foreground-lab-trace` target for Success, CommitFail and PostFinalizeFail empty
per-machine LABTRACEONLY MSIs. No production CMake/CPack or install rule references
them. Keep artifacts in ignored `build/foreground-lab-*`, never stage/dist.
Each DLL compiles a fixed failure point; no runtime command/property selects it.
The separate observer does not link the worker/journal and cannot enroll or
authorize native operation. Existing fail-closed exports are unchanged.

MSVC x64/ARM64 compilation, unsuppressed ICE for six actual MSIs and read-only
MSI/Binary/PE checks passed. x64 standalone CTest passed 4/4; ARM64 host-side checks
passed 3/3, including 42 negative database mutations per architecture. ICE09 notes
the absent Component table; ICE71 passes the explicit empty Media row. No callback,
installation, VM or release was run. Linux and production matrix/benchmarks are
inapplicable to this disconnected Windows-only target. Commands, trace schema,
identities, hashes and remaining runtime limits are recorded in
`packaging/windows/foreground-prototype/foreground-README.md`.

The corrected lab uses `EnsureTable` to create an empty Component table. The
read-only checker requires all six columns with the MSI schema and zero rows;
its prior strict allowlist and negative checks remain in force. The earlier ICE
pass did not establish runtime behavior. The first Success VM attempt failed at
InstallInitialize after error 2205 for the missing table; causality remains a
hypothesis pending independent review and a parent-led repeat.

## CostInitialize discrimination experiment (specification only)

The separate foreground lab specifies four frozen-MSI costing cases and strict
isolation and offline verification gates in its README. This is not a release
package, product change, or authorization to run MSI actions on the host. Guest
execution requires independent review and proof of the documented isolation gate.

Implementation appendix: the standalone
[bounded costing probe](../packaging/windows/foreground-prototype/lab-costing-probe/README.md)
originally used a flag-1 restricted MSI handle and literal CostInitialize. Its cached-tool
x64 build, four frozen-input copies, actual compound/logical comparisons, hash
negatives and compiled MSI API allowlist passed offline. It is outside production
CMake/CPack and does not change the supported package flow. No host MSI actions, release or architecture matrix were performed. The restricted
mode was subsequently run in a disposable x64 VM; review and guest execution
of the new mode remain pending.

The accepted follow-up specification in the probe README adds a separately
selected normal machine-dependent handle, with the same fixed inputs and bounded
CostInitialize call path. The normal handle itself does not guarantee immutability.
The saved restricted-mode guest run returned 0 for all four cases; a full `/qn`
run of the original source MSI failed with 2728 at CostInitialize. This is a
discrimination experiment, not a claimed fix. Independent review precedes the
parent's guest run of the new mode.


The parent-operated disposable x64 VM full-server FeatureComponents-only
discriminator passed CostInitialize, InstallInitialize and InstallFinalize, with
four successful intended callbacks and no Rollback; the both-changes case also
passed. Component-stream-only and the original Component-only MSI failed with
2728 at CostInitialize. Client probes all passed and did not discriminate. The
empty FeatureComponents database table is sufficient for that fixture; no internal
engine cause is established. ProductState -1 before and after is expected for
the zero-resource lab and is not production installation acceptance.

The accepted correction adds WiX EnsureTable for FeatureComponents, retaining
Component and all strict payload and sequence gates. Source commit
`a761106bd03f3710fbd2b092943cc493727289d1` produced six fresh MSIs and DLLs;
x64 CTest passed 4/4 and ARM64 host checks 3/3, with unsuppressed ICE and actual
read-only table/Binary/PE checks. The old Component-only MSI is rejected for the
missing FeatureComponents table. Exact hashes, identities, paths and VM limits
are in the prototype README. These fresh bytes remain runtime-untested pending
independent review and a parent-operated VM run. No host MSI actions, production
integration or release matrix were performed; Linux, performance and profiling
are inapplicable to this disconnected Windows fixture.

### Offline protected access observation

The separate standalone foreground prototype offers the default-off
`FOREGROUND_LAB_PROTECTED_ACCESS` option and explicit
`foreground-lab-protected-access` target. It is a fail-closed token-source
observation only, with no install rule or distributable MSI. See the prototype
README for its missing security and guest-execution gates. It does not alter
supported build or packaging flows.

### Disconnected pending-file build option

The standalone foreground project adds default-off FOREGROUND_LAB_PROTECTED_FILE
and explicit foreground-lab-protected-file target, with no install rule or MSI.
Configure separate ignored build/foreground-file-amd64 and arm64 directories with
that option; build that target in Release and run only its x64 CTest. It uses
installed MSVC and Windows SDK only. Strict protected-path positive availability
is reported separately from codec/ACL models and owned temporary I/O; passing
models cannot establish installer authority. Supported package flow is unchanged.

Pending-file offline evidence: both Windows architectures compiled the standalone
non-injected library and injected harness with /W4 /WX. x64 CTest passed 1/1;
ARM64 is compile-only. Strict native protected-path admission was unavailable on
the host. Codec/ACL/identity models and owned temporary write/flush checks do not
establish protected storage or installer trust. See the fixture README for the
exact limits. Linux/performance/package checks are inapplicable to this isolated
Windows-only option; no release artifacts were generated.

The standalone pending-file follow-up uses the native Program Files known folder
as its authority boundary and exact TrustedInstaller SID in addition to SYSTEM and
Administrators. It retains root-to-leaf traversal pins and revalidates descriptors
from that boundary. x64/ARM64 /W4 /WX compilation and x64 offline CTest passed;
protected native positive was unavailable on the host. No guest bundle or guest
execution is authorized by this result. See the prototype README for the minimal
separate guest-mode plan. Supported packaging and MSI exports are unchanged.


Pending-file anchor correction appendix: the standalone primitive now retains a
separate native known-folder handle, compares its volume/file identity with the
traversal anchor, and rejects every case-sensitive or unqueryable directory pin.
There is no unsupported-query fallback. The single volume-GUID mapping, existing
DACL/mutation/reparse/root pins and unconditional MSI export failures remain.
MSVC x64/ARM64 /W4 /WX builds passed; x64 protected-file/access CTest passed 2/2.
An owned temporary native case-sensitive directory demonstrated actual differently
cased open behavior and rejection; protected Program Files positive remained
unavailable. See the prototype README for model/native evidence boundaries.
No build option, supported packaging flow, guest harness or release changed.

### Offline protected-file guest harness

The optional standalone `FOREGROUND_LAB_PROTECTED_FILE` build also exposes the
explicit, excluded-from-ALL `lab-protected-file-guest` target. It has no install
rule and does not enter packages. With existing Visual Studio x64 and ARM64 C++
toolchains and an existing `dumpbin.exe`, run from the repository root:

```powershell
./packaging/windows/foreground-prototype/lab-protected-file-guest-check.ps1 -Dumpbin '<absolute path to dumpbin.exe>' -FrozenBundlePath '<existing frozen guest-bundle directory>'
```

The script performs static-only frozen x64 hash and explicit DLL/API allowlist
inspection, including negative parser fixtures; it never executes the harness or
builds either architecture. It preserves the old provisional bundle and writes a
final x64-only permission manifest under new `build/guest-bundle-final-x64-reviewed`.
ARM64 remains unbuilt for this bundle and completeArchitectureMatrix is false;
this does not block x64 permission preparation or claim full release validation.
Independent final review and explicit approval of the concrete bundle precede
guest provisioning/execution. Preparation-only edits need no executable rebuild. It does not provision or run the guest experiment. See
[the guest acceptance criteria](../packaging/windows/foreground-prototype/lab-protected-file-guest-README.md).
Rebuild and rehash after primitive changes; native success requires separate
permission and a disposable Windows VM.

### Isolated protected ACK MSI access fixture

The standalone foreground project adds default-OFF FOREGROUND_LAB_PROTECTED_ACK
and explicit `foreground-lab-protected-ack`, excluded from ALL and installation.
It produces three compiled Success/CommitFail/PostFinalizeFail Binary DLL/MSI pairs
per Windows architecture using explicitly supplied cached WiX 3, with normal
unsuppressed ICE. Empty Component and FeatureComponents tables use EnsureTable;
there are no installed resources or production CPack changes. Its only protected
path is native Program Files\BimeronProtectedAckLab\LABProtectedFiles, separate
from all earlier guest state. The original pending-file pin/counter behavior and
fail-closed exports remain unchanged.

See the foreground README for exact configure/build/CTest commands, canonical
post-build protected manifest encoding, external MSI hash pinning, offline coverage,
frozen review-bundle paths and proposed guest effects. The x64 native test opens
actual MSI databases read-only and exercises token precedence and owned temporary
record I/O; it never opens an installer session. ARM64 is compile/static-check only.
No MSI actions, host protected writes, elevation, VM operation or release are part
of this build flow. A review bundle grants no guest permission or production trust.
Linux, performance and full production package checks are inapplicable to this
disconnected Windows-only target. Supported release packaging is unchanged.

Protected ACK offline evidence: all six x64/ARM64 /W4 /WX DLL/MSI variants built;
normal verbose ICE passed without warning/error diagnostics. x64 focused CTest
passed 4/4; ARM64 host read-only checks passed 1/1, with 57 database negative models
per architecture. C++ read-only MSI projection matched the generated manifest;
actual token precedence/error refusal and owned temporary record I/O passed.
No host MSI action or guest execution occurred. Review and runtime limitations,
source/artifact evidence and the permission-not-granted bundle are in the foreground
README and ignored build/protected-ack-review state.

ACK freshness/diagnostic source follow-up adds an OS product-state query and fixed
numeric stage reporting. The lab-only REMOVE=ALL allowance requires an exact
canonical zero-resource database and UNKNOWN product state; it grants no caller
provenance or production authority. The standalone import checker must explicitly
allow the new MSI API entry after inspecting the linked image. Fresh source builds,
read-only checks, manifests and review are required; never overwrite frozen inputs.
Supported production packaging and original fail-closed exports remain unchanged.

ACK expanded offline verification follow-up: after the new native resource-query
negative test's Unicode sentinel and owned-database commit corrections, the parent
rebuilt its x64 harness and the previously unbuilt base fixture targets. The full
configured x64 standalone CTest set passed 7/7, including missing/nonempty resource
queries without installer actions. The revised test target also compiled for
ARM64; ARM64 actual read-only ACK checks passed 1/1. These later test-only source
changes do not change the frozen source-a1ab617 MSI/DLL behavior bytes. Initial
unbuilt-target and test-build/cleanup failures were resolved before this pass;
none was skipped to report success. Frozen Success artifact review and a new VM
run remain separate gates. No product runtime or release matrix is established.

ACK active-table diagnostic appendix: the accepted standalone README specification
adds only fixed private active-tables.txt on Success Preflight stage 41/detail 1.
It retains strict canonical projection, original 1603 and protected CREATE_NEW
semantics. Fresh cached-WiX bundles are required; old frozen inputs remain intact.
Supported production packaging is unchanged. Parent alone performs VM checks.

ACK runtime metadata projection correction: the accepted foreground README limits
exclusion to nine exact engine metadata row-owner names with persistence FALSE,
only in _Tables/_Columns. Persistent owners require TRUE; all other owners refuse.
Canonical persistent bytes and source MSI strict allowlists remain unchanged.
New x64/ARM64 cached-WiX builds and immutable review evidence are required; no
host MSI actions or protected writes are authorized. Windows 10 engine 5.00.10011
is the sole parent runtime observation; ARM64 runtime and production authority
remain unproved. Supported release packaging is unchanged.

ACK runtime metadata correction offline result: fresh build/ack-projection-x64 and
arm64 compiled /W4 /WX and linked six cached-WiX MSIs with unsuppressed ICE.
x64 focused CTest passed 4/4; ARM64 read-only checks passed 1/1, never executing
ARM64 code. Owned MSI copies verified exact baseline/temporary metadata projection
and unknown/persisted collision/missing/schema refusal. Source allowlists and
manifest encoding remain strict. Stages 42/43 distinguish persistence query/policy
refusal from mismatch. New ignored build/ack-projection-review freezes source,
identities, hashes, manifests and logs for independent review and parent VM work;
it grants no guest permission or production authority. Existing admission and
snapshot gates are unchanged. See the foreground README for evidence limits.

The isolated protected ACK Success fixture from a6d93adc was observed once in the disposable x64 VM on 2026-10-30: exit 0, all four successful callbacks, retained Pending counter 1, and no diagnostic snapshot. See the prototype README's Native x64 protected ACK Success observation for exact artifact hashes and limits. This is access evidence only; production packaging, enrollment and ARM64 runtime remain unavailable.
The two frozen x64 protected ACK failure variants were subsequently observed once each in the disposable VM: CommitFail rolled back with Pending counter 0; PostFinalizeFail failed after successful Finalize without rollback and retained counter 0. The prototype README records the acceptance and evidence limits; no production packaging behavior changed.

### Bounded offline ACK checkpoint build

The separate default-OFF FOREGROUND_LAB_PROTECTED_ACK_CHECKPOINT option exposes
only explicit foreground-lab-protected-ack-checkpoint on x64, outside ALL/install
and production packaging. It reuses the protected ACK source/sequence with fresh
identities and variant 3. See the foreground README acceptance for exact 80-byte
checkpoint encoding, fixed 60-second fail-closed wait and unconditional pre-ACK
PostFinalize refusal. This is partial offline fixture preparation; no runner,
termination or VM implementation belongs here. Existing ACK/trace contracts and
supported release packaging remain unchanged. Shared code requires existing six
ACK static checks, focused x64 regressions and ARM64 compilation; the checkpoint
constructor refuses ARM64. Use cached WiX and unsuppressed ICE, freezing all new
review evidence in a fresh ignored build directory. No guest-ready bundle claim.

Checkpoint offline result: fresh x64 checkpoint plus three existing ACK pairs and
three ARM64 ACK regression pairs compiled /W4 /WX and linked cached WiX with
unsuppressed ICE. x64 focused checks passed 6/6; ARM64 read-only checks passed 1/1,
with no ARM64 execution. Explicit ARM64 checkpoint configure refuses; default
options stay OFF. The fresh build/ack-checkpoint-review bundle is partial offline
evidence only, without a runner or VM execution. See the foreground README for
commands, fixed encoding, model/native evidence separation and review limits.
Supported production packaging remains unchanged.

Checkpoint owned-client runner blocker: the separate Run-CheckpointLab.ps1 refuses
before launch because the requested hard no-termination-after-deadline contract
cannot be enforced atomically by TerminateProcess(HANDLE, UINT). The prototype
README specifies the scheduling witness and explicit safe-API blocker fallback.
Offline PS 5.1/7 tests and a fresh ignored blocker-only evidence bundle are required;
this is not a guest-ready implementation and must not trigger parent MSI execution.
Frozen checkpoint inputs, supported packaging and existing runners stay unchanged.
The strict-deadline blocker witness passed offline on PS 5.1 and 7.6.9. The new
ignored build/ack-checkpoint-runner-blocked-review contains unchanged frozen
checkpoint inputs and refusal-only source/evidence, pending independent review.
Operational interruption acceptance is unimplemented; this bundle must not be
used to authorize parent MSI execution. No build/package flow changed.

### Disconnected callback interactive-context observation

The standalone foreground-prototype DLL now links Windows secur32 for
LsaGetLogonSessionData/LsaFreeReturnBuffer; its DLL and test compile /W4 /WX.
Configure fresh ignored build/callback-context-x64 and callback-context-arm64 with
the existing standalone VS commands, omitting WIX_TOOL_DIR. Build only
--target foreground-test; run x64 CTest and ARM64 foreground-sequence only.
No MSI is built. This observation has no production caller or install rule.
The original MSI PE checker still permits only its historical three imports;
new MSI preparation would require a separately scoped secur32 allowlist review.
Supported production packaging, checkpoint, trace, runner and package pins are unchanged.

### Checkpoint client commitment-deadline runner

The accepted foreground README resolution supersedes the refusal-only runner
contract while retaining its historical hard-deadline witness. The separate runner
uses a 300-second monotonic commitment deadline and one Eligible/Cancelled/Committed
gate; API entry/return/death and observer latency are unbounded after commitment.
Only the owned retained launch handle can receive one direct TerminateProcess call.
Frozen reconciled checkpoint MSI/DLL/manifest bytes are reused without rebuilding;
Run-Lab and the three-variant contract remain unchanged. Offline PS 5.1/7 mocks and
interop compilation precede a new ignored READY FOR REVIEW bundle. Parent VM
execution, retained protected state and possible late server work are separate
review gates. This disconnected Windows x64 runner changes no supported release
build or package flow; product matrix, benchmarks and profiling are inapplicable.

Checkpoint commitment runner offline result: PS 5.1 and 7 each passed 106 managed
assertions and AST checks with exact interop compiled only, no native API calls or
real process/MSI execution. Frozen index/inventory/sums, 180 immutable source ZIP
entries and seven MSI/DLL/manifest bindings verified. The separate native-x64-only
runner and exact committed source evidence are frozen under ignored
build/ack-checkpoint-runner-ready-review-cf12d14, READY FOR REVIEW only. See the
foreground README for path/pin/decision semantics, exact effects and untested VM
boundaries. Historical hard API-entry deadline evidence remains superseded, not
deleted. No MSI rebuild, original Run-Lab/ACK/context/CMake change or release flow
change occurred; all protected/isolated state and late-server uncertainty remain.

Final checkpoint log-reservation review uses metadata-only CREATE_NEW access to
avoid competing with native logger write access. The fresh final review bundle is
build/ack-checkpoint-runner-ready-review-final; earlier bundles remain intact.
Both PS suites rerun on exact committed ZIP-extracted sources, and source hashes
cover those same immutable Git-blob bytes. Native runtime remains a parent gate.

Checkpoint P1 ownership correction: final wait/query failure or unconfirmed death
now retains the worker, actual process handle and input pins in an explicit sticky
pending owner until host exit. Observers report Unresolved, Completed false and
possibleLateOperation true; observer completion is not resource release. No retry,
polling or recovery API was added. Confirmed death releases once; failure before
any process exists can release. PS 5.1/7 each pass 150 exact-worker assertions and
AST/interop checks without native execution. Fresh ignored
build/ack-checkpoint-runner-retention-review freezes exact committed source and
unchanged MSI/DLL/manifest with updated tests/effects for a fresh parent independent
review before VM work. Earlier bundles remain preserved. No supported packaging
flow, product matrix, MSI build/action, VM, benchmark/profile or release change.

Checkpoint fixed-system-image correction acceptance: only the internally selected
GetSystemDirectoryW-validated System32 msiexec pin may have >=1 links. Lab leaves
remain single-link. Explicit trusted OS owner/DACL checks replace the OS bypass;
safe inherited OS DACLs are allowed, protected lab DACLs remain mandatory. See the
foreground README for the MEDIUM specification, separated model/native checks,
immutable review freeze and parent review gate. No MSI rebuild or supported flow
change; no VM, launch, termination or product matrix belongs to this correction.

Fixed-system-image offline evidence: PS 5.1/7 pass 150 unchanged worker regressions
plus 34 descriptor/metadata/role models. Separately selected native checks verify
the exact two-link host system image, trusted owner/DACL/ancestor metadata/identity,
retained read-open compatibility and owned hardlink sharing/refusal. No operation
constructor, launch, termination, MSI API/action or VM ran. New ignored
build/ack-checkpoint-system-image-review freezes exact committed sources and
unchanged artifact pins for fresh parent review. Native guest/loader/logger and
server behavior remain unproved; supported package flow is unchanged.

### Optional callback context trace build

The standalone project may enable default-OFF FOREGROUND_LAB_TRACE_CONTEXT only
with FOREGROUND_LAB_TRACE. Configure fresh ignored build/trace-context-x64 and
build/trace-context-arm64 using the standalone VS 18 BuildTools commands and
explicit cached WIX_TOOL_DIR, adding both options ON. Build foreground-lab-trace,
foreground-test and lab-context-record-test. Run native x64 tests and ARM64 host
source/static tests only. Only context trace DLLs link the shared observer and
secur32; historical trace builds remain context-OFF. Use the explicit checker
context profile; default invocation keeps the historical profile. Normal WiX ICE
remains unsuppressed. No production install/CPack flow changes. See the foreground
README acceptance for immutable evidence, review and parent-only VM limits.

Implementation uses shared callback-context.cpp only for token/LSA capture and
policy; foreground retains its descriptor wrapper. Explicit context checker API
sets and .imports.json reports cover actual direct symbols, while default
historical profile still refuses secur32. The fixed numeric context record is
bounded to 2048 wchar including termination; its complete/eligible values are
observations only. Build only explicit targets and use the focused test filters
in the foreground README. Context-OFF regressions use separate ignored
build/trace-historical-x64 and arm64 directories. No production flow changes.

Callback context trace offline result: immutable source
751426da89c586ae66ab79b7b7f37fc2ed03e48d built six fresh x64/ARM64 context pairs
with cached WiX and unsuppressed ICE; actual tables/Binary/PE/API checks passed.
x64 focused CTest passed 4/4, ARM64 host statics 2/2 (compile-only runtime).
Context-OFF regression pairs passed historical checks on both architectures,
including default-profile invocation. Default-OFF/dependency refusal, fixed record
bounds/errors/logging return preservation and selected-token/LSA regressions pass.
The foreground README records resolved preparation errors and exact evidence.
Ignored build/trace-context-review-751426d freezes immutable source/archive,
artifact hashes/18 context GUIDs, tables/imports/logs/effects before evidence append.
This is offline review material, NOT VM-READY; parent review/execution remains.
No supported package flow changed. Linux/product matrix and performance checks
are inapplicable; no host MSI actions, protected writes, VM or release occurred.

Checkpoint DOS argument correction acceptance (MEDIUM): the foreground README
specifies native known-folder DOS /i and /L*V arguments with retained GUID pins,
strict alias identity checks and immediate mapping/anchor revalidation. This is a
bounded compatibility hypothesis after MSI path error 1314, not a proven root
cause. Same-handle exit-code diagnostics follow confirmed signal before close;
query failure cannot weaken P1 retention/release rules. New exact-source offline
and separate read-only native evidence precede a fresh immutable review bundle
and parent independent review. No guest, MSI rebuild or supported flow changes.

Checkpoint DOS alias offline result: PS 5.1/7 each pass 159 worker/format, 34 policy
and 21 alias/mapping assertions with exact interop/AST checks. Separate native
reads verify known-folder DOS/GUID identity/mapping and system opens; owned log
fixtures verify metadata-only sharing without protected writes. New ignored
build/ack-checkpoint-dos-alias-review freezes exact committed Git-blob/archive
bytes and unchanged MSI/DLL/manifest, extracted-source tests, native logs and
review effects/command. Parent fresh independent review and intact fresh-suffix
c260f52f prepared-root archive precede any future VM staging. Validation-time
identity is not service-consumption proof; actual guest logger/path behavior and
MSI root cause remain unproved. No supported package flow, product matrix,
benchmark/profile, Core/MSI rebuild, guest operation or release changed.

### Exploratory disconnected enrollment model

Run manually from the repository root with standard-library Python (without `-O`):

```powershell
python packaging/windows/foreground-prototype/enrollment-model-test.py
```

MODEL/assumed closure evidence: 16,807 original single-seed length-five traces
pass. Additional depth-five exploration from five reachable seeds (Unenrolled,
Settled, active admitted work, modification Pending and modified inventory) uses
32 events and checks 3,008 edges, reaching 28 unique states including six active
states. Edges include repeats; this is bounded exploration, not exhaustive real
lifecycle coverage. Focused checks independently require each mutation, rollback,
service-restoration, nested and late-server continuation to change exact inventory
while retaining bindings and exclusion. Both enrollment and modification exercise
all binding-field mismatches, unrelated work, prepublication, post-terminal and
Unsafe refusal. Closing NEW admissions on uncertainty preserves existing active
work until explicit drain; Unsafe cannot mutate or admit new work.

Ten in-memory transition source mutants are caught by those same behavioral
checks: deletion of each of the five handlers, removal of binding/domain/drain/
Pending gates, and silent active clearing on uncertainty. No invalid-state
construction is counted as mutation evidence. Normal Python execution passes;
`python -O` refuses with exit 1 because assertions are required. All results
assume serialized durable exclusion, complete migration inventory and enforceable
terminal closure; no native producer supplies these assumptions. The standard-
library script reads its own transition source for mutation checks, compiles the
changed functions only in memory and writes only interpreter output; no fixture
state, CMake/MSI integration, native calls, VM operations or dependencies are added.
This is finite safety exploration, not production acceptance, a schema/API or
successful removal support. Native durability, authority, closure, old-host
participation and signed updater preservation remain unproved. Supported packaging
is unchanged; the four product targets, benchmarks and profiling are inapplicable
to this model-only edit.

### Persistent observation host offline implementation (incomplete)

Checkpoint-ObservationHost.ps1 and lab-observation-host-test.ps1 are disconnected
PS 5.1-compatible offline protocol functions. Run the focused test using
`powershell -NoProfile -ExecutionPolicy Bypass -File packaging/windows/foreground-prototype/lab-observation-host-test.ps1`
and the same command with `pwsh -NoProfile -File`. Both passed 77 synthetic
assertions; no native runner constructor, MSI, process launch or Task operation
was performed. The production entry remains resident after explicit refusal,
without Ready or dispatch: native protected retained-handle, task descriptor and
host identity verification are unresolved implementation blockers. See the
foreground README clarification. This partial implementation is not guest-ready
or an accepted durable capture host. No supported packaging/build flow changes;
product matrix, benchmarks and profiling are inapplicable. Prior outcome remains
unknown and all existing state must be preserved. Independent exact-code review
and completion of native verification precede parent-owned provisioning/start.

Persistent observation host native-support follow-up: PS 5.1 and 7 each pass 108
bounded assertions, including actual owned nonprotected CREATE_NEW/write-through,
Flush(true)/same-handle readback and duplicate-path refusal. Config/hash/schema
and task-XML refusal checks accompany unchanged injected protocol regressions.
ObservationHost-Native.ps1 is a disconnected experiment library; protected native
positive acceptance, token attestation, task COM/security verification and full
one-shot host wiring remain incomplete. Production entry still refuses and stays
resident; no Ready or dispatch is authorized. See the foreground README for the
canonical config/freeze recipe and exact missing implementation. No Task, MSI,
runner constructor, VM or release ran. Product build matrix and performance
checks are inapplicable; supported packaging is unchanged.

Persistent observation host wiring follow-up: the entry now performs fixed-root
preparation, retained image/process/token identity checks, read-only Scheduler COM
XML/descriptor verification and protected one-shot Ready/dispatch/intent wiring.
The foreground README specifies exact paths, five-line config, hash freeze order
and conservative task ACL policy. PS 5.1/7 pass 114 offline assertions with owned
temporary sinks and interop compilation only. Native protected preparation,
SYSTEM admission and scheduler survival remain parent review/observation gates.
No deployment, task lifecycle operation, runner invocation, product build/package
flow, architecture matrix or performance benchmark was performed.


### Proposed Core installation controller (review pending)

This controller addendum supersedes the historical trusted-invocation selection
and callback-settlement direction above, without changing supported packaging.
The selected [proposed architecture](ikev2-profiles.md#proposed-core-installation-controller-selected-architecture-review-pending)
uses a proposed Core-owned narrow installation command applying a protected
approved plan; this is not an existing command or a new setup wrapper. Core
`66d84d8f` needs amendment; production remains disabled.
No released command/schema or native implementation is approved by this text.

Authenticate and stage pinned inputs outside replaced trees. Core
BeginInstallationTransaction owns one OS thread and exclusion guard; on that
thread MsiBeginTransaction must create the outer transaction, refusing existing
transactions with no Join. Flush bound Pending before exact MsiInstallProduct;
MsiEndTransaction commit/rollback supplies completion only for the approved bounded
domain. Verify final inventory and durable settlement, then release the guard last.
No native settlement callbacks, detached work, reboot/chainer routes or quiet-window
inference are allowed. Begin success followed by Pending write/flush/readback failure
prohibits Install and attempts End rollback on the same thread; uncertain partial
publication or failed/unknown End retains unsafe exclusion without absence
inference or guard release. Failed Install with successful End rollback, exact
baseline restoration, complete closure and durable settlement is a safely restored
failed operation. Failed/unknown End (including access denied, install failure or
in progress), disabled rollback, reboot or incomplete inventory cannot settle.
Death after Pending fences NEW participating work; it cannot revoke an already-
authorized standard MSI segment. Bound rollback/restoration authority must survive
death as an explicit model assumption, not a proven native capability. Death
cannot settle; uncertain outcomes need separately reviewed recovery.

Direct enrolled destructive-action bypass, including nested removal, remains an
unresolved gate: require authenticated controller/action identity and operation-bound
authorization. EVERY participating approved effective package requires mandatory
execute-sequence preflight and a first deferred admission gate before mutation,
including maintenance, cached packages and nested old removal. Neither gate may
be skipped by UI, conditions or properties; old ungated baselines refuse. Require
independent approval of exact effective DB/Binary/sequence and trusted preload.
A local pipe authenticates a process, not a DLL export/action/session; CAD is only
a locator, never authority. Native action/preload/session proof remains unresolved;
a public property/nonce is insufficient. Conditional installer
permission does not approve procedural bypass. Bound signed-updater restoration
must work while Pending without reacquiring the held mutex or requiring settlement
first. Unenrolled direct packet MSI and existing signed update/rollback stay unchanged;
successful enrolled removal remains separate work.

Next acceptance is only the smallest disconnected injected controller model defined
in the linked specification: thread guard, ordered Pending/install/end/inventory/
settlement, commit and restored rollback, all MSI/error/reboot/durability/death refusal
paths, both unskippable gates, forged process/action/CAD, ungated old baselines,
death with surviving bound rollback, distinct End outcomes and unenrolled
compatibility. Preserve the existing reviewed
enrollment model and label its closure/durability/migration assumptions explicitly.
This addendum authorizes no code, MSI/VM execution, credentials, release or Core edit.
Product build/package matrix and benchmarks/profiling are inapplicable to this
specification-only change; native authority, durability and domain closure remain
production risks requiring separate evidence and independent review.

### Disconnected proposed controller algorithm fixture

Run manually from the repository root:

```powershell
python packaging/windows/foreground-prototype/controller-model-test.py
python -O packaging/windows/foreground-prototype/controller-model-test.py
```

Offline evidence (2026-11-01): normal execution passes; optimized execution
refuses with exit 1 because assertions are required. The fixture reuses the
reviewed enrollment model's logical bindings by read-only import, without editing
it or writing bytecode. Injected call logs check ordered guard lifetime, Pending
write/flush/readback, both gates, exact Install, distinct End dispositions,
inventory, settlement durability and release last. Focused negative checks cover
API errors, callback exceptions, wrong assumed thread tokens, forged claims,
missing/bypassed gates across direct/quiet/maintenance/cached/nested route labels,
old-host migration refusal, publication uncertainty, End errors, reboot/rollback
refusal, incomplete inventory/closure and death with surviving bound continuation.
Failed Install with successful rollback and complete baseline settlement is a
safely restored failed operation. Fourteen in-memory deletion/gate mutations are
caught by the same behavioral checks (the original ten plus four fence/acquisition
probes); these are not count-only state assertions.

Review refinement and acceptance (2026-11-01): every live controller injected
boundary must check death before invocation and after callback return, including
acquisition, inventory/status verification, End and release. A dead controller
must neither advance nor settle. Acquisition intent must exclude new admission
before calling the adapter: an exception or ambiguous error may mean the mutex
was acquired. Only an explicit live-verified `proven-not-acquired` result permits
Unenrolled refusal without retained exclusion. Release callback death or uncertainty
retains logical Unsafe exclusion and cannot report successful settlement; this is
an assumed conservative exclusion obligation, not proof that a released native
mutex remains held. Already-admitted segment and bound rollback/restoration
continuation use separate explicitly assumed surviving authority, never the live
controller call path, and cannot settle or open new admission.

Focused rerun: 119 death cases, 122 failure cases and four acquisition cases pass
in the expanded boundary oracle, in addition to the existing behavioral checks.
The successful commit and restored-failure paths each exercise all 29 boundaries
with dead-before-call, callback death, error return and exception injection. The
extra cases cover cleanup End, live/surviving continuation authority and an
acquire-then-throw callback; counters count cases, not individual assertions.
All 14 behavioral mutants are caught. Normal execution exits 0; `python -O`
refuses with exit 1. `git diff --check` passes. No product/native behavior or
packaging flow changed; other host/provisioning work and notes are preserved.

Authorization/preload, protected staging, durable exclusion/publication, migration,
exact inventory, enforceable domain closure, surviving restoration authority and
owning-thread identity are explicit MODEL assumptions, with no native evidence
producer. Thread tokens do not prove Windows thread affinity. Route labels are
synthetic refusal inputs, not inspected MSI sequences. Death does not revoke an
already admitted segment or prove End completion; uncertain state retains Unsafe
exclusion. No native revocation, recovery API, production enablement, Core edit,
MSI/native/VM operation, credentials, commit or release is implied. The Core
master checkout remains outside this fixture's authorization. Supported packaging
is unchanged; the Windows x64/ARM64 and Linux amd64/arm64 product matrix and
benchmark/profiling are inapplicable to this disconnected algorithm-only change.
Native authority, durability, fencing and closure remain unresolved review risks.


Persistent observation host atomic sink correction: the shared sink now uses
native SECURITY_ATTRIBUTES and CREATE_NEW with explicit protected BA owner/group
and SYSTEM/admin full-access DACL at creation. SafeFileHandle ownership transfers
to the retained read/write, share-read, write-through FileStream; no ACL repair,
path cleanup or weaker pin fallback is used. PS 5.1/7 each pass 295 focused
assertions, preserving 233 regressions and both mutants, with actual owned temp
ACL readback/LogAlias, closed-writer no-overwrite and Ready record checks.
See the foreground README for acceptance, new exact source pins and limitations.
Parent orchestration v2/frozen bundle remains unchanged pending a new freeze and
independent review. No Program Files write, Task/MSI/VM action, real runner
construction/launch, release or supported build/package flow change occurred.
The four-product matrix and performance checks are inapplicable to this isolated
Windows script correction; SYSTEM/task/guest survival remain unproved.


Process-only observation action amendment (2026-11-01, offline acceptance):
The exact hash-approved experimental Task Scheduler Windows PowerShell action
must use `-NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File
"C:\Program Files\BimeronCheckpointObservation-c260f52f\Checkpoint-ObservationHost.ps1"`.
Require MachinePolicy and UserPolicy both exactly Undefined before provisioning;
refuse every configured value, including Bypass. Default Restricted with undefined
scopes is allowed only because this child action explicitly sets process policy.
No Set-ExecutionPolicy, registry/GPO/global setting or parent remoting policy change
is permitted. Reject missing/changed/extra arguments and arbitrary host paths even
with recomputed XML hashes. Preserve all other pins, settings, source selection,
protected state, one-shot dispatch and 300-second bound. Freeze v7 separately,
support first, embedded host digest second, then parent/test pins, task XML and
seven-line config002 hashes; preserve every earlier bundle. Native mode must not
execute during this amendment. Offline PS5.1/7 host, parent and adapter suites plus
DryRun are required. Product packaging/runtime behavior is unchanged.

Reported v6 preparation boundary: effective Restricted, all five scopes Undefined
including MachinePolicy/UserPolicy (no configured policy). HostRoot absent, Client
exists. Stopped before host-root creation, archive, staging, task/MSI/runner launch.
Earlier read-only bootstrap, retained pins/inventory/process queries and local
native-evidence/sink/remoting preparation may already have occurred. Session 86808
and all references remain parent-owned and retained; no cleanup or liveness query
is authorized here. Earlier lost outcome remains Unknown. This is supplied context,
not a fresh guest observation or evidence of quiescence.

Amendment validation: PS5.1/7 each pass 320 host assertions (295 preserved),
parent/adapters and DryRun; checkpoint 159+34+21 and Run-Lab 47 negatives pass.
No native mode, Task APIs, VM, credentials, MSI or real runner launch.
Independent review and native admission remain pending. Product matrix and
performance checks are inapplicable; supported packaging is unchanged.
New exact LF source pins:

- `ObservationHost-Native.ps1`: `e970502dbdd95c5162c84afb0df1093beebb537d353751c66cdf2c9371bb3347`
- `Checkpoint-ObservationHost.ps1`: `9b37fea468f91ca18718c5845c711b774c38a22435eaacff02f76dfd1d9a585b`
- `lab-observation-host-test.ps1`: `a63a073b1173f1ab71253e1230acca76fd198a346af7676925502322c33e34ed`

Ignored frozen candidate: `build/stage8-parent-orchestration-20261101-v7`;
see SPEC.md, REVIEW.md, COMMANDS.md and SHA256SUMS.txt for pins and config recipe.
Actual task XML/config hashes require future verified Scheduler readback; no
guest task/config was created during offline validation. No commit or push.


Authority boundary correction offline evidence (2026-11-01): foreground README specification
preceded implementation. Runner Chain uses component equality and explicit owned
roots; exact Program Files and DOS anchor pins use TrustedOS. Host shares that
selector, retains independent DOS/GUID known-folder identity, and uses local Stop
and strict mode in each support helper. OSContent distinguishes safe OS descendant
checks from exact anchor authority; it does not relax descriptor/mutation policy.
Existing trusted SIDs, single-link lab checks and retention behavior are unchanged.

PS5.1/7 each pass checkpoint 159 worker + 41 policy/role + 21 alias assertions,
and host 334 assertions with both existing mutants detected. Constructor injection
fails at traversal; descriptor injection fails at exact OS anchor under Continue,
without later calls or removal of retained owners. git diff --check passes.
Review corrected diagnostic wrapping to preserve native Win32 exceptions used by
checkpoint absence polling. No performance-sensitive path or product build/package
change: benchmarks/profiling and four-target release matrix are inapplicable.

Final source candidate is build/lab-boundary-review/final; PROVENANCE.json records
HEAD blob, exact checkout and frozen normalized LF UTF-8 byte hashes. SOURCE.diff
records the uncommitted changes; this is not claimed to be committed source.
The top-level runner copy is a superseded intermediate candidate, never deploy it.
Final runner SHA-256: 461997fda2094cdd08dcc28ff82917a16350266773959ca36147b38353cebc06.
Fresh host import/config/invocation pins use that final runner. Support is frozen
before the embedded host digest. Earlier archive-only runner instructions and
hashes are historical and superseded solely for this candidate.

No native preparation is authorized: reported Move Access denied is unresolved,
client hostroot onlyclient-before and all sessions remain retained. Parent source
reader/remote Stop correction and parent/config/XML pins require separate review.
No VM, Task, MSI, real operation constructor/launch, credentials, build, commit or
push occurred. No native positive or guest survival evidence is claimed.


### Fresh fixed checkpoint boundary layout (specification only, 2026-11-01)

For `boundary-v1`, the [foreground acceptance addendum](../packaging/windows/foreground-prototype/foreground-README.md#fresh-fixed-boundary-attempt-2026-11-01-specification-only)
supersedes archive-before-staging only for newly absent native Program Files roots
`BimeronCheckpointClientLabBoundary`, `BimeronCheckpointObservationBoundary` and
exact task `\BimeronLab\CheckpointObservationBoundary`. No configurable fallback,
reuse, overwrite or retry. Inventory old evidence read-only and preserve every old
root/partial state, frozen pin, session and reference; the native parent performs
no archive calls. Use independently reviewed local frozen inputs and protected
CREATE_NEW staging with fresh exact runner/host/support/parent/config/XML pins.
MSI/DLL and protected ACK paths remain unchanged; fresh Pending/checkpoint absence,
immutable manifest and UNKNOWN product gates still apply.

Reported v7 ACL-error continuation lacked remote fail-fast; explicit roles and
parent fail-fast corrections await review. Old host root contains only
`client-before680`, client root remains, and session 86808/all handles are retained.
No task/MSI ran; Move AccessDenied remains UNKNOWN. This is no ACL bypass or native
success claim. All prior role/fail-fast gates and same-process host/Ready/one-shot
dispatch/300-second observation/retention acceptance remain mandatory. The parent
adopts the routine layout choice under existing authority without a new permission
request; fresh freeze and independent review precede native admission. No code,
VM, credentials, commit or push belongs to this docs-only change. Product behavior
and MSI/DEB packaging stay unchanged; product matrix and performance checks are
inapplicable. Native admission/survival risks remain unresolved.


Boundary-v1 integrated offline candidate (2026-11-01): fixed new client/host/task
names and experiment binding are implemented. Parent candidate and test adapters
are in ignored `build/boundary-v1-review`. Guest source selection and archive
functions/calls are removed. Only local frozen inputs are staged, with pinned
MSI/DLL/manifest and protected atomic CREATE_NEW file/directory creation; old roots
are inventoried read-only. The existing new-dispatch pending-file publication
remains atomic; it never moves old evidence. Protected ACK paths stay unchanged.
Constructor/descriptor wrappers retain their original inner failures. The parent
receives failed jobs before transport fallback, writes bounded allowlisted durable
diagnostics, and keeps phase/context/HResult and sanitized original inner message.
PS5.1/7 each pass checkpoint 159+41+21, host 339 (334 preserved, two mutants),
parent offline/adapters/fail-fast and DryRun. Actual preparation/chain body faults
under Continue/strict Off prove first-error termination and retained prior owners.
Binary staging and existing-directory refusal use actual owned temp fixtures.
See that candidate's PROVENANCE.json, SHA256SUMS.txt, COMMANDS.md and REVIEW.md.
Independent exact-source/security review and guest task/config readback remain
required; no native positive, VM, credentials, Task/MSI or real runner operation,
commit, push or release is claimed. Session 86808 and earlier references/bundles
remain untouched. Supported packaging is unchanged; the product four-target
build/package matrix and performance profiling are inapplicable to this lab-only
Windows script change.


Null owned-root correction: see foreground README acceptance. Explicit NullString
interop plus empty-string rejection preserve the existing authority and packaging
policy. Fresh ignored boundary-v1-null-review freeze requires runner -> support ->
host -> parent pins and both-shell offline checks. No native operation or release;
product matrix and performance profiling are inapplicable to this lab-only fix.

Offline validation: both outer Test-All drivers passed (seven suites x two engines
each); final checkout checkpoint, host and Run-Lab negative suites passed in both
PS5.1/7. Checkpoint 159+41+21; host 358 (339 regressions plus 19 compiled
interop/real-chain checks); Run-Lab 47 negatives. git diff --check passed.
No performance-sensitive or product build/package changes; four-target package
matrix and benchmarks/profiling are inapplicable. Independent native review and
positive protected preparation remain outstanding. No commit/push.


### Boundary XML schema correction (2026-11-01, accepted offline scope)

Before implementation: replace the invalid XML ServiceAccount token with omitted
LogonType, canonical authored UserId S-1-5-18 and HighestAvailable. Microsoft
Task Scheduler schema makes LogonType optional and its enumeration excludes
ServiceAccount; RegisterTask still uses TASK_LOGON_SERVICE_ACCOUNT (5), empty
password, and SYSTEM. Both parent and host independently read
RegisteredTask.Definition.Principal: resolve UserId to exact SID S-1-5-18 and
require numeric LogonType 5 and RunLevel 1. XML identity also resolves to that SID;
no name alone grants acceptance. Use SelectNodes to require zero LogonType nodes,
preserving exact XML UTF-8/config002 pins and all settings/SDDL/image/token/session
checks. OS-normalized SYSTEM is permitted only after SID resolution.

New fixed roots are Program Files\BimeronCheckpointClientLabBoundaryXml and
Program Files\BimeronCheckpointObservationBoundaryXml; exact task is
\BimeronLab\CheckpointObservationBoundaryXml, experiment boundary-xml-v1.
No arbitrary roots, reuse, overwrite, cleanup or archive. Preserve all prior
staged roots, probes, pins, bundles, sessions (including 86808) and references.
ACK state, MSI, DLL and manifest stay byte-identical. Freeze runner -> support ->
host -> parent in new ignored build/boundary-xml-review from the scheduler-SDDL
candidate, retaining null interop, handoff, fail-fast, bounded diagnostics, current
VM identity, GPO/process bypass, seven streams, one dispatch and all gates.

Acceptance: offline schema validation against official XSD if obtainable; reject
XML ServiceAccount and every other XML LogonType even with recomputed hash;
accept omitted XML LogonType + resolved SYSTEM SID + COM 5, reject other COM
logons, non-SYSTEM/unresolvable identities and changed elevation. Both PS5.1/7
Test-All drivers and focused checkout regressions must pass. Source byte hashes
and final manifest are generated after final logs. No native mode, VM access,
Task API, credentials, MSI, real runner construction/launch, commit or push.
Actual new task XML readback remains unobserved: exact freeze and independent
review precede native admission; verify readback or stop, never substitute an
approval claim. Supplied builtin Defrag evidence (SYSTEM, COM5, zero XML
LogonType, no lab task) is context only, not new lab acceptance.

Primary references:
- https://learn.microsoft.com/en-us/windows/win32/taskschd/task-scheduler-schema
- https://learn.microsoft.com/en-us/windows/win32/taskschd/taskschedulerschema-principaltype-complextype
- https://learn.microsoft.com/en-us/windows/win32/taskschd/taskschedulerschema-logontype-simpletype
- https://learn.microsoft.com/en-us/windows/win32/taskschd/taskfolder-registertask
- https://learn.microsoft.com/en-us/windows/win32/taskschd/principal-logontype

Supported MSI/DEB packaging and protected ACK behavior are unchanged. Product
four-target matrix and benchmarks/profiling are inapplicable to this isolated
Windows lab script correction; native readback/survival remain review gates.

Specification refinement before code: use Task version 1.3, the fixed version
of the unmodified official published full XSD. Validate the actual authored XML
against that schema; retain the exact native readback/config freeze gate.

Offline validation result: both outer Test-All drivers passed, each running ten
suites under PS5.1 and PS7 (40 suite executions). Focused checkout checkpoint,
host and Run-Lab suites passed under both shells. Checkpoint 159+41+21; host 393
assertions with both existing mutants detected; Run-Lab 47 negative checks.
Unmodified official full XSD accepts authored version-1.3 XML and rejects XML
ServiceAccount. git diff --check passed. No performance-sensitive/product change;
benchmarks and four-target product build/package matrix are inapplicable.
Candidate: build/boundary-xml-review. Actual new lab readback, exact-source
independent review and native survival remain unfulfilled gates. No native mode,
VM/Task/MSI operation, credentials, real runner construction/launch, commit/push.

GeoData routing uses a Core-owned CLI document/catalog adapter without a new
packaged executable or dependency. The current pinned candidate is not evidence
that this development CLI surface is present; package pins and signed-update
approval remain unchanged. For local bridge tests set BIMERON_GEODATA_CORE to a
reviewed build implementing Core docs/DESKTOP_DOCUMENT_API.MD. With
BIMERON_DEPLOY_QT=OFF on Windows, run CTest with the architecture-matching Qt bin
on PATH and QT_QPA_PLATFORM_PLUGIN_PATH pointing to its plugins/platforms
folder. Use QT_QPA_PLATFORM=offscreen for headless profile fixtures and
QT_QPA_FONTDIR=C:/Windows/Fonts for readable offscreen screenshots. The deployed
default build also needs QT_QPA_PLATFORM_PLUGIN_PATH for offscreen, because it
contains only the windows platform plugin (see the offline native IKEv2 section
above). Never run
ARM64 test executables on an x64 host as native runtime acceptance.


The explicit shared GeoData manager adds `GeoDataDialog`, `GeoDataDownload`,
`GeoDataSelection` and `GeoDataUpdater` to the desktop and profile fixture source
lists. It uses the existing Qt Network dependency. The default Loyalsoldier
databases are a pinned package payload described in
[Default country and site databases](#default-country-and-site-databases). `geodata-download-test` uses injected local fake
Qt replies (no public download), covering pinning, redirects, bounds, cancellation,
timeouts and immutable publication. `geodata-selection-test` uses synthetic
protobufs with `BIMERON_GEODATA_CORE` for shared settings/groups and document
preparation. The existing developer-mode fixtures check shared profile preparation
and modal manager geometry through the actual editor action. Use the same explicit
Qt environment described above for every Windows test invocation.

Native geometry capture: run `developer-mode-test --profile-geometry <absolute-png>`
with `QT_QPA_PLATFORM=windows` and `QT_SCALE_FACTOR=1`, `1.5` or `2`. Each run waits
500 ms for the editor and another 500 ms for its manager, captures collapsed and
expanded Details, and writes size diagnostics. Do not substitute offscreen output
for native Windows DPI evidence. These checks build applications/tests only; they
do not authorize packages or installed-service changes.

For isolated captures also pass `--visual-check` to suppress the unrelated CLI
version probe. `--geometry-theme light|dark` and `--geometry-english` exercise
appearance/English strings. `QT_SCALE_FACTOR` multiplies the native screen DPR;
verify the emitted `.databases.json` rather than assuming the requested factor
is the final DPR. On this host's native 150% screen, factors 2/3, 1 and 4/3
produced measured DPR 1, 1.5 and 2.

For the GeoSite classification fixture, set `BIMERON_GEOSITE_IDS` to an external
JSON array of the real catalog IDs (the fixture normalizes the source's uppercase
envelope keys). The same native capture writes `.catalog.png`, `.topic.png`,
`.selected.png` (including a synthetic unavailable selection), `.minimum.png`
(590x350 logical pixels), and `.catalog.json` with measured DPR and geometry.
These are actual Qt picker captures using the application stylesheet, not HTML
mockups or saved user profiles. `profile-vless-test` uses the same optional IDs
file for diagnostic construction/filter timings; no timing threshold is enforced.


GeoData feedback regression captures now also write `.transfer.png`, `.failure.png`
and `.error-popup.png` beside `--profile-geometry` output. The transfer fixture
uses the application stylesheet and injected held/HTTP-429 replies, checks the
painted progress groove against row controls, and exercises keyboard error-popup
activation plus cancellation/retry without public traffic. The optional manual
`geodata-download-test --real-probe [--geosite]` makes one bounded real fixed-source
operation in test storage, prints only phase/codes or verified size/hash/tag and
removes its candidate; it is never invoked by CTest and publishes/selects nothing.


GeoIP bilingual-search fixtures embed the existing ru.json resource in
profile-vless-test and developer-mode-test. This exercises the same cached
English/Russian lookup used by the application, without a new dependency or
installed payload. The application already embeds this catalog.


The GeoSite transfer fixture additionally captures `.4-business-crm.png`,
`.5-weather.png` and `.unknown.png` beside the existing OS/update and selected
captures. Use a fresh output basename to preserve historical captures. Read each
`.catalog.json` for its actual DPR; native windows may land on different screens.

GeoSite topic-name search reuses the embedded Russian catalog and cached picker
row search text. Mac evidence import changes only curated labels/translations;
there is no new runtime research input, dependency or packaged payload. Native
fixtures also capture 4-ai and AI/ИИ/Codex/Claude/928Net/RU-CENTER queries under the
existing --profile-geometry workflow. See geosite-picker-trial.md for the external
179-ID provenance ledger, four Release builds, CTest results and runtime limits.

The mixed-purpose placement fixture also writes `.mixed-<original-id>.png` for
all 40 reviewed additions in each language. Use a fresh `mixed-*-native` basename
and the same documented native geometry workflow; set the reviewed
`BIMERON_GEODATA_CORE` as well as `BIMERON_GEOSITE_IDS`. Capture output is ignored
build evidence, never product metadata or package input.

The final Xiaomi AI delta uses the same fixture and fresh `final-delta-en-native`
and `final-delta-ru-native` basenames. Its `.search-xiaomi-ai.png` capture shows
the mixed MiMo/XiaoAI collection in both languages. Prior captures are retained.


The eight-section taxonomy fixture retains the populated stable `4-ai` topic in
Artificial intelligence. It additionally writes `.section-6.png`, `.section-7.png`
and `.section-8.png` for Ecosystems, Artificial intelligence and General lists,
and `.distinction-google.png`, `.distinction-youtube.png`,
`.distinction-github.png` and `.distinction-neuralink.png` using the existing
native `--profile-geometry` workflow. Use fresh `eight-*-native` basenames;
read `.catalog.json` for measured DPR. No build or packaging flow changes.


GeoSite interaction/order captures also write `.grouped-search.png`,
`.selected-search.png` and `.selected-empty.png`. Use
`developer-mode-test --visual-check --profile-geometry <absolute-png> --geosite-only`
with the existing language/theme, real-ID and native DPR environment above for
isolated picker captures. This uses the same capture function and MainWindow
stylesheet as the full editor fixture, waits for native clear-button animation,
and does not run or replace editor geometry acceptance. Normal CTest continues
to exercise the full editor/manager fixtures. The fixture anchors the picker to the primary screen. Use fresh `order-screen-*`
basenames and read `.catalog.json` for measured DPR. Build/package flow is unchanged.

### Protected repair broker package payload

The one-session repair implementation adds an independently installed broker path:
`repair/bimeron-repair.exe` under the Windows MSI installation directory, and
`/usr/libexec/bimeron/repair/bimeron-repair` on Linux. MSI records its installation
directory in HKLM `Software\Bimeron Network\Repair`; desktop discovery never uses
HKCU, PATH or an environment override and requires protected executable ancestry.
Windows includes the verified bundle's Wintun DLL and license beside the broker.
Manual protected development staging must also create this machine registration
when a separate GUI in `build/` is expected to discover the staged broker.
Copying the protected files alone does not register their location. The GUI
revalidates the registered executable and its ancestry before use.

Release packages ship the same pinned Core executable as the protected repair
broker. Package scripts explicitly reset its path and computed digest on every
configure and verify the staged broker against its target executable pin before
CPack. BIMERON_REQUIRE_CORE requires a broker matching both the supplied digest
and the target pin. GUI-only builds can omit it. PE/ELF checks remain mandatory.

For Windows recovery acceptance, install the matching Desktop and Core
components together in an isolated VM. Record the path and SHA-256 of the
broker that actually ran. A protected broker registered by MSI in HKLM takes
precedence over the adjacent and embedded copies. A GUI-only update can leave
an older broker handling repair, including when a stopped service cannot
report a pending update hold. Verify the selected broker, bundled Core and
embedded broker against the intended build before testing cleanup, preservation
of update protection and recovery without a downgrade.

Updating the bundled core version: after updating the archive pins and verifying
and extracting all four ZIPs, hash each bimeron(.exe) and update the four
BIMERON_CORE_EXECUTABLE_SHA256 pins together with version, revision and archive
pins. Executable pins identify extracted bytes, not ZIP bytes. Core archives use a fixed file time, so a replaced payload can keep an older mtime; CMake therefore embeds configure-time copies under `build/<target>/repair-bootstrap/<sha256>/`, and any byte change regenerates the GUI resources. `repair-resource-test` checks the embedded broker digest. Desktop 0.4.1 pinned Core `v0.4.0` (`67a7ad97`). The earlier Core `v0.4.0-beta.2` candidate (`5251bd09`) added the Go 1.26.11 and dependency security updates, control server identity hardening (bimeron-core #159) and the endless reconnect policy with kill switch hold (bimeron-core #163) to `v0.4.0-beta.1` (`5fcadd71`), which includes the repair window fix, bounded reconnect recovery, a clean stop after terminal reconnect failure (bimeron-core #138) and repair of differing service executables plus alternate-administrator readiness (bimeron-core #140), and first-attempt repair after an abnormal Windows service exit (bimeron-core #142), service updates that keep the previous service state (bimeron-core #146) and reclaiming a stale Bimeron Wintun adapter (bimeron-core #147).

Upgrade from brokerless 0.2.0 installs the broker and protected GUI bootstrap.
Migration and elevation behavior remain VM acceptance gates.

### Embedded protected-GUI repair bootstrap

When BIMERON_REPAIR_BROKER and its reviewed hash are configured, the target broker
is also embedded in the GUI resource. Windows embeds the package Wintun DLL and
`WINTUN-LICENSE.txt`; service installation requires both adjacent to the broker.
If the separate broker is missing, a protected GUI containing that resource can
be elevated once with the same bounded repair-session arguments. Its headless
entry runs before QApplication, settings and plugins. It provisions embedded
bytes into a digest-named protected directory, refuses mismatched existing bytes,
and launches the broker without another elevation. Linux exec preserves PID;
Windows retains the child and authenticates ancestry, creation time, protected
image and embedded digest before sending consent. Cache directories currently
remain across upgrades; no garbage collection is claimed.

The same elevated bootstrap also restores missing package-owned broker files:
Windows derives `repair/` from its own protected GUI directory; Linux requires
`/usr/bin` and derives `/usr/libexec/bimeron/repair`. Windows restores missing
adjacent Wintun DLL/license from the embedded resources. Present identical files
are untouched. Differing files, unsafe ancestry, reparse points and symlinks are
refused with a diagnostic, without overwriting package-owned bytes or requesting
another elevation. Cache and package provisioning share verified temporary-file
hashing and atomic no-replace rename; Linux reads with O_NOFOLLOW and hashes the
opened descriptor. Unsupported Linux GUI layouts refuse package provisioning.
`core-update-test` exercises this primitive with temporary inert bytes and injected
path policies; it never writes protected package paths or elevates.

Profile imports strip one UTF-8 BOM before validation/storage, retain the original
64 KiB input bound and reject invalid UTF-8. `profile-vless-test` checks storage,
BOM/invalid/duplicate-BOM inputs and bounds; `developer-mode-test` exercises the
actual MainWindow importer. File paths from selection, paste and file URLs use
that importer; there is no separate drag/drop file-import implementation.

This requires a protected updated GUI built with the reviewed payload. Old GUIs
and wholly writable portable installations cannot supply that entry point.
The existing Ed25519 update public key is available; Authenticode publisher
bootstrap trust is a distinct requirement. Cached older MSI repair cannot add
files absent from that MSI, and cached databases need not contain payload cabinets.
See [Microsoft installer source documentation](https://devblogs.microsoft.com/setup/resolving-prompts-for-source/).
The existing release pins are unchanged. Real UAC/polkit acceptance is outstanding.

Independent bootstrap negative fixtures: `python tests/RepairPayloadNegativeTest.py`
executes the production CMake validation block in temporary script mode with inert
PE/ELF header bytes. Thirty-two cases include required-but-empty brokers, wrong
target pins, positive acceptance, absent payload, wrong digest, wrong target
architecture, truncated headers, and bytes changed after the reviewed digest was
computed, for both supported architectures on both formats. No fixture is executed
or embedded. This is configure-gate evidence, not native executable validation or
verification/use race protection. There are no production test switches.

Bootstrap audit status: Linux uses O_NOFOLLOW, descriptor hashing and fexecve
in src/RepairBootstrap.cpp. Windows authenticatedChild returns an owned handle
bound to the socket. Alternate-administrator attribution, prompt counts, retained
handle lifetime and single dispatch across failures/repeated clicks/close-reopen
remain VM acceptance gates. Release remains blocked as described in release-0.3.0.md.

repair-payload-test registers the Python gate fixtures alongside msi-inventory-test.
Broker-enabled builds run repair-resource-test to hash the embedded Qt resource
against the configured digest; the existing *-test* install exclusion covers it.

## Optional offline MSI inventory

The supported build/package flow is unchanged. With standard-library Python on
Windows, run `python -B scripts/msi_inventory.py inspect <source.msi>` and redirect
JSON to a fresh file under ignored `build/msi-inventory/`. The utility opens only a
READONLY database, hashes embedded Binary streams and preserves authored metadata;
it never starts an installer session. Run `python -B scripts/msi_inventory.py check
<projection.json>` on any Python host to validate a saved projection. Exit 0 means
structural inventory success only: compatibility remains unresolved and native
eligibility remains false. Unknown tables/actions and all conditions require review.
Absent optional tables appear only in table_names when present; read failures abort.
Run `python -B -m unittest discover -s tests -p test_msi_inventory.py` for focused
checks. CTest registers the same command as `msi-inventory-test` (source-tree
working directory, no bytecode) when CMake finds a Python 3 interpreter; otherwise
configuration prints a status message and skips only this test, because Python is
not a build or packaging dependency. CI configures with
`-DBIMERON_REQUIRE_PYTHON_TESTS=ON`, which turns a missing interpreter into a
configuration error so the test cannot silently drop out of CI. The checks use saved fixtures and pass on
Linux and Windows. See [scope and observed artifacts](dev/ikev2-msi-compatibility.md); this procedure
does not replace release/runtime acceptance or establish installed/cache state.

Inventory projections now require exact supported observed table layouts and
Summary WordCount flags. Unsupported layouts fail closed. WordCount and cabinet
metadata do not authenticate releases or establish installed/cache state; extracted
stage sources remain derived artifacts. See the tracked per-hash source ledger.


Repair package integration verification (2026-11-14): the cached four Core ZIPs
verified, 32 production configure-gate cases passed, and Windows x64 plus WSL
Linux amd64 CTest each passed 10/10, including embedded-resource hashing.
The complete package-all.ps1 run produced exactly two MSI and two DEB 0.3.0
packages. Fresh MSI administrative extraction and WSL dpkg-deb extraction verified
all broker paths, executable pins and PE/ELF target machines, Windows adjacent
Wintun/license bytes and absence of *-test* files. Both ARM64 targets compiled and
packaged without runtime execution. Diff review and git diff --check passed.
Benchmarks/profiling are inapplicable to this packaging change. Qt ARM64 deployment
warned that dxcompiler.dll and dxil.dll were unavailable; no build failed.
No elevation, VM acceptance, service installation or host network change was run.
Release remains blocked on the documented real UAC/polkit gates and the upcoming
Core candidate re-freeze requires new pins, packages and verification.

Reconnect-candidate verification (2026-11-14): Core 0e08a5c8 archive and extracted
broker pins replaced e1cada7d together. The full four-package script completed;
Windows x64 and WSL Linux amd64 CTest each passed 10/10. Final extracted package
files match stage, executable architectures/pins, Wintun and GeoData. Two stale
local Windows output backups were preserved outside compiler output after rejecting
the first MSI, then all four packages were regenerated and reverified. The existing
Windows directory-copy install rule requires clean compiler output and package
inventory review. See release-0.3.0.md for final hashes and evidence. ARM64 remains
compile/package-only; the existing missing DX compiler DLL warning remains.
VM acceptance of this new Desktop/Core pair and final publication approval remain
outstanding. No performance-sensitive path or packaging flow was changed.

## Ubuntu 22.04 Linux release baseline

See [Linux compatibility](linux-compatibility.md) for specification and acceptance.
Build release DEBs on Ubuntu 22.04 with stock Qt 6.2.4, glibc 2.35 and GCC 11;
newer build hosts can silently introduce newer runtime symbol requirements.
The configure/build/package presets use schema 6 and require CMake >=3.25
(the project itself can configure without presets with CMake >=3.21). Ubuntu
22.04's CMake 3.22 can build manually; install a newer CMake in an isolated build
tool environment when using the preset scripts. It is not a runtime dependency.
The baseline build dependencies additionally include libgl1-mesa-dev. ARM64
cross-builds need the matching arm64 Qt/OpenGL development packages and GCC 11
cross-compiler, with amd64 host tools retained. On Ubuntu amd64, restrict archive
and security repository entries to arch=amd64 before adding arm64; arm64 Jammy
entries use ports.ubuntu.com/ubuntu-ports with main/universe and updates/security.

scripts/package-linux.sh checks the GUI's ELF symbol requirements before staging:
GLIBC <=2.35, GLIBCXX <=3.4.29, CXXABI <=1.3.13 and versioned Qt <=6.2.
A failed gate requires rebuilding on the baseline, not weakening dependencies.
CPack also runs dpkg-shlibdeps so actual runtime library requirements are declared,
including libc/libstdc++/Qt libraries. The DEB explicitly requires qt6-qpa-plugins
and qt6-translations-l10n. Qt is still supplied by ordinary distribution packages.

The full Windows/WSL script requires a baseline WSL build environment for its Linux
phase. On this host the existing WSL is Ubuntu 24.04: build the two MSIs with
scripts/package-all.ps1 -WindowsOnly, build both DEBs on the Ubuntu 22.04 VM using
scripts/package-linux.sh, then copy only the final DEBs into dist. Build Windows
first because its script clears existing distributables. Keep native Linux build
state/stage on that build host and use its own verified Core/GeoData caches; copy
only final packages and test evidence back. Recheck all four hashes and metadata.
Ubuntu 24.04 remains a newer-library CI target; amd64 CI now checks stock 22.04.
This does not claim Ubuntu 18.04/20.04, arbitrary derivatives or ARM64 runtime
acceptance. Native install/GUI/polkit and upgrade tests remain release gates.

## Desktop display metadata

Windows builds configure app.rc.in into build/<target>/app.rc using the project
version. The GUI PE FileDescription and ProductName are Bimeron; InternalName and
OriginalFilename retain bimeron-desktop and bimeron-desktop.exe. The existing
icon remains embedded. CompanyName is the brand Bimeron Network (shown as
Publisher in Task Manager Startup, matching the MSI Manufacturer from
CPACK_PACKAGE_VENDOR); LegalCopyright names the legal owner as
© 2026 NOOB RP LTD. These are plain strings: the UAC verified publisher
comes only from an Authenticode signature, which this metadata does not provide.
Qt applicationDisplayName is Bimeron, while applicationName/settings identity
remains Bimeron Desktop. Windows Run value Bimeron and its command are unchanged;
no startup migration or StartupApproved write is required. MSI shortcuts and
Linux desktop/autostart entries already use Bimeron. See
[display-name acceptance](dev/application-display-name.md) for validation and limits.

## Desktop 0.3.0 installer service servicing

The accepted [installer update specification](core-updates.md#desktop-030-installer-service-update-accepted)
supersedes historical package-only service preservation for 0.3.0. MSI and DEB
must best-effort update an installed older Core, or an equal-version Core with
a different executable build, after payload installation,
without a second elevation prompt or network download. Unknown versions skip.
VPN replacement interrupts the session; installer reconnection is not provided.
Native installer and ARM64 runtime checks remain release gates.

The implementation uses the existing GUI executable's headless
`--installer-update-core` entry before QApplication/settings/plugins. No new
packaged executable or runtime dependency is added. WiX 3 WixQuietExec64 runs
it deferred, without impersonation, after InstallFiles, with Return=ignore and
NOT REMOVE (also covering repair). Its captured output goes to the MSI log.
DEB postinst calls it only for configure, as root, and catches startup failure.
Windows discovery reads BimeronCore SCM configuration; Linux accepts the standard
Core-owned unit and fixed /usr/local/lib/bimeron/bimeron-core path. Unsupported
registration layouts skip. Both CLI executable paths require existing protected
path checks. CLI version queries have a 10-second deadline; replacement waits
for Core's own bounded operation/rollback rather than killing it mid-recovery.
CTest installer-core-test covers SemVer and injected decisions without servicing
the host. No package or VM run is part of these checks.

Installer service update verification (2026-11-15): Windows x64 Release build
(build/windows-amd64, Qt deployment OFF) and WSL Linux amd64 Release build
(build/linux-amd64) passed. CTest passed 11/11 on Windows and 10/10 on Linux.
After adding subprocess fixtures, focused installer-core-test passed again on
both. Fixtures execute only themselves for JSON version and nonzero exit checks.
The initial inventory-test failure was the historical no-custom-action assertion;
the revised test checks the exact new actions, elevation, ignore policy and order.
Source diff/security review and git diff --check passed. No benchmarks/profiling
apply. No final packages, dist writes, installed-service operations or VM checks
were performed. These GUI-only builds omit the optional embedded broker-resource
test. ARM64 and native MSI/DEB servicing remain release gates; this shared code
can affect both ARM64 targets, so they are deferred, not declared unaffected.

Equal-version installer servicing compares SHA-256 of the protected registered
service executable and bundle. If the installed hash cannot be read, full
40-hex CLI revisions are compared; unknown identity skips and logs. Hashes take
priority over revisions. Newer versions never downgrade; the bundle hash remains
mandatory for source update. Discovery and execution retain existing protection
checks and do not use IPC. No release packages are rebuilt by this change.

Equal-build comparison verification (2026-11-15): GUI-only Release builds passed
on Windows x64 and WSL Linux amd64; full CTest passed 11/11 and 10/10 respectively.
The first Windows test invocation preceded the developer fixture link; the full
suite was rerun after build completion. Installer fixtures cover equal prereleases
with different/identical hashes, hash priority over revision, full-revision fallback,
unknown identity, newer/invalid/absent decisions, hash I/O and nonfatal failure.
Diff/security review and git diff --check passed. No performance-sensitive runtime
path changed; benchmarks/profiling are inapplicable. No packages, dist changes,
service operations or VM acceptance were performed. ARM64 CI compilation/runtime
checks and native installer acceptance remain separate release evidence.

Package broker/BOM verification (2026-11-15): Windows x64 Release build passed
with Qt deployment OFF; full CTest passed 11/11 with QT_QPA_PLATFORM=offscreen,
QT_QPA_PLATFORM_PLUGIN_PATH and QT_QPA_FONTDIR=C:/Windows/Fonts as documented.
The native-platform attempt failed in the existing clipboard fixture with Windows
OleSetClipboard 0x800401d0; this is not native clipboard acceptance. An initial
offscreen run without the documented font directory failed a GeoData label check.
WSL Linux amd64 Release build and full CTest passed 10/10. The initial Windows
provisioning fixture found a retained QTemporaryFile native handle preventing
MoveFileEx (error 32); destroying that object before rename fixed the cause.
The old BOM-preserving import assertions were updated to the accepted normalized
storage rule. Diff/security review and git diff --check passed. No benchmark or
profiling applies to this explicit cold repair/import path. No package, dist,
pin, frozen candidate, installed service or network changes were made. Builds
omit optional embedded-resource fixtures; provisioning uses inert test bytes.
ARM64 CI and real UAC/polkit package restoration remain separate evidence.

The Windows in-app updater compares the protected bundled CLI with the
architecture-specific executable SHA-256 pinned by the build before probing
`service update-contract`. A matching signed archive alone does not enable
hold. After the helper exits, Desktop obtains a new authenticated hello and
status, and records a guarded resume attempt in the current Windows user's
local, non-roaming application data before dispatch. A service restart cannot
reset the attempt for the same residual profile and generation.

### Windows MSI service preflight

The Windows package embeds an architecture-matched, statically linked
preflight DLL in the MSI Binary table. It runs in InstallExecuteSequence
before InstallValidate for a locally installed product feature. Full UI
and quiet installation use the same check. Full removal skips the check.
A process snapshot taken before InstallValidate defers if Desktop is open in
a window, in the tray, or in another session. An unreadable process list also
defers. A same-name process whose identity is unknown counts as possibly
running Desktop. The interactive error asks the user to disconnect the VPN,
choose Quit from the tray, and retry. Quiet installation returns 1603 and
records the named `upgrade_deferred` reason in the verbose MSI log. The
snapshot is a refusal check, not a lock against a later concurrent launch.
The preflight queries SCM and hashes the registered service image at the
standard protected service location. An absent service or the exact pinned
bundle is allowed. Without a retained-Core inventory, distinct or unverified service evidence returns
`upgrade_deferred` before package execution, including when SCM reports
Stopped. SCM state alone does not establish clean VPN idle or compatibility.

This conservative path does not initiate service replacement. Interactive
hold and
session-bound Desktop relaunch and rollback require separate admission and
native acceptance. Verify the compiled MSI sequence places the preflight
before both InstallValidate and removal of the previous product.

For a quiet GUI upgrade, a package builder can set
`BIMERON_RETAINED_CORE_ARCHIVE` to one reviewed Windows Core release ZIP beside
its exact `update-manifest.json` and detached `.sig`. The build-only inventory
tool uses the GUI's verifier and trust set to check the signature, channel,
reviewed GUI range, IPC 1, profile format 1 and target OS/architecture. It
checks the signed ZIP name, size and hash, extracts the expected executable,
and checks its signed hash when present. The preflight DLL embeds the SHA-256
of those exact extracted bytes. The tool runs on the build host; opt-in builds
require a host that can execute the target-architecture verifier. Normal builds
require the pinned production keys and a stable release. Isolated local builds
can use their own keys and prereleases. An invalid configured input fails the
build. Omitting it leaves the additional admission path disabled.

The managed MSI is limited to 64 MiB. Its complete installed tree is limited to 160 MiB,
with at most 128 files of at most 64 MiB each and a 64 KiB canonical inventory.

For the Windows package presets, pass `-RetainedCoreDirectory <directory>` to
`scripts/package-all.ps1`. Supply exactly one reviewed release ZIP for each Windows
architecture beside its signed update manifest. Omitting the directory clears any
cached retained archive for both presets.

With Desktop closed and the expected service registration, a quiet install
(`/qn`) can retain a running, distinct Core whose protected image matches this
digest. The preflight log records `core_deferred_admin_required`. Core stays
in place; the caller checks the terminal MSI result for the GUI transaction.
Interactive installs, transitional/stopped services and unknown distinct
images still defer before InstallValidate. This record authorizes no service
operations or postcommit dispatch.

The optional Windows handoff lab target requires a local update test build
and an absolute `BIMERON_MSI_HANDOFF_TEST_RECEIPT` input. It embeds the
receipt at build time and has a separate output directory outside the
Windows install tree. The receipt binds the local MSI path and SHA-256, its
architecture, ProductCode and PackageCode, and the old and new GUI component
IDs, installed paths and executable SHA-256 values. The helper accepts no
runtime input. It verifies the MSI database read-only and independently
checks machine-context installed identities. It does not run the MSI or
start Desktop. Model tests cover waiting, verified success and rollback, a
late validator failure with the new image still installed, and reboot.
Production Update remains disabled pending signed Desktop metadata and
native acceptance.

The isolated handoff verifier also requires the sibling files
`.manifest`, `.signature`, and `.public-key` beside its configured
receipt. The Desktop manifest is separate from the Core update manifest and
has schema 1 and kind `desktop_msi`. It binds one release tag and Desktop
version to a Windows MSI name, size, architecture, ProductCode, PackageCode,
GUI ComponentId, MSI SHA-256 and GUI executable SHA-256. The detached Ed25519
signature covers the exact manifest bytes. The local test public key is
independent of the Core update trust set. Signed metadata must agree with the
local receipt, expected MSI bytes and database before the lab accepts it.
Production Desktop trust and the Update entry remain disabled.

The default handoff helper only verifies. `BIMERON_MSI_HANDOFF_LAB_EXECUTION`
adds explicitly gated execution and GUI acknowledgement to a local update
test build. It requires a compiled receipt that authorizes lab execution,
an unelevated interactive Windows session, exact old installation identity,
and protected helper and MSI paths outside the Desktop installation trees.
The helper holds the verified MSI read handle while waiting on the specific
system msiexec client it launched. It checks installed package and image
identity again before selecting the old or new GUI. Both GUI images must be
lab builds that support the private, one-use inherited event acknowledgement
after acquiring the single-instance lock and restoring the requested display
mode. The running Desktop starts the helper only after verifying the external
`BIMERON_MSI_HANDOFF_LAB_DIRECTIVE` and its sibling `.sig` with the pinned
`BIMERON_MSI_HANDOFF_LAB_DIRECTIVE_KEY`. Both files live in a protected
directory. The directive binds the architecture, old GUI digest, absolute
helper path and helper digest. An inherited old-process handle and a private
pipe bind the handoff to the running GUI and helper PIDs. The helper checks
the user SID, session and installed image before asking Desktop to exit.
Desktop captures its window or tray mode and releases its own connections.
The helper waits for process exit before starting MSI with basic UI so
the coordinator owns the restart. An isolated 0.4.1 target package can use
`BIMERON_MSI_HANDOFF_LAB_VERSION=0.4.1`. Historical 0.4.0 fixtures retain their explicit 0.4.0 override. With
`BIMERON_MSI_HANDOFF_LAB_ROLLBACK=ON`, that target schedules a failing
deferred action after InstallFiles to exercise Windows Installer rollback.
Keep these packages separate from supported release artifacts.
Execution fixtures explicitly author a per-machine Wix package. This keeps
the installed product and GUI component in the machine context that the
helper verifies with Windows Installer APIs. Legacy per-user registration
requires separate migration design and validation before production use.
For a same-Core lab using a different known baseline, pass its reviewed
executable digest in `BIMERON_MSI_HANDOFF_LAB_RETAINED_CORE_SHA256` and
provide the exact matching `BIMERON_CORE_ROOT`. Configure refuses an absent
or mismatched image. This changes only the lab installer's comparison pin.
The protected running service must still match it at install time. An uncertain outcome requests recovery
without selecting an image. A reboot result waits for manual revalidation.
This path remains out of production packages and does not enable MSI hold.

For production, use a separately serviced, signed native companion under an
administrator-writable machine directory outside both Desktop and Core
installation roots. Pin the trusted publisher and bind each allowed companion
version, architecture and image digest in signed Desktop update metadata.
Keep the companion and its runtime dependencies protected with no user-writable
lookup paths. Stage the signed directive and package under the same trust
boundary. Keep the old companion version available through terminal outcome,
rollback and GUI acknowledgement, then retire it after reconciliation.
Production trust, companion deployment and servicing, and active VPN update
and rollback acceptance are prerequisites for exposing the update action.

A Desktop MSI and any subsequent Core replacement have separate outcomes.
After the GUI acknowledges its restart, the coordinator rechecks the live
child process, owner session and image identity, both MSI registrations, and
the pending-reboot state. Only a verified successful Desktop update is
eligible for later Core replacement. A verified Desktop rollback restores
the old GUI and ends the operation. Ambiguity enters recovery.

A future Core replacement must use the existing authenticated in-app Core
update flow from the relaunched Desktop. The offer requires a verified
signed Core artifact, exact executable digest and a compatible trusted
helper. Fresh service capability and session checks precede any hold.
Keep hold disabled if any prerequisite fails. A Core rollback is a separate
service transaction and needs independent active VPN evidence.

Quiet admission of a running bundled or signed-compatible retained Core requires a running SCM process and a locked, hashed executable whose kernel file object matches the process image. The preflight rechecks SCM state, PID and process liveness before admission. Unavailable evidence defers installation.

For quiet bundled admission a stopped service must still be stopped with PID zero after hashing. Transitional states defer. Before WiX runs, CPack verifies the final staged Core against the effective digest compiled into the preflight DLL, including a lab override.

The Windows managed update coordinator keeps its authenticated SOURCE connection after prepare. Once the original Desktop has acknowledged exit and the held staged MSI identity still matches, the coordinator sends one execute request. It displays installation progress from SOURCE. Only SOURCE owns the Windows Installer transaction. A lost terminal response leaves the outcome unknown and permits read-only history lookup. Fresh consent for the Core update belongs to the relaunched Desktop.

### Windows coordinator runtime archive

The coordinator executable ships in the separate runtime archive and is excluded from the Desktop MSI payload.

For source provisioning, build the reviewed coordinator and its architecture-matched runtime into an isolated stage. Run
`python scripts/package-msi-coordinator.py <amd64|arm64> <stage> <new-output.zip> <reviewed-relative-members...>`.
The package contains the explicit file list and a compact LF-terminated UTF-8
`runtime-inventory.json`. Each entry records its relative path, size and SHA-256.
The coordinator basename is `bimeron-msi-coordinator.exe`. Record the exact ZIP
SHA-256 as `runtime_archive_sha256` in the version 2 Desktop coordinator role.
Source provisioning requires this archive-bearing role. The updater uses its
version 1 Core role. Sign only after reviewing the exact payload and validating
the helper's actual module loads on the supported Windows installation.

### Windows target GUI inventory

CPack generates the fixed MSI Binary stream `BimeronTargetGuiInventoryV1` from the
final installation stage before WiX links the package. Its compact UTF-8 JSON
ends with LF. The keys are `schema` (1), `architecture` (amd64 or arm64) and
`files`. Each entry contains `path`, `size` and `sha256`, in that order, sorted
by ASCII installation-relative path. The inventory covers every installed file
under INSTALL_ROOT, including the five required Qt, Monocypher and miniz notices.
Windows installation excludes the preflight linker's .exp and .lib outputs.
The linked cabinet must match the full inventory within its file and size limits.

Windows packaging requires Python 3.11+ and the WiX v3 decompiler beside the
linker. The CPack post-build check decompiles the linked MSI, reconstructs
destinations from its directories/components, reads extracted cabinet members
and compares the regenerated inventory byte for byte with the Binary stream.
A mismatch fails packaging. SOURCE must separately authenticate the signed
parent and exact MSI, verify machine registration and the actual installed
closure, restrict dynamic loading to approved roots and retain it through launch.
Windows diagnostics use the Windows SDK DNS and WMI libraries. The Desktop and its integration test embed the same versioned DNS catalogue as a Qt resource. The catalogue is part of the executable on all targets.

## Local SOCKS proxy credentials

Desktop stores per-profile listener credentials in Windows Credential Manager or Linux Secret Service. The private binding file contains item identifiers. The editor preserves manually configured listener credentials. Starting a profile with a bound item requires an available credential store and a Core daemon supporting authenticated start.

## Verify finished release packages offline

From the matching release checkout, place the four final packages and their
trusted `SHA256SUMS` in one directory. Run on Windows with PowerShell 7, Python 3 and Windows `tar.exe`.

```powershell
pwsh -NoProfile -File ./scripts/verify-release-packages.ps1 ./dist
```

A successful run prints the container, Core and repair SHA-256 values for each
target. A missing, duplicated or mismatched input stops the command with a
nonzero exit. The verifier reads the MSI database and its embedded cabinet and
streams the DEB data archive. It checks both executables against the target pin
in `cmake/core-release.cmake`. This is a static pre-publication check.

With Python 3 on the Windows host, run the positive control and seven rejection
cases on temporary copies of the packages and manifest:

```powershell
python ./tests/test-release-packages.py ./dist
```

### Guarded Restore lab payload

Windows amd64 local-update builds can stage a separately approved service image at `repair/target/bimeron.exe` with `BIMERON_RESTORE_TARGET`, `BIMERON_RESTORE_TARGET_VERSION` and `BIMERON_RESTORE_TARGET_SHA256`. Supply the protected repair broker and its independent pin as usual. Packaging checks the target PE machine and digest. Record both executable versions and digests from the extracted MSI before acceptance.

Windows residual cleanup requires a fresh installed-service hello advertising
`conditional_recovery_contract = 1` and the exact system owner, instance and
WFP generation. Desktop repeats the check after UAC and verifies the repair
pipe peer against the launched process and the locked, hash-pinned image.
It sends one version 3 conditional recovery request. Missing ownership,
a pending Restore or an unsupported broker keeps recovery pending. Local and
inherited resources have no system recovery identity. A lost reply after
dispatch produces an unknown outcome. The separate lab version 2 update-hold
operation can reconcile an authenticated pre-intent refusal after restart
by clearing only its own pending ID.

An unresolved Restore ID blocks automatic service and profile startup across restarts. Windows refuses generic disruptive repair of a running backend. An interrupted developer session without independent clean-exit evidence remains available for read-only diagnosis.
