[CmdletBinding()]
param(
    [string]$Zig='zig',
    [string]$OutputDirectory,
    [switch]$DF5317,
    [switch]$WorkOnly
)
$ErrorActionPreference='Stop'
$out=if($OutputDirectory){[IO.Path]::GetFullPath($OutputDirectory)}else{
    Join-Path (Split-Path -Parent $PSScriptRoot) $(if ($WorkOnly) {'build\work-only-5317'} elseif ($DF5317) {'build\playtest-5317'} else {'build\playtest'})
}
$Zig=(Get-Command -Name $Zig -CommandType Application -ErrorAction Stop).Source
$profile=@('-DDA_PLAYTEST')
if ($DF5317) { $profile += '-DDA_DF5317' }
if ($WorkOnly) { $profile += '-DDA_WORK_ONLY' }
New-Item -ItemType Directory -Path $out -Force | Out-Null
$sources=@('composition-probe.c','layer-probe.S','vendor/minhook/src/buffer.c','vendor/minhook/src/hook.c','vendor/minhook/src/trampoline.c','vendor/minhook/src/hde/hde64.c') | ForEach-Object { Join-Path $PSScriptRoot $_ }
& $Zig cc -target x86_64-windows-gnu @profile -O2 -std=c11 -Wall -Wextra -Wno-unused-function -Wno-unused-variable -shared @sources -o (Join-Path $out 'dwarf-actions-native.dll') -lkernel32 -lbcrypt
if ($LASTEXITCODE -ne 0) { throw 'Playtest build failed.' }
Write-Output (Join-Path $out 'dwarf-actions-native.dll')
