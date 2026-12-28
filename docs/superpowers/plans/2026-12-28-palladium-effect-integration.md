# Palladium エフェクトエンジン統合 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Palladium（DX11 ブランチ 9184bdd）のエフェクトエンジンを `EwhM_Effect.dll` として ModelTest に統合し、モデルと同じ画面・カメラ・深度で音声付きエフェクトを表示できるようにする。

**Architecture:** `EwhM_Effect.dll` が Palladium のエンジンソース（デバイス注入型 `EffectRenderer` + チャンネルエンジン + XAudio2 音声）を取り込み、公開 API `ewhm::EffectSystem` を提供する。ModelTest は `AppRenderer` に追加する effect パスコールバックから同一 RTV/DSV に描画し、操作パネルに Effect タブを追加する。

**Tech Stack:** MSVC v143 / C++17 / Direct3D 11 / DirectXMath / XAudio2 / Win32 / MSBuild

**Spec:** `docs/superpowers/specs/2026-12-28-palladium-effect-integration-design.md`

## Global Constraints

- ビルド構成: Debug / Release × Win32 / x64 の 4 構成。MSVC v143、C++17、MultiByte、`/MD`（Debug は `/MDd`）、`/utf-8 /FS /wd4251`。
- 外部依存: Windows SDK 10.0 のみ（DirectX SDK 不使用）。追加ライブラリは `d3d11.lib` / `d3dcompiler.lib` / `xaudio2.lib` / `ole32.lib` / `winmm.lib`。
- DLL 出力: `bin/<Platform>/<Configuration>/EwhM_Effect.dll` と `.lib`。ModelTest の既存 PostBuild が `EwhM_*.dll` をコピーする。
- 音声は v1 で有効。`InitSoundDS(NULL)` 失敗は警告ログのみで無音継続（`Result` は成功）。
- エフェクト DAT は `EngineConfig::ffxiDir` 基準で解決（`meshRedirectPath` / `texRedirectPath` は適用しない）。
- `EffectSystem` はプロセス内 1 インスタンス・メインスレッドのみ・device/context は呼び出し側が所有。
- エフェクトはワールド原点配置（モデル追従・複数同時再生は v2）。4面図・シャドウパスには描画しない。
- 既存の `EwhM_Core` / `EwhM_Scenario` / `EwhM_Export` の API・ABI・挙動を変更しない。`include/ewhm/Effect.h` は `ewhm.h` から include しない。
- **Git: CLAUDE.md の指示により、ユーザーから明示的な指示があるまで `git commit` / `git push` は行わない。** 各タスク末はビルド・テスト・`git diff` 確認で終える。
- ソース取り込み元は `D:\projects\Palladium`（DX11 ブランチ、HEAD 9184bdd）。取り込んだファイル先頭に出自コメントを付ける。

## Review Focus

1. `effect_renew.txt` の境界入力（UTF-8 BOM、`//` カテゴリコメントと `//2910,br_s` コメントアウト、カテゴリ外エントリ、カンマなし行、空ファイル/存在しないファイル）→ カテゴリ・一覧が正しく解釈され、不正行でクラッシュしない。→ Task 2 の `effect_support_tests`。
2. スケジュール選択の境界（`main` も `tgt*` 系もない DAT、スケジュール 0 件、存在しないスケジュール指定）→ 既定選択が先頭にフォールバックし、無効指定は失敗 `Result` で未ロードのまま。→ Task 1 の `test_choose_default_schedule`、Task 8 の実行時確認。
3. エラー経路（存在しない／壊れたエフェクト DAT、XAudio2 初期化失敗、音声ファイルなし）→ `Result` と `onLog` で通知し、アプリはクラッシュせず無音・モデル表示継続。→ Task 3 の API 実装、Task 8 の実行時確認。
4. 破棄・連続操作（エフェクト切替・スケジュール切替・Stop・Reset・再生中の終了）→ 旧 `WaveBuffer` スレッドと GPU テクスチャが解放され、クラッシュ・リークなしで終了。→ Task 8 の実行時確認。
5. カメラ移動・リサイズ・x64 リング要素（オービット/ズーム/パン/リサイズ中の深度順、モデルの状態復元、list2 `0x3A` のポインタ切り詰め）→ 深度順が現在カメラに追従し、モデル表示が乱れず、x64 でリング要素がクラッシュしない。→ Task 1 の `x64` エンジンテスト（`TestLoadGroupRing` 含む）、Task 2 の `ComputeCameraForwardFromView` テスト、Task 8 の実行時確認。

---

### Task 1: 数学ヘッダ・エクスポートマクロ・Palladium エンジンソース取り込み

**Files:**
- Modify: `include/ewhm/DxMath.h`（LH 関数群の近くに RH 関数・YawPitchRoll・`D3DMATRIX` を追加）
- Modify: `include/ewhm/Export.h`（`EWHM_EFFECT_API` 追加）
- Create: `src/effect/`（Palladium 9184bdd から次の 15 ファイルをコピー: `effect_altana_default_context.h`, `effect_channel.cpp`, `effect_channel.h`, `effect_data.cpp`, `effect_elements.cpp`, `effect_elements.h`, `effect_renderer.cpp`, `effect_renderer.h`, `effect_runtime.cpp`, `ffxi_file.cpp`, `palladium.h`, `palladium_util.cpp`, `sound.cpp`, `sound.h`, `chunk_view.h`）
- Create: `tests/effect/engine_tests.cpp`（`D:\projects\Palladium\tests\engine_tests.cpp` のコピーを調整）
- Create: `tests/effect/build_tests.bat`

**Interfaces:**
- Produces: `include/ewhm/DxMath.h` の `D3DXMatrixLookAtRH`, `D3DXMatrixPerspectiveFovRH`, `D3DXMatrixRotationYawPitchRoll`, `typedef D3DXMATRIX D3DMATRIX;`
- Produces: `EWHM_EFFECT_API`（`EWHM_EFFECT_EXPORTS` 定義時 `__declspec(dllexport)`、それ以外 `dllimport`）
- Produces: `src/effect/` のコンパイル可能な Palladium エンジンソース一式

