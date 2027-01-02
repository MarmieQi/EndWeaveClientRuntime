#requires -Version 7.4
# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

param(
    [string]$Sdk = $env:ANDROID_HOME,
    [string]$NdkVersion = '28.2.13676358',
    [string]$BuildTools = '37.0.0',
    [ValidateSet('Debug', 'Release', 'RelWithDebInfo', 'MinSizeRel')]
    [string]$Configuration = 'MinSizeRel'
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
if (!$Sdk) { throw 'Set ANDROID_HOME or pass -Sdk.' }
$Sdk = (Resolve-Path -LiteralPath $Sdk).Path
$toolchain = Resolve-Path -LiteralPath (Join-Path $Sdk "ndk/$NdkVersion/build/cmake/android.toolchain.cmake")
$build = "build/android/$Configuration"

Push-Location $PSScriptRoot
try {
    cmake -S . -B $build -G Ninja --toolchain $toolchain.Path `
        "-DVERSPAN_ANDROID_SDK:PATH=$Sdk" "-DVERSPAN_BUILD_TOOLS=$BuildTools" `
        -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-28 -DANDROID_STL=c++_static `
        "-DCMAKE_BUILD_TYPE=$Configuration"
    cmake --build $build --target android_package --parallel 4
} finally {
    Pop-Location
}
