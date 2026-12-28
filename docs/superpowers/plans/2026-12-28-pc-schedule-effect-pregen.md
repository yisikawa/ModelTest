# モデル別・Schedule 別エフェクト事前生成 実装計画（案 A）

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 対象モデル（PC 8 種族 + NPC モデル一覧）の Schedule コンボ表示分について、`EwhM_Effect` で再生できるエフェクト定義を事前生成（カタログ化）し、ModelTest の PC／NPC タブ Schedule 再生でモーション＋エフェクトを AltanaView と同等に再生する。

**Architecture:** オフライン生成ツール `tools/EffectScheduleGen` が `EwhM_Core` でモデルごとの表示 Schedule 名を取得し、`EwhM_Effect` の内部パーサ／解決ロジックを共有して type-7 タイムラインを解析・カタログ化する。`EwhM_Effect` に Schedule エフェクト一覧 API と、Effect タブとは独立した PC/NPC スロット再生 API（`StartScheduleEffect` / `StopScheduleEffect`）を追加し、ModelTest の PC／NPC タブ Schedule 操作から呼び出す。ゲームデータは複製しない。

**Tech Stack:** C++17, MSVC v143, DirectX 11, XAudio2, MSBuild (Win32/x64, Debug/Release), EwhM_Core / EwhM_Effect DLL

**Spec:** `docs/superpowers/specs/2026-12-28-pc-schedule-effect-pregen-design.md`

## Global Constraints

- Build: Debug/Release × Win32/x64、MSVC v143、C++17、MultiByte、`/MD`（Debug `/MDd`）、`/utf-8 /FS /wd4251`。
- Windows SDK 10.0 のみ。`EwhM_Effect` の依存は `d3d11.lib;d3dcompiler.lib;xaudio2.lib;ole32.lib;winmm.lib`。
- `EffectSystem` はプロセス内 1 インスタンス、メインスレッドのみ。device/context は呼び出し側所有で `Shutdown` まで有効。
- パスは `EngineConfig::ffxiDir` 基準。共有 `ROM\0\0.DAT` は `Initialize` で読み込む。
- 対象 Model: PC は `ListRace` の 8 種族（`1-27-82`, `1-32-58`, `1-37-31`, `1-42-4`, `1-46-93`(タルタル♂♀共通), `1-51-89`, `1-56-59`）。「なし（1-0-0）」は対象外。NPC は NPC タブに読み込まれる `List/NPC_ROM*.lst` の全モデル。
- 対象 Schedule は各モデルの Schedule コンボに表示されるもの（`ModelAsset::GetScheduleNames(MotionSet::Default)`）のみ。
- カタログ形式（UTF-8、TSV、`#` 行はコメント）:
  `baseDat<TAB>schedule<TAB>effectPlayable(0|1)<TAB>durationMs<TAB>frames<TAB>textureCount<TAB>subChunks<TAB>displayName`
  `subChunks` は `NAME@REL_DAT` をカンマ区切り。
- ModelTest の PC／NPC タブ由来エフェクトは Effect タブの一覧・ハンドル（`GetActiveEffects` 等）とは独立管理。Effect タブの操作で停止しない。
- EwhM_Core/Scenario/Export の既存 API の挙動は変更しない（追加 API のみ）。`ewhm.h` は `Effect.h` を include しない。
- CLAUDE.md: ユーザーから明示的に指示されるまで `git commit` / `git push` を実行しない。
- `cmd /c "D:\projects\ModelTest\tests\effect\build_tests.bat"` が x64/Win32 とも ALL PASS（現行 engine 77 + support 9）。

## Review Focus

- カタログ未ロード、該当なし、`effectPlayable=0`、base DAT 不在／破損、Schedule チャンク未発見のとき、クラッシュせずモーションのみ再生され、既存エフェクトが壊れないこと。
- Schedule エフェクト再生中の Schedule 切替／Stop／Reset／モーション選択への切替／PC レース変更／NPC 本体変更／モデル再読込で、旧エフェクトと音声が確実に停止し、旧 DAT を指すダングリング参照が残らないこと。
- PC スロット・NPC スロット・Effect タブの 8 インスタンスが同時に存在しても、更新／描画の対象行列（PC は PC 行列、NPC は NPC 行列、Effect タブはカテゴリ別）が混ざらず、Effect タブのハンドル一覧・選択 UI・`RemoveAllEffects` に影響しないこと。
- モデル Schedule 内の op `0x3C` が Effect タブ用のグローバル対象 DAT ではなく、そのモデル自身の base DAT → 共有 DAT の順で解決されること（0x3C を含まない Schedule は従来どおり）。
- カタログのパース: CRLF、UTF-8 BOM、空行、表示名にカンマ／空白を含む行、タブ欠け・列不足の行、数千行規模の入力で落ちないこと。