- [ ] **Step 1: テストとビルドスクリプトを用意して失敗を確認する**

`D:\projects\Palladium\tests\engine_tests.cpp` を `tests/effect/engine_tests.cpp` にコピーし、include を `../../src/effect/effect_channel.h` / `../../src/effect/effect_elements.h` に変更する。x64 でポインタ切り詰めを検証するため、テスト内の `ring.ElementCommand((DWORD)(UINT_PTR)(rec + 4))` 2 箇所も `ring.ElementCommand((UINT_PTR)(rec + 4))` に変更する。末尾の `main()` に次の特徴づけテストを追加して `RunTest("test_choose_default_schedule", ...)` を登録する:

```cpp
static bool TestChooseDefaultSchedule()
{
    // main 優先
    memset(g_schedules, 0, sizeof(g_schedules));
    lstrcpynA(g_schedules[0], "mai0", 5);
    lstrcpynA(g_schedules[1], "tgt0", 5);
    lstrcpynA(g_schedules[2], "main", 5);
    g_scheduleCount = 3;
    g_selectedSchedule[0] = '\0';
    ChooseDefaultSchedule();
    if (memcmp(g_selectedSchedule, "main", 4) != 0) return false;
    // main なし: target 系優先
    lstrcpynA(g_schedules[0], "sub0", 5);
    lstrcpynA(g_schedules[1], "tgt0", 5);
    lstrcpynA(g_schedules[2], "mai0", 5);
    g_scheduleCount = 3;
    g_selectedSchedule[0] = '\0';
    ChooseDefaultSchedule();
    if (memcmp(g_selectedSchedule, "tgt0", 4) != 0) return false;
    // main/target なし: 先頭。既存選択が有効なら維持
    lstrcpynA(g_schedules[0], "a000", 5);
    lstrcpynA(g_schedules[1], "b000", 5);
    g_scheduleCount = 2;
    g_selectedSchedule[0] = '\0';
    ChooseDefaultSchedule();
    if (memcmp(g_selectedSchedule, "a000", 4) != 0) return false;
    lstrcpynA(g_selectedSchedule, "b000", 5);
    ChooseDefaultSchedule();
    if (memcmp(g_selectedSchedule, "b000", 4) != 0) return false;
    // 0 件
    g_scheduleCount = 0;
    g_selectedSchedule[0] = '\0';
    ChooseDefaultSchedule();
    if (g_selectedSchedule[0] != '\0') return false;
    return true;
}
```

`tests/effect/build_tests.bat` を作成する（`vcvars64.bat` と `vcvars32.bat` の両方で `tests\effect\engine_tests.cpp` と `src\effect\` のエンジン .cpp 群を `/EHsc /MD /O2 /utf-8 /I..\..\include /I..\..\src\effect` でコンパイルし、`d3d11.lib dxgi.lib d3dcompiler.lib xaudio2.lib ole32.lib winmm.lib user32.lib gdi32.lib advapi32.lib` をリンクして x64 版・Win32 版をビルドして実行する）。

Run: `tests\effect\build_tests.bat`
Expected: FAIL（`../../src/effect/effect_channel.h` などが無い／`D3DMATRIX` 未定義）

- [ ] **Step 2: `include/ewhm/DxMath.h` に関数を追加する**

既存の `D3DXMatrixLookAtLH` / `D3DXMatrixPerspectiveFovLH` の隣に、DirectXMath をそのまま呼ぶ薄いラッパを追加する:

```cpp
typedef D3DXMATRIX D3DMATRIX;

inline D3DXMATRIX* D3DXMatrixLookAtRH(D3DXMATRIX* pOut, const D3DXVECTOR3* pEye,
                                       const D3DXVECTOR3* pAt, const D3DXVECTOR3* pUp)
{
	XMStoreFloat4x4(pOut, XMMatrixLookAtRH(XMLoadFloat3(pEye), XMLoadFloat3(pAt), XMLoadFloat3(pUp)));
	return pOut;
}

inline D3DXMATRIX* D3DXMatrixPerspectiveFovRH(D3DXMATRIX* pOut, float fovY, float aspect,
                                               float zn, float zf)
{
	XMStoreFloat4x4(pOut, XMMatrixPerspectiveFovRH(fovY, aspect, zn, zf));
	return pOut;
}

inline D3DXMATRIX* D3DXMatrixRotationYawPitchRoll(D3DXMATRIX* pOut, float yaw, float pitch, float roll)
{
	XMStoreFloat4x4(pOut, XMMatrixRotationRollPitchYaw(pitch, yaw, roll));
	return pOut;
}
```

- [ ] **Step 3: `include/ewhm/Export.h` に `EWHM_EFFECT_API` を追加する**

既存マクロと同じ形式で追加する:

```cpp
#if defined(EWHM_EFFECT_EXPORTS)
#define EWHM_EFFECT_API __declspec(dllexport)
#else
#define EWHM_EFFECT_API __declspec(dllimport)
#endif
```

- [ ] **Step 4: エンジンソースをコピーし、数学ヘッダと x64 ポインタを修正する**

- 上記 15 ファイルを `D:\projects\Palladium`（DX11 9184bdd）から `src/effect/` へコピーし、各ファイル先頭に `// Imported from D:\projects\Palladium (branch DX11 @ 9184bdd)` コメントを入れる。
- `palladium.h` の `#include "dx11_math.h"` と、その他の `.cpp` に残る `dx11_math.h` include を `#include "ewhm/DxMath.h"` に置換する（`dx11_math.h` はコピーしない）。
- `effect_elements.h` の `ElementCommand` 仮想関数（基底と `EffectElementRing`）の引数を `DWORD` から `UINT_PTR` に変更する。`effect_elements.cpp` の `EffectElementRing::ElementCommand` 定義も `UINT_PTR arg` にし、`effect_data.cpp` の呼び出しを `g->element->ElementCommand((UINT_PTR)(rec + 4));` に変更する。
- このステップではホスト UI・音声初期化・アルゴリズムの変更は行わない。

- [ ] **Step 5: テストを再実行して通過を確認する**

