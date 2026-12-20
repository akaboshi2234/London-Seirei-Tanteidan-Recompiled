param(
    [Parameter(Mandatory)][string]$Install,
    [Parameter(Mandatory)][string]$Disc,
    [Parameter(Mandatory)][string]$Data
)
$ErrorActionPreference = 'Stop'
$Install = (Resolve-Path -LiteralPath $Install).Path
$Disc = (Resolve-Path -LiteralPath $Disc).Path
$Data = (Resolve-Path -LiteralPath $Data).Path
if (!(Test-Path "$Data/runtime-v2/complete") -or (Test-Path "$Data/profile")) {
    throw 'Use a prepared disposable QA directory without a player profile.'
}
$manifest = Get-Content -Raw -LiteralPath "$Install/recomplauncher.json" | ConvertFrom-Json
if ($manifest.prepare.program[0] -cne 'LondonRecompiled.exe' -or
    $manifest.start.program[0] -cne 'LondonRecompiled.exe') { throw 'Unexpected executable' }
$exe = Join-Path $Install 'LondonRecompiled.exe'
function Invoke-DiscCheck([string]$Path, [bool]$Valid) {
    $arguments = foreach ($item in $manifest.prepare.args) {
        $item.Replace('{input:game}', $Path).Replace('{data}', $Data)
    }
    $output = & $exe @arguments 2>&1
    $code = $LASTEXITCODE
    $output | Write-Output
    if ($Valid) {
        if ($code -ne 0 -or !($output -match '^progress 1 Ready')) { throw 'Cache miss' }
    } elseif ($code -eq 0 -or !($output -match '^wrong-input game ')) { throw 'Wrong BIN accepted' }
}
$marker = "$Data/runtime-v2/complete"
$before = (Get-Item $marker).LastWriteTimeUtc
Invoke-DiscCheck "$Install/README.md" $false
Invoke-DiscCheck $Disc $true
if ((Get-Item $marker).LastWriteTimeUtc -ne $before) { throw 'Cache replaced' }
$env:SDL_VIDEODRIVER='dummy'
$env:SDL_AUDIODRIVER='dummy'
$env:RECOMPLAUNCHER_DATA=$Data
foreach ($mode in '--smoke','--verify') {
    & $exe $mode --data $Data
    if ($LASTEXITCODE) { throw "$mode failed" }
}
if (Test-Path "$Data/profile") { throw 'Unexpected profile' }
