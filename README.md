# EndWeaveClientRuntime

Minecraft 基岩版的 EndWeave 客户端宿主。只加载 EndWeave，不提供通用 Endstone 插件环境。Windows 和 Android 共用协议会话、玩家身份绑定、Python 宿主、包管理与翻译资源。

## 安装和更新

退出游戏后安装。手动部署时，将下表中的模组目录放到对应实例的 `mods/EndWeaveClientRuntime/`，确保下一层就是 `manifest.json`。Android 也可以直接导入构建生成的 `.mcmod`。

| 平台 | 模组目录 | wheel 来源 |
| --- | --- | --- |
| Windows x64 | `bin/windows/EndWeaveClientRuntime/` | [EndstoneMC 官方发布](https://github.com/EndstoneMC/endweave/releases) 的 Windows x64 兼容包 |
| Android ARM64 | `bin/android/EndWeaveClientRuntime/` | [MarmieQi 第三方构建](https://github.com/MarmieQi/endweave/releases) 的 Android ARM64 兼容包 |

- 更新宿主时保留 `data/`，其中包括 EndWeave 的 `config.toml` 和客户端的 `runtime_ui.json`。需要沿用已安装版本时也保留原来的 wheel。
- 单独更新 EndWeave 时，可从主菜单下载或导入，重启游戏生效。手动操作时退出游戏，在 `plugins/` 中只保留一个兼容的 `endstone_endweave-*.whl`。无需解压或重新编译宿主。没有 wheel 时不启用翻译。
- 旧版的 `endweave.zip` 和独立的 `_pipeline.so`、`_pipeline.pyd` 已停用。当前原生扩展随 wheel 分发。两端的 wheel 不能互换。
- 悬浮入口仅在主菜单显示。语言默认跟随游戏，可手动选择简体中文、繁体中文、英语、日语、俄语或巴西葡萄牙语。未识别的语言使用英语。

## 开发环境

以下命令在 Windows 主机的项目根目录运行。使用 PowerShell 7.4+、CPython 3.14、pip、curl.exe 和 tar。首次构建需要联网。Android 随包 wheel 的版本、摘要见 [upstream.json](upstream.json)。

### Windows x64

需要 Visual Studio 2022 的 C++ 工具链、Windows SDK、LLVM clang-cl 和 Xmake。LeviLamina 客户端版本、ImGui 和 Python 开发依赖由 [xmake.lua](xmake.lua) 声明。

~~~powershell
xmake f -p windows -a x64 -m release
xmake
~~~

首次配置后直接运行 `xmake`。默认目标编译三个原生目标，并由 [Xmake 打包模块](xmake/windows.lua) 组装嵌入式 CPython、依赖、宿主源码、清单和 wheel。发布包为 `bin/EndWeaveClientRuntime-win-x64.zip`。仅编译主 DLL 可运行 `xmake build EndWeaveClientRuntime`。

默认打包时从 EndstoneMC 最新 Release 选择 Windows x64 ABI3 wheel。增量构建无需重新打包时不查询 Release。若要指定本地文件，可使用以下命令。该选项会保存在 Xmake 配置中，恢复自动选择可用 `xmake f --wheel=`。

~~~powershell
xmake f --wheel=build/cache/windows/endstone_endweave-0.7.0-cp312-abi3-win_amd64.whl
xmake
~~~

调试时用 `xmake f -m debug` 切换，发布前切回 `release` 并重新构建。两种模式共用 Windows 发布目录。

### Android ARM64

需要 CMake 3.28+、Ninja、JDK 21、Android SDK Platform 28、Build Tools 37.0.0 和 SDK 内的 NDK 28.2.13676358。设置 `JAVA_HOME` 和 `ANDROID_HOME`。SDK 根目录也可以通过 `-Sdk` 指定。

~~~powershell
pwsh -File ./build.ps1
~~~

[build.ps1](build.ps1) 配置 NDK 工具链，由 [AndroidDependencies.cmake](cmake/AndroidDependencies.cmake) 准备依赖，再构建 CMake 的 `android_package` 目标。默认使用 `arm64-v8a`、API 28、静态 libc++ 和 `MinSizeRel`。可用 `-BuildTools`、`-NdkVersion` 指定已安装的工具版本。切换 NDK 时使用新的 CMake 构建目录。

- 中间产物位于 `build/android/<Configuration>/`。例如 `-Configuration Debug` 的未剥离库位于 `build/android/Debug/`。安装包中的原生库会剥离调试符号。
- [AndroidUi.cmake](cmake/AndroidUi.cmake) 编译 Java、运行 D8 并将 DEX 嵌入 `libewclient.so`。无需另装 APK。
- [AndroidPackage.cmake](cmake/AndroidPackage.cmake) 使用 CMake 安装规则生成 `bin/EndWeaveClientRuntime-android-arm64.mcmod` 和手动安装目录。不同配置共用发布目录。
- 在默认配置下仅重新编译宿主可运行 `cmake --build build/android/MinSizeRel --target ewclient`。更新 Python 文件或 wheel 后需要重新打包。

## 构建目录

| 路径 | 用途 |
| --- | --- |
| `build/windows/x64/<mode>/` | Windows 原生编译产物及调试符号 |
| `build/windows/packages/`、`build/windows/i18n/` | 按 Python 版本缓存的依赖和生成的语言表 |
| `build/android/<Configuration>/` | Android 原生库、DEX、语言表和 Python 打包中间文件 |
| `build/cache/windows/`、`build/cache/android/` | 各平台的 CPython 下载包和 EndWeave wheel |
| `build/tests/desktop/`、`build/tests/resolve/`、`build/tests/i18n/` | 桌面生命周期、ARM64 解析和国际化测试产物 |
| `build/.objs/`、`build/.deps/`、`build/.prelink/` | Xmake 和 LeviLamina 自动管理的中间文件 |
| `deps/` | Android 的 CPython SDK 及 Preloader 头文件 |
| `bin/` | 两端安装目录和发布包 |

清理单个平台时可以保留 `build/cache/` 复用下载。完整移除 `build/` 后需重新编译、生成测试产物，并可能重新下载依赖。显式指定的本地 wheel 请保存在构建目录外。游戏库样本和分析记录也应单独保存。

## 运行机制

| 职责 | Windows | Android |
| --- | --- | --- |
| 加载、游戏接口与 Tick | `src/windows/entry.cpp`，LeviLamina 客户端 | `src/entry.cpp`，Preloader、`specs/Client.h` 和 `src/resolve/` 动态解析 |
| 联机入口 | 外部服列表、好友加入流程、Realms 请求 | `src/bridge/Network.cpp` 接入 NetworkWorldInfo、好友加入流程和 Realms 请求 |
| 主菜单 | `src/windows/ui/`，Dear ImGui，DX11/DX12 | `src/android/java/` 和 `src/android/ui/`，Java 与 JNI |
| wheel 解压缓存 | `plugins/.local/` | 应用私有代码缓存中的 `plugins/` |

两端都从游戏的连接流程获取信息，无需主动探测服务器。外部服或好友连接缺少有效目标协议、协议相同或不受支持时，走原生连接。Realms 有单独的版本协商逻辑，启用且本机协议低于 wheel 支持的最高协议时，在相关请求中使用该版本，并在加入时选择对应协议。

- `src/bridge/PacketSession.cpp` 在握手时消费一次目标协议，双方协议不同且均受支持时才创建翻译会话。Windows 从游戏枚举获取握手包 ID，Android 通过包名匹配游戏的 getName 和 getId，解析 ID。
- 两端在本地玩家世界 Tick 中读取 `UserEntityIdentifierComponent` 的客户端 UUID。共享层只在翻译会话中绑定一次，空 UUID 不绑定，断开或重新握手后清除旧身份。这里读取的是游戏客户端身份，代理服可能使用不同的玩家列表 UUID。
- 宿主不再编译或链接 bedrock-protocol。协议转换仍由所安装的 EndWeave wheel 处理。
- `src/embed.cpp` 管理解释器和回调。`python/client_host.py` 负责插件生命周期，`python/client_network.py` 适配数据包和玩家事件。世界 Tick 驱动调度器。
- `python/wheel_loader.py` 检查包名、平台标签和入口，按 SHA-256 复用解压缓存。`python/package_manager.py` 管理下载、待生效操作和设置。
- `src/i18n/lang/` 是双端共享文案，`generate.py` 检查键和占位符并生成 C++ 资源。

## 验证

Windows 完成打包后，使用支持协议 2225 和 2259 的 Windows wheel 运行桌面测试。它覆盖启停、协议选择、UUID 和 Tick。以下示例使用 0.7.0。

~~~powershell
$wheel = Get-Item ./bin/windows/EndWeaveClientRuntime/plugins/endstone_endweave-0.7.0-*.whl
pwsh -File tests/desktop.ps1 -Wheel $wheel.FullName
New-Item -ItemType Directory -Force build/tests/i18n | Out-Null
clang++ -std=c++23 -Isrc -Ibuild/windows/i18n tests/i18n.cpp src/i18n/Translator.cpp -o build/tests/i18n/i18n-test.exe
./build/tests/i18n/i18n-test.exe
~~~

Android 可用 `python -B tests/resolve.py <libminecraftpe.so 路径>` 离线检查 ARM64 解析和地址重定位。该测试不验证游戏内挂接。

真机验收需要已连接的 ADB 设备、root 读取进程映射的权限，以及已安装 wheel 并启动的游戏。在主菜单执行 `pwsh -File ./verify.ps1 -Device <设备序列号>`，脚本将模块映射和日志写入 `evidence/game.log`。实际 Tick 和联机转换需要另行进入世界或服务器验证。正常退出时可检查同一进程的 `DISABLED` 和 `Interpreter finalized clean=1`，强制停止可能跳过停用回调。

## 致谢

EndWeaveClientRuntime 的运行时设计灵感来自 [LiteLDev/LeviStone](https://github.com/LiteLDev/LeviStone)。LeviStone 让 Endstone 插件可以在使用 LeviLamina 的基岩版服务端上运行。受此启发，我们为 Windows 和 Android 基岩版客户端开发了专门加载 EndWeave 的运行环境。

感谢以下项目及其贡献者：

- [Endstone](https://github.com/EndstoneMC/endstone) 提供了宿主适配的插件 API。
- [EndWeave](https://github.com/EndstoneMC/endweave) 负责基岩版跨版本协议转换。
- [LeviLamina](https://github.com/LiteLDev/LeviLamina) 为 Windows 客户端提供模组加载与游戏接口。

## 版权与分发

Copyright 2026 MarmieQi。宿主采用 [Apache-2.0](LICENSE)，署名见 [NOTICE](NOTICE)。MarmieQi 对从 LHolo 复用且拥有版权的部分在本宿主中单独授予 Apache-2.0 许可。LHolo 原项目的 GPL-3.0 授权保持不变。第三方代码和二进制沿用各自许可，详见 [第三方声明](THIRD_PARTY_NOTICES.md)。

Windows 和 Android 打包时读取 [许可清单](licenses/manifest.txt)。手动分发时请完整复制模组目录，保留 LICENSE、NOTICE、THIRD_PARTY_NOTICES.md、licenses/、Python 运行时和 wheel 内的许可文件。升级依赖时同步核对清单与原文。

检查更新会访问 GitHub 发布接口。公开诊断信息前请移除设备地址、服务器地址、UUID 和本地路径。不要提交 evidence/、个人配置或签名密钥。

NOT AN OFFICIAL MINECRAFT PRODUCT. NOT APPROVED BY OR ASSOCIATED WITH MOJANG OR MICROSOFT.
