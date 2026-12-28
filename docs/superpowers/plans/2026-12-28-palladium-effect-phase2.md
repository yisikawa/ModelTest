# Palladium統合 第2段階 実装計画（モデル追従・複数同時再生・ターゲットスケジュール）

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `targetScheduleEnabled` 常時 true で PC ベース DAT のターゲットスケジュール（`shwh` 等）を再生し、エフェクトを対象モデル（アビリティー/アイテムは PC、それ以外は NPC）の Transform / 選択ボーンに追従させ、最大 8 件のエフェクトを同時再生できるようにする。

**Architecture:** エンジン（`src/effect/`）に (1) ターゲットスケジュール DAT の解決と done 後の更新継続、(2) 描画ルート行列の適用を追加する。`EwhM_Effect` は単一 `g_pEffect` 管理からハンドルベースの複数インスタンス管理へ移行し、`SetTargetTransforms(pc, npc)` / `SetTargetScheduleDat` を追加する。`EwhM_Core` はベース DAT パスとボーン行列取得の追加 API のみ足し、ModelTest が PC/NPC の Transform／ボーン行列と PC ベース DAT を毎フレーム／ロード時に渡す。

**Tech Stack:** C++17, MSVC v143, DirectX 11, XAudio2, MSBuild (Win32/x64, Debug/Release)

**Spec:** `docs/superpowers/specs/2026-12-28-palladium-effect-phase2-design.md`

## Global Constraints

- Build: Debug/Release × Win32/x64、MSVC v143、C++17、MultiByte、`/MD`（Debug `/MDd`）、`/utf-8 /FS /wd4251`。
- Windows SDK 10.0 のみ。`EwhM_Effect` の依存は `d3d11.lib; d3dcompiler.lib;xaudio2.lib;ole32.lib;winmm.lib`。
- `EffectSystem` はプロセス内 1 インスタンス、メインスレッドのみ。device/context は呼び出し側所有で `Shutdown` まで有効。
- エフェクト DAT・ターゲットスケジュール DAT は `EngineConfig::ffxiDir` 基準の相対パス。共有 `ROM\0\0.DAT` は `Initialize` で読み込む。
- `targetScheduleEnabled` は常に true（UI トグルなし）。① ターゲットスケジュール実行元 = PC 固定、② エフェクト実行ターゲット = カテゴリ「アビリティー」「アイテム」は PC、それ以外は NPC。同時表示の有無で分岐しない。
- 同時再生は最大 8 件（`EffectSystem::kMaxActiveEffects = 8`）。
- EwhM_Core/Scenario/Export の既存 API の挙動は変更しない（追加 API のみ）。`ewhm.h` は `Effect.h` を include しない。ScenarioSample は EwhM_Effect を参照しない。
- 1 回再生終了後は凍結（自動ループなし）、Reset で先頭から再開、の従来方針を維持。
- CLAUDE.md: ユーザーから明示的に指示されるまで `git commit` / `git push` を実行しない（タスク完了は作業ツリーの差分で確認する）。
- `cmd /c "D:\projects\ModelTest\tests\effect\build_tests.bat"` が x64/Win32 とも ALL PASS（既存 engine 69 件 + support 9 件）。

## Review Focus

- op `0x3C` のレコード長 < 0x0C、ターゲット DAT 未設定、id 未発見のとき、クラッシュせずタイムラインを終了しないこと。ターゲット DAT から生成したサブスケジュールが親 `done` 後も複数フレーム進むこと。
- 複数選択の同期: プログラム更新中（`effectUpdating`）、`AddEffect` 失敗、9 件以上の選択で、選択行と再生中インスタンスが不一致にならないこと。
- PC/NPC 未ロード、Bone 番号範囲外、再読込中の Bone 変更で、単位行列／Root にフォールバックしコンボが壊れないこと。アビリティー/アイテムのエフェクトが PC に、それ以外が NPC に追従すること。
- PC レース／ロードアウト変更でターゲット DAT を差し替えたとき、旧データを参照せず新しい `shwh` が解決され、テクスチャキャッシュ／`ChanPtrTable` のクリアが再生中 0 件時のみ行われること。
- 複数エフェクト＋音声再生中の `RemoveAllEffects` / `Shutdown` / 再 `Initialize` がクラッシュせず、旧音声が止まり、再初期化できること。

---

### Task 1: エンジン — ターゲットスケジュール解決（0x3C）と done 後の更新継続

**Files:**
- Modify: `src/effect/palladium.h`, `src/effect/ffxi_file.cpp`, `src/effect/effect_runtime.cpp`, `src/effect/effect_data.cpp`, `src/effect/effect_renderer.cpp`
- Test: `tests/effect/engine_tests.cpp`

