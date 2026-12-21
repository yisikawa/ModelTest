# EwhM ライブラリ DLL 化 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 設計書 [2026-12-21-ewhm-dll-migration-design.md](../specs/2026-12-21-ewhm-dll-migration-design.md) に従い、`EwhM_Core` / `EwhM_Export` / `EwhM_Scenario` を DLL 化し、共通の `bin\<Platform>\<Configuration>\` へ出力・各ホストの exe と同じフォルダへコピーする構成にする。

**Architecture:** 公開 API 用に `include/ewhm/Export.h` のエクスポートマクロ（`EWHM_CORE_API` / `EWHM_CORE_INTERNAL_API` / `EWHM_EXPORT_API` / `EWHM_SCENARIO_API`）を導入し、`ewhm.h` の公開シンボルと `src/core/Model.h` / `InternalAccess.h` の内部クラスへ適用する。3 プロジェクトを `DynamicLibrary` に変更し、OutDir を `bin\<Platform>\<Configuration>\` に統一。`ModelTest` / `ScenarioSample` のビルド後イベントで `EwhM_*.dll` を exe と同じフォルダへコピーする。Core を先に DLL 化し、次に Export / Scenario を DLL 化する 2 段階で進める。

**Tech Stack:** C++17 / MSVC v143 / MSBuild、Win32 UI、DirectX 11、DirectXTex、FBX SDK（Export のみ）。

## Global Constraints

- 4 構成（Debug/Release × Win32/x64）すべてを維持し、ビルド 0 errors であること。
- ビルド確認はリポジトリルートで MSBuild を使う:
  `& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`
- DLL / import lib の出力先は各 DLL プロジェクトで `$(ProjectDir)..\..\bin\$(Platform)\$(Configuration)\`。`IntDir` は従来どおり `$(ProjectDir)obj\$(Platform)\$(Configuration)\`。
- 公開 API のシグネチャは変更しない（エクスポートマクロの付与のみ）。C API は新設しない。
- `src/core/` 配下の内部ヘッダ（`Model.h` / `InternalAccess.h`）は `EwhM_Core` と `EwhM_Export` からのみ include し、ホストアプリは include しない。
- ホストプロジェクト（`ModelTest.vcxproj` / `samples/ScenarioSample/ScenarioSample.vcxproj`）の OutDir・IncludePath は変更しない。
- ブランチは `API` のみ。`master` へはマージしない。コミットメッセージは日本語、末尾に `Co-Authored-By: Claude Code <noreply@anthropic.com>` を付ける。
- 一時テストコードはリポジトリ外（`%TEMP%`）に置き、コミットしない。

## Review Focus

- **EwhM_Export.dll から Core 内部シンボルが解決できるか**: `ExportApi.cpp` / `ExportModel.cpp` / `FbxExport.cpp` が `CModel` / `CMesh` / `CList` 等の out-of-line メソッドを呼ぶ。`EWHM_CORE_INTERNAL_API` の付け漏れは LNK2019 になる（Task 2 のビルドと実行時ロード確認で検出）。
- **exe と同じフォルダに DLL が無い状態で起動しないか**: ホストのビルド後コピー先と実行ファイルの OutDir が一致していること（Task 1 / Task 2 の実行時モジュール確認で検出）。
- **Debug/Release・Win32/x64 の構成不一致**: 各構成で DLL が `bin\<Platform>\<Configuration>\` とホスト出力フォルダに揃うこと（Task 2 / Task 3 の 4 構成ビルドで検出）。
- **境界越えの STL / コールバック**: `EngineConfig::onLog`（exe 側で設定した `std::function` を DLL が呼ぶ）や `std::vector` 返却値が同一 CRT で問題なく動作すること（Task 1 / Task 2 の実行時スモークで確認）。
- **古い静的 lib の残骸によるリンク**: 既存の `obj\` に残る静的 `.lib` を拾わないこと（Task 3 の `-t:Rebuild` で確認）。

---

### Task 1: エクスポートマクロ新設と EwhM_Core の DLL 化、ホストの DLL コピー設定

**Files:**
- Create: `include/ewhm/Export.h`
- Modify: `include/ewhm/ewhm.h`（Core 公開シンボルへのマクロ付与）
- Modify: `src/core/InternalAccess.h`（`EWHM_CORE_INTERNAL_API`）
- Modify: `src/core/Model.h:161,185,213,250,281,357,400,421,459,542,601,678`（内部クラスへ `EWHM_CORE_INTERNAL_API`）
- Modify: `src/core/EwhM_Core.vcxproj`（4 構成: DynamicLibrary / 定義 / `/wd4251` / OutDir）
- Modify: `ModelTest.vcxproj`（4 構成: PostBuildEvent）
- Modify: `samples/ScenarioSample/ScenarioSample.vcxproj`（4 構成: PostBuildEvent）
- Modify: `.gitignore`（`bin/` 追加）

**Interfaces:**
- Produces: `include/ewhm/Export.h` のマクロ `EWHM_CORE_API` / `EWHM_CORE_INTERNAL_API` / `EWHM_EXPORT_API` / `EWHM_SCENARIO_API`（`EWHM_<MODULE>_EXPORTS` 定義時が `dllexport`、未定義時が `dllimport`）
- Produces: `bin\<Platform>\<Configuration>\EwhM_Core.dll` / `EwhM_Core.lib`。`ModelTest` 出力フォルダと `samples\bin\<Platform>\<Configuration>\` に `EwhM_Core.dll` がコピーされる。
- Consumes: 既存の `ewhm` 公開 API と `src/core/Model.h` の内部クラス階層。

- [ ] **Step 1: `include/ewhm/Export.h` を作成する**

```cpp
#pragma once

