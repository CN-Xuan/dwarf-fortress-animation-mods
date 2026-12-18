#Requires -Version 7.3
# Produce the scripts-only Actions package, without rebuilding any native library.
[CmdletBinding()]
param(
    [ValidatePattern('^[a-zA-Z0-9_-]+$')][string]$Label='test',
    [string]$OutputDirectory
)
$ErrorActionPreference='Stop'
$project=$PSScriptRoot
$repo=Split-Path -Parent $project
$info=Get-Content -LiteralPath (Join-Path $project 'info.txt') -Raw
if($info -notmatch '\[DISPLAYED_VERSION:(\d+\.\d+\.\d+)\]'){throw 'Missing version'}
$version=$Matches[1]
$name="dwarf-actions-$version"
if(!$OutputDirectory -or $PSBoundParameters.ContainsKey('Label')){$name+="-$Label"}
if($OutputDirectory){
    $base=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
    $out=Join-Path $base 'mods'
    $dist=Join-Path $base 'dist'
}else{
    $out=Join-Path $project "build/$name"
    $dist=Join-Path $project 'dist'
}
$archive=Join-Path $dist "$name.zip"
$manifest=Join-Path $dist "$name.sha256"
$package=Join-Path $out 'dwarf-actions'
foreach($file in $package,$archive,$manifest){
    if(Test-Path -LiteralPath $file){throw "Output exists, choose a fresh -OutputDirectory or -Label: $file"}
}
$scripts=Join-Path $package 'scripts_modinstalled'
$internal=Join-Path $scripts 'internal/dwarf-actions'
$null=New-Item -ItemType Directory -Path $internal
if(!(Test-Path -LiteralPath $dist)){$null=New-Item -ItemType Directory -Path $dist}
foreach($file in 'info.txt','README.md','preview.png'){
    Copy-Item -LiteralPath (Join-Path $project $file) -Destination $package
}
Copy-Item -LiteralPath (Join-Path $repo 'LICENSE') -Destination $package
Copy-Item -LiteralPath (Join-Path $project 'shared/dwarf-actions.lua') -Destination $scripts
foreach($file in 'shared/speed.lua','shared/walk-mode.lua','shared/combat.lua','shared/anvilweave.lua',
        'shared/activity.lua','bridge/workshops.lua','standalone/renderer.lua'){
    Copy-Item -LiteralPath (Join-Path $project $file) -Destination $internal
}
Copy-Item -LiteralPath (Join-Path $repo 'dwarf-step/scripts/dwarf-walking.lua') -Destination (Join-Path $internal 'walking.lua')
Copy-Item -LiteralPath (Join-Path $repo 'dwarf-step/scripts/animation-events.lua') -Destination $internal
if(!(Select-String -LiteralPath (Join-Path $scripts 'dwarf-actions.lua') -SimpleMatch "local VERSION='$version'" -Quiet)){
    throw 'Actions script version does not match info.txt'
}
foreach($file in Get-ChildItem -LiteralPath $scripts -Recurse -File){
    if($file.Extension -ne '.lua' -or (Select-String -LiteralPath $file.FullName -Pattern '\b53\.\d+|getDF(Hack)?Version\(\)\s*[~=]=' -Quiet)){
        throw "Unexpected binary or host version check in $file"
    }
}
[IO.Compression.ZipFile]::CreateFromDirectory($package,$archive,[IO.Compression.CompressionLevel]::Optimal,$true)
$zip=[IO.Compression.ZipFile]::OpenRead($archive)
try {
    if($zip.Entries.Count -ne 14){throw 'Unexpected package file count'}
    foreach($entry in $zip.Entries){
        if(!$entry.FullName.StartsWith('dwarf-actions/')){throw "Unexpected path $($entry.FullName)"}
        $stream=$entry.Open()
        try { $hash=(Get-FileHash -InputStream $stream -Algorithm SHA256).Hash } finally { $stream.Dispose() }
        if($hash -ne (Get-FileHash -LiteralPath (Join-Path $out $entry.FullName)).Hash){throw "Mismatch $($entry.FullName)"}
    }
} finally { $zip.Dispose() }
$digest=(Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
"$digest  $name.zip" | Set-Content -LiteralPath $manifest -Encoding ascii
Write-Output $package,$archive,$digest