---

### Task 1: カタログ形式・パーサと Schedule エフェクト一覧 API

**Files:**
- Modify: `include/ewhm/Effect.h`, `src/effect/EffectSupport.h`, `src/effect/EffectSupport.cpp`, `src/effect/EwhMEffectApi.cpp`
- Test: `tests/effect/effect_support_tests.cpp`（パーサ）、`tests/effect/engine_tests.cpp`（API の状態管理）

**Interfaces:**
- Produces:
  - `struct ScheduleEffectEntryInfo { std::string baseDat; std::string schedule; bool effectPlayable=false; int durationMs=0; int frames=0; int textureCount=0; std::string subChunks; std::string displayName; };`
  - `Result EffectSystem::LoadScheduleEffectList(const char* listPath);`（一覧を置換）
  - `Result EffectSystem::AppendScheduleEffectList(const char* listPath);`（既存一覧へ追記。1 行も読めなければ失敗）
  - `int EffectSystem::GetScheduleEffectCount() const;`
  - `ScheduleEffectEntryInfo EffectSystem::GetScheduleEffect(int index) const;`
  - `int EffectSystem::FindScheduleEffect(const char* baseDatRelPath, const char* schedule4) const;`（見つからなければ -1。baseDat はバックスラッシュ区切り・大文字小文字区別なしで比較、schedule は 4 文字完全一致）
  - `EffectSupport`: `bool ParseScheduleEffectListText(const std::string& utf8Text, std::vector<ScheduleEffectEntryRec>& entries);`
  - 内部レコード: `struct ScheduleEffectEntryRec { std::string baseDat, schedule, subChunks, displayName; bool effectPlayable=false; int durationMs=0, frames=0, textureCount=0; };`

- [ ] **Step 1: 失敗するパーサテストを追加する**

`tests/effect/effect_support_tests.cpp` に以下を追加する（`ParseScheduleEffectListText` 呼び出し。テスト名は既存の `RunTest` 登録に合わせる）。

```cpp
// test_parse_schedule_effect_list
// 入力: UTF-8 BOM + "# comment\r\n" +
// "ROM\\27\\82.DAT\tshwh\t1\t1000\t60\t2\thwmg@ROM\\27\\82.DAT,stwh@ROM\\0\\0.DAT\tヒューム♂ shwh\r\n" +
// "ROM\\27\\82.DAT\tswht\t0\t0\t0\t0\t\tヒューム♂ swht\r\n" +
// "\r\n" + "broken line without tabs\r\n" +
// "ROM\\31\\6.DAT\tatk0\t1\t500\t30\t1\tvswy@ROM\\31\\6.DAT\tNPC atk0, extra\r\n"
// 期待: entries.size()==4
//  [0] baseDat=="ROM\\27\\82.DAT", schedule=="shwh", effectPlayable==true,
//      durationMs==1000, frames==60, textureCount==2,
//      subChunks=="hwmg@ROM\\27\\82.DAT,stwh@ROM\\0\\0.DAT", displayName=="ヒューム♂ shwh"
//  [1] effectPlayable==false, subChunks==""
//  [2] baseDat=="ROM\\31\\6.DAT", displayName=="NPC atk0, extra"（カンマは列分割に使わない）
// 期待: 壊れた行は無視され、entries は 3 件。
```

- [ ] **Step 2: テストを実行して失敗を確認する**

Run: `cmd /c "D:\projects\ModelTest\tests\effect\build_tests.bat"`
Expected: FAIL（`ParseScheduleEffectListText` 未定義でコンパイルエラー）。

- [ ] **Step 3: パーサと公開 API を実装する**

