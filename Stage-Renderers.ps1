# Stage the native portion of an AW unit-renderer-v1 development build.
# Host approval is deliberately separate and belongs in AW's tested policies.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Mods,
    [Parameter(Mandatory)][string]$AnvilWeave
)
$ErrorActionPreference='Stop'
$modsRoot=(Get-Item -LiteralPath $Mods).FullName
$awRoot=(Get-Item -LiteralPath $AnvilWeave).FullName
$internal=Join-Path $awRoot 'scripts_modinstalled/internal/anvilweave'
if (!(Test-Path -LiteralPath "$internal/host-policies.lua" -PathType Leaf)) { throw 'Expected a staged AnvilWeave host policy directory' }
$output=Join-Path $internal 'unit-renderer-v1'
if (Test-Path -LiteralPath $output) { throw 'Use a fresh staging directory' }
$actions=Join-Path $modsRoot 'dwarf-actions'
$walking=Join-Path $modsRoot 'dwarf-walking'
$files=@(
    "$actions/scripts_modinstalled/internal/dwarf-actions/dwarf-actions-renderer.dll"
    "$walking/scripts_modinstalled/internal/dwarf-step/dwarf-step-native.dll"
    "$actions/LICENSE"
    "$actions/MinHook-LICENSE.txt"
)
foreach ($src in $files) {
    if (!(Test-Path -LiteralPath $src -PathType Leaf)) { throw "Missing file $src" }
}
foreach ($notice in 'LICENSE','MinHook-LICENSE.txt') {
    if ((Get-FileHash -LiteralPath "$actions/$notice").Hash -ne (Get-FileHash -LiteralPath "$walking/$notice").Hash) {
        throw "Check the different $notice files before redistributing"
    }
}
$null=New-Item -ItemType Directory -Path $output
foreach ($src in $files) {
    Copy-Item -LiteralPath $src -Destination $output
}
Get-ChildItem -LiteralPath $output -File | Get-FileHash | Select-Object Hash,Path
