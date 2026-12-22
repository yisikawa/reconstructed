# ffxitool5 (Palladium.cpp) DX9 再現性修正 実装計画（日本語版）

> **エージェント実行ワーカー向け:** 必須サブスキル: `superpowers:subagent-driven-development`（推奨）または `superpowers:executing-plans`。チェックボックス（`- [ ]`）で進捗管理すること。

**目的:** 再構築した `Palladium.cpp` を修正し、エフェクト 2848 でオリジナルと同じ緑色のシェルを描画できるようにする。あわせて HUD、パーティクル挙動、D3D9 ステート移行、サウンド／キー処理を一致させ、一時デバッグ計測を除去する。

**構成:** 単一ファイルの Win32/D3D9/DirectSound8 アプリ（`reconstructed/Palladium.cpp`）。依存順に修正する: エレメント割り当て修正（描画のブロッカー解除）→ パーティクル計算 → ワールド行列 → HUD／ステート移行 → 細部の再現性修正 → デバッグ除去 → 総合検証。

**技術スタック:** C++（MSVC v143、Win32）、Direct3D 9、D3DX9、DirectSound 8、PowerShell 検証スクリプト。

**仕様書:**
- `reconstructed/docs/01-basic-design.md`
- `reconstructed/docs/02-functional-design.md`
- `reconstructed/docs/03-detailed-design.md`

## 全体制約

- `git commit` および git の書き込みコマンドは実行しない（ユーザーのグローバルルール。ワークスペースは git リポジトリではない）。
- 明示的に新規作成を指定した `reconstructed/tools/verify_window.ps1` を除き、変更は `reconstructed/Palladium.cpp` に限定する。
- `/source-charset:utf-8 /execution-charset:.932` を維持し、プロジェクト設定・ビルド設定を変更しない。
- 元アドレス付きの関数コメントを残し、元の関数名を変更しない。
- 設計書で意図的差分とした項目は維持する: 終了時 `FreeEffect`、`~WaveBuffer()->CrearImg`、`EffectElementC::Draw` の範囲ガード、`CreateTexture` の Levels=1、`EffectElementA` のテクスチャ 8 本上限、`int` 構造体レイアウト。
- `'DXT3'`/`'DXT1'` のマルチキャラクタリテラルは変更しない。`'main'` のみ `MAKEFOURCC` を使う。
- `build.bat` と `MSBuild Palladium.sln /p:Configuration=Release /p:Platform=Win32` の両方でクリーンにビルドできること。

## レビュー重点項目

- type 0x25 エレメントチャンクの範囲外インデックス: ガード経路がゼロ頂点のまま描画を継続し、クラッシュしないこと（エフェクト 2848 の実行テストで確認）。
- エレメント参照チャンク欠落／未知サブチャンク type: エレメント欠落時に `DrawParticleSprite` や `UpdateParticleSystem` がクラッシュしないこと（2848 実行とログ確認で確認）。
- エフェクト再読み込みとテクスチャキャッシュ解放（`k`/`m`/`Space`/数字キー）: 新規読み込み前に旧エフェクトが解放され、ダングリングテクスチャがないこと（`SendM` によるタイトル遷移テストで確認）。
- `k`/`m` の境界挙動: 最大 1001 回の読み込み試行、読み込み失敗時はフォールバックタイトルを表示してクラッシュしないこと（1001 回の静的チェックとキーテストで確認）。
- `.spw` サウンドファイルが存在しない／不正: `LoadSe`/`ImgLoad` が失敗を返し、`SoundElement::wave` は NULL のままで、ワーカースレッドのリークがないこと（2848 実行時のサウンドエレメント読み込み経路と手動サウンド確認で確認）。

---

### Task 1: エレメント kind 割り当て修正と実行検証スクリプト追加

**ファイル:**
- 変更: `reconstructed/Palladium.cpp:1695-1720`
- 新規: `reconstructed/tools/verify_window.ps1`

**インタフェース:**
- 利用: 既存の `EffectElementA`、`EffectElementB`、`EffectElementC`、`FFXIFile::FindChunk(id, type)`
- 提供: `reconstructed/tools/verify_window.ps1`（パラメータ `-Exe`, `-WaitMs`, `-Out`, `-SendM`, `-Close`、`TITLE_INITIAL=`、`TITLE=`、`ALIVE=`、`GREEN=`、任意で `EXIT=` を出力）