**Interfaces:**
- Produces:
  - `extern FFXIFile g_targetScheduleFile; extern bool g_targetScheduleReady;`
  - `void ClearTargetScheduleFile();`
  - `BOOL BuildTargetScheduleContext();` — `g_targetScheduleFile` の type-7 チャンク一覧から `FileContext` を構築
  - `FileContext* GetTargetScheduleContext();`
  - `BOOL LoadTargetScheduleFile(const char* relDatPath);` — `LoadDirect(relDatPath)` → context 構築 → type-0x20 チャンクを `RegisterTextureChunk` で登録
  - `CreateSubSchedule` はファイル／コンテキスト上書き引数（既定 NULL）を追加

- [ ] **Step 1: 失敗するテストを追加する**

`tests/effect/engine_tests.cpp` に以下のテスト関数と `RunTest` 登録を追加する。既存ヘルパー `MakeDatWithChunks` / `InitEmptyTimelineChunk` / `InitSimpleGroupChunk` を使い、テスト終了時に `g_targetScheduleFile` / `g_targetScheduleReady` / `g_sharedFile` / `g_sharedReady` を元に戻す。

```cpp
// 1) test_target_schedule_0x3c_from_target_file
// ターゲット DAT に type-7 'shwh' (空タイムライン)、共有 DAT に別スケジュールのみ。
// Effect timeline = 0x3C len=4 delta=0 data='shwh'。e.targetScheduleEnabled=true。
// 期待: UpdateEffectFrame 後 subEffects.size()==1, done==true,
//       sub->mainChunk == ターゲット DAT の 'shwh' チャンク,
//       sub->file == &g_targetScheduleFile, sub->parentTimeline == &e。
//
// 2) test_target_schedule_0x3c_shared_fallback
// ターゲット DAT に id なし、共有 DAT に 'shwh'。期待: 共有側チャンクで sub 生成、
// sub->file == &g_sharedFile。
//
// 3) test_target_schedule_missing_is_noop
// ターゲット DAT・共有 DAT のどちらにも無い。期待: subEffects.size()==0, done==false。
// レコード長 < 0x0C (len=2) でもクラッシュしない。
//
// 4) test_done_timeline_continues_updating
// 0x02 で grp1 生成 → 0x3B sub1（中に 0x02 grpA）で done。
// 初回 UpdateEffectFrame 後にもう 2 回 UpdateEffectFrame し、
// e.groups[0]->frameAccum と sub1->groups[0]->frameAccum がそれぞれ +2/60 進むこと
// （現行は done で早期 return し進まない）。
//
// 5) test_setup_main_chunk_enables_target_schedule
// 合成 main type-7 チャンクを SetupMainChunk した Effect で
// targetScheduleEnabled == true であること。
```

- [ ] **Step 2: 失敗を確認する**

Run: `cmd /c "D:\projects\ModelTest\tests\effect\build_tests.bat"`
Expected: 追加テストが FAIL（`g_targetScheduleFile` 等未定義でビルド失敗、または挙動不一致）。

- [ ] **Step 3: 実装する**

- `palladium.h`: 上記グローバル／関数宣言を追加。
- `ffxi_file.cpp`: `g_targetScheduleFile` / `g_targetScheduleReady` 定義、`ClearTargetScheduleFile`、`BuildTargetScheduleContext`（type-7 チャンク配列を static に所有し `ChunkList`/`FileContext` を構築）、`GetTargetScheduleContext`、`LoadTargetScheduleFile` を実装。
- `effect_data.cpp`:
  - `SetupMainChunk`: `e->targetScheduleEnabled = true;`
  - `CreateSubSchedule` に `FFXIFile* fileOverride = NULL, FileContext* fileContextOverride = NULL` を追加し、`sub->file` / `sub->fileContext` を上書き可にする。
- `effect_runtime.cpp`:
  - `ResolveSubChunk` の `0x3C`: `g_targetScheduleReady && g_targetScheduleFile.FindChunk(id, 7)` → 見つかれば `&g_targetScheduleFile`、なければ `g_sharedReady && g_sharedFile.FindChunk(id, 7)` → `&g_sharedFile`。どちらも無ければ NULL。既存の `e->fileContext` 検索は 0x3C では使わない。
  - `0x3C` の分岐: 見つかった `usedFile` と `GetTargetScheduleContext()`（無ければ `e->fileContext`）を `CreateSubSchedule` に渡す。
  - `UpdateEffectWithDt`: `if (e->done)` の早期 return を廃止し、`done` のときはタイムライン while を実行せず、既存グループの `GroupUpdate(1/60)` → 既存 `subEffects` の `UpdateEffectFrame` → サウンドの `curTime` 更新、を行う（`frame++` も行う）。`done` でない場合の既存処理・テスト期待値（新規生成グループは catch-up のみ、等）は変えない。
