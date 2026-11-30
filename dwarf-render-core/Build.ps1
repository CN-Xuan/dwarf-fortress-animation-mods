param(
    [Parameter(Mandatory=$true)][Alias('Profile')][ValidateSet('Walking','Actions')][string]$Renderer,
    [string]$OutputDirectory,
    [string]$Zig='zig',
    [switch]$DesignationTrace
)
$ErrorActionPreference='Stop'
$workspace=Split-Path -Parent $PSScriptRoot
$walking=$Renderer -eq 'Walking'
$entry=Join-Path $workspace $(if($walking){'dwarf-step/native/dwarf-step-native.c'}else{'dwarf-actions/native/renderer/actions-renderer.c'})
$macro=if($walking){'BRIDGE_VERSION'}else{'RENDERER_VERSION'}
$match=Select-String -LiteralPath $entry -Pattern ('^#define '+$macro+' "([0-9A-Za-z.-]+)"$')
if(@($match).Count -ne 1){throw 'Expected one native profile version'}
$version=$match.Matches[0].Groups[1].Value
if(-not $OutputDirectory){$OutputDirectory=Join-Path (Split-Path -Parent $entry) 'build'}
$out=[IO.Path]::GetFullPath($OutputDirectory)
$Zig=(Get-Command -Name $Zig -CommandType Application -ErrorAction Stop).Source
$null=New-Item -ItemType Directory -Path $out -Force
$vendor=Join-Path $PSScriptRoot 'native/vendor/minhook'
$sources=@($entry)+@('buffer.c','hook.c','trampoline.c','hde/hde64.c'|ForEach-Object {Join-Path $vendor ('src/'+$_)})
$common=@('-target','x86_64-windows-gnu','-O2','-std=c11','-Wall','-Wextra','-Wno-unused-parameter','-I',(Join-Path $vendor 'include'))
if($DesignationTrace){$common+='-DDS_DESIGNATION_TRACE'}
$dll=Join-Path $out $(if($walking){"dwarf-walking-$version.dll"}else{'dwarf-actions-renderer.dll'})
$test=Join-Path $out $(if($walking){"release-$version-selftest.exe"}else{'actions-renderer-selftest.exe'})
& $Zig cc @common -shared @sources -o $dll -lkernel32 -lbcrypt
if($LASTEXITCODE -ne 0){throw "Shared $Renderer renderer build failed: $LASTEXITCODE"}
& $Zig cc @common -DDS_SELFTEST_MAIN -fsanitize=undefined -fsanitize-trap=undefined @sources -o $test -lkernel32 -lbcrypt
if($LASTEXITCODE -ne 0){throw "Shared $Renderer self-test build failed: $LASTEXITCODE"}
& $test
if($LASTEXITCODE -ne 0){throw "Shared $Renderer self-test failed: $LASTEXITCODE"}
$coreInputs=@(Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot 'native') -File -Recurse | Where-Object Extension -In '.c','.h' | Sort-Object FullName | ForEach-Object {
    [ordered]@{path=[IO.Path]::GetRelativePath($PSScriptRoot,$_.FullName).Replace('\','/');sha256=(Get-FileHash -LiteralPath $_.FullName).Hash.ToLowerInvariant()}
})
[ordered]@{schema=1;renderer=$Renderer;version=$version;diagnostic=[bool]$DesignationTrace;entry_sha256=(Get-FileHash -LiteralPath $entry).Hash.ToLowerInvariant();native_sha256=(Get-FileHash -LiteralPath $dll).Hash.ToLowerInvariant();inputs=$coreInputs} | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $out 'renderer-build.json') -Encoding utf8NoBOM
Get-Item -LiteralPath $dll | Select-Object FullName,Length