- [ ] **Step 1: 実行検証スクリプトを作成する**

`reconstructed/tools/verify_window.ps1` を作成する（内容は英語版計画 `2026-12-22-palladium-dx9-fixes.md` の Task 1 Step 1 と同一の PowerShell スクリプト。`-WorkDir` パラメータ（既定値は `[IO.Path]::GetFullPath` で正規化した exe のディレクトリ = `reconstructed`。同梱の `effect.txt` を読む）と `TITLE_INITIAL=` 出力を含む）。

- [ ] **Step 2: 変更前に kind チェックが失敗することを確認する**

```powershell
$s = Get-Content -Raw D:\tool\ffxitool13032900\reconstructed\Palladium.cpp
if ($s -match 'kind == 0x0b[\s\S]{0,250}?FindChunk\([^\n]*0x1f\)[\s\S]{0,120}?new EffectElementA') { exit 0 } else { exit 1 }
```
期待結果: 終了コード 1（現行コードは `0x0b` で `EffectElementC` を生成している）。

- [ ] **Step 3: `ParseEffectGroupChunk` の kind→クラス割り当てを入れ替える**

`ParseEffectGroupChunk`（`Palladium.cpp:1695-1720`）の `type == 1` 分岐:
- `kind == 0x0b`: `FindChunk(id, 0x1f)` → `new EffectElementA()` → `el->Setup((BYTE*)sub)`
- `kind == 0x0e`: `FindChunk(id, 0x21)` → `new EffectElementB()`（変更なし）
- `kind == 0x1d`: `FindChunk(id, 0x25)` → `new EffectElementC()` → `el->Setup((BYTE*)sub)`

- [ ] **Step 4: カラーチャネルセッターを修正する（計画変更の裁定）**

`EffectElement::SetAlpha/SetBlue/SetGreen/SetRed`（`Palladium.cpp:1225-1228`）は正規化 float を直接 int 打ち切りしており、元実装の `* 255.0f`（`FMUL [0x4301c8]` → `__ftol2`、元 `0x402E60/0x402E90/0x402EC0/0x402EF0`）が欠落している。この乗算がないと全エレメントのアルファが 0 になり描画されない。
各式を `(int)(f * 255.0f)` の打ち切りに変更する（バイトマスク/OR のチャネル置換は現状どおり）。例: alpha は `m_color = (m_color & 0x00ffffff) | (((DWORD)(int)(f * 255.0f) & 0xff) << 24);`、Blue/Green/Red も同様に `f * 255.0f`。

- [ ] **Step 5: 静的チェックが通りビルドが成功することを確認する**

```powershell
$s = Get-Content -Raw D:\tool\ffxitool13032900\reconstructed\Palladium.cpp
if ($s -notmatch 'kind == 0x0b[\s\S]{0,250}?FindChunk\([^\n]*0x1f\)[\s\S]{0,120}?new EffectElementA') { exit 1 }
if ($s -notmatch 'kind == 0x1d[\s\S]{0,250}?FindChunk\([^\n]*0x25\)[\s\S]{0,120}?new EffectElementC') { exit 1 }
cmd /c "D:\tool\ffxitool13032900\reconstructed\build.bat"
```
期待結果: ビルド成功、`reconstructed\ffxitool5_rebuilt.exe` 生成。

- [ ] **Step 6: エフェクト 2848 でパリティ確認を実行する**

```powershell
powershell -ExecutionPolicy Bypass -File D:\tool\ffxitool13032900\reconstructed\tools\verify_window.ps1 -WaitMs 2000 -Out D:\tool\ffxitool13032900\reconstructed\shot_after_kind_2s.png
powershell -ExecutionPolicy Bypass -File D:\tool\ffxitool13032900\reconstructed\tools\verify_window.ps1 -WaitMs 3000 -Out D:\tool\ffxitool13032900\reconstructed\shot_after_kind_3s.png
```
期待結果: `ALIVE=True`、`TITLE_INITIAL=FFXITool5 シェル [2848] ROM\10\56.DAT Ver.8.02.05.0`、エフェクトメッシュが目視できる（紫背景＋黄 HUD のみではない）。`GREEN` > 1000 は Task 2〜4 完了後の Task 7 で検証する最終目標。計測した `GREEN` を記録し、`screenshot_original.png` および `reports/orig_2s.png` / `reports/orig_3s.png` と比較する。

