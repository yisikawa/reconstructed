# ffxitool5 (Palladium.cpp) 再構築 + Direct3D 9 対応 設計書

- 日付: 2026-12-22
- 状態: **Draft（レビュー待ち・未承認）**
- 対象: `ffxitool5.exe` (Ver.8.02.05.0, 内部名 Palladium) の再構築ソース `Palladium.cpp`
- 参照: `old_src/`（ffxi.cpp / ffxidx3d.cpp / Selenium.cpp などの共有モジュール）

---

## 1. 意図と理由（Why）

`ffxitool5.exe` のソース（Palladium.cpp）は残っておらず、`old_src/` には他ツール
（ffxitool / 2 / 3 / 4 など）のソースと共有モジュールのみが存在する。
ffxitool5 を再度ビルド・改造できるようにするため、Ghidra の解析結果と `old_src/` を
根拠に `Palladium.cpp` を再構築し、現代の Visual Studio 2022 と Direct3D 9 で
ビルド・実行できる形にする。

前回までの作業では、設計書とレビューの工程を飛ばして実装を進め、さらに
「タイトルが一致して 8 秒生存した」だけで動作確認済みと報告してしまった。
実際には再構築版はオリジナルの描画（エフェクト 2848「シェル」の緑色のシェル）を
表示できておらず、オリジナルとの挙動差が残っている。本書はその状態をまず
設計として整理し、承認後に修正・検証を進めるためのものである。

---

## 2. 目標 / 非目標 / アンチゴール

### 目標（Goals）

1. `ffxitool5.exe` の処理を Ghidra 解析と `old_src/` に基づいて再構築し、
   主要な関数・データ構造・処理フローをソース上で追えるようにする。
2. Visual Studio 2022 (Win32) + DirectX SDK (June 2010) で
   `Palladium.sln` からビルドできるようにする。
3. 描画 API を Direct3D 8 から Direct3D 9 に移植する（DirectSound は 8 のまま）。
4. 同一の FFXI データで、オリジナル `ffxitool5.exe` と同じウィンドウタイトル・
   エフェクト選択・描画結果になることを確認する。
5. オリジナルとの差分（D3D9 移植点、近似した処理、安全性ガード）を
   README / 設計書に明記する。

### 非目標（Non-goals）

- ffxitool5 以外（ffxitool.exe / ffxitool2/3/4.exe / ffxi解析.exe）の再構築。
- UI の追加・改善、新しいエフェクト形式への対応。
- オリジナルにない機能追加やパフォーマンス最適化。
- バイナリの完全一致（コンパイラ・リンカ・ライブラリ差があるため）。

### アンチゴール（Anti-goals）

- 確認していない状態を「動作確認済み」と報告すること。
- オリジナルとの挙動差を黙って残すこと。
- 根拠のない推測で描画処理を書き換えること。
- ユーザー承認前に仕様・設計を勝手に変更すること。

---

## 3. 制約（Constraints）

- 実行環境: Windows x86 (Win32)、MSVC v143、DirectX SDK (June 2010)。
- ヘッダ・ライブラリ: `d3d9.h` / `d3dx9.h` / `dsound.h`。
- 文字コード: ソースは UTF-8、実行時文字列は CP932（Shift-JIS）にする
  （`/source-charset:utf-8 /execution-charset:.932`）。
- `old_src/` は 2015 年版（Ver.4.08.23.0）の別ツールソースであり、
  ffxitool5 のソースそのものではない。共有モジュールの構造・定数・文字列は
  参考にできるが、行単位の一致は保証されない。
- 実行には FFXI のデータ（レジストリ `PlayOnline\InstallFolder\0001` または
  カレントディレクトリの FFXI フォルダ）と `effect.txt` が必要。
- 対象の FFXI データは 2026 年時点のもので、2008 年ビルドのオリジナル
  `ffxitool5.exe` でも一部エフェクトでクラッシュ（C0000005）することが確認されている。