- `EffectSupport.h/.cpp` に `ScheduleEffectEntryRec` と `ParseScheduleEffectListText` を追加。`#` で始まる行・空行はスキップ、行末 `\r` 除去、タブ区切り 8 列必須（不足行はスキップ）、`schedule` が 4 文字でない行はスキップ、`effectPlayable` は `"1"` のみ true、数値は `strtol` 失敗時 0。
- `Effect.h` に `ScheduleEffectEntryInfo` と 5 つのメソッドを宣言。
- `EwhMEffectApi.cpp` の匿名名前空間に `std::vector<ewhm_effect_internal::ScheduleEffectEntryRec> g_scheduleEffects;` を置き、`LoadScheduleEffectList` は `LoadEffectList` と同様にファイル読み込み→パース→置き換え（失敗時は空）。`AppendScheduleEffectList` は読み込んだエントリを既存一覧の末尾へ追加（パース結果 0 件またはファイル不能なら失敗し、既有一覧は変更しない）。`ClearListState` や `Shutdown` では消さない（Effect 一覧とは独立。2 つのロード関数のみが更新）。
- パス比較ヘルパー: `/` を `\` に正規化して `_stricmp`。

- [ ] **Step 4: テストを実行して PASS を確認する**

Run: `cmd /c "D:\projects\ModelTest\tests\effect\build_tests.bat"`
Expected: x64/Win32 とも ALL TESTS PASSED。

- [ ] **Step 5: ビルド確認**

Run: MSBuild `ModelTest.sln` Release x64（0 エラー）。

---

### Task 2: モデル Schedule 再生 API（StartScheduleEffect / StopScheduleEffect）

**Files:**
- Modify: `include/ewhm/Effect.h`, `src/effect/EwhMEffectApi.cpp`, `src/effect/palladium.h`, `src/effect/effect_runtime.cpp`, `src/effect/effect_data.cpp`
- Test: `tests/effect/engine_tests.cpp`

**Interfaces:**
- Consumes: Task 1 の `FindScheduleEffect` / `ScheduleEffectEntryImpl`。
- Produces:
  - `Result EffectSystem::StartScheduleEffect(const char* baseDatRelPath, const char* schedule4, bool targetIsPc);`
  - `void EffectSystem::StopScheduleEffect(bool targetIsPc);`
  - （Task 1 の `AppendScheduleEffectList` を利用）
  - `Effect::targetScheduleOwnFile`（bool、既定 false）。true のとき op 0x3C は `e->file` から type-7 を探し（見つからなければ共有 DAT）、`CreateSubSchedule` の fileContext は `e->fileContext` を使う。
  - 内部スロット: `Impl` に PC/NPC 各 1 件の schedule-effect インスタンス（EffectPtr + FFXIFile + effectFile 安定保持）。Effect タブの `instances`・`GetActiveEffects`・`RemoveAllEffects` とは無関係。

**動作仕様:**
- `StartScheduleEffect`:
  1. 未初期化なら `Result{false, "EffectSystem is not initialized"}`。
  2. `FindScheduleEffect(baseDat, schedule4)` が -1 なら `Result{false, "Schedule effect not found: <baseDat> <schedule>"}`。`effectPlayable==false` なら `Result{false, "Schedule effect has no visible effect: <schedule>"}`。
  3. 同じ `targetIsPc` スロットの既存再生を停止（Effect破棄＋音声停止）してから新インスタンスをロード。
  4. `FFXIFile::LoadDirect(baseDat)` → `FindMainChunk(e, &file, scheduleId)`（schedule 4 文字の 4CC）。失敗なら `Result{false, "Failed to load schedule effect: <baseDat> <schedule>"}`。
  5. その base DAT の type-0x20 チャンクを `RegisterTextureChunk` で登録（`LoadInstance` と同じ走査）。
  6. `targetScheduleOwnFile = true` を設定し、`targetIsPc` に従って PC/NPC のどちらかのスロットに保持。成功時 `Result{true,{}}`。
- `StopScheduleEffect(targetIsPc)`: 該当スロットを破棄（音声停止含む）。未初期化・再生なしでも安全（no-op）。
- `Update(dt)` は Effect タブのインスタンスに加えて PC/NPC スロットも固定ステップ更新（同じ `StepScheduler` または同等）。`Render()` は PC スロットを `pcTarget`、NPC スロットを `npcTarget` の行列で描画（メインのターゲット行列とは別に `SetEffectPcTargetMatrix` / `SetEffectTargetMatrix` を適用し、描画後は元に戻す）。
- `Shutdown()` は両スロットを停止。`RemoveAllEffects()` / `SetTargetScheduleDat()` はスロットを停止しない。
- テクスチャキャッシュ／`ChanPtrTable` のクリアは `instances.empty() && 両スロット空` のときのみ（`CleanupIfEmpty` を拡張）。

**エンジン変更（0x3C）:**
- `ResolveSubChunk` の `op == 0x3C` 先頭で `if (e->targetScheduleOwnFile)`: `FindChunkFallback(e->file, id, 7, &used)` で解決し、あれば `outUsedFile = used` を返す。無ければ既存の `g_targetScheduleFile` → `g_sharedFile` 経路。
- `UpdateEffectWithDt` の 0x3C で、`targetScheduleOwnFile` なら `ctx = e->fileContext`（NULL でも GetTargetScheduleContext にフォールバックしない）、通常は従来どおり `GetTargetScheduleContext()`。
- `CreateSubSchedule` は `world->targetScheduleOwnFile` を子へ継承する（`0x3C` 以外の `0x03`/`0x3B` 子も含む）。

- [ ] **Step 1: 失敗するテストを追加する**

`tests/effect/engine_tests.cpp`:

```cpp
// 1) test_model_schedule_0x3c_resolves_own_file
// 合成 base DAT に type-7 'shwh' (空) と type-7 'own3' (中に 0x02 group 等は不要)、
// g_targetScheduleFile に別の type-7 'shwh'。Effect e: file=&baseFile,
// targetScheduleEnabled=true, targetScheduleOwnFile=true, timeline=0x3C->shwh。
// 期待: sub->mainChunk は base DAT 側の 'shwh'、sub->file == &baseFile。
// 次に targetScheduleOwnFile=false では g_targetScheduleFile 側が選ばれること。
//
// 2) test_model_schedule_own_0x3c_falls_back_to_shared
// base DAT に 'shwh' が無く共有 DAT に 'shwh' があるとき、共有側が使われること。
```

- [ ] **Step 2: テスト実行（FAIL 確認）**

Run: `cmd /c "D:\projects\ModelTest\tests\effect\build_tests.bat"`
Expected: FAIL（`targetScheduleOwnFile` 未定義）。

- [ ] **Step 3: エンジン変更と API 実装**

上記仕様に従い `palladium.h` / `effect_runtime.cpp` / `effect_data.cpp` を変更し、`EwhMEffectApi.cpp` にスロット管理・`StartScheduleEffect` / `StopScheduleEffect`・`Update`/`Render`/`Shutdown`/`CleanupIfEmpty` の拡張を実装する。`Effect.h` に宣言を追加。

- [ ] **Step 4: テスト実行（PASS 確認）**

Run: `cmd /c "D:\projects\ModelTest\tests\effect\build_tests.bat"`
Expected: ALL TESTS PASSED（x64/Win32）。

- [ ] **Step 5: ビルド確認**

MSBuild `ModelTest.sln` Release x64 で 0 エラー。

---

### Task 3: 生成ツールと事前生成カタログ

**Files:**
- Create: `tools/EffectScheduleGen/EffectScheduleGen.cpp`, `tools/EffectScheduleGen/build_gen.bat`, `tools/EffectScheduleGen/run_gen.bat`
- Create: `List/Effect/ScheduleEffects/pc_schedules.txt`, `List/Effect/ScheduleEffects/npc_schedules.txt`
- Modify: `tests/effect/EffectSupport.h/.cpp`（必要なら今後の共有ヘルパー）

**Interfaces:**
- 生成ツール実行: `run_gen.bat [ffxiDir] [repoRoot]`（省略時は既定パス `C:\Program Files (x86)\PlayOnline\SquareEnix\FINAL FANTASY XI` と script から 2 階層上）。
- ツールは EwhM_Core の公開 API（`ModelAsset::LoadPC/LoadNPC`、`GetBaseDatPath`、`GetScheduleNames(MotionSet::Default)`）と、EwhM_Effect の内部パーサ（`engine` ソースを直接コンパイル）を使う。
- 出力: `List/Effect/ScheduleEffects/pc_schedules.txt`（8 種族、同一 baseDat は 1 回のみ）、`npc_schedules.txt`（`List/NPC_ROM1.lst`〜`List/NPC_ROM9.lst`、先頭コメント以外の行、DNO 先頭 ROM 種別を付与して `ParseDno`、baseDat 重複は表示名を `,` 連結して 1 行にまとめる）。

**生成アルゴリズム:**
- PC 種族表（`type` 0..7 と race DNO）:
  0=1-27-82, 1=1-32-58, 2=1-37-31, 3=1-42-4, 4=1-46-93, 5=1-46-93, 6=1-51-89, 7=1-56-59。
- モデルごとに `GetScheduleNames(MotionSet::Default)` の各 schedule（4 文字）を走査:
  1. base DAT を `FFXIFile::LoadDirect` し、type-7 `schedule` を base DAT → 共有 `ROM\0\0.DAT` の順で解決。
  2. チャンク未発見: `effectPlayable=0`, 他は 0/空 の行を出力（runtime の対象名一覧として残す）。
  3. 発見: 一時 `Effect` に `SetupMainChunk` し、`UpdateEffectFrame` を最大 600 フレーム（10 秒）回して `effectPlayable` = 途中で `groups` / `subEffects` / `sounds` のいずれかが 1 件以上生成されたか。`frames` = 最初に `done` になるかグループが空になったフレーム（上限 600）、`durationMs = frames * 1000 / 60`。`textureCount` = base DAT 内の type-0x20 チャンク総数。`subChunks` = 解決した `0x03`/`0x3B`/`0x3C` の参照名と解決先 DAT を出現順に重複除去して `NAME@REL_DAT` カンマ連結。
  4. 実行時ログ（未解決サブチャンク等）は標準エラーへ。
- ソート順: `baseDat` 昇順 → `schedule` 昇順。displayName は PC は種族名 + 半角スペース + schedule、NPC は LST の名前（複数は `, ` 連結）+ 半角スペース + schedule。
- 出力は UTF-8（BOM なし）、改行 LF、先頭に `# generated by EffectScheduleGen` コメント行。