- `effect_renderer.cpp`: `ResolveElementTexture` のフォールバック順を `sourceFile` → `g_targetScheduleReady` なら `&g_targetScheduleFile` → 既存 `g_effectFile`（Task 3 で除去）→ `g_sharedFile` にする。

- [ ] **Step 4: テスト通過を確認する**

Run: `cmd /c "D:\projects\ModelTest\tests\effect\build_tests.bat"`
Expected: x64 / Win32 とも ALL PASS（既存 69 件 + 追加 5 件 + support 9 件）。既存 `test_target_schedule_0x3c` は共有 DAT を `g_sharedFile`/`g_sharedReady` に設定する形へ更新する。

---

### Task 2: 描画ルート行列の適用と EwhM_Core 追加 API

**Files:**
- Modify: `include/ewhm/ewhm.h`, `src/core/EwhMCoreApi.cpp`, `src/effect/palladium.h`, `src/effect/effect_runtime.cpp`
- Test: `tests/effect/engine_tests.cpp`

**Interfaces:**
- Produces:
  - `void SetEffectTargetMatrix(const D3DXMATRIX* matrix);`（NULL で単位行列）
  - `const D3DXMATRIX& GetEffectTargetMatrix();`
  - `void ComposeEffectParticleMatrix(const D3DMATRIX& particle, const D3DXMATRIX& target, D3DMATRIX* out);`（`particle * target` の行ベクトル合成）
  - `std::string ModelAsset::GetBaseDatPath() const;`（`ffxiDir` 相対。PC はレースベース DAT、NPC は本体 DAT）
  - `bool ModelInstance::GetBoneWorldMatrix(int boneIndex, D3DXMATRIX* out) const;`（ボーン行列 × `GetWorldMatrix()`、範囲外 false）

- [ ] **Step 1: 失敗するテストを追加する**

```cpp
// 1) test_target_matrix_composition
// particle = translate(1,0,0), target = translate(0,0,2)
// ComposeEffectParticleMatrix -> out._41==1, _42==0, _43==2
// SetEffectTargetMatrix(&target) -> GetEffectTargetMatrix()._41==0, _43==2
// SetEffectTargetMatrix(NULL) -> identity (GetEffectTargetMatrix() の _41.._43==0, _11/_22/_33==1)
//
// 2) test_render_list_target_matrix_depth
// カメラ前方 (0,0,-1) 相当の既存 TestRenderListSort の構成を流用し、
// ターゲット行列に Z+10 の平行移動を与えたとき、P_DW_DEPTH が平行移動後の位置で
// 計算され並び順が変わることを確認。終了後に SetEffectTargetMatrix(NULL)。
```

- [ ] **Step 2: 失敗を確認する**

Run: `cmd /c "D:\projects\ModelTest\tests\effect\build_tests.bat"`
Expected: FAIL（未宣言／未実装）。

- [ ] **Step 3: 実装する**

- `effect_runtime.cpp`: `SetEffectTargetMatrix` / `GetEffectTargetMatrix`（静的 `D3DXMATRIX`、初期値単位行列）、`ComposeEffectParticleMatrix` を実装。
  - `BuildRenderList`: 各パーティクルの深度計算を `ComposeEffectParticleMatrix(particleMatrix, GetEffectTargetMatrix(), &merged)` の `_41.._43` で行う（パーティクル本体の行列は書き換えない）。
  - `DrawGroupParticles`: `DrawWithParams` に渡す `world` を合成後の行列にする。
- `palladium.h`: 上記3関数を宣言。
- `include/ewhm/ewhm.h` / `src/core/EwhMCoreApi.cpp`:
  - `ModelAsset::GetBaseDatPath()`: `LoadPC` で `GetFileNameFromDno(buf, sizeof(buf), (DWORD)loadout.race, cfg)` を解決し、`cfg.ffxiDir` 前置部分を除いて相対パスを保存。`LoadNPC` では `npcDef.body` から同様に保存。空なら空文字列。
  - `ModelInstance::GetBoneWorldMatrix`: `m_impl`・モデル・`boneIndex` 範囲 (`0 <= i < model->m_nBone`) を検証し、`out = state.m_boneWorld[i] * GetWorldMatrix()` を書き込んで true。範囲外・`out==nullptr` は false。
  - 既存 API のシグネチャ・挙動は変えない。

- [ ] **Step 4: 確認する**

