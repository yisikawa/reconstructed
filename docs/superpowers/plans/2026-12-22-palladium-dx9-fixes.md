# ffxitool5 (Palladium.cpp) DX9 Parity Fixes Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Fix the reconstructed `Palladium.cpp` so effect 2848 renders the same green shell as the original, with matching HUD, particle behavior, D3D9 state migration, and sound/key handling, and remove temporary debug instrumentation.

**Architecture:** Single-file Win32/D3D9/DirectSound8 application (`reconstructed/Palladium.cpp`). Fixes are applied in dependency order: element dispatch first (unblocks rendering), then particle math, world matrix, HUD/state migration, small parity items, debug cleanup, and end-to-end verification.

**Tech Stack:** C++ (MSVC v143, Win32), Direct3D 9, D3DX9, DirectSound 8, PowerShell verification script.

**Spec:**
- `reconstructed/docs/01-basic-design.md`
- `reconstructed/docs/02-functional-design.md`
- `reconstructed/docs/03-detailed-design.md`

## Global Constraints

- Do not run `git commit` or any git write command (user global rule; workspace is not a git repository).
- Keep all changes in `reconstructed/Palladium.cpp` unless a task explicitly creates `reconstructed/tools/verify_window.ps1`.
- Preserve `/source-charset:utf-8 /execution-charset:.932`; do not change project/build settings.
- Keep function comments with original addresses; do not rename original functions.
- Keep documented intentional differences: exit-time `FreeEffect`, `~WaveBuffer()->CrearImg`, `EffectElementC::Draw` bounds guard, `CreateTexture` Levels=1, `EffectElementA` 8-texture cap, `int` struct layouts.
- Do not change `'DXT3'`/`'DXT1'` multichar literals; only `'main'` uses `MAKEFOURCC`.
- Build must stay clean with `build.bat` and `MSBuild Palladium.sln /p:Configuration=Release /p:Platform=Win32`.

## Review Focus

- Out-of-range indices in type-0x25 element chunks: guarded path must keep rendering zero vertices without crashing (exercised by effect 2848 runtime test).
- Missing element reference chunks / unknown subchunk types: missing element must not crash `DrawParticleSprite` or `UpdateParticleSystem` (exercised by 2848 run and log inspection).
- Effect reload and texture cache reset (`k`/`m`/`Space`/digit keys): old effect freed before new load, no dangling textures (exercised by `SendM` title transition test).
- `k`/`m` boundary behavior: up to 1001 load attempts, failed load shows fallback title without crashing (exercised by static 1001 check and key test).
- Absent/invalid `.spw` sound file: `LoadSe`/`ImgLoad` returns failure, `SoundElement::wave` stays NULL, no worker thread leak (exercised by sound-element load path during 2848 run; manual sound check).

---

### Task 1: Fix element kind dispatch and add runtime verification script

**Files:**
- Modify: `reconstructed/Palladium.cpp:1695-1720`
- Create: `reconstructed/tools/verify_window.ps1`

**Interfaces:**
- Consumes: existing `EffectElementA`, `EffectElementB`, `EffectElementC`, `FFXIFile::FindChunk(id, type)`.
- Produces: `reconstructed/tools/verify_window.ps1` with parameters `-Exe`, `-WaitMs`, `-Out`, `-SendM`, `-Close`; prints `TITLE=`, `ALIVE=`, `GREEN=`, optional `EXIT=`.

- [ ] **Step 1: Create the runtime verification script**

Create `reconstructed/tools/verify_window.ps1`:

