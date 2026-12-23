param(
    [string]$InputFile = (Join-Path $PSScriptRoot '..\effect.txt'),
    [string]$OutputFile = (Join-Path $PSScriptRoot '..\effect_renew.txt'),
    [string]$FFXIDir = ''
)

# Resolve FFXI install folder from the 32-bit registry key when not supplied.
if (-not $FFXIDir) {
    $reg = 'HKLM:\SOFTWARE\WOW6432Node\PlayOnline\InstallFolder'
    if (Test-Path $reg) {
        $FFXIDir = (Get-ItemProperty $reg).'0001'
    }
}
if (-not $FFXIDir -or -not (Test-Path $FFXIDir)) {
    throw "FFXI install folder not found: $FFXIDir"
}
if ($FFXIDir[-1] -ne '\') { $FFXIDir += '\' }

# Load VTABLE/FTABLE for ROM1..ROM5.
$vtable = @{}
$ftable = @{}
foreach ($v in 1..5) {
    $vp = if ($v -eq 1) { Join-Path $FFXIDir 'VTABLE.DAT' } else { Join-Path $FFXIDir "ROM$v\VTABLE$v.DAT" }
    $fp = if ($v -eq 1) { Join-Path $FFXIDir 'FTABLE.DAT' } else { Join-Path $FFXIDir "ROM$v\FTABLE$v.DAT" }
    if (-not (Test-Path $vp) -or -not (Test-Path $fp)) { throw "Missing VTABLE/FTABLE for ROM$v" }
    $vtable[$v] = [IO.File]::ReadAllBytes($vp)
    $ftable[$v] = [IO.File]::ReadAllBytes($fp)
}

function Resolve-EffectPath([int]$id) {
    # Same lookup order as GetFIDFromID: ROM5 down to ROM1.
    for ($v = 5; $v -ge 1; $v--) {
        $vb = $vtable[$v]
        $fb = $ftable[$v]
        if ($id -ge $vb.Length -or $id -ge [int]($fb.Length / 2)) { continue }
        if ($vb[$id] -eq 0) { continue }
        $f = [BitConverter]::ToUInt16($fb, $id * 2)
        if ($f -eq 0) { continue }
        $xx = [int][math]::Floor($f / 128)
        $yy = $f % 128
        if ($v -eq 1) { return "ROM\$xx\$yy.DAT" }
        return "ROM$v\$xx\$yy.DAT"
    }
    return $null
}

$out = New-Object System.Collections.Generic.List[string]
$resolved = 0
$unresolved = New-Object System.Collections.Generic.List[string]

foreach ($line in [IO.File]::ReadAllLines($InputFile, [Text.Encoding]::UTF8)) {
    if ($line -match '^(\d+),(.*)$') {
        $id = [int]$Matches[1]
        $rest = $Matches[2]
        $path = Resolve-EffectPath $id
        if ($null -eq $path) {
            $unresolved.Add($id)
            $out.Add($line)
        } else {
            $out.Add("$path,$rest")
            $resolved++
        }
    } else {
        $out.Add($line)
    }
}

[IO.File]::WriteAllLines($OutputFile, $out, (New-Object Text.UTF8Encoding($false)))
Write-Output "Resolved: $resolved"
if ($unresolved.Count -gt 0) {
    Write-Output "Unresolved: $($unresolved.Count) ($($unresolved -join ','))"
    exit 1
}
Write-Output "Wrote: $OutputFile"