Run: `cmd /c "D:\projects\ModelTest\tests\effect\build_tests.bat"`
Expected: ALL PASS（既存 + 追加 2 件）。
Run: `& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" src\core\EwhM_Core.vcxproj /p:Configuration=Release /p:Platform=x64 /m /v:minimal`
Expected: 0 エラー。

---

### Task 3: EwhM_Effect を複数インスタンス API に拡張

**Files:**
- Modify: `include/ewhm/Effect.h`, `src/effect/EwhMEffectApi.cpp`, `src/effect/effect_renderer.cpp`
- 影響確認: `src/app/WinMain.cpp`（旧 API の互換ラッパーでこのタスク時点ではビルド可能のまま）

**Interfaces:**
- Consumes: Task 1 の `LoadTargetScheduleFile` / `ClearTargetScheduleFile` / `GetTargetScheduleContext`、Task 2 の `SetEffectTargetMatrix`
- Produces（最終 API）:
  - `using EffectHandle = int;`（>0）
  - `struct ActiveEffectInfo { EffectHandle handle = 0; int effectIndex = -1; std::string name; std::string schedule; bool targetIsPc = false; };`
  - `static constexpr int EffectSystem::kMaxActiveEffects = 8;`
  - `Result AddEffect(int effectIndex, EffectHandle* outHandle, std::string_view schedule = {});`
  - `Result RestartEffect(EffectHandle handle);`
  - `Result RestartAllEffects();`
  - `Result SetEffectSchedule(EffectHandle handle, std::string_view schedule);`
  - `void RemoveEffect(EffectHandle handle);`
  - `void RemoveAllEffects();`
  - `std::vector<ActiveEffectInfo> GetActiveEffects() const;`
  - `std::vector<std::string> GetSchedules(EffectHandle handle) const;`
  - `std::string GetSelectedSchedule(EffectHandle handle) const;`
  - `void SetTargetTransforms(const D3DXMATRIX& pcWorld, const D3DXMATRIX& npcWorld);`
  - `Result SetTargetScheduleDat(const char* relDatPath);`
- 既存の単一 API（`LoadEffect/Restart/SetSchedule/UnloadEffect/GetLoadedEffectIndex/GetLoadedEffectName/IsLoaded/GetSchedules()/GetSelectedSchedule()`）は **Task 5 まで一時的な互換ラッパー**として残す（先頭アクティブインスタンスに対して動作。`LoadEffect` は全解除＋1件追加、`UnloadEffect` は全解除）。Task 5 で削除する。

- [ ] **Step 1: `include/ewhm/Effect.h` を更新する**

上記の新しい型・メソッドを追加する（`<cstdint>` 不要、`EffectHandle` は `int`）。コメントに最大 8 件、ターゲット行列、ターゲットスケジュール DAT の説明を書く。`kMaxActiveEffects` は `static constexpr int`。

- [ ] **Step 2: `EwhMEffectApi.cpp` を複数インスタンス化する**

- `Impl`: `EngineConfig config; bool initialized=false; bool ownsComInit=false; int nextHandle=1; std::vector<std::unique_ptr<Instance>> instances; std::string targetSchedulePath; D3DXMATRIX pcTarget(identity), npcTarget(identity);`
- `Instance`: `EffectHandle handle; int effectIndex=-1; std::string name; FFXIFile effectFile; EffectPtr effect; std::vector<std::string> schedules; std::string selectedSchedule; ewhm_effect_internal::StepScheduler scheduler; bool targetIsPc=false;`
- `LoadInstance` 内で `inst.targetIsPc = IsPcTargetCategory(g_categories[g_effectNames[effectIndex].category].name);`（category < 0 は false）。`IsPcTargetCategory` は ANSI 名を `MultiByteToWideChar(CP_ACP)` で UTF-16 化して `L"アビリティー"` / `L"アイテム"` と比較する static ヘルパー。
- 共通ロード関数（`LoadInstance(Instance& inst, int effectIndex, std::string_view requestedSchedule)`）:
  1. `g_effectNames` index 範囲検証。
  2. `inst.effectFile.LoadDirect(entry.path)`。
  3. `EnumerateSchedules(&inst.effectFile)` → 直後に `g_scheduleCount` / `g_schedules` を `inst.schedules` にコピー。`requestedSchedule` が空なら `g_selectedSchedule[0]='\0'; ChooseDefaultSchedule();`、非空なら 4 文字一致を `inst.schedules` で検証（不一致は失敗）し `inst.selectedSchedule` に設定。
  4. type 0x20 チャンクを走査し `RegisterTextureChunk(view.data + 0x10, view.size - 0x10)`。`TextureCache::Register` に同一 id16 の重複スキップを追加（`if (Find(payload + 1)) return true;`）。
  5. `Effect* e = new Effect(); scheduleId = selectedSchedule の4文字 or 'main'; FindMainChunk(e, &inst.effectFile, scheduleId)`。失敗なら `delete` して失敗 Result。
  6. 成功時 `inst.effect.reset(e); inst.effectIndex; inst.name = entry.name; inst.scheduler = StepScheduler();`。