---

## 4. 現状（As-Is）

### 4.1 すでに存在するもの

- `reconstructed/Palladium.cpp`: Ghidra デコンパイル結果を元にした単一ファイルの
  再構築ソース（FFXIFile / サウンド / Direct3D9 / エフェクト解析 / パーティクル /
  タイムライン / WndProc / WinMain を含む）。
- `reconstructed/Palladium.sln` / `Palladium.vcxproj` / `build.bat`
- `reconstructed/README.md`
- Ghidra プロジェクト・デコンパイルダンプ一式 (`_ghidra/`)。

### 4.2 確認できていること

- `MSBuild` (Release|Win32) は exit code 0 でビルド成功。
- `main` チャンク検索の 4CC 不一致（MSVC の `'main'` = `0x6D61696E` に対し
  FFXI のチャンク ID は `0x6E69616D`）を `MAKEFOURCC('m','a','i','n')` に修正済み。
- 修正後はウィンドウタイトルがオリジナルと同じ
  `FFXITool5 シェル [2848] ROM\10\56.DAT Ver.8.02.05.0` になる。
- 起動して 8 秒間クラッシュしない（現状は範囲チェックのガードを追加しているため）。

### 4.3 確認できている未解決の差分（重要）

同じ FFXI データ・同じエフェクト番号 2848 で、オリジナル `ffxitool5.exe` と
再構築版を起動して画面を取得した結果:

- **オリジナル**: `FFXITool5 シェル [2848] ...` を表示し、画面中央に緑色の
  シェル（エフェクト）とデバッグログ文字列を描画する
  （取得後 4 秒以内に C0000005 でクラッシュする）。
- **再構築版**: 同じタイトルが出るが、描画は背景色（紫）とデバッグログ文字列のみで、
  緑色のシェルが表示されない。

追加の計測ログ（一時的なデバッグ出力）では、再構築版は
`mah1 / yur1 / tam2 / mah3 / hou0 / bar0 / bar1 / spe0 / pik3 / sf00 / hou1`
などのグループを生成し、`EffectElementC` の描画を呼んでいるが、
- `maho` / `po` などの `EffectElementC` は `tri=0`（描画三角形 0）
- テクスチャが `NULL`（`tex=00000000`）
- `EffectElementB`（LOD メッシュ）の描画は呼ばれていない
という状態が観測されている。

**未確定点**: オリジナルが表示している緑色のシェルが、どのグループ・どの
エレメントクラス・どの描画パスから出ているか、なぜ再構築版で描画されないのかは
まだ特定できていない。4CC 修正前のコードや追加した範囲ガードの影響も含め、
切り分けが必要。

### 4.4 現在のソース状態に関する注意

`Palladium.cpp` には、上記切り分けのために一時的に追加したデバッグ出力
（`DBG()` と `dbg_render.txt` への書き込み）が残っている。
設計承認後の実装で除去する。

---

## 5. 検討した方式（Approaches）

### 方式 A: 単一ファイル忠実再構築 + D3D9 アダプタ（推奨）

- Ghidra デコンパイルと元アドレスコメントを保ったまま、`Palladium.cpp` 1 ファイルに
  共有モジュールを含めて再構築する。
- D3D8 → D3D9 の差はソース内で API を置き換える（`IDirect3DDevice8` → `IDirect3DDevice9`、
  `SetVertexShader` → `SetFVF`、`ID3DXFont` の `Begin/End` 廃止など）。
- 元の関数 addr をコメントで残し、Ghidra 解析結果と照合しやすい。
- 利点: 元の挙動を追いやすく、差分の説明が容易。既存の `old_src/` の
  関数構造とも対応付けやすい。
- 欠点: 単一ファイルが大きくなる（約 2,500 行）。

### 方式 B: 共有モジュール分割（ffxi.cpp / ffxidx3d.cpp / sound.cpp + Palladium.cpp）