---

### Task 2: パーティクル type 6 / 7 / 0x1F の計算と評価順を修正する

**ファイル:**
- 変更: `reconstructed/Palladium.cpp:1835-2019`

**インタフェース:**
- 利用: `Rand01()`（`rand()*RAND_SCALE`）、`Particle` フィールド、`EffectGroup::table2/table3/table5`
- 提供: `UpdateParticleSystem(EffectGroup*) -> BOOL` のシグネチャは不変。`p->pos`・`p->dpos` の値のみ修正。

- [ ] **Step 1: 新しい式に対する失敗する静的チェックを追加する**

```powershell
$s = Get-Content -Raw D:\tool\ffxitool13032900\reconstructed\Palladium.cpp
$ok = $true
if ($s -notmatch 'D3DXVECTOR3 unit\(1\.0f, 0\.0f, 0\.0f\)[\s\S]{0,600}?D3DXVec3Normalize') { $ok = $false }
if ($s -notmatch 'p->pos\[1\] \+= rnd \+ f3') { $ok = $false }
if ($s -match 'p->pos\[1\] \+= f14 \+ rnd \+ f3') { $ok = $false }
if (-not $ok) { exit 1 } else { exit 0 }
```
期待結果: 終了コード 1。

- [ ] **Step 2: type 6（ランダム半径＋乱数 4 回消費）を修正する**

`table2[6]` ブロック（既存の `BYTE* r` レコードポインタは残し、新しい `float radius` ローカルを使う）:
- 最初の乱数呼び出しで半径を計算: `radius = *(float*)(r + 8) + Rand01() * *(float*)(r + 4)`
- 続けて `roll`、`pitch`、`yaw` の順に `Rand01() * 6.283185f` を 3 回消費する。
- `D3DXMatrixRotationYawPitchRoll(&rm, yaw, pitch, roll)` で `(radius, 0, 0)` を `D3DXVec3TransformCoord` により回転し、`p->pos` に加算する。

- [ ] **Step 3: type 7（X 単位ベクトル、軸スケール、正規化）を修正する**

`table2[0x07]` ブロック:
- 単位ベクトル `(1.0f, 0.0f, 0.0f)` を、`roll`→`pitch`→`yaw` の順に消費した 3 回の `Rand01()*6.283185f` で `YawPitchRoll` 回転する。
- 回転後の方向成分に `*(float*)(rec + 0x0c)`、`*(float*)(rec + 0x10)`、`*(float*)(rec + 0x14)` をそれぞれ乗算する。
- `D3DXVec3Normalize(&dir, &dir)` で正規化する。
- `pos += dir * (particleLife + 1) * speed`、`dpos -= dir * speed` を適用する。

- [ ] **Step 4: type 0x1F の Y 成分と方向正規化の順序を修正する**

- `table2[0x1f]` 内で `p->pos[1] += rnd + f3;` とする（`f14` を外す。元実装では `rec+0x10` に 0.0f が乗算される）。未使用になる `f14` ローカルを削除する。
- `if (!g->table2[0x07] && (g->table2[0x08] || g->table2[0x41]))` の正規化ブロックを、**`table2[0x1f]` ブロックの後**（`table3[0x27]` の UV 速度代入より前）へ移動する。

- [ ] **Step 5: 静的チェックとビルドを検証する**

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
期待結果: 終了コード 0、ビルド成功（`!g->table2[0x07]` 正規化条件が `table2[0x1f]` ブロックより後に存在すること）。

- [ ] **Step 6: 実行サニティ確認**

`verify_window.ps1 -WaitMs 3000` を実行し、`ALIVE=True`、`GREEN` > 1000 を確認する。

---

### Task 3: パーティクルのワールド行列順を修正する

**ファイル:**
- 変更: `reconstructed/Palladium.cpp:2074-2085`

**インタフェース:**
- 利用: 既存の `D3DXMatrix*` ヘルパー
- 提供: `DrawParticleSprite` のシグネチャは不変。ワールド行列の乗算順のみ変更。