- `AddEffect`: 初期化済み・`effectIndex` 範囲・`instances.size() < kMaxActiveEffects` を検証。失敗時は `Result{false, message}`（未初期化は `"EffectSystem is not initialized"` 等）。`std::unique_ptr<Instance>` を新規作成（ポインタ安定のため vector は `unique_ptr` 保持）、`LoadInstance` 成功なら `handle = nextHandle++` を設定し push、`outHandle != nullptr` なら書き込む。失敗時は何も push しない。
- `RemoveEffect(handle)`: 該当インスタンスを削除。`instances.empty()` になったら `g_textureCache.Clear();` と `#if defined(_WIN64) ChanPtrTable::Get().Clear(); #endif`。
- `RemoveAllEffects()`: `instances.clear(); g_textureCache.Clear();` + x64 `ChanPtrTable::Get().Clear(); g_debugLog[0]='\0';`。
- `RestartEffect(handle)` / `SetEffectSchedule(handle, schedule)`: 該当インスタンスの `effectIndex` を保存し、新しい `Instance` を `LoadInstance` で構築（schedule は指定または現在選択）。成功なら既存 instance と差し替え・ハンドル維持。失敗ならそのインスタンスを削除し（全滅ならクリア処理）失敗 Result。
- `RestartAllEffects()`: 全インスタンスのハンドルをコピーし順に再構築。失敗インスタンスは削除し最初のエラーを返す。全て成功なら ok。
- `GetActiveEffects()`: instances 順に `ActiveEffectInfo{handle, effectIndex, name, selectedSchedule, targetIsPc}`。
- カテゴリ判定（`targetIsPc`）: `g_effectNames[effectIndex].category` から `g_categories[cat].name`（ANSI/CP932）を取り、`MultiByteToWideChar(CP_ACP, 0, name, -1, wbuf, ...)` の結果が `L"アビリティー"` または `L"アイテム"` なら true。それ以外（category < 0 を含む）は false。`LoadInstance` で設定し `ActiveEffectInfo` に反映する。
- `GetSchedules(handle)` / `GetSelectedSchedule(handle)`: 範囲外・無効ハンドルは空。
- `SetTargetTransforms(pcWorld, npcWorld)`: `pcTarget` / `npcTarget` に保存（既定は両方単位行列）。`Initialize` で両方単位行列に戻し `SetEffectTargetMatrix(NULL)` を呼ぶ。
- `SetTargetScheduleDat(relDatPath)`: null/空 → `RemoveAllEffects(); ClearTargetScheduleFile(); targetSchedulePath.clear(); return ok;`。前回と同じパスで `g_targetScheduleReady` なら ok。パスが変わる（または未ロード）場合は、0x3C で生成されたサブが旧 DAT のポインタを保持しているため、先に `RemoveAllEffects()` を呼んでから `LoadTargetScheduleFile(relDatPath)` を実行する（Task 1 レビューの必須引き継ぎ）。`LoadTargetScheduleFile` が false なら `config.onLog(LogLevel::Warning, "...")`（メッセージは失敗内容が分かる文字列）を出して `Result{false, ...}`。成功なら `targetSchedulePath = relDatPath`。
- `Update(dt)`: 全インスタンスについて `int steps = scheduler.Advance(dt); for (i<steps) UpdateEffectFrame(inst.effect.get());`。
- `Render()`: インスタンス順に `SetEffectTargetMatrix(inst.targetIsPc ? &pcTarget : &npcTarget);` → `DrawEffectFrame(inst.effect.get());`。ループ後 `SetEffectTargetMatrix(NULL)`。
- `Shutdown`: `RemoveAllEffects(); ClearTargetScheduleFile(); CleanUpDS(); ownsComInit なら CoUninitialize(); renderer Shutdown/delete; ...`（既存の COM 所有ロジック維持）。
- `effect_renderer.cpp`: `ResolveElementTexture` から `g_effectFile` フォールバックを削除し、`sourceFile` → `g_targetScheduleFile`（ready 時）→ `g_sharedFile` の順にする。
- 互換ラッパーを上記仕様で実装。

- [ ] **Step 3: ビルドと既存テストを確認する**