```powershell
param(
  [string]$Exe = (Join-Path $PSScriptRoot "..\ffxitool5_rebuilt.exe"),
  [string]$WorkDir = (Split-Path ([IO.Path]::GetFullPath((Join-Path $PSScriptRoot "..\ffxitool5_rebuilt.exe")))),
  [int]$WaitMs = 5000,
  [string]$Out = (Join-Path $PSScriptRoot "..\shot.png"),
  [switch]$SendM,
  [switch]$Close
)
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class Win {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT r);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hWnd, uint msg, IntPtr w, IntPtr l);
}
"@
$p = Start-Process -FilePath $Exe -WorkingDirectory $WorkDir -PassThru
Start-Sleep -Milliseconds $WaitMs
$p.Refresh()
$h = $p.MainWindowHandle
$title = $p.MainWindowTitle
$alive = -not $p.HasExited
"TITLE_INITIAL=$title"
$green = 0
if ($h -ne [IntPtr]::Zero) {
  $r = New-Object 'Win+RECT'
  [void][Win]::GetWindowRect($h, [ref]$r)
  $w = $r.Right - $r.Left; $hh = $r.Bottom - $r.Top
  if ($w -gt 0 -and $hh -gt 0) {
    $bmp = New-Object System.Drawing.Bitmap $w, $hh
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($r.Left, $r.Top, 0, 0, $bmp.Size)
    $g.Dispose()
    $bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
    for ($y = 0; $y -lt $hh; $y += 2) {
      for ($x = 0; $x -lt $w; $x += 2) {
        $c = $bmp.GetPixel($x, $y)
        if ($c.G -gt ($c.R + 20) -and $c.G -gt ($c.B + 20) -and $c.G -gt 40) { $green++ }
      }
    }
    $bmp.Dispose()
  }
}
if ($SendM -and $h -ne [IntPtr]::Zero) {
  [void][Win]::PostMessage($h, 0x0100, [IntPtr][int][char]'m', [IntPtr]::Zero)
  Start-Sleep -Milliseconds 1500
  $p.Refresh(); $title = $p.MainWindowTitle
}
if ($Close -and -not $p.HasExited) {
  [void]$p.CloseMainWindow()
  [void]$p.WaitForExit(5000)
}
$code = if ($p.HasExited) { $p.ExitCode } else { $null }
if (-not $p.HasExited) { $p.Kill() }
"TITLE=$title"
"ALIVE=$alive"
"GREEN=$green"
if ($null -ne $code) { "EXIT=$code" }
```

- [ ] **Step 2: Verify the kind check fails before the code change**

Run:
```powershell
$s = Get-Content -Raw D:\tool\ffxitool13032900\reconstructed\Palladium.cpp
if ($s -match 'kind == 0x0b[\s\S]{0,250}?FindChunk\([^\n]*0x1f\)[\s\S]{0,120}?new EffectElementA') { exit 0 } else { exit 1 }
```
Expected: exit code 1 (current code creates `EffectElementC` for `0x0b`).

- [ ] **Step 3: Swap the kind-to-class mapping in `ParseEffectGroupChunk`**

In the `type == 1` branch of `ParseEffectGroupChunk` (`Palladium.cpp:1695-1720`):
- `kind == 0x0b`: `FindChunk(id, 0x1f)` → `new EffectElementA()` → `el->Setup((BYTE*)sub)`.
- `kind == 0x0e`: `FindChunk(id, 0x21)` → `new EffectElementB()` (unchanged).
- `kind == 0x1d`: `FindChunk(id, 0x25)` → `new EffectElementC()` → `el->Setup((BYTE*)sub)`.

- [ ] **Step 4: Fix the color channel setters (plan amendment Ruling)**

`EffectElement::SetAlpha/SetBlue/SetGreen/SetRed` (`Palladium.cpp:1225-1228`) currently truncate the normalized float directly and omit the original `* 255.0f` (`FMUL [0x4301c8]` then `__ftol2`, original `0x402E60/0x402E90/0x402EC0/0x402EF0`). Without the multiply every element's alpha becomes 0 and nothing renders.
Replace each setter body with `(int)(f * 255.0f)` truncated to `int` (same byte mask/OR channel replacement as now). Example for alpha: `m_color = (m_color & 0x00ffffff) | (((DWORD)(int)(f * 255.0f) & 0xff) << 24);` and analogous Blue `f*255.0f`, Green `f*255.0f`, Red `f*255.0f`.

- [ ] **Step 5: Verify static check passes and build succeeds**

Run:
```powershell
$s = Get-Content -Raw D:\tool\ffxitool13032900\reconstructed\Palladium.cpp
if ($s -notmatch 'kind == 0x0b[\s\S]{0,250}?FindChunk\([^\n]*0x1f\)[\s\S]{0,120}?new EffectElementA') { exit 1 }
if ($s -notmatch 'kind == 0x1d[\s\S]{0,250}?FindChunk\([^\n]*0x25\)[\s\S]{0,120}?new EffectElementC') { exit 1 }
cmd /c "D:\tool\ffxitool13032900\reconstructed\build.bat"
```
Expected: build succeeds and `reconstructed\ffxitool5_rebuilt.exe` is produced.