// EwhM ライブラリの DLL エクスポートマクロ。
// 各 DLL プロジェクトのビルド時のみ EWHM_<MODULE>_EXPORTS を定義する。
// 利用側（ホストアプリ）は何も定義せずに include する（dllimport になる）。
#if defined(EWHM_CORE_EXPORTS)
#define EWHM_CORE_API __declspec(dllexport)
#define EWHM_CORE_INTERNAL_API __declspec(dllexport)
#else
#define EWHM_CORE_API __declspec(dllimport)
#define EWHM_CORE_INTERNAL_API __declspec(dllimport)
#endif

#if defined(EWHM_EXPORT_EXPORTS)
#define EWHM_EXPORT_API __declspec(dllexport)
#else
#define EWHM_EXPORT_API __declspec(dllimport)
#endif

#if defined(EWHM_SCENARIO_EXPORTS)
#define EWHM_SCENARIO_API __declspec(dllexport)
#else
#define EWHM_SCENARIO_API __declspec(dllimport)
#endif
```

- [ ] **Step 2: `include/ewhm/ewhm.h` に Export.h を include し、Core の公開シンボルに `EWHM_CORE_API` を付ける**

`#include "DxMath.h"` の直後に `#include "Export.h"` を追加。以下の宣言を書き換える（`Scenario` / `ScenarioRunner` / `Export*` は Task 2 で行うため、ここでは変更しない）:

- `bool        ParseDno( ... )` → `EWHM_CORE_API bool        ParseDno( ... )`
- `std::string FormatDno( Dno dno );` → `EWHM_CORE_API std::string FormatDno( Dno dno );`
- `class ModelAsset {` → `class EWHM_CORE_API ModelAsset {`
- `class AnimationPlayer {` → `class EWHM_CORE_API AnimationPlayer {`
- `class ModelInstance {` → `class EWHM_CORE_API ModelInstance {`
- `class Scene {` → `class EWHM_CORE_API Scene {`

- [ ] **Step 3: Core の内部シンボルに `EWHM_CORE_INTERNAL_API` を付ける**

`src/core/InternalAccess.h` の `#include "ewhm/ewhm.h"` 直後に `#include "ewhm/Export.h"` を追加し、`struct InternalAccess {` を `struct EWHM_CORE_INTERNAL_API InternalAccess {` にする。

`src/core/Model.h` の `#include "ewhm/ewhm.h"` 直後に `#include "ewhm/Export.h"` を追加し、次の 12 行のクラス宣言のクラス名の前に `EWHM_CORE_INTERNAL_API` を付ける（例: `typedef class EWHM_CORE_INTERNAL_API CListBase`）:

`CListBase` (161), `CList` (185), `CStream` (213), `CMaterial` (250), `CMesh` (281), `CMotionElement` (357), `CMotionFrame` (400), `CBone` (421), `CData` (459), `CModel` (542), `CPC` (601), `CNPC` (678)。

- [ ] **Step 4: `src/core/EwhM_Core.vcxproj` を DLL 化する（4 構成すべて）**