- [ ] **Step 1: ツール実装とビルドバッチ作成**

`build_gen.bat`: VS 環境をロードして x64 Release `EwhM_Core.lib` を前提に、`EffectScheduleGen.cpp` + `src/effect/*.cpp`（build_tests と同リスト）を `cl /EHsc /MD /O2 /utf-8` でコンパイルし、Core の import lib と `d3d11.lib dxgi.lib d3dcompiler.lib xaudio2.lib ole32.lib winmm.lib user32.lib gdi32.lib advapi32.lib` をリンクして `tools/EffectScheduleGen/bin/EffectScheduleGen.exe` を作る。事前に Release x64 の `EwhM_Core` をビルドすること。

- [ ] **Step 2: 生成を実行する**

Run: `cmd /c "D:\projects\ModelTest\tools\EffectScheduleGen\run_gen.bat"`
Expected: exit 0、`pc_schedules.txt` と `npc_schedules.txt` が生成。標準エラーに致命的エラーなし（個別未解決は警告）。

- [ ] **Step 3: 生成結果のゴールデン確認**

Run: スクリプト/PowerShell で grep:
- `pc_schedules.txt` に `ROM\27\82.DAT	shwh	1	` で始まる行が 1 件のみ存在。
- その行の subChunks に `sswh@` と `wash@` を両方含む。
- `ROM\32\58.DAT`（ヒューム♀）にも `shwh` 行がある（`effectPlayable` は実測値で可、0 でないなら 1）。
- `ROM\46\93.DAT`（タルタル共通）は 1 回だけ出力され、displayName に タルタル♂ と タルタル♀ を含む。
- NPC ファイルに `ROM\31\6.DAT`（NPC ROM1 例）の行がある。
- 全行が 8 列タブ区切りである（列数チェック）。