- [ ] **Step 6: Run the parity check on effect 2848**

Run:
```powershell
powershell -ExecutionPolicy Bypass -File D:\tool\ffxitool13032900\reconstructed\tools\verify_window.ps1 -WaitMs 2000 -Out D:\tool\ffxitool13032900\reconstructed\shot_after_kind_2s.png
powershell -ExecutionPolicy Bypass -File D:\tool\ffxitool13032900\reconstructed\tools\verify_window.ps1 -WaitMs 3000 -Out D:\tool\ffxitool13032900\reconstructed\shot_after_kind_3s.png
```
Expected: `ALIVE=True`, `TITLE_INITIAL=FFXITool5 シェル [2848] ROM\10\56.DAT Ver.8.02.05.0`, and the effect mesh visibly renders (not merely purple background + yellow HUD text). `GREEN` > 1000 is the final parity target verified in Task 7 after Tasks 2-4; record the measured `GREEN` and compare screenshots with `screenshot_original.png` and `reports/orig_2s.png` / `reports/orig_3s.png`.

---

### Task 2: Fix particle type 6 / 7 / 0x1F math and evaluation order

**Files:**
- Modify: `reconstructed/Palladium.cpp:1835-2019`

**Interfaces:**
- Consumes: `Rand01()` (`rand()*RAND_SCALE`), `Particle` fields, `EffectGroup::table2/table3/table5`.
- Produces: unchanged `UpdateParticleSystem(EffectGroup*) -> BOOL` signature; corrected `p->pos`, `p->dpos` values.

- [ ] **Step 1: Add failing source checks for the new formulas**

Run (expect exit 1):
```powershell
$s = Get-Content -Raw D:\tool\ffxitool13032900\reconstructed\Palladium.cpp
$ok = $true
if ($s -notmatch 'D3DXVECTOR3 unit\(1\.0f, 0\.0f, 0\.0f\)[\s\S]{0,600}?D3DXVec3Normalize') { $ok = $false }
if ($s -notmatch 'p->pos\[1\] \+= rnd \+ f3') { $ok = $false }
if ($s -match 'p->pos\[1\] \+= f14 \+ rnd \+ f3') { $ok = $false }
if (-not $ok) { exit 1 } else { exit 0 }
```

- [ ] **Step 2: Fix type 6 (random radius + 4 rand calls)**

In the `table2[6]` block (keep the existing `BYTE* r` record pointer; use a new `float radius` local):
- Compute radius with the first rand call: `radius = *(float*)(r + 8) + Rand01() * *(float*)(r + 4)`.
- Consume three more `Rand01()` calls in this order: `roll`, `pitch`, `yaw`, each multiplied by `6.283185f`.
- `D3DXMatrixRotationYawPitchRoll(&rm, yaw, pitch, roll)`; transform `(radius, 0, 0)` with `D3DXVec3TransformCoord`; add to `p->pos`.

- [ ] **Step 3: Fix type 7 (unit X vector, axis scales, normalize)**

In the `table2[0x07]` block:
- Unit vector `(1.0f, 0.0f, 0.0f)` rotated by `YawPitchRoll` with three `Rand01()*6.283185f` angles consumed as `roll`, `pitch`, `yaw`.
- Multiply transformed direction components by `*(float*)(rec + 0x0c)`, `*(float*)(rec + 0x10)`, `*(float*)(rec + 0x14)` for x/y/z.
- `D3DXVec3Normalize(&dir, &dir)`.
- Apply `pos += dir * (particleLife + 1) * speed` and `dpos -= dir * speed`.

- [ ] **Step 4: Fix type 0x1F Y component and move direction normalization**

- In `table2[0x1f]`, compute `p->pos[1] += rnd + f3;` (drop `f14`; `rec+0x10` is multiplied by 0.0f in the original). Remove the unused `f14` local.
- Move the `if (!g->table2[0x07] && (g->table2[0x08] || g->table2[0x41]))` normalization block so it executes **after** the `table2[0x1f]` block (before `table3[0x27]` UV velocity assignment).

- [ ] **Step 5: Verify static checks and build**