Run: `tests\effect\build_tests.bat`
Expected: x64 版・Win32 版ともビルド成功、`ALL PASS`（Palladium 由来の全テスト + `test_choose_default_schedule`）。リング要素・カメラ・数学互換のテストも PASS。

- [ ] **Step 6: 変更確認**

Run: `git status --short && git diff --stat`
Expected: 追加・変更が意図したファイルのみ。`grep -r "dx11_math" src/effect` が 0 件。

---

### Task 2: `EffectSupport` モジュール（一覧パーサ・パス・固定ステップ・カメラ前方）と単体テスト

**Files:**
- Create: `src/effect/EffectSupport.h`
- Create: `src/effect/EffectSupport.cpp`
- Create: `tests/effect/effect_support_tests.cpp`
- Modify: `tests/effect/build_tests.bat`（対応テスト exe のビルド・実行を追加）

**Interfaces:**
- Produces（`src/effect/EffectSupport.h`、namespace `ewhm_effect_internal`）:
  - `struct EffectCategoryRec { std::string name; int first = 0; int count = 0; };`
  - `struct EffectEntryRec { int category = -1; std::string path; std::string name; };`
  - `bool ParseEffectListText( const std::string& utf8Text, std::vector<EffectCategoryRec>& categories, std::vector<EffectEntryRec>& entries );`
  - `std::string NormalizeDirWithBackslash( const std::string& dir );`
  - `std::string ResolveEffectDatPath( const std::string& ffxiDir, const std::string& relPath );`
  - `void ComputeCameraForwardFromView( const D3DXMATRIX& view, float out[3] );`
  - `struct StepScheduler { float accumulator = 0.f; int Advance( float dtSeconds ); };`（1/60 秒固定ステップ、最大 4 ステップ、超過分は破棄）
- Consumes: `Utf8ToAnsi`（`palladium_util.cpp`）、DxMath

- [ ] **Step 1: 失敗するテストを書く**

`tests/effect/effect_support_tests.cpp`（`main` は失敗件数を返す）に以下を追加する:

```cpp
// ParseEffectListText: BOM, カテゴリ, コメントアウト無視, カテゴリ外, 壊れた行
const std::string text =
    "\xEF\xBB\xBF*EFFECT INFO\r\n"
    "ROM\\1\\1.DAT,Pre\r\n"
    "//G1\r\n"
    "ROM\\10\\9.DAT,Cure\r\n"
    "//2910,br_s\r\n"
    "//G2\r\n"
    "ROM\\10\\10.DAT,Cure II\r\n"
    "broken line\r\n";
// categories: G1{first=1,count=1}, G2{first=2,count=1}（Pre が first=0 をずらす）
// entries: [0]{category=-1,path="ROM\\1\\1.DAT",name="Pre"},
//          [1]{category=0,path="ROM\\10\\9.DAT",name="Cure"},
//          [2]{category=1,path="ROM\\10\\10.DAT",name="Cure II"}

// StepScheduler
StepScheduler s;
assert(s.Advance(1.0f / 60.0f) == 1);
assert(s.Advance(1.0f / 30.0f) == 2);
assert(s.Advance(0.0f) == 0 && s.Advance(-1.0f) == 0);
s = StepScheduler();
assert(s.Advance(2.0f) == 4);   // 上限 4 で超過破棄
assert(s.Advance(0.0f) == 0);
s = StepScheduler();
assert(s.Advance(0.01f) == 0 && s.Advance(0.01f) == 1);

// パス
assert(NormalizeDirWithBackslash("C:\\ffxi") == "C:\\ffxi\\");
assert(NormalizeDirWithBackslash("C:\\ffxi\\") == "C:\\ffxi\\");
assert(ResolveEffectDatPath("C:\\ffxi\\", "ROM\\10\\9.DAT") == "C:\\ffxi\\ROM\\10\\9.DAT");

// カメラ前方（RH view から）
D3DXVECTOR3 eye(3, 0, 0), at(0, 0, 0), up(0, -1, 0);
D3DXMATRIX view;
D3DXMatrixLookAtRH(&view, &eye, &at, &up);
float f[3];
ComputeCameraForwardFromView(view, f);
// f ≈ (-1, 0, 0)
```

`build_tests.bat` に `effect_support_tests.cpp`, `..\..\src\effect\EffectSupport.cpp`, `..\..\src\effect\palladium_util.cpp`（＋必要なら `effect_channel.cpp`）をビルドする x64/Win32 の `effect_support_tests.exe` を追加する。

Run: `tests\effect\build_tests.bat`
Expected: FAIL（`EffectSupport.h` が無い）

- [ ] **Step 2: `EffectSupport.h` / `EffectSupport.cpp` を実装する**

