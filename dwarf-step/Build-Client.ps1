#Requires -Version 7.3
# Lua-only Walking client. Native components are verified and supplied by AW.
[CmdletBinding()]
param([string]$OutputDirectory)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$version=[regex]::Match((Get-Content -LiteralPath "$root/info.txt" -Raw),'\[DISPLAYED_VERSION:([^\]]+)\]').Groups[1].Value
if ($version -notmatch '^\d+\.\d+\.\d+$' -or
    !(Select-String -LiteralPath "$root/scripts/dwarf-walking.lua" -SimpleMatch -Quiet "host.version or '$version'")) {
    throw 'Walking script and info.txt must declare the same version.'
}
if($OutputDirectory){
    $base=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
    $out=Join-Path $base 'mods'
    $dist=Join-Path $base 'dist'
}else{
    $out=Join-Path $root 'build/mods'
    $dist=Join-Path $root 'dist'
}
$package=Join-Path $out 'dwarf-walking'
$scripts=Join-Path $package 'scripts_modinstalled'
$internal=Join-Path $scripts 'internal/dwarf-step'
$name="dwarf-walking-$version"
$archive=Join-Path $dist "$name.zip"
$manifest=Join-Path $dist "$name.sha256"
foreach($file in $package,$archive,$manifest){
    if(Test-Path -LiteralPath $file){throw "Output exists, choose a fresh -OutputDirectory: $file"}
}
$null=New-Item -ItemType Directory -Path $internal
if(!(Test-Path -LiteralPath $dist)){$null=New-Item -ItemType Directory -Path $dist}
Copy-Item -LiteralPath "$root/info.txt","$root/preview.png","$root/README.md","$root/../LICENSE" -Destination $package
Copy-Item -LiteralPath "$root/scripts/dwarf-walking.lua" -Destination $scripts
Copy-Item -LiteralPath "$root/scripts/animation-events.lua","$root/scripts/anvilweave.lua" -Destination $internal
$files=Get-ChildItem -LiteralPath $package -File -Recurse -Force
if ($files.Count -ne 7 -or ($files | Where-Object Extension -eq '.dll')) {
    throw 'Unexpected staging files. Use a clean Walking build directory.'
}
[IO.Compression.ZipFile]::CreateFromDirectory($package,$archive,[IO.Compression.CompressionLevel]::Optimal,$true)
$zip=[IO.Compression.ZipFile]::OpenRead($archive)
try {
    if($zip.Entries.Count -ne $files.Count){throw 'Unexpected package file count'}
    foreach($entry in $zip.Entries){
        if(!$entry.FullName.StartsWith('dwarf-walking/')){throw "Unexpected path $($entry.FullName)"}
        $stream=$entry.Open()
        try { $hash=(Get-FileHash -InputStream $stream -Algorithm SHA256).Hash } finally { $stream.Dispose() }
        if($hash -ne (Get-FileHash -LiteralPath (Join-Path $out $entry.FullName)).Hash){throw "Mismatch $($entry.FullName)"}
    }
} finally { $zip.Dispose() }
$digest=(Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
"$digest  $name.zip" | Set-Content -LiteralPath $manifest -Encoding ascii
Write-Output $package,$archive,$digest
