# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

param([Parameter(Mandatory)][string]$Device)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$true
Set-Location $PSScriptRoot
$processId=(adb -s $Device shell pidof org.levimc.launcher).Trim()
if ($processId -notmatch '^\d+$') { throw 'Expected a single running launcher process' }
$maps=adb -s $Device shell "su -c 'cat /proc/$processId/maps'" 
$modules=$maps | Where-Object {$_ -match '/(libminecraftpe|libewclient|libembed|libpython3\.14|_pipeline|_python)\.so$'} | ForEach-Object {($_ -split '\s+')[-1]} | Sort-Object -Unique
foreach ($name in 'libminecraftpe.so','libewclient.so','libembed.so','libpython3.14.so','_pipeline.so','_python.so') {
    if (!($modules -like "*/$name")) { throw "Missing $name in pid $processId" }
}
$lines=adb -s $Device logcat -d --pid=$processId -s 'EWClient:*'
if (!($lines -match 'MC [0-9.]+ protocol=[1-9][0-9]*') -or !($lines -match 'World tick attached')) {
    throw 'Game interface initialization failed'
}
if (!($lines -match 'Waiting for server protocol') -or !($lines -match 'Network peer attached') -or !($lines -match 'CPython \S+ EndWeave \S+ pipeline=\S+/plugins/site-packages/endweave/_pipeline\.so') -or ($lines -match 'DISABLED|Traceback|finalized')) {
    $lines
    throw 'EndWeave host startup check failed'
}
New-Item -ItemType Directory -Force evidence | Out-Null
@("org.levimc.launcher PID $processId") + $modules + $lines | Tee-Object evidence/game.log