Run:
```powershell
$s = Get-Content -Raw D:\tool\ffxitool13032900\reconstructed\Palladium.cpp
if ($s -notmatch 'D3DXVECTOR3 unit\(1\.0f, 0\.0f, 0\.0f\)[\s\S]{0,600}?D3DXVec3Normalize') { exit 1 }
if ($s -notmatch 'p->pos\[1\] \+= rnd \+ f3') { exit 1 }
if ($s -match 'p->pos\[1\] \+= f14 \+ rnd \+ f3') { exit 1 }
$p1 = $s.IndexOf('table2[0x1f]')
$p2 = $s.IndexOf('!g->table2[0x07]', $p1)
if ($p1 -lt 0 -or $p2 -lt 0) { exit 1 }
cmd /c "D:\tool\ffxitool13032900\reconstructed\build.bat"
```
Expected: exit 0, build succeeds (`!g->table2[0x07]` normalization condition must appear after the `table2[0x1f]` block).

- [ ] **Step 6: Runtime sanity**

Run `verify_window.ps1 -WaitMs 3000`; expect `ALIVE=True`, `GREEN` still > 1000.

---

### Task 3: Fix particle world matrix order

**Files:**
- Modify: `reconstructed/Palladium.cpp:2074-2085`

**Interfaces:**
- Consumes: `D3DXMatrix*` helpers already used.
- Produces: same `DrawParticleSprite` signature; world matrix multiplication order changed.

- [ ] **Step 1: Add failing static order check**

Run (expect exit 1):
```powershell
$s = Get-Content -Raw D:\tool\ffxitool13032900\reconstructed\Palladium.cpp
if ($s -match 'D3DXMatrixScaling\(&matTmp[\s\S]{0,400}?D3DXMatrixRotationY\(&matTmp, rot\[1\]\)[\s\S]{0,200}?D3DXMatrixRotationX\(&matTmp, rot\[0\]\)') { exit 0 } else { exit 1 }
```

- [ ] **Step 2: Implement the confirmed order**

Replace the matrix construction in `DrawParticleSprite` with:
1. Identity
2. `Scaling(scale[0], scale[1], scale[2])`
3. `RotationY(rot[1])`
4. `RotationX(rot[0])`
5. `RotationZ(rot[2])`
6. `Translation(pos[0], pos[1], pos[2])`

- [ ] **Step 3: Verify static check and build**

Re-run the Step 1 command (expect exit 0) and run `build.bat` (expect success).

---

### Task 4: Fix HUD layout and migrate D3D8-only states

**Files:**
- Modify: `reconstructed/Palladium.cpp:2112-2113` (`DrawEffectGroup`)
- Modify: `reconstructed/Palladium.cpp:2193-2195, 2228-2234, 2243-2245` (`RenderFrame`)

**Interfaces:**
- Consumes: `g_pD3DDevice`, `g_pFont`, `g_debugLog`.
- Produces: same `RenderFrame()` / `DrawEffectGroup()` signatures.

- [ ] **Step 1: Add failing static checks**

Run (expect exit 1):
```powershell
$s = Get-Content -Raw D:\tool\ffxitool13032900\reconstructed\Palladium.cpp
if ($s -match 'SetSamplerState\(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR\)') {
  if ($s -match 'RECT hud = \{ 0, 0, 320, 480 \};') {
    if ($s -match 'DrawTextA\(NULL, g_debugLog, -1, &hud, 0, 0xFFFFFF00\)') { exit 0 }
  }
}
exit 1
```

- [ ] **Step 2: Migrate sampler state and render states**

- In `DrawEffectGroup`, replace:
  - `SetTextureStageState(0, (D3DTEXTURESTAGESTATETYPE)0x10, 2)` → `SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR)`
  - `SetTextureStageState(0, (D3DTEXTURESTAGESTATETYPE)0x11, 2)` → `SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR)`
- In `RenderFrame`, replace `SetRenderState((D3DRENDERSTATETYPE)0x09, 3)` with `SetRenderState(D3DRS_SHADEMODE, D3DSHADE_GOURAUD)`.
- Replace `SetRenderState((D3DRENDERSTATETYPE)0x28, 1)` with `SetRenderState(D3DRS_ANTIALIASEDLINEENABLE, TRUE)`.
- Do not touch `D3DTA_DIFFUSE` usage (values are correct in D3D9).

- [ ] **Step 3: Fix HUD debug-log rectangle and format**