- [ ] **Step 4: カタログをパーサで読めることを確認する**

`effect_support_tests` の `ParseScheduleEffectListText` を使うか、`EffectScheduleGen.exe --verify "<file>"` を実装して両カタログの全行が `entries.size() == 有効行数` で読めることを確認する（0 件・パース不能行なし）。

Expected: verify exit 0、読み込み件数一致。

---

### Task 4: ModelTest PC／NPC タブ Schedule 再生への統合

**Files:**
- Modify: `src/app/WinMain.cpp`
- Create/Modify: 必要なら `List/Effect/ScheduleEffects/` の読み込みパス（`execDir` 基準で `List\Effect\ScheduleEffects\pc_schedules.txt`, `npc_schedules.txt`）
- Test: 既存の GUI 自動検証（Task 6）、`tests/effect` の回帰

**Interfaces:**
- `AppState` の Effect 初期化時（`LoadEffectList` と同じ場所）に `AppendScheduleEffectList` を 2 回呼び、`List\Effect\ScheduleEffects\pc_schedules.txt` → `npc_schedules.txt` の順に 1 つの一覧へ読み込む（各ファイル失敗は無視して続行。0 件でもエフェクト無しでモーションのみ動作）。
- `AppState` に `bool pcScheduleEffectActive` / `bool npcScheduleEffectActive` は持たず、`start/stop` 呼び出しで管理（既存スロット状態はエンジン側）。
- ヘルパー:
  - `static void PlayPcScheduleEffect(AppState& app, const std::string& scheduleName)`:
    `app.effects && app.pcAsset` なら `baseDat = app.pcAsset->GetBaseDatPath()` を `StartScheduleEffect(baseDat, name, true)` へ。失敗は無視（モーションのみ継続。既存のステータス表示を壊さない）。
  - `static void StopPcScheduleEffect(AppState& app)`: `StopScheduleEffect(true)`。
  - NPC 版も同様に `targetIsPc=false` / `app.npcAsset->GetBaseDatPath()`。