- [ ] **Step 1: 失敗する順序チェックを追加する**

```powershell
$s = Get-Content -Raw D:\tool\ffxitool13032900\reconstructed\Palladium.cpp
if ($s -match 'D3DXMatrixScaling\(&matTmp[\s\S]{0,400}?D3DXMatrixRotationY\(&matTmp, rot\[1\]\)[\s\S]{0,200}?D3DXMatrixRotationX\(&matTmp, rot\[0\]\)') { exit 0 } else { exit 1 }
```
期待結果: 終了コード 1。

- [ ] **Step 2: 確定した順序を実装する**

`DrawParticleSprite` の行列構築を次の順序に置き換える:
1. Identity
2. `Scaling(scale[0], scale[1], scale[2])`
3. `RotationY(rot[1])`
4. `RotationX(rot[0])`
5. `RotationZ(rot[2])`
6. `Translation(pos[0], pos[1], pos[2])`

- [ ] **Step 3: 静的チェックとビルドを検証する**

Step 1 のコマンドを再実行（終了コード 0）し、`build.bat` を実行（成功）。

---

### Task 4: HUD レイアウトと D3D8 固有ステートの移行

**ファイル:**
- 変更: `reconstructed/Palladium.cpp:2112-2113`（`DrawEffectGroup`）
- 変更: `reconstructed/Palladium.cpp:2193-2195, 2228-2234, 2243-2245`（`RenderFrame`）

**インタフェース:**
- 利用: `g_pD3DDevice`、`g_pFont`、`g_debugLog`
- 提供: `RenderFrame()` / `DrawEffectGroup()` のシグネチャは不変。

- [ ] **Step 1: 失敗する静的チェックを追加する**

```powershell
$s = Get-Content -Raw D:\tool\ffxitool13032900\reconstructed\Palladium.cpp
if ($s -match 'SetSamplerState\(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR\)') {
  if ($s -match 'RECT hud = \{ 0, 0, 320, 480 \};') {
    if ($s -match 'DrawTextA\(NULL, g_debugLog, -1, &hud, 0, 0xFFFFFF00\)') { exit 0 }
  }
}
exit 1
```
期待結果: 終了コード 1。

- [ ] **Step 2: sampler state とレンダーステートを移行する**

- `DrawEffectGroup` で置換:
  - `SetTextureStageState(0, (D3DTEXTURESTAGESTATETYPE)0x10, 2)` → `SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR)`
  - `SetTextureStageState(0, (D3DTEXTURESTAGESTATETYPE)0x11, 2)` → `SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR)`
- `RenderFrame` で `SetRenderState((D3DRENDERSTATETYPE)0x09, 3)` → `SetRenderState(D3DRS_SHADEMODE, D3DSHADE_GOURAUD)` に置換。
- `SetRenderState((D3DRENDERSTATETYPE)0x28, 1)` → `SetRenderState(D3DRS_ANTIALIASEDLINEENABLE, TRUE)` に置換。
- `D3DTA_DIFFUSE` の使用は変更しない（D3D9 でも値は正しい）。

- [ ] **Step 3: HUD デバッグログの矩形と Format を修正する**

- `RECT rc`（クライアント矩形、`top += height/3`）は「エフェクトなし」メッセージ用のみに使う。
- `RenderFrame` に `RECT hud = { 0, 0, 320, 480 };` を追加し、`g_pFont->DrawTextA(NULL, g_debugLog, -1, &hud, 0, 0xFFFFFF00);` で描画する（Format 0 = 左上、色は不変）。

- [ ] **Step 4: 静的チェック、ビルド、実行を検証する**

Step 1 のコマンドを再実行（終了コード 0）、`build.bat` 実行、`verify_window.ps1 -WaitMs 3000` で `ALIVE=True`、`GREEN` > 1000 を確認。

---

### Task 5: 細部の再現性修正（キーボード、符号付き char、サウンド検証、エフェクト名）