- `old_src/` と同じように共有コードを別ファイルに分けて構成する。
- 利点: 構造がすっきりする。
- 欠点: 元バイナリのリンク構成が不明であり、DX9 化のためのヘッダ調整が増える。
  再構築の目的（元の挙動再現・解析）には過剰。

### 方式 C: 最小限の再実装（エフェクト表示に必要な部分だけ）

- ファイル参照・エフェクト描画だけを新規実装し、サウンド等は省略する。
- 利点: 短い。
- 欠点: ffxitool5 の再構築にならない。元の挙動（SE 再生・タイムライン等）を
  失う。将来 `old_src/` と照合しにくい。

**採用案（提案）**: 方式 A。理由は、今回の目的が
「ffxitool5 の再構築」と「D3D9 対応」であり、元の関数構造・挙動を保ちながら
差分を説明できる形が最も適しているため。

---

## 6. 設計（How）

### 6.1 全体構成（`Palladium.cpp` 内）

1. **共通定義・ユーティリティ**
   - `DATHEAD` / `D3DTEXVERTEX` / テクスチャキャッシュ / `FFXIFile`
   - `LogAppend` / `DebugPrintf` / `InterpKeyframe` / `MulColorARGB`
2. **FFXI ファイル参照**
   - `InitFFXIDataFolder` / `_GetFileNameFromIDsub` / `GetFIDFromID` /
     `GetFileNameFromID`
   - ROM1〜ROM5 対応、VTABLE/FTABLE → `ROMn\dir\file.DAT`
3. **サウンド**
   - `WaveBuffer` 基底（`WaveBufferADPCM` / `WaveBufferPCM`）
   - `InitSoundDS` / `CleanUpDS` / `LoadSe` / `ImgLoad`
   - `SeWave` / `BGMStream`、ADPCM デコード、DirectSound 8 再生
4. **Direct3D 9 層**
   - `InitD3D` / `CleanUpD3D` / `CreatTex`
   - D3D8 → D3D9 の対応（6.3 参照）
5. **エフェクトデータ / 描画**
   - `Effect` / `EffectGroup` / `Particle` / `SoundElement`
   - `EffectElementA` / `EffectElementB` / `EffectElementC`
   - `ParseEffectGroupChunk` / `UpdateParticleSystem` / `DrawParticleSprite` /
     `UpdateEffectFrame` / `DrawEffectFrame` / `LoadEffect`
6. **ウィンドウ / メインループ**
   - `WndProc`（k/m/Space/1-0/Q-R）
   - `WinMain`（`effect.txt` 読み込み、33ms ループ、クリーンアップ）

### 6.2 再構築の根拠ルール

- 関数の処理は Ghidra のデコンパイルと逆アセンブラ（`0x401000`〜`0x406350`）を
  一次根拠とする。
- 共有モジュール相当（`InitFFXIDataFolder`、`CreatTex`、`InitD3D`、サウンド処理等）は
  `old_src/` のコードとバイナリの差分を比較し、ffxitool5 側の変更
  （ROM1〜5、sound5〜0 など）を反映する。
- 不明な定数・構造は「未確定」と明記し、推測で確定扱いしない。

### 6.3 Direct3D 8 → 9 の対応方針

| 項目 | 元 (D3D8) | 再構築 (D3D9) |
|---|---|---|
| コア | `Direct3DCreate8` / `IDirect3D8` / `IDirect3DDevice8` | `Direct3DCreate9` / `IDirect3D9` / `IDirect3DDevice9` |
| デバイス生成 | `CreateDevice` (D3D8 引数) | `CreateDevice` (D3D9 引数、`hDeviceWindow` 設定) |
| FVF 設定 | `SetVertexShader(FVF)` | `SetFVF(FVF)` |
| テクスチャ | `IDirect3DTexture8` | `IDirect3DTexture9` |
| 頂点バッファ | `IDirect3DVertexBuffer8` | `IDirect3DVertexBuffer9` |
| フォント | `D3DXCreateFont(hDev, HFONT, &font)` + `Begin/End` | `D3DXCreateFontIndirectA(hDev, &D3DXFONT_DESCA, &font)` + `DrawTextA` |
| 描画 | `DrawPrimitiveUP` / `SetRenderState` / `SetTextureStageState` | 同じ API 名（D3D9 版） |
| ライティング | `LightEnable` | 同じ |
| 行列 | `D3DXMatrix*` | 同じ API 名（D3DX9 版） |