Run:
```powershell
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" src\effect\EwhM_Effect.vcxproj /p:Configuration=Release /p:Platform=x64 /m /v:minimal
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" src\effect\EwhM_Effect.vcxproj /p:Configuration=Release /p:Platform=Win32 /m /v:minimal
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln /p:Configuration=Release /p:Platform=x64 /m /v:minimal
```
Run: `cmd /c "D:\projects\ModelTest\tests\effect\build_tests.bat"`
Expected: すべて 0 エラー、テスト ALL PASS。

---

### Task 4: ModelTest ライフサイクル・フレームループ統合（追従行列・ターゲット DAT・ボーン状態）

**Files:**
- Modify: `src/app/WinMain.cpp`

**Interfaces:**
- Consumes: Task 2 の `ModelAsset::GetBaseDatPath` / `ModelInstance::GetBoneWorldMatrix`、Task 3 の `SetTargetTransforms` / `SetTargetScheduleDat`
- Produces: `AppState::effectBoneIndex = -1`（Task 5 の Bone コンボが更新）、PC ベース DAT の `SetTargetScheduleDat` 呼び出し、毎フレームの PC/NPC ターゲット行列

- [ ] **Step 1: AppState とターゲット DAT 設定を追加する**

- `AppState` に `int effectBoneIndex = -1;` を追加。
- EffectSystem 初期化ブロック（`LoadEffectList` 後、`SetEffectPass` の近く）で `app.effects && app.pcAsset` なら `app.effects->SetTargetScheduleDat(app.pcAsset->GetBaseDatPath().c_str());` を呼ぶ（失敗 Result は `effectStatus` に入れず、`onLog` の警告に任せる）。
- `ReloadPcAsset` 成功後に同じ `SetTargetScheduleDat` 呼び出しを行う。

- [ ] **Step 2: フレームループにターゲット行列を追加する**

`app.scene.Update(dt)` の後、`effects->SetViewProj` の前に追加:
```cpp
D3DXMATRIX pcTarget, npcTarget;
D3DXMatrixIdentity(&pcTarget);
D3DXMatrixIdentity(&npcTarget);
if (app.pcInst) {
    if (app.effectBoneIndex < 0 || !app.pcInst->GetBoneWorldMatrix(app.effectBoneIndex, &pcTarget))
        pcTarget = app.pcInst->GetWorldMatrix();
}
if (app.npcInst) {
    if (app.effectBoneIndex < 0 || !app.npcInst->GetBoneWorldMatrix(app.effectBoneIndex, &npcTarget))
        npcTarget = app.npcInst->GetWorldMatrix();
}
if (app.effects) app.effects->SetTargetTransforms(pcTarget, npcTarget);
```
（`GetBoneWorldMatrix` は instance Transform を含むワールド行列を返す。Bone 番号が対象モデルの範囲外なら Root にフォールバックする。）

- [ ] **Step 3: ビルドとスモーク確認**

Run: `MSBuild ModelTest.sln /p:Configuration=Release /p:Platform=x64 /m /v:minimal` → 0 エラー。
Run: リポジトリルートから `x64\Release\ModelTest.exe` を起動し 5 秒以上生存・FPS 表示を確認（対象プロセスのみ終了）。Task 5 前なので UI は旧単一動作のまま、`targetScheduleEnabled=true` と PC/NPC ターゲット行列が適用されていることを確認する（Cure 選択時は従来の Cure パーティクルではなく `shwh` 由来のターゲットスケジュールが再生される）。

---

### Task 5: Effect タブ UI（複数選択・Bone・上限/エラー）と旧 API 削除

**Files:**
- Modify: `src/app/resource.h`, `src/app/resource.rc`, `src/app/WinMain.cpp`, `include/ewhm/Effect.h`, `src/effect/EwhMEffectApi.cpp`

**Interfaces:**
- Consumes: Task 3 の複数インスタンス API、`GetActiveEffects`, `AddEffect`, `RemoveEffect`, `RemoveAllEffects`, `RestartAllEffects`, `SetEffectSchedule`, `GetSchedules(handle)`, `GetSelectedSchedule(handle)`
- Produces: 複数選択リスト（`LBS_EXTENDEDSEL`）、Bone コンボ（ID 1111/1112）

- [ ] **Step 1: リソースを追加する**

- `resource.h`: `#define IDC_STATIC_EFFECT_BONE 1111`, `#define IDC_COMBO_EFFECT_BONE 1112`。`_APS_NEXT_CONTROL_VALUE` を 1113 にする。
- `resource.rc` `IDD_DIALOG2`:
  - `LISTBOX IDC_LIST_EFFECT,12,60,190,136,LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_EXTENDEDSEL | WS_VSCROLL | WS_TABSTOP`
  - `LTEXT "Bone",IDC_STATIC_EFFECT_BONE,12,204,40,10`
  - `COMBOBOX IDC_COMBO_EFFECT_BONE,54,202,144,100,CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP`
  - Schedule 行を `12,222` / `54,220`、Reset/Stop を `12,242` / `62,242`、Status を `12,264,190,60` に移動