- `<ConfigurationType>StaticLibrary</ConfigurationType>`（4 箇所）→ `<ConfigurationType>DynamicLibrary</ConfigurationType>`
- `<AdditionalOptions>%(AdditionalOptions) /utf-8 /FS</AdditionalOptions>`（4 箇所）→ `<AdditionalOptions>%(AdditionalOptions) /utf-8 /FS /wd4251</AdditionalOptions>`
- `_DEBUG;_LIB;%(PreprocessorDefinitions)` → `_DEBUG;_WINDLL;EWHM_CORE_EXPORTS;%(PreprocessorDefinitions)`（Debug 2 箇所）
- `NDEBUG;_LIB;%(PreprocessorDefinitions)` → `NDEBUG;_WINDLL;EWHM_CORE_EXPORTS;%(PreprocessorDefinitions)`（Release 2 箇所）
- `<OutDir>$(ProjectDir)obj\$(Platform)\$(Configuration)\</OutDir>` → `<OutDir>$(ProjectDir)..\..\bin\$(Platform)\$(Configuration)\</OutDir>`（`IntDir` は変更しない）

- [ ] **Step 5: ホスト 2 プロジェクトに DLL コピーのビルド後イベントを追加する（4 構成すべて）**

`ModelTest.vcxproj` の各 `ItemDefinitionGroup`（4 個）の `</Link>` の直後（`</ItemDefinitionGroup>` の前）に追加:

```xml
    <PostBuildEvent>
      <Command>copy /Y "$(ProjectDir)bin\$(Platform)\$(Configuration)\EwhM_*.dll" "$(OutDir)"</Command>
    </PostBuildEvent>
```

`samples/ScenarioSample/ScenarioSample.vcxproj` の各 `ItemDefinitionGroup`（4 個）の `</Link>` の直後（`</ItemDefinitionGroup>` の前）に追加:

```xml
    <PostBuildEvent>
      <Command>copy /Y "$(ProjectDir)..\..\bin\$(Platform)\$(Configuration)\EwhM_*.dll" "$(OutDir)"</Command>
    </PostBuildEvent>
```

- [ ] **Step 6: `.gitignore` に `bin/` を追加する**

末尾に `bin/` を 1 行追加する。

- [ ] **Step 7: Release|x64 をビルドして確認する**

Run:
```powershell
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m
```
Expected: 0 errors。`bin\x64\Release\` に `EwhM_Core.dll` / `EwhM_Core.lib` / `EwhM_Core.pdb` が生成され、`x64\Release\EwhM_Core.dll` と `samples\bin\x64\Release\EwhM_Core.dll` が存在する。`EwhM_Export` / `EwhM_Scenario` はまだ静的 lib としてビルドされる。

- [ ] **Step 8: ModelTest と ScenarioSample を起動して Core DLL が読み込まれることを確認する**

Run（リポジトリルートで実行）:
```powershell
$p = Start-Process -FilePath ".\x64\Release\ModelTest.exe" -WorkingDirectory (Get-Location) -PassThru
Start-Sleep -Seconds 5
(Get-Process -Id $p.Id).Modules | Where-Object { $_.ModuleName -like 'EwhM_*' } | Select-Object -ExpandProperty ModuleName
Stop-Process -Id $p.Id
```
Expected: `EwhM_Core.dll` が表示される。

同様に ScenarioSample:
```powershell
$p = Start-Process -FilePath ".\samples\bin\x64\Release\ScenarioSample.exe" -WorkingDirectory (Get-Location) -PassThru
Start-Sleep -Seconds 5
(Get-Process -Id $p.Id).Modules | Where-Object { $_.ModuleName -like 'EwhM_*' } | Select-Object -ExpandProperty ModuleName
Stop-Process -Id $p.Id
```
Expected: `EwhM_Core.dll` が表示される。

- [ ] **Step 9: コミットする**

```bash
git add include/ewhm/Export.h include/ewhm/ewhm.h src/core/InternalAccess.h src/core/Model.h src/core/EwhM_Core.vcxproj ModelTest.vcxproj samples/ScenarioSample/ScenarioSample.vcxproj .gitignore
git commit -m "EwhM_Core を DLL 化し、エクスポートマクロとホストの DLL コピーを追加

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 2: EwhM_Export / EwhM_Scenario の DLL 化

