# 第三方组件与署名

宿主的 Apache-2.0 授权仅覆盖 MarmieQi 有权许可的部分。以下版本用于定位本次整理的许可文本。升级依赖或替换 wheel 时，请按实际构建重新核对。安装包只携带对应平台及 common 目录的文本。

## 两个平台

- [EndWeave](https://github.com/EndstoneMC/endweave) 0.7.0，由 The Endstone Project 开发，Apache-2.0。原始许可随 wheel 保留。Windows 使用官方 wheel，Android 使用 [MarmieQi 分支](https://github.com/MarmieQi/endweave) 为 Android ARM64 重新编译的扩展。宿主内的 python/endstone 是兼容接口。
- wheel 的原生扩展涉及 [bedrock-protocol](https://github.com/EndstoneMC/bedrock-protocol/tree/v0.5.2) 0.5.2（MIT）、[nanobind](https://github.com/wjakob/nanobind)（BSD-3-Clause）和 [robin-map](https://github.com/Tessil/robin-map)（MIT）。许可见 licenses/common/ 下的同名文件。后两份取自 Android 构建使用的 nanobind 3.1.0，Windows 官方构建的具体版本未锁定。
- [CPython](https://www.python.org/downloads/) 使用 PSF License 及其附带声明。Windows 嵌入版 3.14.6 见 runtime/LICENSE.txt，Android 3.14.5 见 runtime.zip 内的 LICENSE.txt。保留标准库内附的第三方声明及 Windows 运行库的各自条款。
- 运行时相关的 [OpenSSL](https://github.com/openssl/openssl) 3.0.20 / 3.5.7（Apache-2.0）、[zlib](https://github.com/madler/zlib) 1.3.1（Zlib）、[Zstandard](https://github.com/facebook/zstd) 1.5.7（BSD-3-Clause）见 licenses/common/ 下的 openssl.txt、zlib.txt、zstd.txt。

## Python 包

Windows 在 runtime/site-packages/，Android 在 runtime.zip 根目录。请保留每个包的 .dist-info/，其中包含 METADATA、许可原文和随包提供的 NOTICE。

| 包 | 许可 |
| --- | --- |
| aiohappyeyeballs | PSF-2.0 |
| aiohttp | Apache-2.0，内含 llhttp 的 MIT 声明 |
| aiosignal、frozenlist、multidict、propcache、yarl | Apache-2.0 |
| attrs、tomlkit | MIT |
| idna | BSD-3-Clause |
| packaging | Apache-2.0 或 BSD 双授权 |

## Windows

原文位于 licenses/windows/。

| 来源 | 许可文件 |
| --- | --- |
| [LeviLamina v26.60.14](https://github.com/LiteLDev/LeviLamina/tree/v26.60.14) 开源部分 | LeviLamina-LGPL.txt 和 LeviLamina-GPL.txt，另见[闭源部分条款](https://github.com/LiteLDev/LeviLamina/blob/v26.60.14/EULA.en.md) |
| [Dear ImGui v1.92.9-docking](https://github.com/ocornut/imgui) | imgui.txt（MIT） |
| [JSON for Modern C++ v3.12.0](https://github.com/nlohmann/json) | nlohmann-json.txt（MIT） |
| [fmt 11.2.0](https://github.com/fmtlib/fmt) | fmt.txt（MIT 及例外） |
| [LevelDB 1.23](https://github.com/google/leveldb)、[Snappy 1.2.2](https://github.com/google/snappy) | leveldb.txt、snappy.txt（BSD 及附带声明） |

## Android

licenses/android/ 下的 libcxx.txt 来自 [LLVM libc++ 19.1.7](https://github.com/llvm/llvm-project/tree/llvmorg-19.1.7/libcxx)（Apache-2.0 含 LLVM 例外），libffi.txt 来自 [libffi 3.4.8](https://github.com/libffi/libffi)，bzip2.txt 来自 [bzip2 1.0.8](https://github.com/libarchive/bzip2)。

## 外部环境

Minecraft、启动器和加载器由用户另行安装。Windows 的 SymbolProvider 1.3.0 和 Android 的 preloader-android（175ef825）按来源列出，未在引用版本中找到明确许可。宿主授权不涵盖这些组件。