**ファイル:**
- 変更: `reconstructed/Palladium.cpp:235`（`g_effectNames`）
- 変更: `reconstructed/Palladium.cpp:768-784, 793`（`WaveBuffer::Init`）
- 変更: `reconstructed/Palladium.cpp:1633-1638`（`ParseSoundElement`）
- 変更: `reconstructed/Palladium.cpp:2145`（`UpdateEffectFrame`）
- 変更: `reconstructed/Palladium.cpp:2341, 2348`（`WndProc` の k/m）
- 変更: `reconstructed/Palladium.cpp:2463`（effect.txt の比較）

**インタフェース:**
- 利用: 既存の `FFXIFile`、`WaveBuffer`、`Effect`、`WndProc`
- 提供: 公開挙動は不変。元の回数・符号・検証を厳密に合わせる。

- [ ] **Step 1: 失敗する静的チェックを追加する**

```powershell
$s = Get-Content -Raw D:\tool\ffxitool13032900\reconstructed\Palladium.cpp
$ok = $true
if ($s -notmatch 'for \(int i = 0; i < 1001; i\+\+\)') { $ok = $false }
if ($s -notmatch 'rec \+= \(signed char\)rec\[1\] \* 4;') { $ok = $false }
if ($s -notmatch 'm_wavefmt\.nSamplesPerSec  = \(DWORD\)\(\(m_nazoLow \+ m_nazoHigh\) & 0x7fffffff\)') { $ok = $false }
if ($s -notmatch 'g_effectNames\[4096\]') { $ok = $false }
if (-not $ok) { exit 1 } else { exit 0 }
```
期待結果: 終了コード 1。

- [ ] **Step 2: キーボードとタイムラインの符号を修正する**

- `WndProc` の `k` と `m`: 両方のループを `for (int i = 0; i < 1001; i++)` に変更。
- `UpdateEffectFrame`: `rec += (unsigned char)rec[1] * 4;` → `rec += (signed char)rec[1] * 4;`。

- [ ] **Step 3: サウンド検証／ヘッダ修正を適用する**

- `ParseSoundElement`: ルートチャンク検証の失敗条件に `|| (((flags >> 7) & 0x7ffff) * 16 > file->dwSize)` を追加。
- `WaveBuffer::Init`: `nSamplesPerSec` を `0x7fffffff` でマスク。
- `.spw` のバイトフィールド: BGMStream の `0x2c..0x2f`、SeWave の `0x2a..0x2c` を `(unsigned char)` ではなく `(signed char)` で読む。

- [ ] **Step 4: エフェクト名の容量と比較を修正する**

- `g_effectNames[1024]` → `g_effectNames[4096]`。
- `_strnicmp(line + 1, "EFFECT INFO", 11)` → `strncmp(line + 1, "EFFECT INFO", 11)`（MSVC CRT に `_strncmp` は存在しないため、大小区別の `strncmp` を使う）。

- [ ] **Step 5: 静的チェックとビルドを検証する**

Step 1 のコマンドを再実行（終了コード 0）、`build.bat` 実行、`verify_window.ps1 -WaitMs 3000 -SendM` で `m` キー後にタイトルが変わり `ALIVE=True` であることを確認。

---

### Task 6: 一時デバッグ計測の除去と誤コメント修正

**ファイル:**
- 変更: `reconstructed/Palladium.cpp:259-271`（DBG ヘルパーとカウンタ）
- 変更: DBG 呼び出し箇所: `1387, 1400, 1498, 1840, 2099, 2240`
- 変更: コメント `561, 690`（`decodeADPCMReset` / `0x402CE0`）

**インタフェース:**
- 提供: ソース内に `DBG`、`g_dbgCount`、`dbg_render.txt`、絶対パス出力が存在しない状態。

- [ ] **Step 1: 失敗する静的チェックを追加する**

```powershell
$s = Get-Content -Raw D:\tool\ffxitool13032900\reconstructed\Palladium.cpp
if ($s -match 'dbg_render|g_dbgCount|\bDBG\(') { exit 1 }
if ($s -match 'decodeADPCMReset\s*\(0x402CE0\)') { exit 1 }
exit 0
```
期待結果: 終了コード 1。

- [ ] **Step 2: 計測コードを除去する**