- `ParseEffectListText`: Palladium `palladium_main.cpp` の `*EFFECT INFO` 読み込み規則を移植する。先頭 3 バイトの UTF-8 BOM を読み飛ばす、行分割は `\n`、末尾の `\r` を除去、`//` かつ `*EFFECT INFO` 内でカンマを含まない行の残りをカテゴリ名として `Utf8ToAnsi` で変換して追加（上限 16）、`*` 行で `*EFFECT INFO` 判定、`path,name` 行を追加（上限 4096、名前は `Utf8ToAnsi`、path はカンマ前の文字列、名前は CR/LF 除去）、カンマなし行は無視。エントリの `category` は現在カテゴリ（未所属は -1）、カテゴリ追加時に `first = entries.size()`、エントリ追加時にカテゴリの `count` を増やす。
- `NormalizeDirWithBackslash`: 空でなければ末尾が `\` でなければ付ける。
- `ResolveEffectDatPath`: `NormalizeDirWithBackslash(ffxiDir) + relPath`。
- `StepScheduler::Advance`: `dtSeconds <= 0` なら 0。`accumulator += dtSeconds`、1/60 以上ごとに `steps++`（最大 4）。4 に達したら `accumulator = 0` にして超過を破棄。
- `ComputeCameraForwardFromView`: `D3DXMatrixInverse(&inv, NULL, &view)` し、RH ビューの前方 = `-(inv._31, inv._32, inv._33)` を正規化して返す。逆行列失敗時は `(-0.938802f, 0.20173f, -0.279194f)` とする。

- [ ] **Step 3: テストを実行して通過を確認する**

Run: `tests\effect\build_tests.bat`
Expected: 両アーキテクチャの `effect_support_tests.exe` が `ALL PASS`、`engine_tests.exe` も引き続き `ALL PASS`。

- [ ] **Step 4: 変更確認**

Run: `git status --short && git diff --stat`

---

### Task 3: `EwhM_Effect.dll` プロジェクトと公開 API 実装

**Files:**
- Create: `include/ewhm/Effect.h`
- Create: `src/effect/EwhMEffectApi.cpp`
- Create: `src/effect/EwhM_Effect.vcxproj`
- Modify: `ModelTest.sln`, `ModelTest.vcxproj`（ProjectReference 追加）
- Modify: `src/effect/palladium.h`（ホスト用宣言・グローバル削除）
- Modify: `src/effect/ffxi_file.cpp`（`InitFFXIDataFolder` 削除）
- Modify: `src/effect/effect_data.cpp`（`RefreshScheduleCombo` 削除）
- Modify: `src/effect/effect_runtime.cpp`（カメラ前方で深度ソート）

**Interfaces:**
- Produces: `include/ewhm/Effect.h` の `ewhm::EffectSystem`（設計書 §6 のクラス宣言そのまま: `Initialize`, `Shutdown`, `LoadEffectList`, `GetCategoryCount`, `GetCategory`, `GetEffectCount`, `GetEffect`, `LoadEffect`, `Restart`, `UnloadEffect`, `GetLoadedEffectIndex`, `GetLoadedEffectName`, `GetSchedules`, `GetSelectedSchedule`, `SetSchedule`, `SetViewProj`, `Update`, `Render`, `IsLoaded`, `GetDebugLog`）と `EffectCategoryInfo`, `EffectEntryInfo`
- Consumes: Task 1 のエンジンソース・Task 2 の `EffectSupport.h`

- [ ] **Step 1: `include/ewhm/Effect.h` を作成する**

設計書 §6 の定義どおりに作成する。`#include "ewhm.h"`、`#include <memory> <string> <string_view> <vector>`、`struct ID3D11Device; struct ID3D11DeviceContext;` の前方宣言を置き、`ewhm::EffectSystem` に `EWHM_EFFECT_API` を付ける。

- [ ] **Step 2: エンジンからホスト UI 依存を除去する**

- `palladium.h`: `dx11_math.h` include（Task 1 で置換済み）に加え、ホスト専用グローバル（`g_pSwapChain`, `g_pRTV`, `g_pDSV`, `g_bSetupOK`, `g_bD3DReady`, `g_hwndMain`, `g_hwndPanel`, `g_hwndSchedule`, `g_hFontPanel`, `g_panelUpdating`）とホスト関数宣言（`InitD3D`, `CleanUpD3D`, `RenderFrame`, `Hud*`, panel 関数群, `InitFFXIDataFolder`, `RefreshScheduleCombo`）を削除する。エンジン関数宣言（sound の `InitSoundDS` / `CleanUpDS` / `LoadSe` / `ImgLoad` / `InitSoundElement` / `ParseSoundElement` / `SpawnSoundElement` を含む）とエンジン用グローバル（`g_ffxiDir`, `g_pEffectRenderer`, `g_textureCache`, `g_effectFile`, `g_sharedFile`, `g_sharedReady`, `g_pEffect`, `g_debugLog`, `g_schedules`, `g_scheduleCount`, `g_selectedSchedule`, `g_effectIndex`, 一覧配列、effect 関数群）は残す。
- `ffxi_file.cpp`: `InitFFXIDataFolder()`（レジストリ読込・日本語 `MessageBox`）を削除する。`g_ffxiDir` の定義と `InitSharedFile()` は残す。
- `effect_data.cpp`: `RefreshScheduleCombo()`（`g_hwndSchedule` 参照）を削除する。
- `effect_runtime.cpp`: ファイル内に `static void GetCurrentCameraForward(float out[3])` を追加し、`GetEffectViewMatrix(&view)` が成功すれば `ewhm_effect_internal::ComputeCameraForwardFromView(view, out)`、失敗時は `GetDefaultCameraForward(out)` を呼ぶ。`DrawEffectGroup` の `BuildRenderList(g, &list, NULL);` を `float fwd[3]; GetCurrentCameraForward(fwd); BuildRenderList(g, &list, fwd);` に変更する。
- `grep -rnE "MessageBox|SetWindowText|SendMessageA\\(g_hwnd|g_hwnd" src/effect` でヒットが無いことを確認する（`sound.cpp` の SetEvent 等は対象外）。

- [ ] **Step 3: `src/effect/EwhMEffectApi.cpp` を実装する**

- グローバル定義（Palladium の `palladium_main.cpp` にあったもの）: `int g_effectIndex = 0; EffectCategory g_categories[MAX_EFFECT_CATEGORIES]; int g_categoryCount = 0; EffectNameEntry g_effectNames[4096]; int g_effectNameCount = 0; char g_effectTitleName[68];`
- `struct EffectSystem::Impl` に `EngineConfig config; bool initialized=false; int loadedIndex=-1; std::string loadedName; std::string selectedSchedule; ewhm_effect_internal::StepScheduler scheduler;` を持たせる。プロセス内 1 インスタンス制約のため `static bool s_active = false;` をファイルスコープに置く。
- `Initialize(cfg, device, context)`:
  - `s_active` が真なら `Result{false, "EffectSystem is already initialized"}`。device/context が null、または `cfg.ffxiDir` が空なら失敗。
  - `config = cfg`、`NormalizeDirWithBackslash(cfg.ffxiDir)` の結果（512 バイト超は切り詰めずエラー）を `g_ffxiDir` へコピー。`InitSharedFile()` を呼ぶ。
  - `g_pEffectRenderer = new EffectRenderer();` に `Initialize(device, context)` させる。失敗時は削除して失敗 `Result`。
  - `InitSoundDS(NULL)` を呼び、失敗なら `cfg.onLog` に `LogLevel::Warning` で「XAudio2 initialization failed; continuing without sound」を通知（`Result` は成功）。
  - `initialized = true; s_active = true;` 成功 `Result` を返す。