**呼び出し箇所（PC タブ）:**
- `PlayPcItem` / `IDC_BTN_SCHED_PLAY_PC` / `IDC_RADIO_SCHEDULE_PC`: `PlayPcMotion(..., true)` 成功後に `PlayPcScheduleEffect(app, name)`。
- `IDC_COMBO_SCHED_PC` の `CBN_SELCHANGE`: `PlayPcMotion(..., true)` 成功後に `PlayPcScheduleEffect`。
- `IDC_BTN_MOTION_PLAY_PC` / `IDC_RADIO_MOTION_PC` / `IDC_COMBO8`（モーション選択）成功時: `StopPcScheduleEffect`。
- `IDC_BTN_STOP_PC`: `StopPcScheduleEffect`（既存の一時停止処理の後または前）。
- `IDC_BTN_RESET_PC`: PC が Schedule ラジオ選択中でコンボ選択名があれば `PlayPcScheduleEffect` を再実行（先頭から再生し直す）。
- `ReloadPcAsset`: 成功後に `StopPcScheduleEffect` してから既存の `PlayPcMotion` 再実行経路で新しい baseDat の `PlayPcScheduleEffect` を呼ぶ。
- 初期化（WM_INITDIALOG の初回 `PlayPcMotion` 相当があれば）も同様。

**呼び出し箇所（NPC タブ）:** 上記 PC と同じ対応を `PlayNpcItem` / `IDC_BTN_SCHED_PLAY_NPC` / `IDC_RADIO_SCHEDULE_NPC` / `IDC_COMBO_SCHED_NPC` / `IDC_BTN_MOTION_PLAY_NPC` / `IDC_RADIO_MOTION_NPC` / `IDC_COMBO9` / `IDC_BTN_STOP_NPC` / `IDC_BTN_RESET_NPC` / `ReloadNpcAsset` に対して行う（targetIsPc=false）。

**Effect タブとの関係:**
- `RemoveAllEffects` / `SetTargetScheduleDat` / カテゴリ変更では PC/NPC スロットを停止しない（エンジン仕様どおり）。
- 画面終了時の `Shutdown` で両スロット停止済み。

- [ ] **Step 1: 実装**

`WinMain.cpp` の上記箇所を変更。`EffectSystem` の読み込みは `app.effects->Initialize` 後、`LoadEffectList("effect_renew.txt")` の近傍で `AppendScheduleEffectList` を 2 回呼ぶ。ファイル不在は `Result` 失敗だが無視して続行。

- [ ] **Step 2: ビルド**

MSBuild Release x64 `ModelTest.sln` 0 エラー。

- [ ] **Step 3: 単体テスト回帰**

Run: `cmd /c "D:\projects\ModelTest\tests\effect\build_tests.bat"`
Expected: ALL TESTS PASSED（x64/Win32）。

- [ ] **Step 4: 実機確認（簡易）**

x64 Release `ModelTest.exe` を起動し、PC タブで Schedule `shwh` を Play → モーション＋エフェクト（水柱・リング）が出る。Stop で止まる。Motion に切替でエフェクトが消える。NPC タブで Schedule を Play → モーション＋エフェクト（出るスケジュールで確認）が出る。詳細な自動検証は Task 6。