### 6.4 既知の差分・未解決課題（実装時に確認する項目）

1. **描画パリティ（最優先）**
   - オリジナルが緑色のシェルを描画するのに対し、再構築版は描画できていない。
   - 調査対象:
     a. タイムライン処理（`UpdateEffectFrame`）で生成されるグループ・順序・
        タイミングがオリジナルと同じか。
     b. `EffectElementA/B/C` の `Setup` / `Draw` のフィールド解釈・チャンク
        オフセットが現在のデータで正しいか。
     c. 追加した範囲ガードが正常な頂点までスキップしていないか。
     d. D3D9 のレンダーステート・FVF・テクスチャ・行列・アルファ設定の差。
   - オリジナルの描画画面と再構築版の描画画面をスクリーンショットで比較し、
     一致するまで修正する。
2. **サウンドの実行確認**
   - `LoadSe` / `ImgLoad` / `WaveBuffer` の再生・ADPCM デコードを実際に確認する。
3. **近似実装の明記**
   - パーティクル初期方向生成（type 6/7）とワールド行列の乗算順序は
     Ghidra で引数が失われているため近似。設計上は「近似」と明記し、
     必要なら逆アセンブリで精緻化する。
4. **範囲ガードの扱い**
   - 現在の FFXI データではオリジナルも C0000005 で落ちる。
     ガードを残すか、オリジナルと同じクラッシュを許容するかは要決定（6.6）。

### 6.5 ビルド / 実行 / 検証方針

- ビルド:
  - `MSBuild reconstructed\Palladium.sln /p:Configuration=Release /p:Platform=Win32`
  - `reconstructed\build.bat`
- 検証（作業完了の判定に使用）:
  1. ビルドが exit code 0。
  2. 一時デバッグ出力がソースに残っていない。
  3. 起動してウィンドウタイトルがオリジナルと一致する。
  4. エフェクト 2848（シェル）で、オリジナルと再構築版のスクリーンショットを
     比較し、描画内容が一致する（少なくとも「背景＋ログのみ」ではない）。
  5. キー操作（`k` / `m` / `Space` / `1`〜`0` / `Q`〜`R`）で番号・タイトルが
     オリジナルと同様に切り替わる。
  6. クラッシュ有無と、クラッシュする場合はオリジナルと同じか確認。
- 検証結果は、実際に実行したコマンド・出力・スクリーンショットを根拠に報告する。

### 6.6 未決事項（ユーザー確認が必要）

1. **範囲ガードのポリシー**
   - 案 1: オリジナル忠実（クラッシュも再現する）。
   - 案 2: 不正データ時のみガードして落ちないようにする（現在の実装）。
   - 推奨: 案 2。ただし差分明記とログ出力を条件とする。
2. **合格基準**
   - エフェクト 2848 の描画一致のみで良いか、キーで移動できる全エフェクトの
     スクリーンショット比較まで必要か。
3. **再構築の到達目標**
   - オリジナルと同じ見た目・挙動の再現を優先するか、改造しやすいソース構造
     （方式 B）に寄せるか。

---

## 7. 今回のレビューで確認してほしいこと

- 方式 A（単一ファイル忠実再構築 + D3D9 アダプタ）で進めてよいか。
- 6.6 の未決事項（範囲ガード、合格基準、到達目標）の希望。
- 4.3 の未解決差分（描画されないシェル）の調査・修正を、本書承認後に
  進めることでよいか。
