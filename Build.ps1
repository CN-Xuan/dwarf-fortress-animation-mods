[CmdletBinding()]
param(
    [ValidateSet('Actions','Walking','Both')][string]$Mod='Both',
    [string]$Zig='zig',
    [string]$OutputDirectory=(Join-Path $PSScriptRoot 'build')
)
$ErrorActionPreference='Stop'
$output=[IO.Path]::GetFullPath($OutputDirectory)
$compiler=(Get-Command -Name $Zig -CommandType Application -ErrorAction Stop).Source
$core=Join-Path $PSScriptRoot 'dwarf-render-core/Build.ps1'
$actions=Join-Path $PSScriptRoot 'dwarf-actions'
$walking=Join-Path $PSScriptRoot 'dwarf-step'
$profiles=if($Mod -eq 'Both'){'Actions','Walking'}else{$Mod}

foreach($profile in $profiles){
    $package=Join-Path $output "mods/dwarf-$($profile.ToLowerInvariant())"
    if(Test-Path -LiteralPath $package){throw "Package already exists: $package. Choose a new output directory."}
}

foreach($profile in $profiles){
    $name=$profile.ToLowerInvariant()
    $native=Join-Path $output "native/$name"
    $package=Join-Path $output "mods/dwarf-$name"
    $scripts=Join-Path $package 'scripts_modinstalled'
    & $core -Renderer $profile -Zig $compiler -OutputDirectory $native | Out-Host
    if($profile -eq 'Actions'){
        $project=$actions
        $internal=Join-Path $scripts 'internal/dwarf-actions'
        $probe=& (Join-Path $project 'native/Build-Playtest.ps1') -Zig $compiler -DF5317 -OutputDirectory (Join-Path $output 'native/composition')
        $null=New-Item -ItemType Directory -Path $internal
        Copy-Item -LiteralPath (Join-Path $project 'shared/dwarf-actions.lua') -Destination $scripts
        foreach($file in @('shared/speed.lua','shared/walk-mode.lua','standalone/renderer.lua',
                'scripts/internal/dwarf-actions/state.lua','bridge/motion.lua','bridge/swings.lua','bridge/workshops.lua')){
            Copy-Item -LiteralPath (Join-Path $project $file) -Destination $internal
        }
        Copy-Item -LiteralPath (Join-Path $native 'dwarf-actions-renderer.dll'),$probe -Destination $internal
    }else{
        $project=$walking
        $internal=Join-Path $scripts 'internal/dwarf-step'
        $dll=Get-ChildItem -LiteralPath $native -Filter 'dwarf-walking-*.dll' -File
        if(@($dll).Count -ne 1){throw "Expected one Walking DLL in $native."}
        $null=New-Item -ItemType Directory -Path $internal
        Copy-Item -LiteralPath (Join-Path $project 'scripts/dwarf-walking.lua') -Destination $scripts
        Copy-Item -LiteralPath $dll.FullName -Destination (Join-Path $internal 'dwarf-step-native.dll')
    }
    Copy-Item -LiteralPath (Join-Path $project 'info.txt'),(Join-Path $PSScriptRoot 'LICENSE') -Destination $package
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'dwarf-render-core/native/vendor/minhook/LICENSE.txt') -Destination (Join-Path $package 'MinHook-LICENSE.txt')
    Write-Output $package
}