**Files:**
- Modify: `include/ewhm/ewhm.h`（Scenario / Export 公開シンボルへのマクロ付与）
- Modify: `src/export/EwhM_Export.vcxproj`（4 構成: DynamicLibrary / 定義 / `/wd4251` / OutDir）
- Modify: `src/scenario/EwhM_Scenario.vcxproj`（4 構成: DynamicLibrary / 定義 / `/wd4251` / OutDir）

**Interfaces:**
- Consumes: Task 1 の `Export.h` マクロ（`EWHM_EXPORT_API` / `EWHM_SCENARIO_API`）、`bin\<Platform>\<Configuration>\` 出力規約、ホストの `EwhM_*.dll` コピー
- Produces: `bin\<Platform>\<Configuration>\EwhM_Export.dll` / `EwhM_Export.lib`、`EwhM_Scenario.dll` / `EwhM_Scenario.lib`。`ModelTest` 出力フォルダに Core + Export、`samples\bin\<Platform>\<Configuration>\` に Core + Scenario の DLL が置かれる。

- [ ] **Step 1: `include/ewhm/ewhm.h` に Scenario / Export のマクロを付ける**

- `class Scenario {` → `class EWHM_SCENARIO_API Scenario {`
- `class ScenarioRunner {` → `class EWHM_SCENARIO_API ScenarioRunner {`
- `Result ExportFbx( ... )` → `EWHM_EXPORT_API Result ExportFbx( ... )`
- `Result ExportMqo( ... )` → `EWHM_EXPORT_API Result ExportMqo( ... )`
- `Result ExportX( ... )` → `EWHM_EXPORT_API Result ExportX( ... )`

- [ ] **Step 2: `src/export/EwhM_Export.vcxproj` を DLL 化する（4 構成すべて）**

- `<ConfigurationType>StaticLibrary</ConfigurationType>`（4 箇所）→ `<ConfigurationType>DynamicLibrary</ConfigurationType>`
- `<AdditionalOptions>%(AdditionalOptions) /utf-8 /FS</AdditionalOptions>`（4 箇所）→ `<AdditionalOptions>%(AdditionalOptions) /utf-8 /FS /wd4251</AdditionalOptions>`
- `_DEBUG;_LIB;%(PreprocessorDefinitions)` → `_DEBUG;_WINDLL;EWHM_EXPORT_EXPORTS;%(PreprocessorDefinitions)`（Debug 2 箇所）
- `NDEBUG;_LIB;%(PreprocessorDefinitions)` → `NDEBUG;_WINDLL;EWHM_EXPORT_EXPORTS;%(PreprocessorDefinitions)`（Release 2 箇所）
- `<OutDir>$(ProjectDir)obj\$(Platform)\$(Configuration)\</OutDir>` → `<OutDir>$(ProjectDir)..\..\bin\$(Platform)\$(Configuration)\</OutDir>`

- [ ] **Step 3: `src/scenario/EwhM_Scenario.vcxproj` を DLL 化する（4 構成すべて）**

Step 2 と同じ置換を `EWHM_SCENARIO_EXPORTS` で行う。`AdditionalOptions` に `/wd4251` を追加し、`OutDir` を `$(ProjectDir)..\..\bin\$(Platform)\$(Configuration)\` に変更する。

- [ ] **Step 4: Release|x64 と Debug|x64 をビルドして確認する**

Run:
```powershell
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -p:Configuration=Debug -p:Platform=x64 -m
```
Expected: 0 errors。各 `bin\x64\<Configuration>\` に `EwhM_Core` / `EwhM_Export` / `EwhM_Scenario` の `.dll` と `.lib` が存在する。`x64\<Configuration>\` に `EwhM_Core.dll` と `EwhM_Export.dll`、`samples\bin\x64\<Configuration>\` に `EwhM_Core.dll` と `EwhM_Scenario.dll` が存在する。

- [ ] **Step 5: 両ホストの実行時モジュールを確認する**

Release|x64 で Task 1 の Step 8 と同じコマンドを実行する。

Expected:
- ModelTest: `EwhM_Core.dll`、`EwhM_Export.dll` が表示される。
- ScenarioSample: `EwhM_Core.dll`、`EwhM_Scenario.dll` が表示される。

- [ ] **Step 6: コミットする**

```bash
git add include/ewhm/ewhm.h src/export/EwhM_Export.vcxproj src/scenario/EwhM_Scenario.vcxproj
git commit -m "EwhM_Export と EwhM_Scenario を DLL 化

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 3: ドキュメント更新と 4 構成の最終検証

**Files:**
- Modify: `ReadMe.md`
- Modify: `docs/ewhm-library-usage.md`

**Interfaces:**
- Consumes: Task 1 / Task 2 の DLL 構成（`bin\<Platform>\<Configuration>\EwhM_*.dll` / `.lib`、ホスト出力フォルダへのコピー）
- Produces: DLL 構成・利用手順を記載したドキュメント

- [ ] **Step 1: `ReadMe.md` を更新する**

- 「ライブラリ構成」の行（56 行目付近）: 「静的ライブラリ（`EwhM_Core` / `EwhM_Scenario` / `EwhM_Export`）」→「DLL（`EwhM_Core` / `EwhM_Scenario` / `EwhM_Export`）」に変更。
- 「ソリューション構成」の行（102 行目付近）: 「（静的ライブラリ）」→「（DLL）」。
- 「実行方法と構成」に DLL の説明を追記:
  - DLL と import lib は `bin\<Platform>\<Configuration>\` に出力され、`ModelTest` / `ScenarioSample` のビルド時に exe と同じフォルダへコピーされる。
  - `libfbxsdk.dll` は従来どおり exe と同じフォルダか PATH に置く（`EwhM_Export.dll` が使用する）。
  - 別の C++ ホストから使う場合は `include/ewhm/` と `bin\<Platform>\<Configuration>\` の import lib を参照し、DLL を exe と同じフォルダに置く。ホストは同一の MSVC v143・C++17・`/MD`（Debug は `/MDd`）・同じ構成（Debug/Release、Win32/x64）でビルドする。`src/core/` の内部ヘッダ（`Model.h` / `InternalAccess.h`）は include しない。
- 「プロジェクト構造」の `include/ewhm/` の説明に `Export.h` を追加し、`bin/` の説明行を追加する。

- [ ] **Step 2: `docs/ewhm-library-usage.md` を更新する**

- 「構成と依存」の表の `EwhM_Core` / `EwhM_Scenario` / `EwhM_Export` の種別「静的 lib」→「DLL」。
- 「使用するには `include/ewhm/` をインクルードパスに追加し、必要な静的 lib をリンクします。」を、DLL を使う手順に変更する: `include/ewhm/` を参照、`bin\<Platform>\<Configuration>\EwhM_*.lib`（import lib）をリンク、`bin\<Platform>\<Configuration>\EwhM_*.dll` を exe と同じフォルダに配置、`EwhM_Export` を使う場合は `libfbxsdk.dll` も同フォルダに置く。同一 MSVC v143・C++17・`/MD`（Debug は `/MDd`）・同一構成でビルドする制約と、`src/core/` の内部ヘッダは include しないことを明記する。
- 「ディレクトリ構成」の `include/ewhm/` の列挙に `Export.h` を追加し、`bin/<Platform>/<Configuration>/`（DLL・import lib の出力先）の行を追加する。

- [ ] **Step 3: 4 構成すべてを Rebuild して確認する**

Run:
```powershell
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -t:Rebuild -p:Configuration=Release -p:Platform=x64 -m
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -t:Rebuild -p:Configuration=Debug -p:Platform=x64 -m
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -t:Rebuild -p:Configuration=Release -p:Platform=Win32 -m
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -t:Rebuild -p:Configuration=Debug -p:Platform=Win32 -m
```
Expected: 4 構成すべて 0 errors。

- [ ] **Step 4: 実行時確認（Release|x64）と成果物の確認**

Run:
```powershell
Test-Path "bin\x64\Release\EwhM_Core.dll", "bin\x64\Release\EwhM_Export.dll", "bin\x64\Release\EwhM_Scenario.dll"
Test-Path "x64\Release\EwhM_Core.dll", "x64\Release\EwhM_Export.dll"
Test-Path "samples\bin\x64\Release\EwhM_Core.dll", "samples\bin\x64\Release\EwhM_Scenario.dll"
```
Expected: すべて `True`。

そのうえで Task 1 Step 8 の ModelTest / ScenarioSample の起動・モジュール確認コマンドを実行し、期待どおりの DLL が読み込まれること（ModelTest: Core + Export、ScenarioSample: Core + Scenario）を確認する。

- [ ] **Step 5: コミットする**

```bash
git add ReadMe.md docs/ewhm-library-usage.md
git commit -m "ReadMe とライブラリ使用ガイドを DLL 構成に合わせて更新

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```