- `kTabEffectControls` に `IDC_STATIC_EFFECT_BONE`, `IDC_COMBO_EFFECT_BONE` を追加。

- [ ] **Step 2: WinMain の Effect UI を複数インスタンス対応へ書き換える**

- ヘルパー:
  - `static void UpdateEffectBoneCombo(AppState& app, HWND dlg)` — "Root (Transform)" を先頭、`max(pcInst のボーン数, npcInst のボーン数)` 分の `"Bone %d"` を追加（該当インスタンス無しのモデルは 0）。両インスタンス無しは空＋無効化。`effectBoneIndex` に合わせて選択（範囲外は Root）。
  - `static void SyncEffectSelection(AppState& app, HWND dlg)` — `effectUpdating` ガード。list の選択行を収集し（`LB_GETSEL` を行ごとに確認）、現在カテゴリの `first + row` で effect index へ変換（カテゴリなし全体表示の慣例も維持）。`GetActiveEffects()` と突き合わせて不要なハンドルを `RemoveEffect`、未ロードの選択行は `AddEffect(index, &handle)`（既定スケジュール）。`AddEffect` 失敗時はその行を `LB_SETSEL(FALSE)` にしてエラーメッセージを保持。9 件上限エラーも同様。フォーカス行（`LB_GETCURSEL`、-1 なら最初の選択行）のハンドルで Schedule コンボを更新。ステータスはエラー優先、無ければ 0 件で「未選択」、1 件以上は名前を `", "` 区切り。
  - `UpdateEffectScheduleCombo(AppState& app, HWND dlg, ewhm::EffectHandle handle)` — 指定ハンドルのスケジュール一覧を入れ選択中を選ぶ（ガード付き）。
- ハンドラ:
  - `IDC_LIST_EFFECT` / `LBN_SELCHANGE`: `SyncEffectSelection`。
  - `IDC_COMBO_EFFECT_SCHEDULE` / `CBN_SELCHANGE`: フォーカス行のハンドルへ `SetEffectSchedule`。失敗ならステータスにエラー、該当行を選択解除して `SyncEffectSelection` で再同期。
  - `IDC_COMBO_EFFECT_BONE` / `CBN_SELCHANGE`: `app.effectBoneIndex = (sel <= 0) ? -1 : sel - 1;`（`effectUpdating` 中は無視）。
  - `IDC_BTN_EFFECT_RESET`: `RestartAllEffects()` → 失敗があればステータスにエラー、`SyncEffectSelection` で選択状態を再同期（消えたインスタンスの行を外す）。成功は名前表示。
  - `IDC_BTN_EFFECT_STOP`: `RemoveAllEffects()`、全行 `LB_SETSEL(FALSE)`、Schedule コンボクリア、ステータス「未選択」。
  - カテゴリ `CBN_SELCHANGE`: `RemoveAllEffects()` を呼んでからリスト再構築・選択解除・Schedule クリア・ステータス「未選択」。
  - `InitEffectTab`: `UpdateEffectBoneCombo` を呼ぶ。従来どおり失敗時はコントロール無効化＋「一覧を読み込めません」。
- 旧単一 API（`LoadEffect`, `Restart`, `SetSchedule`, `UnloadEffect`, `GetLoadedEffectIndex`, `GetLoadedEffectName`, `IsLoaded`, `GetSchedules()`, `GetSelectedSchedule()`）を `include/ewhm/Effect.h` と `EwhMEffectApi.cpp` から削除する。

- [ ] **Step 3: ビルドと UI 自動検証**

Run: `MSBuild ModelTest.sln /p:Configuration=Release /p:Platform=x64 /m /v:minimal` → 0 エラー。
対象プロセスへのメッセージ操作のみで確認（グローバル入力注入はしない）:
- Effect タブ: Bone コンボ項目数 = max(PC ボーン数, NPC ボーン数) + 1、"Bone 3" 選択で `effectBoneIndex` が 3 になる。
- カテゴリ「白魔法」のケアル選択 → NPC 側に描画、カテゴリ「アビリティー」または「アイテム」の行選択 → PC 側に描画される（カメラ/同時表示で位置を比較して確認）。
- 行 0 と行 1 を `LB_SETSEL(TRUE)` + `LBN_SELCHANGE` → ステータスに2名、`GetActiveEffects` 相当の再生が2件。行 1 を解除 → 1件に。Schedule コンボがフォーカス行のものに更新。
- 9 行選択 → 8 件再生、9 行目は選択解除・上限メッセージ。
- Reset で全件先頭から、停止で全解除・「未選択」。カテゴリ変更で全解除。
- 破損 DAT 行選択でエラー表示・他インスタンスは継続（一覧は正常のまま、該当行のみ解除）。
- PC/NPC 未ロード相当（再読込失敗を模擬）で Bone コンボが無効化／最大ボーン数で再構築され、選択が Root に戻り範囲外アクセスが無いこと。