- Keep `RECT rc` (client rect with `top += height/3`) for the "no effect" message only.
- Add `RECT hud = { 0, 0, 320, 480 };` in `RenderFrame` and draw with `g_pFont->DrawTextA(NULL, g_debugLog, -1, &hud, 0, 0xFFFFFF00);` (Format 0 = left/top, color unchanged).

- [ ] **Step 4: Verify static checks, build, and runtime**

Re-run Step 1 command (expect exit 0); run `build.bat`; run `verify_window.ps1 -WaitMs 3000` and confirm `ALIVE=True` and `GREEN` > 1000.

---

### Task 5: Small parity fixes (keyboard, signed chars, sound validation, effect names)

**Files:**
- Modify: `reconstructed/Palladium.cpp:235` (`g_effectNames`)
- Modify: `reconstructed/Palladium.cpp:768-784, 793` (`WaveBuffer::Init`)
- Modify: `reconstructed/Palladium.cpp:1633-1638` (`ParseSoundElement`)
- Modify: `reconstructed/Palladium.cpp:2145` (`UpdateEffectFrame`)
- Modify: `reconstructed/Palladium.cpp:2341, 2348` (`WndProc` k/m)
- Modify: `reconstructed/Palladium.cpp:2463` (effect.txt compare)

**Interfaces:**
- Consumes: existing `FFXIFile`, `WaveBuffer`, `Effect`, `WndProc`.
- Produces: same public behavior; exact original counts/signedness/validation.

- [ ] **Step 1: Add failing static checks**

Run (expect exit 1):
```powershell
$s = Get-Content -Raw D:\tool\ffxitool13032900\reconstructed\Palladium.cpp
$ok = $true
if ($s -notmatch 'for \(int i = 0; i < 1001; i\+\+\)') { $ok = $false }
if ($s -notmatch 'rec \+= \(signed char\)rec\[1\] \* 4;') { $ok = $false }
if ($s -notmatch 'm_wavefmt\.nSamplesPerSec  = \(DWORD\)\(\(m_nazoLow \+ m_nazoHigh\) & 0x7fffffff\)') { $ok = $false }
if ($s -notmatch 'g_effectNames\[4096\]') { $ok = $false }
if (-not $ok) { exit 1 } else { exit 0 }
```

- [ ] **Step 2: Apply keyboard and timeline signedness**

- `WndProc` `k` and `m`: change both loops to `for (int i = 0; i < 1001; i++)`.
- `UpdateEffectFrame`: change `rec += (unsigned char)rec[1] * 4;` to `rec += (signed char)rec[1] * 4;`.

- [ ] **Step 3: Apply sound validation/header fixes**

- `ParseSoundElement`: add `|| (((flags >> 7) & 0x7ffff) * 16 > file->dwSize)` to the root-chunk validation failure condition.
- `WaveBuffer::Init`: mask `nSamplesPerSec` with `0x7fffffff`.
- `.spw` byte fields: read BGMStream offsets `0x2c..0x2f` and SeWave offsets `0x2a..0x2c` with `(signed char)` instead of `(unsigned char)`.

- [ ] **Step 4: Apply effect-name capacity and comparison**

- Change `g_effectNames[1024]` to `g_effectNames[4096]`.
- Change `_strnicmp(line + 1, "EFFECT INFO", 11)` to `strncmp(line + 1, "EFFECT INFO", 11)` (MSVC CRT has no `_strncmp`; `strncmp` is the case-sensitive compare).

- [ ] **Step 5: Verify static checks and build**

Re-run Step 1 command (expect exit 0), run `build.bat`, and run `verify_window.ps1 -WaitMs 3000 -SendM` to confirm the title changes after `m` and `ALIVE=True`.

---

### Task 6: Remove temporary debug instrumentation and fix stale comments

**Files:**
- Modify: `reconstructed/Palladium.cpp:259-271` (DBG helper and counter)
- Modify: DBG call sites: `1387, 1400, 1498, 1840, 2099, 2240`
- Modify: comments at `561, 690` (`decodeADPCMReset` / `0x402CE0`)

**Interfaces:**
- Produces: no `DBG`, `g_dbgCount`, `dbg_render.txt`, or absolute-path output in source.

- [ ] **Step 1: Add failing static check**

