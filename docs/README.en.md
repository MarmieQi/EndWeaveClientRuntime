# VerSpan

[简体中文](../README.md) · English

**Cross-version multiplayer for Minecraft Bedrock Edition**

VerSpan uses [EndWeave](https://github.com/EndstoneMC/endweave) to let you join servers running different versions of Minecraft without switching your game version. It supports external servers, Xbox friends’ worlds, and Realms on Windows and Android.

> VerSpan is an unofficial third-party project with no affiliation with EndstoneMC.

## Installation and updates

Click the floating button on the main menu to see which versions EndWeave supports.

Close the game before installing VerSpan. Both packages include Python and EndWeave.

| Platform | Installation | EndWeave source |
| --- | --- | --- |
| Windows x64 | Extract `VerSpan-client-windows-x64.zip` into your instance’s `mods/VerSpan/` folder. Check that `manifest.json` sits directly inside that folder. | [Official EndstoneMC release](https://github.com/EndstoneMC/endweave/releases) |
| Android ARM64 | Import `VerSpan-client-android-arm64.mcmod` into LeviLauncher. | [Third-party build by MarmieQi](https://github.com/MarmieQi/endweave/releases) |

- **Updating VerSpan** — Keep `data/config.toml` and `data/runtime_ui.json`. To keep your current version of EndWeave, also save its wheel file.
- **Updating EndWeave** — Download or import the plugin from the main menu, then restart the game. For a manual update, close the game and leave only one compatible `endstone_endweave-*.whl` in `plugins/`. Leave the file compressed.
- **Language** — The interface follows the game language by default. It supports Simplified Chinese, Traditional Chinese, English, Japanese, Russian, and Brazilian Portuguese. Other languages fall back to English.

## Development environment

Run the commands below from the project root on Windows. You’ll need PowerShell 7.4 or later, CPython 3.14, pip, curl.exe, and tar. The first build requires internet access. See [upstream.json](../upstream.json) for the bundled Android wheel’s version and checksum.

### Windows x64

Install the Visual Studio 2022 C++ toolchain, Windows SDK, LLVM clang-cl, and Xmake. [xmake.lua](../xmake.lua) specifies the LeviLamina client version, ImGui, and Python development dependencies.

~~~powershell
xmake f -p windows -a x64 -m release
xmake
~~~

After configuration, run `xmake` to rebuild. By default, Xmake downloads the Windows x64 ABI3 wheel from the latest EndstoneMC release. To use a local wheel, specify its path as shown below. Xmake remembers this setting until you run `xmake f --wheel=` to restore automatic selection.

~~~powershell
xmake f --wheel=build/cache/windows/endstone_endweave-0.7.0-cp312-abi3-win_amd64.whl
xmake
~~~

Use `xmake f -m debug` for debugging and switch back to `release` before publishing. To build only the main DLL, run `xmake build VerSpan`.

### Android ARM64

Install CMake 3.28 or later, Ninja, JDK 21, Android SDK Platform 28, Build Tools 37.0.0, and NDK 28.2.13676358 under the Android SDK. Set `JAVA_HOME` and `ANDROID_HOME`. You can also pass the SDK root with `-Sdk`.

~~~powershell
pwsh -File ./build.ps1 -Configuration Release
~~~

[build.ps1](../build.ps1) defaults to `MinSizeRel` and targets `arm64-v8a` at API level 28. Use `-BuildTools` and `-NdkVersion` to select tool versions. Use a fresh build directory when changing NDK versions.

## Mod manifest and build directories

Both platforms share the [manifest.json](../manifest.json) template. On Windows, LeviBuildScript’s `modpacker` fills in the client metadata. On Android, CMake sets the entry type to `preload-native`. Before publishing, check that the VerSpan version matches across `xmake.lua`, `CMakeLists.txt`, and [lip.toml](../lip.toml).

| Directory | Contents |
| --- | --- |
| `bin/` | Release archives and complete installations under `windows/VerSpan/` and `android/VerSpan/` |
| `build/` | Intermediate files, cached downloads, and test outputs |
| `deps/` | Android CPython SDK and Preloader headers |

For manual Windows deployment, use `bin/windows/VerSpan/`. The `bin/VerSpan/` directory contains only the native build outputs.

## How it works

| Component | Windows | Android |
| --- | --- | --- |
| Loading, game interfaces, and ticks | LeviLamina client in `src/windows/entry.cpp` | Preloader in `src/entry.cpp`, with dynamic resolution in `specs/Client.h` and `src/resolve/` |
| Multiplayer | External server list, friend joins, and Realms requests | `src/bridge/Network.cpp` handles NetworkWorldInfo, friend joins, and Realms requests |
| Main menu | Dear ImGui with DX11/DX12 in `src/windows/ui/` | Java and JNI in `src/android/java/` and `src/android/ui/` |
| Extracted wheel cache | `plugins/.local/` | `plugins/` inside the app’s private code cache |

Both platforms prefer the protocol number reported by the game. If it’s missing for a manually added server, VerSpan probes the server in the background. If the probe fails, VerSpan uses the fallback protocol if configured.

For external servers and friends’ worlds, VerSpan uses the native connection when the target protocol remains unknown, both sides use the same protocol, or translation is unsupported. When Realms negotiation is enabled, VerSpan uses the highest protocol supported by EndWeave only if it exceeds the client’s protocol.

- `src/bridge/PacketSession.cpp` starts a translation session only when the protocols differ and both are supported. Translation requires EndWeave.
- On each platform, VerSpan reads the local player’s client UUID during a world tick. It binds the UUID once per translation session and clears it on disconnect or a new handshake. Proxy servers may use a different UUID in the player list.
- `src/embed.cpp` manages the Python interpreter. `python/client_host.py` manages the plugin lifecycle, and `python/client_network.py` adapts packets and player events. EndWeave handles protocol translation.

## Testing

After building the Windows package, run the desktop tests with a Windows wheel that supports protocols 2225 and 2259. These tests cover startup, shutdown, protocol selection, UUID binding, and ticks. The example uses EndWeave 0.7.0.

~~~powershell
$wheel = Get-Item ./bin/windows/VerSpan/plugins/endstone_endweave-0.7.0-*.whl
pwsh -File tests/desktop.ps1 -Wheel $wheel.FullName
New-Item -ItemType Directory -Force build/tests/i18n | Out-Null
clang++ -std=c++23 -Isrc -Ibuild/windows/i18n tests/i18n.cpp src/i18n/Translator.cpp -o build/tests/i18n/i18n-test.exe
./build/tests/i18n/i18n-test.exe
~~~

For Android, run `python -B tests/resolve.py <path-to-libminecraftpe.so>` to check ARM64 resolution and address relocation offline. In-game hooks require a separate device test.

Android resolves the menu and language interfaces and installs the screen observer before returning from enable. The worker resolves the remaining interfaces, prepares the native libraries, starts Python and attaches the network hooks. A successful enable means the worker was launched. On both cold and repeat launches, check the VerSpan log for `Enable (ms)`, `Startup (ms)`, `Network peer attached` and `Android UI shell installed`. Verify the floating button works on the first visit to the main menu.

Connect a device over ADB with root access to read process maps. Install the wheel and launch the game. At the main menu, run `pwsh -File ./verify.ps1 -Device <device-serial>` to save module mappings and logs to `evidence/game.log`. Enter a world or join a server to verify ticks and translation. After a normal exit, look for `DISABLED` and `Interpreter finalized clean=1` from the same process. A forced stop may skip the shutdown callback.

## Acknowledgments

[LeviStone](https://github.com/LiteLDev/LeviStone) inspired VerSpan’s runtime design. Thanks to the following projects and their contributors.

- [Endstone](https://github.com/EndstoneMC/endstone) provides the plugin API that VerSpan adapts.
- [EndWeave](https://github.com/EndstoneMC/endweave) translates between Bedrock protocol versions.
- [LeviLamina](https://github.com/LiteLDev/LeviLamina) provides mod loading and game interfaces for the Windows client.

## Copyright and distribution

Copyright © 2026 MarmieQi

The VerSpan host is licensed under [Apache-2.0](../LICENSE). See [NOTICE](../NOTICE) for details. Third-party components retain their own licenses, listed in [Third-party notices](../THIRD_PARTY_NOTICES.md). Include the bundled licenses and attribution files when redistributing VerSpan.

Update checks contact the GitHub Releases API. Remove device and server addresses, UUIDs, and local paths before sharing diagnostic logs.

NOT AN OFFICIAL MINECRAFT PRODUCT. NOT APPROVED BY OR ASSOCIATED WITH MOJANG OR MICROSOFT.