- `LoadEffectList(listPath)`: ファイルをバイナリで読み込み、`ParseEffectListText` に渡す。失敗時は `Result{false, message}`（一覧はクリアされた状態にする）。成功時は上限付きで `g_categories` / `g_effectNames` にコピーし `g_categoryCount` / `g_effectNameCount` を更新。
- `GetCategory(index)` / `GetEffect(index)`: 範囲外は空の構造体を返す。
- `LoadEffect(effectIndex, schedule)`:
  - 進行中のエフェクトを破棄（`g_pEffect.reset(); g_textureCache.Clear(); g_debugLog[0]=0;`）。index 範囲外は失敗 `Result`。
  - `entry = g_effectNames[effectIndex]`。`g_effectFile.LoadDirect(entry.path)` が失敗したら、`loadedIndex = -1` にして失敗 `Result`。
  - `EnumerateSchedules(&g_effectFile)`。`schedule` が空でなければ `g_schedules` に一致するか確認し、無ければ未ロードのまま失敗 `Result`、あれば `g_selectedSchedule` に設定。空なら `g_selectedSchedule[0]='\0'; ChooseDefaultSchedule();`。
  - Palladium `palladium_main.cpp` の `LoadEffect` の構築部分（root chunk が type 1 であること、type `0x20` チャンクを `RegisterTextureChunk(view.data + 0x10, view.size - 0x10)` で登録、`new Effect()`、`FindMainChunk(g_pEffect.get(), &g_effectFile, scheduleId)`、`scheduleId` は `g_selectedSchedule` の 4 文字または `'main'`）を移植する。失敗時は `g_pEffect.reset()` し未ロードで失敗 `Result`。
  - 成功時: `loadedIndex = effectIndex; loadedName = entry.name; selectedSchedule = g_selectedSchedule; scheduler = StepScheduler();`（リセット）し成功 `Result`。
- `Restart()`: 未ロードなら失敗。`LoadEffect(loadedIndex, selectedSchedule)` を返す。
- `SetSchedule(schedule)`: 未ロードなら失敗。`LoadEffect(loadedIndex, schedule)` を返す。
- `UnloadEffect()`: `g_pEffect.reset();` の後に x64 の `ChanPtrTable::Get().Clear();` を呼ぶ（`_WIN64` のものがある場合。エフェクト破棄後は粒子が残らないため安全）。続けて `g_textureCache.Clear(); g_effectFile.Release(); g_sharedReady` は維持。`g_scheduleCount=0; g_selectedSchedule[0]='\0'; loadedIndex=-1; loadedName.clear(); selectedSchedule.clear(); scheduler = StepScheduler();`
- `GetLoadedEffectIndex/Name`, `IsLoaded`, `GetSchedules`（`g_schedules` をコピー）, `GetSelectedSchedule`（`g_selectedSchedule`）, `GetDebugLog`（`g_debugLog`）。
- `SetViewProj(view, proj)`: `GfxSetViewProj(&view, &proj);`
- `Update(dtSeconds)`: 未初期化・未ロードなら return。`int steps = scheduler.Advance(dtSeconds);` の回数だけ `UpdateEffectFrame(g_pEffect.get());` を呼ぶ。
- `Render()`: 未初期化・未ロードなら return。`DrawEffectFrame(g_pEffect.get());`
- `Shutdown()`: `initialized` でなければ何もしない。`UnloadEffect(); g_textureCache.Clear(); CleanUpDS();` → `g_pEffectRenderer->Shutdown(); delete g_pEffectRenderer; g_pEffectRenderer = NULL;` → `g_sharedReady=false; g_sharedFile.Release();` → 一覧配列・カウントをクリア → `initialized=false; s_active=false;`。デストラクタは `Shutdown()` を呼ぶ。

- [ ] **Step 4: `EwhM_Effect.vcxproj` を作成し、ソリューションへ追加する**

設計書 §9「ビルド設定」に従い、既存 `EwhM_Core.vcxproj` と同じ構成（DynamicLibrary, MultiByte, v143, 4 構成, `OutDir=$(ProjectDir)..\..\bin\$(Platform)\$(Configuration)\`, `IntDir=$(ProjectDir)obj\$(Platform)\$(Configuration)\`, `TargetName=EwhM_Effect`, `PreprocessorDefinitions` に `_WINDLL;EWHM_EFFECT_EXPORTS`, `/utf-8 /FS /wd4251`, `MultiThreadedDebugDLL`/`MultiThreadedDLL`, `stdcpp17`, 依存 `d3d11.lib;d3dcompiler.lib;xaudio2.lib;ole32.lib;winmm.lib`）で作成する。ソースは `src/effect/` の 10 個の .cpp（`effect_channel`, `effect_data`, `effect_elements`, `effect_renderer`, `effect_runtime`, `ffxi_file`, `palladium_util`, `sound`, `EwhMEffectApi`, `EffectSupport`）とし、include パスに `include` と `src/effect` を追加する。
`ModelTest.sln` にプロジェクトを追加し、`ModelTest.vcxproj` に `ProjectReference`（すべての構成）を追加する。

- [ ] **Step 5: ビルドとエンジンテストを確認する**

Run:
```powershell
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" src\effect\EwhM_Effect.vcxproj /p:Configuration=Release /p:Platform=x64 /m /v:minimal
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" src\effect\EwhM_Effect.vcxproj /p:Configuration=Release /p:Platform=Win32 /m /v:minimal
tests\effect\build_tests.bat
```
Expected: 両ビルド 0 エラー、`bin\x64\Release\EwhM_Effect.dll` と `bin\Win32\Release\EwhM_Effect.dll` が生成。`build_tests.bat` は Task 1/2 の全テストが `ALL PASS`（`DrawEffectGroup` のカメラ前方変更で既存テストが壊れないこと）。

- [ ] **Step 6: 変更確認**

Run: `git status --short && git diff --stat`

---

### Task 4: `AppRenderer` へエフェクトパスの統合ポイントを追加

**Files:**
- Modify: `src/app/render/AppRenderer.h`
- Modify: `src/app/render/AppRenderer.cpp`

**Interfaces:**
- Produces（`app::AppRenderer`）:
  - `ID3D11Device* Device() const;`
  - `ID3D11DeviceContext* Context() const;`
  - `void GetViewProj( D3DXMATRIX* outView, D3DXMATRIX* outProj ) const;`
  - `using EffectPassCallback = std::function<void( ID3D11DeviceContext* context, const D3DXMATRIX& view, const D3DXMATRIX& proj )>;`
  - `void SetEffectPass( EffectPassCallback callback );`

- [ ] **Step 1: ヘッダに宣言を追加する**

`AppRenderer.h` に `#include <functional>`、`struct ID3D11Device; struct ID3D11DeviceContext;` の前方宣言、上記 `using` と 4 メソッドを追加する。`Impl` に `EffectPassCallback effectPass;` と `void ComputeViewProj( D3DXMATRIX& view, D3DXMATRIX& proj ) const;` を持たせる。