---

### Task 5: ドキュメント更新

**Files:**
- Modify: `docs/api/EwhM_Effect.md`, `docs/ewhm-library-usage.md`, `ReadMe.md`
- Optionally: `docs/superpowers/specs/2026-12-28-pc-schedule-effect-pregen-design.md`（実装で確定した API 名を反映）

**内容:**
- `EffectSystem` 新 API: `LoadScheduleEffectList` / `AppendScheduleEffectList` / `GetScheduleEffectCount` / `GetScheduleEffect` / `FindScheduleEffect` / `StartScheduleEffect` / `StopScheduleEffect`、ScheduleEffectEntryInfo、カタログ TSV 形式、Effect タブとの独立性、`targetIsPc` スロット、`0x3C` の own-file 解決（`targetScheduleOwnFile`）。
- `docs/ewhm-library-usage.md`: モデル Schedule エフェクトの使い方とカタログ生成手順（`tools/EffectScheduleGen/run_gen.bat`、対象モデル・対象 Schedule）。
- `ReadMe.md`: PC／NPC タブ Schedule 再生でエフェクトが再生されること、カタログ再生成手順、対象範囲（PC 8 種族 + NPC、「なし」除外）。
- 生成ツールの前提（Release x64 Core ビルド、ffxiDir、生成物のコミット対象）を明記。

- [ ] **Step 1: ドキュメント編集**
- [ ] **Step 2: grep 確認**（新 API 名がドキュメントにあり、旧説明の矛盾がないこと）
- [ ] **Step 3: 報告**

---

### Task 6: 総合検証

**Files:** 変更なし（検証のみ。不具合があれば該当タスクへ戻る）

- [ ] **Step 1: 4 構成ビルド**

```powershell
$msb = "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe"
foreach ($cfg in @("Debug","Release")) { foreach ($plat in @("Win32","x64")) {
  & $msb ModelTest.sln /p:Configuration=$cfg /p:Platform=$plat /m /v:minimal
  if ($LASTEXITCODE -ne 0) { throw "build failed: $cfg $plat" }
}}
```
Expected: 全 4 構成 0 エラー。

- [ ] **Step 2: 単体テスト**

Run: `cmd /c "D:\projects\ModelTest\tests\effect\build_tests.bat"`
Expected: x64/Win32 とも ALL PASS。

- [ ] **Step 3: 生成カタログ再現性**

Run: `cmd /c "D:\projects\ModelTest\tools\EffectScheduleGen\run_gen.bat"` → 既存カタログと差分なし（再実行で同じ内容）。ゴールデン確認（Task 3 Step 3 再実施）。

- [ ] **Step 4: x64 Release 実機確認（対象プロセスへのメッセージ操作のみ）**

1. PC タブ Schedule `shwh`: モーション＋エフェクトが `ROM\27\82.DAT` の PC 位置に出る（AltanaView PC タブ `shwh` と比較）。
2. PC タブで別 Schedule に切替 → 旧エフェクトが消え、新 Schedule のモーション＋エフェクトになる。Stop で両方止まる。Reset で再開。Motion 選択でエフェクトが消える。
3. PC レース変更（ヒューム♂→ヒューム♀等）→ 旧エフェクト停止、新ベース DAT の `shwh` で再生。同時表示 ON/OFF で追従先が変わらない。
4. NPC タブ Schedule 再生: モーション＋エフェクトが NPC 位置に出る。NPC 本体変更・Stop・Reset・Motion 切替で停止/再開。
5. Effect タブでケアル等を再生したまま PC/NPC タブ Schedule を再生 → 両方描画され、Effect タブ一覧・選択・停止操作に影響しない。`0x3C` の解決が混ざらないこと（モデル Schedule の 0x3C は自モデル DAT、Effect タブは PC ベース DAT）。
6. カタログ未ロード／削除状態で起動 → 従来どおりモーションのみでクラッシュなし。
7. 複数エフェクト＋音声再生中に終了 → クリーン終了。再起動で再 Initialize 成功。

- [ ] **Step 5: 最終差分確認**

Run: `git status --short && git diff --stat`
Expected: 意図したファイルのみ、ビルド生成物なし、コミットなし。
