# VerSpan

简体中文 · [English](docs/README.en.md)

**基岩版客户端跨版本联机模组**

基于 [EndWeave](https://github.com/EndstoneMC/endweave)，让 Minecraft 基岩版客户端能够加入不同协议版本的服务器，无需频繁切换游戏版本。

支持 Windows 和 Android，可跨版本加入外部服务器、Xbox 好友世界和 Realms。

> VerSpan 是非官方第三方项目，与 EndstoneMC 无隶属关系。

## 安装和更新

点击游戏主菜单的悬浮按钮，可查看 EndWeave 支持的版本范围。

退出游戏后，按平台安装。两个安装包都已包含 Python 和 EndWeave。

| 平台 | 安装方式 | EndWeave 来源 |
| --- | --- | --- |
| Windows x64 | 将 `VerSpan-client-windows-x64.zip` 解压到实例的 `mods/VerSpan/`，确保该目录下直接包含 `manifest.json` | [EndstoneMC 官方发布](https://github.com/EndstoneMC/endweave/releases) |
| Android ARM64 | 用 LeviLauncher 导入 `VerSpan-client-android-arm64.mcmod` | [MarmieQi 第三方构建](https://github.com/MarmieQi/endweave/releases) |

- **更新宿主**时保留 `data/` 中的 `config.toml` 和 `runtime_ui.json`。如需沿用现有 EndWeave 版本，请保留对应的 wheel。
- **更新 EndWeave** 时，在主菜单下载或导入插件包，重启游戏生效。手动安装时，退出游戏后在 `plugins/` 中只保留一个适用于当前平台的 `endstone_endweave-*.whl`。无需解压。
- **界面语言**默认跟随游戏，支持简体中文、繁体中文、英语、日语、俄语和巴西葡萄牙语。其他语言默认使用英语。

## 开发环境

以下命令在 Windows 主机的项目根目录运行。使用 PowerShell 7.4+、CPython 3.14、pip、curl.exe 和 tar。首次构建需要联网。Android 随包 wheel 的版本、摘要见 [upstream.json](upstream.json)。

### Windows x64

需要 Visual Studio 2022 的 C++ 工具链、Windows SDK、LLVM clang-cl 和 Xmake。LeviLamina 客户端版本、ImGui 和 Python 开发依赖由 [xmake.lua](xmake.lua) 声明。

~~~powershell
xmake f -p windows -a x64 -m release
xmake
~~~

首次配置后直接运行 `xmake`。默认从 EndstoneMC 最新 Release 下载 Windows x64 ABI3 wheel。指定本地 wheel 的配置会保留，使用 `xmake f --wheel=` 恢复自动选择。

~~~powershell
xmake f --wheel=build/cache/windows/endstone_endweave-0.7.0-cp312-abi3-win_amd64.whl
xmake
~~~

调试时用 `xmake f -m debug`，发布前切回 `release`。仅编译主 DLL 可运行 `xmake build VerSpan`。

### Android ARM64

需要 CMake 3.28+、Ninja、JDK 21、Android SDK Platform 28、Build Tools 37.0.0 和 SDK 内的 NDK 28.2.13676358。设置 `JAVA_HOME` 和 `ANDROID_HOME`。SDK 根目录也可以通过 `-Sdk` 指定。

~~~powershell
pwsh -File ./build.ps1 -Configuration Release
~~~

[build.ps1](build.ps1) 默认使用 `MinSizeRel`，目标为 `arm64-v8a`、API 28。可用 `-BuildTools` 和 `-NdkVersion` 指定工具版本。切换 NDK 时请使用新的构建目录。

## 模组清单与构建目录

两端共用 [manifest.json](manifest.json) 模板。Windows 由 LeviBuildScript 的 `modpacker` 填入客户端信息，Android 由 CMake 设置 `preload-native` 入口。发布前保持 `xmake.lua`、`CMakeLists.txt` 和 [lip.toml](lip.toml) 中的宿主版本一致。

| 目录 | 用途 |
| --- | --- |
| `bin/` | 发布包及完整安装目录 `windows/VerSpan/`、`android/VerSpan/` |
| `build/` | 构建中间产物、下载缓存和测试产物 |
| `deps/` | Android 的 CPython SDK 和 Preloader 头文件 |

手动部署 Windows 时使用完整安装目录。`bin/VerSpan/` 仅包含原生打包产物。

## 运行机制

| 职责 | Windows | Android |
| --- | --- | --- |
| 加载、游戏接口与 Tick | `src/windows/entry.cpp`，LeviLamina 客户端 | `src/entry.cpp`，Preloader、`specs/Client.h` 和 `src/resolve/` 动态解析 |
| 联机入口 | 外部服列表、好友加入流程、Realms 请求 | `src/bridge/Network.cpp` 接入 NetworkWorldInfo、好友加入流程和 Realms 请求 |
| 主菜单 | `src/windows/ui/`，Dear ImGui，DX11/DX12 | `src/android/java/` 和 `src/android/ui/`，Java 与 JNI |
| wheel 解压缓存 | `plugins/.local/` | 应用私有代码缓存中的 `plugins/` |

两端优先使用游戏提供的协议号。手动添加的服务器缺少协议号时，VerSpan 会异步探测，探测失败时使用已设置的兜底协议。外服和好友联机若仍无法确定协议、双方协议相同或不支持转换，则走原生连接。Realms 启用版本协商后，仅在本机协议较低时使用 EndWeave 支持的最高协议。

- `src/bridge/PacketSession.cpp` 仅在双方协议不同且均受支持时建立翻译会话。没有安装 EndWeave 时不启用翻译。
- 两端在世界 Tick 中读取本地玩家的客户端 UUID，每个翻译会话只绑定一次，断开或重新握手后清除。代理服的玩家列表可能使用不同的 UUID。
- `src/embed.cpp` 管理 Python 解释器，`python/client_host.py` 管理插件生命周期，`python/client_network.py` 适配数据包和玩家事件。协议转换由 EndWeave 负责。

## 验证

Windows 完成打包后，使用支持协议 2225 和 2259 的 Windows wheel 运行桌面测试。它覆盖启停、协议选择、UUID 和 Tick。以下示例使用 0.7.0。

~~~powershell
$wheel = Get-Item ./bin/windows/VerSpan/plugins/endstone_endweave-0.7.0-*.whl
pwsh -File tests/desktop.ps1 -Wheel $wheel.FullName
New-Item -ItemType Directory -Force build/tests/i18n | Out-Null
clang++ -std=c++23 -Isrc -Ibuild/windows/i18n tests/i18n.cpp src/i18n/Translator.cpp -o build/tests/i18n/i18n-test.exe
./build/tests/i18n/i18n-test.exe
~~~

Android 可用 `python -B tests/resolve.py <libminecraftpe.so 路径>` 离线检查 ARM64 解析和地址重定位。该测试不验证游戏内挂接。

Android 启用时同步解析菜单和语言接口并安装屏幕监听，避免遗漏首次主菜单事件。其余解析、原生库准备、Python 初始化和网络挂接在后台执行。启用返回成功只表示启动任务已提交。冷启动和再次启动时分别检查 VerSpan 日志中的 `Enable (ms)` 和 `Startup (ms)`，确认出现 `Network peer attached` 和 `Android UI shell installed`，并验证首次进入主菜单时悬浮按钮可用。

真机验收需要已连接的 ADB 设备、root 读取进程映射的权限，以及已安装 wheel 并启动的游戏。在主菜单执行 `pwsh -File ./verify.ps1 -Device <设备序列号>`，脚本将模块映射和日志写入 `evidence/game.log`。实际 Tick 和联机转换需要另行进入世界或服务器验证。正常退出时可检查同一进程的 `DISABLED` 和 `Interpreter finalized clean=1`，强制停止可能跳过停用回调。

## 致谢

本项目的运行时设计灵感来自 [LeviStone](https://github.com/LiteLDev/LeviStone)。感谢以下项目及其贡献者。

- [Endstone](https://github.com/EndstoneMC/endstone) 提供了宿主适配的插件 API。
- [EndWeave](https://github.com/EndstoneMC/endweave) 负责基岩版跨版本协议转换。
- [LeviLamina](https://github.com/LiteLDev/LeviLamina) 为 Windows 客户端提供模组加载与游戏接口。

## 版权与分发

Copyright © 2026 MarmieQi

宿主采用 [Apache-2.0](LICENSE) 许可证，详见 [NOTICE](NOTICE)。第三方组件沿用各自的许可证，见[第三方声明](THIRD_PARTY_NOTICES.md)。分发时请保留随包提供的许可和署名文件。

检查更新会访问 GitHub 发布接口。分享诊断日志前请移除设备地址、服务器地址、UUID 和本地路径。

NOT AN OFFICIAL MINECRAFT PRODUCT. NOT APPROVED BY OR ASSOCIATED WITH MOJANG OR MICROSOFT.