- `g_dbgCount` 変数と `DBG(...)` ヘルパー関数を削除。
- すべての `DBG(...)` 呼び出しと付随する一時カウンタ／ブロック（`ucount`、`gcount`、`rcount`、`B draw`/`C draw` ログ）を削除。
- コメント修正: `decodeADPCMReset` は `0x402CE0` ではない。`0x402CE0` は WaveBuffer の deleting destructor であり、元実装は ADPCM 状態リセットを `FirstFill_ADPCM (0x4026C0)` と `SaveWaveData_ADPCM (0x4029C0)` にインライン展開している。

- [ ] **Step 3: 静的チェック、ビルド、デバッグファイル非生成を検証する**

Step 1 のコマンド（終了コード 0）、`build.bat`、古い `D:\tool\ffxitool13032900\dbg_render.txt` があれば削除してから `verify_window.ps1 -WaitMs 3000` を実行し、次を確認:
```powershell
if (Test-Path D:\tool\ffxitool13032900\dbg_render.txt) { exit 1 } else { exit 0 }
```
期待結果: `ALIVE=True`、`GREEN` > 1000、終了コード 0。

---

### Task 7: 総合ビルド・実行検証

**ファイル:**
- ソース変更なし（検証のみ）。

- [ ] **Step 1: 2 つのビルド経路でビルドする**

```powershell
cmd /c "D:\tool\ffxitool13032900\reconstructed\build.bat"
$msbuild = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\MSBuild.exe" | Select-Object -First 1
& $msbuild D:\tool\ffxitool13032900\reconstructed\Palladium.sln /p:Configuration=Release /p:Platform=Win32 /m
```
期待結果: 両方終了コード 0、`reconstructed\ffxitool5_rebuilt.exe` と `reconstructed\Release\ffxitool5_rebuilt.exe` が存在。

- [ ] **Step 2: インポート確認（D3D9、D3DX9、DSound、D3D8 なし）**

```powershell
$b = [IO.File]::ReadAllBytes('D:\tool\ffxitool13032900\reconstructed\ffxitool5_rebuilt.exe')
$s = [Text.Encoding]::ASCII.GetString($b).ToLower()
foreach ($n in 'd3d9.dll','d3dx9_43.dll','dsound.dll') {
  if ($s -notmatch [regex]::Escape($n)) { throw "missing $n" }
}
if ($s -match 'd3d8\.dll') { throw 'd3d8.dll found' }
'IMPORTS_OK'
```
期待結果: `IMPORTS_OK`。

- [ ] **Step 3: タイトル、描画、キー切替、正常終了を検証する**

```powershell
powershell -ExecutionPolicy Bypass -File D:\tool\ffxitool13032900\reconstructed\tools\verify_window.ps1 -WaitMs 4000 -SendM -Close -Out D:\tool\ffxitool13032900\reconstructed\shot_final.png
```
期待結果: `TITLE_INITIAL=FFXITool5 シェル [2848] ROM\10\56.DAT Ver.8.02.05.0`、`ALIVE=True`、`-SendM` 後の `TITLE` が別の有効なエフェクト番号、終了後 `EXIT=0`。**Task 7 裁定（適用済み）:** パリティ指標は 2 秒比較（再構築 GREEN≈2312 vs オリジナル≈2295、効果領域平均 RGB 一致）。3 秒は近い値（≈138 vs 149）、4 秒はオリジナルが 3〜4 秒付近でほぼ停止／クラッシュ（`0xC0000005`）するため比較不可（オリジナル≈147 vs 再構築≈7）。以前の草稿の 4 秒 `GREEN>1000` は計画の欠陥。`shot_final.png` を `screenshot_original.png` と目視比較する。

- [ ] **Step 4: ソースのクリーンさを確認する**

```powershell
$s = Get-Content -Raw D:\tool\ffxitool13032900\reconstructed\Palladium.cpp
if ($s -match 'dbg_render|g_dbgCount|\bDBG\(|D:\\\\tool') { exit 1 }
exit 0
```
期待結果: 終了コード 0。

- [ ] **Step 5: 手動サウンド確認の必要性を報告する**

サウンドエレメントを含むエフェクトが利用可能なら実行し、SE が再生され、エフェクト切替時にハング・クラッシュしないことを確認する。手動サウンド再生を確認できたか、あるいは確認できなかったか（サウンド出力デバイスがない／SE 付きエフェクトがない等）を報告する。