- [ ] **Step 2: 実装を追加する**

- `ComputeViewProj`: 現在 `Render` 内で計算している `XMMatrixLookAtRH`（`camera.eye/at/up`）と `XMMatrixPerspectiveFovRH`（`fovY`, `width/height` aspect, `nearZ`, `farZ`）を 1 か所にまとめ、`Render` と `GetViewProj` の両方から使う。
- `GetDevice`/`GetContext` は Impl の `device`/`context` を返す。
- `Render` の `DrawFloorShadow` の直後・return の直前に `if ( effectPass ) effectPass( context, view, proj );` を追加する。`SaveOrthographicViews` では呼ばない。
- 既存の描画順（シャドウパス → DrawMain → DrawFloorShadow）は変更しない。

- [ ] **Step 3: ビルドと回帰確認**

Run:
```powershell
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln /p:Configuration=Release /p:Platform=x64 /m /v:minimal
```
Expected: 0 エラー。`ScenarioSample` もビルド成功し、`samples/ScenarioSample/ScenarioSample.vcxproj` に `EwhM_Effect` 参照が無いこと（`grep -n "EwhM_Effect" samples/ScenarioSample/ScenarioSample.vcxproj` が 0 件）。

- [ ] **Step 4: 変更確認**

Run: `git status --short && git diff --stat`

---

### Task 5: ModelTest アプリのライフサイクル・フレームループ統合

**Files:**
- Create: `effect_renew.txt`（`D:\projects\Palladium\effect_renew.txt` のコピー）
- Modify: `src/app/WinMain.cpp`
- Modify: `.ini`（任意。`EFFECT_PATH` を明示する場合。未指定でも既定 `effect_renew.txt` で動作すること）

**Interfaces:**
- Consumes: Task 3 の `ewhm::EffectSystem`、Task 4 の `AppRenderer::Device/Context/GetViewProj/SetEffectPass`
- Produces: `AppState` の `std::unique_ptr<ewhm::EffectSystem> effects;`、`std::string effectListPath = "effect_renew.txt";`、`std::string effectStatus;`

- [ ] **Step 1: `.ini` の `EFFECT_PATH` 読み込みを追加する**

`LoadInitFile` の引数に `std::string& effectPath` を追加し、`EFFECT_PATH` キーがあれば `effectPath` に設定する（呼び出し前に `effectPath = "effect_renew.txt"` で初期化）。呼び出し側で `app.effectListPath = effectPath;` に保存する。`effect_renew.txt` をリポジトリ直下へコピーする。

- [ ] **Step 2: AppState と初期化・破棄を実装する**

- `#include "ewhm/Effect.h"` を追加。`AppState` に上記フィールドを追加する。
- `WinMain` でモデル初期化後（`InitAppRendererState` と `engineConfig` 確定後、メインループ前）に次の処理を追加する:
  - `app.engineConfig.onLog` 未設定なら `OutputDebugStringA` に出力するラムダを設定（`LogLevel` に応じて先頭に `[Effect]` を付ける）。
  - `app.effects = std::make_unique<ewhm::EffectSystem>();`
  - `ewhm::Result er = app.effects->Initialize(app.engineConfig, app.renderer.Device(), app.renderer.Context());`
  - 失敗時: `app.effectStatus = er.message; app.effects.reset();`
  - 成功時: `app.effects->LoadEffectList(app.effectListPath.c_str())` を呼び、失敗なら `app.effectStatus = lr.message`（`effects` は保持）。
  - `app.renderer.SetEffectPass([&app](ID3D11DeviceContext*, const D3DXMATRIX&, const D3DXMATRIX&) { if (app.effects) app.effects->Render(); });`
- `ShutdownApp` で `app.renderer.Shutdown()` より前に `if (app.effects) { app.effects->Shutdown(); app.effects.reset(); }` を追加する。

- [ ] **Step 3: フレームループに更新と View/Proj 同期を追加する**

メインループの `app.scene.Update(dt)` の後、`renderer.Clear` の前に追加する:

```cpp
D3DXMATRIX effectView, effectProj;
app.renderer.GetViewProj(&effectView, &effectProj);
if (app.effects) {
    app.effects->SetViewProj(effectView, effectProj);
    app.effects->Update((float)dt);
}
```

- [ ] **Step 4: ビルドと起動スモーク確認**

Run:
```powershell
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln /p:Configuration=Release /p:Platform=x64 /m /v:minimal
```
Expected: 0 エラー。`x64\Release\ModelTest.exe` と `x64\Release\EwhM_Effect.dll` が存在する（PostBuild コピー）。リポジトリルートから起動して 5 秒以上応答あり・クラッシュなきことを確認し、プロセスを終了する（ウィンドウタイトルに `EwhM ver0.1` と FPS が出ること）。この時点ではエフェクト未選択なので、モデル・影・4面図の見え方は変更前と同一。

- [ ] **Step 5: 変更確認**

Run: `git status --short && git diff --stat`

---

### Task 6: Effect タブ UI（操作パネル）