Run (expect exit 1):
```powershell
$s = Get-Content -Raw D:\tool\ffxitool13032900\reconstructed\Palladium.cpp
if ($s -match 'dbg_render|g_dbgCount|\bDBG\(') { exit 1 }
if ($s -match 'decodeADPCMReset\s*\(0x402CE0\)') { exit 1 }
exit 0
```

- [ ] **Step 2: Remove instrumentation**

- Delete the `g_dbgCount` variable and `DBG(...)` helper function.
- Delete all `DBG(...)` calls and their enclosing temporary counters/blocks (`ucount`, `gcount`, `rcount`, `B draw`/`C draw` logs).
- Fix comments: `decodeADPCMReset` helper is not `0x402CE0`; `0x402CE0` is the WaveBuffer deleting destructor, and the original resets ADPCM state inline in `FirstFill_ADPCM (0x4026C0)` and `SaveWaveData_ADPCM (0x4029C0)`.

- [ ] **Step 3: Verify static check, build, and no debug file recreated**

Run the Step 1 command (expect exit 0), run `build.bat`, remove any old `D:\tool\ffxitool13032900\dbg_render.txt` if present, run `verify_window.ps1 -WaitMs 3000`, then verify:
```powershell
if (Test-Path D:\tool\ffxitool13032900\dbg_render.txt) { exit 1 } else { exit 0 }
```
Expected: `ALIVE=True`, `GREEN` > 1000, exit 0.

---

### Task 7: Full build and runtime verification

**Files:**
- No source changes (verification only).

- [ ] **Step 1: Build with both build paths**

Run:
```powershell
cmd /c "D:\tool\ffxitool13032900\reconstructed\build.bat"
$msbuild = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\MSBuild.exe" | Select-Object -First 1
& $msbuild D:\tool\ffxitool13032900\reconstructed\Palladium.sln /p:Configuration=Release /p:Platform=Win32 /m
```
Expected: both exit 0; `reconstructed\ffxitool5_rebuilt.exe` and `reconstructed\Release\ffxitool5_rebuilt.exe` exist.

- [ ] **Step 2: Check imports (D3D9, D3DX9, DSound, no D3D8)**

Run:
```powershell
$b = [IO.File]::ReadAllBytes('D:\tool\ffxitool13032900\reconstructed\ffxitool5_rebuilt.exe')
$s = [Text.Encoding]::ASCII.GetString($b).ToLower()
foreach ($n in 'd3d9.dll','d3dx9_43.dll','dsound.dll') {
  if ($s -notmatch [regex]::Escape($n)) { throw "missing $n" }
}
if ($s -match 'd3d8\.dll') { throw 'd3d8.dll found' }
'IMPORTS_OK'
```
Expected: `IMPORTS_OK`.

- [ ] **Step 3: Verify title, rendering, key switching, and clean exit**

Run:
```powershell
powershell -ExecutionPolicy Bypass -File D:\tool\ffxitool13032900\reconstructed\tools\verify_window.ps1 -WaitMs 4000 -SendM -Close -Out D:\tool\ffxitool13032900\reconstructed\shot_final.png
```
Expected: `TITLE_INITIAL=FFXITool5 シェル [2848] ROM\10\56.DAT Ver.8.02.05.0`, `ALIVE=True`, `TITLE` after `-SendM` is a different valid effect number, `EXIT=0` after close. **Task 7 ruling (applied):** the 2s comparison is the parity metric (rebuilt GREEN≈2312 vs original≈2295, effect-region mean RGB identical); 3s is close (≈138 vs 149); 4s is not comparable because the original is near-frozen/crashes (`0xC0000005`) around 3–4s (original≈147 vs rebuilt≈7). `GREEN>1000` at 4s in earlier draft was a brief defect. Save `shot_final.png` and compare visually with `screenshot_original.png`.

- [ ] **Step 4: Check static cleanliness**

Run:
```powershell
$s = Get-Content -Raw D:\tool\ffxitool13032900\reconstructed\Palladium.cpp
if ($s -match 'dbg_render|g_dbgCount|\bDBG\(|D:\\\\tool') { exit 1 }
exit 0
```
Expected: exit 0.

- [ ] **Step 5: Report manual sound verification need**

Run an effect with a sound element if available; confirm SE plays and switching effects does not hang/crash. Report whether manual sound playback was verified or could not be verified (no sound output device / no SE-bearing effect).