---

### Task 6: ドキュメント更新

**Files:**
- Modify: `docs/api/EwhM_Effect.md`, `docs/api/EwhM_Core.md`, `docs/ewhm-library-usage.md`, `ReadMe.md`

- [ ] **Step 1: 各ドキュメントを更新する**

- `EwhM_Effect.md`: 複数インスタンス API（`EffectHandle`, `ActiveEffectInfo`, `targetIsPc`, `kMaxActiveEffects=8`, `AddEffect` 等）、`SetTargetTransforms(pcWorld, npcWorld)`（アビリティー/アイテムは PC、それ以外は NPC に追従、ルート行列）、`SetTargetScheduleDat`（PC ベース DAT、0x3C 常時有効・共有フォールバック）、done 後も更新継続、サウンド、単一 API 削除を反映。旧単一メソッドの記述を削除。ホスト統合例に毎フレームの PC/NPC 行列・PC ベース DAT 設定・複数選択の概略を含める。
- `EwhM_Core.md`: `ModelAsset::GetBaseDatPath()`、`ModelInstance::GetBoneWorldMatrix()` を追加。
- `docs/ewhm-library-usage.md`: EwhM_Effect の複数インスタンス・モデル追従（カテゴリ別ターゲット）・ターゲットスケジュールの説明と利用例を更新。
- `ReadMe.md`: Effect タブの複数選択、Bone、ターゲットスケジュール（PC ベース DAT の shwh 等）・カテゴリ別追従先（アビリティー/アイテム=PC、その他=NPC）・最大8件・カテゴリ変更で解除、の注記を追加。`EwhM_Core` 追加 API に触れる。

- [ ] **Step 2: 記載確認**

Run: `grep -n "AddEffect\|SetTargetTransforms\|SetTargetScheduleDat\|GetBoneWorldMatrix\|GetBaseDatPath\|kMaxActiveEffects\|targetIsPc\|Bone" ReadMe.md docs/api/EwhM_Effect.md docs/api/EwhM_Core.md docs/ewhm-library-usage.md`
Expected: すべてで該当記述があり、旧 `LoadEffect(` の利用者向け記述が残っていない（エンジン内部関数の説明を除く）。

---

### Task 7: 総合検証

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
Expected: x64 / Win32 とも engine（既存 69 + 追加）+ support 9 が ALL PASS。

- [ ] **Step 3: x64 Release 実機確認**

リポジトリルートから `x64\Release\ModelTest.exe` を起動し、対象プロセスのみメッセージ操作で確認:
1. ケアル選択 → ターゲットスケジュール（`shwh` 由来、PC ベース DAT → 共有 DAT の `stwh`/`eis4`/`sswh`/`wash`）が再生される。AltanaView の "Play target's schedules" ON 相当の見た目と比較。
2. 同時表示 ON/OFF、オービット・ズーム・パン・リサイズで、魔法エフェクトは NPC に、アビリティー/アイテムのエフェクトは PC に追従する。Bone を Root と各番号に切替えて位置が変わる。
3. 複数選択で 2〜3 エフェクトが同時再生、個別解除、Schedule がフォーカス行に適用、Reset 全件、停止全解除、9 件上限、カテゴリ変更で全解除、破損 DAT エラー。
4. PC レース変更（PC タブで種族切替）後に再生中エフェクトが全解除され、再度選択したエフェクトのターゲットスケジュールが新ベース DAT で解決される。
5. 複数同時再生中の音声（セッション peak で確認）と、切替・停止・終了で旧音声が止まること。複数再生中に終了してもクリーン終了。
6. `Shutdown` 後の再 `Initialize`（アプリ再起動で確認）。

- [ ] **Step 4: 性能計測**

エフェクト未選択、ケアル単体、3 エフェクト同時の GPU 3D 使用率と FPS を計測し、60fps 維持と増加が許容範囲であることを確認して報告する。

- [ ] **Step 5: 最終差分確認**

Run: `git status --short && git diff --stat`
Expected: 意図したファイルのみ、ビルド生成物なし、コミットなし。
