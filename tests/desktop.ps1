# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

param([Parameter(Mandatory)] [string]$Wheel, [string]$GameLibrary)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$true
Set-Location "$PSScriptRoot/.."
$py=python -B -c 'import sys;print(sys.base_prefix)'
$work="$PWD/build/tests/desktop/$([IO.Path]::GetFileNameWithoutExtension($Wheel))"
$native="$work/native"
New-Item -ItemType Directory -Force $native | Out-Null
New-Item -ItemType Directory -Force "$work/runtime" | Out-Null
$tag=python -B -c 'import sys;print("%d%d"%sys.version_info[:2])'
$bundle="bin/windows/EndWeaveClientRuntime"
Copy-Item "$bundle/runtime/python$tag.zip" "$work/runtime/"
Copy-Item "$bundle/runtime/site-packages" "$work/runtime/" -Recurse -Force
Copy-Item python/* "$work/runtime/site-packages/" -Recurse -Force
New-Item -ItemType Directory -Force "$work/plugins" | Out-Null
Copy-Item $Wheel "$work/plugins/" -Force
Copy-Item "$py/python3.dll","$py/DLLs/*.pyd","$py/DLLs/*.dll" $native -Force
clang -shared -O2 -D_DLL -fms-runtime-lib=dll -Itests/desktop "-I$py/include" src/binding.c "-L$py/libs" -o "$native/_python.pyd"
clang++ -std=c++23 -ffunction-sections -Xlinker /OPT:REF src/bridge/PacketSession.cpp -O2 -fms-runtime-lib=dll -I. -Itests/desktop "-I$py/include" tests/desktop/lifecycle.cpp src/embed.cpp "-L$py/libs" -o "$work/lifecycle.exe"
& "$work/lifecycle.exe" $work $native "1.26.60" 2225
& "$work/lifecycle.exe" $work $native "1.26.71" 2259
if ($GameLibrary) { python -B tests/resolve.py $GameLibrary }

