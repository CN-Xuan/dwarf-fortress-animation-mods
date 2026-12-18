#Requires -Version 7.3
[CmdletBinding()]
param(
    [ValidateSet('Actions','Walking','Both')][string]$Mod='Actions',
    [string]$Zig='zig',
    [string]$OutputDirectory,
    [switch]$RenderersOnly
)
$ErrorActionPreference='Stop'
if(!$OutputDirectory){
    $OutputDirectory=Join-Path $PSScriptRoot $(if($RenderersOnly){'build/renderers'}else{'build/clients'})
}
$output=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if((Test-Path -LiteralPath $output) -and
        (!(Test-Path -LiteralPath $output -PathType Container) -or (Get-ChildItem -LiteralPath $output -Force | Select-Object -First 1))){
    throw "Use a fresh output directory. Existing files will not be merged or overwritten: $output"
}
$profiles=if($Mod -eq 'Both'){'Actions','Walking'}else{$Mod}
if(!$RenderersOnly){
    foreach($profile in $profiles){
        $client=if($profile -eq 'Actions'){'dwarf-actions'}else{'dwarf-step'}
        & (Join-Path $PSScriptRoot "$client/Build-Client.ps1") -OutputDirectory $output
    }
    return
}

# Explicit developer-only staging for Stage-Renderers.ps1. These directories
# contain binaries and license notices only. Never put them under mods/.
$compiler=(Get-Command -Name $Zig -CommandType Application -ErrorAction Stop).Source
$core=Join-Path $PSScriptRoot 'dwarf-render-core/Build.ps1'
foreach($profile in $profiles){
    $name=$profile.ToLowerInvariant()
    $native=Join-Path $output "native/$name"
    & $core -Renderer $profile -Zig $compiler -OutputDirectory $native | Out-Host
    $stage=Join-Path $output "components/dwarf-$name"
    $internal=Join-Path $stage 'scripts_modinstalled/internal'
    if($profile -eq 'Actions'){
        $module='dwarf-actions/dwarf-actions-renderer.dll'
        $pattern='dwarf-actions-renderer.dll'
    }else{
        $module='dwarf-step/dwarf-step-native.dll'
        $pattern='dwarf-walking-*.dll'
    }
    $dll=@(Get-ChildItem -LiteralPath $native -File -Filter $pattern)
    if($dll.Count -ne 1){throw "Expected one $profile DLL in $native"}
    $target=Join-Path $internal $module
    $null=New-Item -ItemType Directory -Path (Split-Path -Parent $target)
    Copy-Item -LiteralPath $dll[0].FullName -Destination $target
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'LICENSE') -Destination $stage
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'dwarf-render-core/native/vendor/minhook/LICENSE.txt') -Destination (Join-Path $stage 'MinHook-LICENSE.txt')
    Write-Output $stage
}