**Files:**
- Modify: `src/app/resource.h`（コントロール ID 追加: `IDC_COMBO_EFFECT_CATEGORY 1102`, `IDC_LIST_EFFECT 1103`, `IDC_COMBO_EFFECT_SCHEDULE 1104`, `IDC_BTN_EFFECT_RESET 1105`, `IDC_BTN_EFFECT_STOP 1106`, `IDC_STATIC_EFFECT_STATUS 1107`, `IDC_STATIC_EFFECT_CATEGORY 1108`, `IDC_STATIC_EFFECT_LIST 1109`, `IDC_STATIC_EFFECT_SCHEDULE 1110`）
- Modify: `src/app/resource.rc`（`IDD_DIALOG2` に Effect タブ用コントロールを追加）
- Modify: `src/app/WinMain.cpp`（タブ・ハンドラ・表示更新）

**Interfaces:**
- Consumes: Task 3 の `EffectSystem` メソッド、Task 5 の `AppState::effects` / `effectStatus`
- Produces: `static void InitEffectTab( AppState& app, HWND dlg );`、`static void UpdateEffectScheduleCombo( AppState& app, HWND dlg );`（内部ヘルパ）

- [ ] **Step 1: リソースを追加する**

`resource.rc` の `IDD_DIALOG2` に、既存タブ領域（`x=4..206, y=24..356`）内で次のコントロールを追加する（他タブと同様に初期表示は `ShowTabPage` が切り替える）:

```
LTEXT           "カテゴリ",IDC_STATIC_EFFECT_CATEGORY,12,30,40,10
COMBOBOX        IDC_COMBO_EFFECT_CATEGORY,54,28,144,100,CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP
LTEXT           "エフェクト",IDC_STATIC_EFFECT_LIST,12,48,40,10
LISTBOX         IDC_LIST_EFFECT,12,60,190,160,LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_TABSTOP
LTEXT           "Schedule",IDC_STATIC_EFFECT_SCHEDULE,12,228,40,10
COMBOBOX        IDC_COMBO_EFFECT_SCHEDULE,54,226,144,100,CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP
PUSHBUTTON      "Reset",IDC_BTN_EFFECT_RESET,12,246,44,14
PUSHBUTTON      "停止",IDC_BTN_EFFECT_STOP,62,246,44,14
LTEXT           "未選択",IDC_STATIC_EFFECT_STATUS,12,268,190,60
```

- [ ] **Step 2: タブとコントロール表示を追加する**

- `enum TabPage { TAB_PC = 0, TAB_NPC = 1, TAB_DISPLAY = 2, TAB_EFFECT = 3 };`
- `kTabEffectControls[]` に追加した 9 コントロール ID を列挙する。
- `InitMainTabs`: `kTitles` を `{ "PC", "NPC", "表示", "Effect" }` の 4 要素にしループ上限を 4 にする。
- `ShowTabPage`: 許容範囲を `TAB_EFFECT` までにし、`pages`/`counts` に Effect 配列を追加する。Effect タブ選択時は既存の `pcActive` を変更しない。
- `InitEffectTab(app, dlg)` を追加し、Task 5 の `app.effects` 初期化直後に呼ぶ:
  - `app.effects` が null／一覧 0 件ならカテゴリ・リストを空にし、`app.effectStatus`（無ければ「エフェクトを利用できません」）をステータスに表示して終了。
  - カテゴリコンボに `GetCategory(i).name` を追加し、先頭を選択してリストを `GetCategory(0)` の範囲（`first..first+count-1`）のエントリで埋める。リスト表示文字列は Palladium パネル同様、`path` の末尾 `.DAT`/`.dat` を除いた文字列 + `" "` + `name`。
  - ステータスは `app.effectStatus` が空なら「未選択」。

- [ ] **Step 3: カテゴリ・リスト・スケジュール・Reset・Stop のハンドラを実装する**

`Dlg2Proc` の `WM_COMMAND` に追加する（プログラムからの populate 中は `app->effectUpdating` で再入を防ぐ）:

- `IDC_COMBO_EFFECT_CATEGORY` の `CBN_SELCHANGE`: 選択カテゴリのエントリでリストを再構築し `LB_SETCURSEL` を -1 にする（再生中エフェクトは変更しない）。
- `IDC_LIST_EFFECT` の `LBN_SELCHANGE`: `int cat = combo sel; int sel = list sel; int index = GetCategory(cat).first + sel;` → `Result r = effects->LoadEffect(index);`。成功時は `UpdateEffectScheduleCombo` とステータス（`GetLoadedEffectName()`）、失敗時はステータスに `r.message` を表示しスケジュールコンボをクリア。エフェクト未選択・選択解除では何もしない。
- `IDC_COMBO_EFFECT_SCHEDULE` の `CBN_SELCHANGE`: 選択文字列を `SetSchedule` に渡し、成功ならステータス更新、失敗ならエラー表示。
- `IDC_BTN_EFFECT_RESET`: `effects->Restart()` を呼び、成功ならステータス更新／失敗ならエラー表示。
- `IDC_BTN_EFFECT_STOP`: `effects->UnloadEffect()`、スケジュールコンボをクリア、リスト選択を解除（`LB_SETCURSEL -1`）、ステータス「未選択」。

`UpdateEffectScheduleCombo(app, dlg)`: `GetSchedules()` をコンボへ入れ、`GetSelectedSchedule()` に一致する項目を選択する（`effectUpdating` ガード）。

- [ ] **Step 4: ビルドと UI 確認**

Run:
```powershell
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln /p:Configuration=Release /p:Platform=x64 /m /v:minimal
```
Expected: 0 エラー。リポジトリルートから起動し、操作パネル（メニュー「ウィンドウ」→「種族・装備」）の Effect タブにカテゴリとエフェクト一覧（日本語名）が表示されること。先頭カテゴリのエフェクトを選択するとモデルの周囲にエフェクトが描画され、ステータスに名前、スケジュールコンボに値が入る。Reset/停止が動作する。

- [ ] **Step 5: 変更確認**

Run: `git status --short && git diff --stat`

---

### Task 7: ドキュメント更新

**Files:**
- Create: `docs/api/EwhM_Effect.md`
- Modify: `docs/api/README.md`
- Modify: `docs/api/EwhM_Core.md`（エクスポートマクロ一覧に `EWHM_EFFECT_API` を追記）
- Modify: `docs/ewhm-library-usage.md`
- Modify: `ReadMe.md`

- [ ] **Step 1: `docs/api/EwhM_Effect.md` を作成する**

設計書 §6/§8/§9 をもとに、`EffectSystem` の全メソッド、`EffectCategoryInfo` / `EffectEntryInfo`、音声（XAudio2、失敗時無音継続）、制約（単一インスタンス、メインスレッド、device/context 所有、`ffxiDir` 基準の DAT 解決、`effect_renew.txt` 形式）、`AppRenderer::SetEffectPass` と `GetViewProj` を使ったホスト統合例（Task 4/5 のコード）を記載する。

- [ ] **Step 2: 既存ドキュメントを更新する**

- `docs/api/README.md`: モジュール表に `Effect | EwhM_Effect.dll | include/ewhm/Effect.h | EwhM_Effect.md` を追加し、共通条件に `EwhM_Effect.dll` の配置、`EWHM_EFFECT_API` を追記。
- `docs/api/EwhM_Core.md`: エクスポートマクロの記述に `EWHM_EFFECT_API` を追加。
- `docs/ewhm-library-usage.md`: モジュール表に `EwhM_Effect` を追加。利用例として `EffectSystem` の `Initialize` → `LoadEffectList` → `LoadEffect` → 毎フレーム `SetViewProj` → `Update` → `Render`、`AppRenderer` の `SetEffectPass` 例、音声の説明、制約を追記。
- `ReadMe.md`: 主な機能にエフェクト表示・音声再生を追記。操作パネル表に `Effect タブ: カテゴリ / エフェクト一覧 / Schedule / Reset / 停止 / ステータス` を追加。ディレクトリ構成に `src/effect/`、`EwhM_Effect.dll`、`effect_renew.txt`、`.ini` の `EFFECT_PATH` を追加。エフェクトは原点配置（v1）、音声は ON 固定（XAudio2 失敗時は無音継続）の注記を追加。

- [ ] **Step 3: 記載確認**

Run: `grep -n "EwhM_Effect\|Effect タブ\|EFFECT_PATH\|effect_renew" ReadMe.md docs/ewhm-library-usage.md docs/api/README.md docs/api/EwhM_Effect.md`
Expected: すべてのドキュメントに該当記述がある。

- [ ] **Step 4: 変更確認**

Run: `git status --short && git diff --stat`

---

### Task 8: 総合検証（全構成ビルド・テスト・実機・性能・回帰）

**Files:** 変更なし（検証のみ）。問題があれば該当タスクへ戻って修正する。

- [ ] **Step 1: 4 構成すべてのビルド**

Run:
```powershell
$msb = "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe"
foreach ($cfg in @("Debug","Release")) { foreach ($plat in @("Win32","x64")) {
  & $msb ModelTest.sln /p:Configuration=$cfg /p:Platform=$plat /m /v:minimal
  if ($LASTEXITCODE -ne 0) { throw "build failed: $cfg $plat" }
}}
```
Expected: 全 4 構成 0 エラー。各 `bin\<Platform>\<Configuration>\EwhM_Effect.dll` と `x64\Release\ModelTest.exe` 等が生成される。

- [ ] **Step 2: 単体テスト（x64 / Win32）**

Run: `tests\effect\build_tests.bat`
Expected: `engine_tests.exe`（x64/Win32、`TestLoadGroupRing` 等を含む）および `effect_support_tests.exe`（x64/Win32）がすべて `ALL PASS`。

- [ ] **Step 3: 実行時確認（x64 Release）**

リポジトリルートから `.\x64\Release\ModelTest.exe` を起動し、次を確認する（スクリーンショット・ウィンドウメッセージ操作可）:

1. 起動直後: モデル・影・床影・4面図が従来と同一（エフェクト未選択、`EwhM_Effect.dll` 読み込み済み）。
2. 操作パネルの Effect タブ: カテゴリと日本語のエフェクト一覧が表示される。
3. ケアルを選択: キャラクター周囲にエフェクトが再生され、モデルと同じカメラで表示される。カメラの左ドラッグオービット・ホイールズーム・中ドラッグパン・ウィンドウリサイズにエフェクトが追従する。
4. 深度: モデルの手前のエフェクトは前に、背後のエフェクトはモデルに隠れる。
5. スケジュール切替で別スケジュールが再生される。Reset で先頭から再生される。停止でエフェクトが消えステータスが「未選択」になる。連続切替でクラッシュ・リークがない。
6. エフェクト描画中もモデルのトゥーン／輪郭線／両面／シャドウ／床影が従来と同一に見える（状態復元）。同時表示（PC/NPC）でも崩れない。
7. エフェクト選択中に 4面図を保存し、PNG にエフェクトが含まれない。
8. 音声: 音声付きエフェクト（ケアル等）で再生音が鳴り、切替・停止・Reset で旧音声が止まる。再生中にアプリを終了してもクラッシュせずクリーンに終了する。音声初期化後に 4面図／ファイル保存のフォルダ選択ダイアログが動作する。
9. エラー経路: `.ini` の `EFFECT_PATH` を存在しないファイルに変えて起動（検証後戻す）→ アプリはクラッシュせずモデル表示を継続し、Effect タブにエラーが表示される。壊れた DAT を指す一覧でも同様。
10. 比較: Palladium 単体版（`D:\projects\Palladium\palladium.exe`）でケアル／ケアルガV／ホーリーを表示し、ModelTest 統合版と色・合成・形状・順序が同等であること（カメラ画角の差は除く）。

- [ ] **Step 4: 性能計測**

エフェクト未選択時とケアル選択時で、`Get-Counter '\GPU Engine(*)\Utilization Percentage'` の対象プロセス 3D エンジン使用率と FPS（ウィンドウタイトル）を計測し、60fps を維持しつつ GPU 増加が通常エフェクトで数%〜十数%に収まることを確認する。計測値を報告に含める。

- [ ] **Step 5: 最終差分確認**

Run: `git status --short && git diff --stat`
Expected: 変更は意図したファイルのみで、ビルド生成物・一時ファイルが混入していない。コミットはしていない。
