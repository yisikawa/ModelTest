# EwhM ライブラリ化 フェーズ3（Export）実装計画

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `EwhM_Export` 静的ライブラリを新設し、FBX/MQO/X 出力とテクスチャ PNG を公開 API（`ewhm::ExportFbx` / `ExportMqo` / `ExportX`、`Result` 返却、`MessageBox` なし、`MotionSet` ベースのアニメーション）として提供し、ModelTest アプリの SAVE MQO/X/FBX をそこへ載せ替える。

**Architecture:** `src/export/` に `EwhM_Export.vcxproj`（静的 lib、EwhM_Core・FBX SDK・DirectXTex に依存）を新設する。既存の `SaveFile.cpp`（MQO/X 出力 + テクスチャ PNG）と `FbxExport.cpp`（FBX 出力）を `src/export/` へ移し、`CModel` のメンバ関数だったエクスポート処理を内部クラス `ModelExportContext`（`Model.h` で friend 宣言）へ移して Core の vtable/ヘッダからエクスポート宣言を除去する。アニメーションは `m_motions` を書き換える旧方式（`LoadPCMotion` / `SetMotionName`）をやめ、`ModelAsset` が保持するモーション種類別ライブラリ（`m_motionSets[set]` / `m_motionSetLoaded[set]`）を `GetMotionNamesFromSet` + `ApplyMotionFromSet` で読み取り専用に走査して出力する。`ExportApi.cpp` が公開 API を実装し、`InternalAccess::GetModel` / `GetConfig` で Core 内部へアクセスする。アプリ側で上書き確認・FBX ASCII 確認のダイアログと `EnsureMotionSet` を担当する。

**Tech Stack:** C++17 / MSVC v143 / MSBuild、EwhM_Core（静的 lib）、FBX SDK 2020.2.1、DirectXTex（NuGet: `packages/directxtex_desktop_win10.2026.4.1.1`）、Win32 UI。

## Global Constraints

- ビルド検証は必ず msbuild を使用する（ユーザー指示）。msbuild は PATH に無いためフルパスを使う:
  `& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`
  （Debug x64 も各タスクで確認。最終検証は Win32 も含む4構成）
- テストフレームワークは導入しない。各タスクの自動検証はビルド成功、機能検証はアプリ起動による目視・可能な範囲の自動スモーク。
- アプリはリポジトリルートを作業ディレクトリにして `.\x64\Release\ModelTest.exe` を起動する（hlsl / toon_ramp.bmp / List / .ini を相対パスで参照）。
- 対象は x64（Debug/Release）。Win32 構成もビルド設定を揃える。
- 各タスク終了時点で `ModelTest.exe` がビルドでき、起動・既存機能が動作すること。
- `EwhM_Core` は Windows SDK と DirectXMath（`include/ewhm/DxMath.h`）のみに依存し、d3d11 / FBX SDK / DirectXTex / UI に依存しない（現状維持）。
- FBX SDK への依存は `EwhM_Export` のみに置く。DirectXTex は `EwhM_Export`（テクスチャ PNG）と ModelTest（4面図 PNG）のみ。`include/ewhm/ewhm.h` は内部クラス・d3d11 型・FBX/DirectXTex 型を露出しない。
- Export はすべて `ewhm::Result` を返し、`MessageBox` / `printf` 等の UI・標準出力を使わない。失敗は `Result` と `EngineConfig::onLog` で通知する。上書き確認・FBX ASCII 確認ダイアログはアプリ側の責務。
- アニメーション出力（FBX の `withAnimation`、X のアニメーションセット）は、指定された `MotionSet` のモーションライブラリに含まれる全モーションを先頭 3 文字の名前ごとにまとめて出力する。`MotionSet` が未読込（`m_motionSetLoaded[set] == false`）の場合は失敗を返す。エクスポートは `ModelAsset` のモーション状態（`m_motions` / `m_MotionArray` / `m_MotionName`）を書き換えない。
- MQO 出力はアニメーションを含まない。テクスチャ PNG は Core の CPU テクスチャデータ（BC1/BC2 は DirectXTex `Decompress`、BGRA8 は RGBA8 変換）から生成する。4面図 PNG はアプリ側（AppRenderer）に残す。
- `EwhM_Export` のコードに `pPC` / `pNPC` / `g_mPCFlag` / `g_mPCMotion` 等のアプリグローバルへの参照を残さない。
- コメント・コミットメッセージは日本語。コミット末尾に `Co-Authored-By: Claude Code <noreply@anthropic.com>`。
- 行番号は計画作成時点（HEAD be934b4）のもの。編集でずれた場合は関数名・文字列を目印にする。
- 未コミットの docs ファイル（設計書・使用ガイド・計画書）には触れず、コミットに含めない。

---

### Task 1: 公開 Export API の宣言と `EwhM_Export` プロジェクト新設、エクスポートソースの移動

**Files:**
- Modify: `include/ewhm/ewhm.h`（Export 公開 API 宣言を追加）
- Create: `src/export/EwhM_Export.vcxproj`
- Move: `SaveFile.cpp` → `src/export/SaveFile.cpp`、`FbxExport.cpp` → `src/export/FbxExport.cpp`、`FbxExport.h` → `src/export/FbxExport.h`（挙動はまだ変えない）
- Modify: `ModelTest.vcxproj`（エクスポートソースを除去し `EwhM_Export` を ProjectReference、FBX SDK 依存を除去、`FbxExport.h` のインクルードはひとまず `src/export/FbxExport.h` を直接インクルード）
- Modify: `WinMain.cpp`（`#include "FbxExport.h"` → `#include "src/export/FbxExport.h"` のみ）
- Modify: `ModelTest.sln`（EwhM_Export プロジェクト追加）
- Modify: `.gitignore`（`src/export/obj/` を追加）

**Interfaces:**
- Consumes: `include/ewhm/ewhm.h` の `ModelAsset` / `MotionSet` / `Result`、`src/core/InternalAccess.h`、Core 内部 `Model.h`
- Produces: 公開 API 宣言（実装は Task 2・3）
  ```cpp
  // ---- Export ----
  struct FbxExportOptions {
      bool withAnimation = true;
      bool ascii = false;
      MotionSet motionSet = MotionSet::Default;   // 出力するモーション種類（EnsureMotionSet 済みであること）
  };
  Result ExportFbx( const ModelAsset&, const char* path, const FbxExportOptions& = {} );
  Result ExportMqo( const ModelAsset&, const char* path );
  Result ExportX( const ModelAsset&, const char* path, MotionSet motionSet = MotionSet::Default );
  ```
- Produces: 静的 lib `EwhM_Export`（GUID は新規固定値、例 `{6E1D2A4B-3F5C-4B8E-9A7D-1C2E3F4A5B6C}`）

- [ ] **Step 1: `include/ewhm/ewhm.h` に Export 宣言を追加**
  `Scene` クラス宣言の後、`} // namespace ewhm` の直前に上記 `FbxExportOptions` と 3 関数の宣言と短い日本語コメント（`path` は拡張子付きの出力パス、上書き確認・ASCII 確認はホストの責務、アニメーションは `MotionSet` の読込済みが必要）を追加する。既存の公開シンボル・friend 宣言は変更しない。

- [ ] **Step 2: エクスポートソースを `src/export/` へ移動**
  ```bash
  mkdir -p src/export
  git mv SaveFile.cpp src/export/SaveFile.cpp
  git mv FbxExport.cpp src/export/FbxExport.cpp
  git mv FbxExport.h src/export/FbxExport.h
  ```
  `WinMain.cpp` の `#include "FbxExport.h"` を `#include "src/export/FbxExport.h"` に変更する。
  `src/export/SaveFile.cpp`・`src/export/FbxExport.cpp` の `#include "Model.h"` はそのまま（インクルードパスで解決）。

- [ ] **Step 3: `src/export/EwhM_Export.vcxproj` を作成**
  `src/core/EwhM_Core.vcxproj` を雛形に、StaticLibrary / v143 / C++17（`LanguageStandard` = `stdcpp17`）/ 4 構成（Debug|Win32, Release|Win32, Debug|x64, Release|x64）/ `/utf-8 /FS` / `CharacterSet` MultiByte / RuntimeLibrary（Debug は `MultiThreadedDebugDLL`、Release は `MultiThreadedDLL`）/ OutDir・IntDir `$(ProjectDir)obj\$(Platform)\$(Configuration)\` / TargetName `EwhM_Export` とする。
  - IncludePath（4 構成共通の PropertyGroup で可）: `$(ProjectDir)..\..\include;$(ProjectDir)..\core;$(ProjectDir);C:\Program Files\Autodesk\FBX\FBX SDK\2020.2.1\include;$(IncludePath)`
  - LibraryPath（構成別、`ModelTest.vcxproj` の既存値を流用）:
    - Debug|Win32: `C:\Program Files\Autodesk\FBX\FBX SDK\2020.2.1\lib\vs2019\x86\debug;$(LibraryPath)`
    - Release|Win32: `C:\Program Files\Autodesk\FBX\FBX SDK\2020.2.1\lib\vs2019\x86\release;$(LibraryPath)`
    - Debug|x64: `C:\Program Files\Autodesk\FBX\FBX SDK\2020.2.1\lib\vs2019\x64\Debug;$(LibraryPath)`
    - Release|x64: `C:\Program Files\Autodesk\FBX\FBX SDK\2020.2.1\lib\vs2019\x64\release;$(LibraryPath)`
  - AdditionalDependencies（4 構成）: `libfbxsdk.lib;%(AdditionalDependencies)`
  - DirectXTex: `ModelTest.vcxproj` と同様に
    ```xml
    <Import Project="..\..\packages\directxtex_desktop_win10.2026.4.1.1\build\native\directxtex_desktop_win10.targets" Condition="Exists('..\..\packages\directxtex_desktop_win10.2026.4.1.1\build\native\directxtex_desktop_win10.targets')" />
    ```
    を ExtensionTargets へ追加し、`EnsureNuGetPackageBuildImports` ターゲットも `ModelTest.vcxproj:334-339` に倣って置く（パスは `..\..\packages\...`）。`packages.config` はリポジトリルートのものをそのまま使う。
  - ProjectReference:
    ```xml
    <ProjectReference Include="..\core\EwhM_Core.vcxproj">
      <Project>{C49963AE-9DF8-4516-A75C-96CE89115B4C}</Project>
    </ProjectReference>
    ```
  - ItemGroup: `<ClCompile Include="SaveFile.cpp" />` `<ClCompile Include="FbxExport.cpp" />` `<ClInclude Include="FbxExport.h" />`

- [ ] **Step 4: `ModelTest.vcxproj` と `ModelTest.sln` を更新**
  - `ModelTest.vcxproj` から `SaveFile.cpp` / `FbxExport.cpp` / `FbxExport.h` の項目を削除。
  - `ModelTest.vcxproj` の 4 構成の IncludePath から FBX SDK パス、LibraryPath から FBX SDK パス、AdditionalDependencies から `libfbxsdk.lib` を削除（`d3d11.lib;dxgi.lib;d3dcompiler.lib;dxguid.lib;winmm.lib;odbc32.lib;odbccp32.lib` と DirectXTex は残す）。
  - 静的 lib はリンク探索パスを伝播しないため、FBX SDK の `LibraryPath`（4 構成）を `src/export/EwhM_Export.props` に定義し、`FbxExport.cpp` に `#pragma comment(lib, "libfbxsdk.lib")` を置く。`ModelTest.vcxproj` は `src\export\EwhM_Export.props` を import する（ModelTest.vcxproj 自体には FBX SDK パスを書かない）。
  - `ModelTest.vcxproj` に ProjectReference `src\export\EwhM_Export.vcxproj`（Project GUID は新規 GUID）を追加。
  - `ModelTest.sln` に `EwhM_Export` プロジェクト（`src\export\EwhM_Export.vcxproj`）と 4 構成の ActiveCfg/Build.0 マッピングを追加（`EwhM_Core` の記述を流用）。
  - `.gitignore` に `src/export/obj/` を追加。

- [ ] **Step 5: ビルド確認**
  Release x64 / Debug x64 を msbuild でビルドし 0 エラーを確認する（`EwhM_Export.lib` と `ModelTest.exe` が出力され、リンカが `pPC`/`pNPC`/`g_mPCFlag`/`g_mPCMotion` を ModelTest.exe 側の定義で解決できること）。既存の警告以外の新規警告がないことを確認。

- [ ] **Step 6: Commit**
  ```bash
  git add include/ewhm/ewhm.h src/export/EwhM_Export.vcxproj src/export/SaveFile.cpp src/export/FbxExport.cpp src/export/FbxExport.h ModelTest.vcxproj ModelTest.sln WinMain.cpp .gitignore
  git commit -m "Export 公開 API を宣言し、EwhM_Export 静的ライブラリを新設してエクスポートソースを移動

Co-Authored-By: Claude Code <noreply@anthropic.com>"
  ```

---

### Task 2: MQO/X エクスポータの分離と Export API（ExportMqo / ExportX）、アプリ SAVE MQO/X の載せ替え

**Files:**
- Modify: `src/core/Model.h`（エクスポート用メソッド宣言を削除し `friend class ModelExportContext;` を追加）
- Create: `src/export/ExportInternal.h`
- Create: `src/export/ExportApi.cpp`
- Create: `src/export/ExportTexture.cpp`
- Create: `src/export/ExportCommon.cpp`
- Move/Rewrite: `src/export/SaveFile.cpp` → `src/export/ExportModel.cpp`（MQO/X 出力を `ModelExportContext` のメソッドへ変換）
- Modify: `src/export/EwhM_Export.vcxproj`（新しいソース項目）
- Modify: `WinMain.cpp`（SAVE MQO / SAVE X を公開 API へ）
- Modify: `src/export/FbxExport.cpp`（Task 2 時点でコンパイルできるよう最小限の追従だけ行う：`Model.h` から消えたメソッドを参照していないことの確認）

**Interfaces:**
- Consumes: Task 1 の公開宣言、`InternalAccess::GetModel(const ModelAsset&)` / `GetConfig(const ModelAsset&)`、`CModel::m_motionSets[4]` / `m_motionSetLoaded[4]` / `GetMotionNamesFromSet(MotionSet)` / `ApplyMotionFromSet(MotionSet, const char*, CMotionElement*)`
- Produces:
  - `src/export/ExportInternal.h`:
    ```cpp
    #pragma once
    #include <string>
    #include "ewhm/ewhm.h"
    #include "Model.h"

    // 旧 SaveFile.cpp の CModel メンバ関数群を置き換える内部エクスポーター。
    // CModel の protected メンバへは Model.h の friend 宣言でアクセスする。
    class ModelExportContext {
    public:
        explicit ModelExportContext( CModel& model );
        bool ExportMqo( const char* path, std::string* error );
        bool ExportX( ewhm::MotionSet set, const char* path, std::string* error );
        // 以下、旧 CModel::saveMQO / saveX 以下のヘルパー関数（すべて非 static メンバ）
        ...
    private:
        CModel& m_model;
    };

    bool SaveTextureToPNG( const char* path, const CPUTextureData& tex );
    ```
  - `ewhm::Result ExportMqo( const ModelAsset&, const char* path )`
  - `ewhm::Result ExportX( const ModelAsset&, const char* path, MotionSet motionSet )`
  - パス規則: `path` に拡張子（`.mqo` / `.x`）が無ければ補う。MQO のテクスチャは `<path から拡張子を除いたベース><連番2桁>.png` に書き、MQO 内の参照名は `<ファイル名から拡張子を除いた名前><連番2桁>.png`（旧 `saveMQO` / `outputTex` と同様）。

- [ ] **Step 1: `Model.h` からエクスポート用メソッド宣言を削除**
  - `src/core/Model.h` 先頭付近に `class ModelExportContext;` を前方宣言し、`CModel` の `friend` 群に `friend class ModelExportContext;` を追加（既存の `friend class ModelFbxExporter;` は Task 3 まで残す）。
  - `CModel` から以下の宣言（590〜620 行付近）を削除する（`ConvertMesh` は残す）:
    `saveMQO`, `totalVertex`, `totalFace`, `countBone2Ver`, `OptimizeVertices`, `outputBone2VerNo`, `outputBone2VerWeight`, `saveX`, `outputConvMatrix`, `outputMatrix`, `outputMatrixSub`, `outputMeshX`, `outputMultiMeshX`, `outputVertex`, `outputFace`, `outputNormal`, `outputNormalFace`, `outputTexCoord`, `outputVerDup`, `outputMaterialList`, `outputMaterial`, `outputSkinX`, `outputSkinWeights`, `outputFrameX`, `outputFrameXsub`, `outputAnimationSet`, `outputAnimationX`, `outputTex`, `outputMesh`, `outputVerFace`, `countParts`。
  - `src/core` 内の他のファイルがこれらのメソッドを参照していないことを grep で確認する（`SaveFile.cpp` は次ステップで書き換える）。参照があれば削除対象から外すか、移動先の実装で対応する。
  - これらは `virtual` だったため、削除により `CModel` の vtable からエクスポートシンボルへの参照が消え、`EwhM_Core` 単体でリンク可能になる。

- [ ] **Step 2: テクスチャ PNG と共通ヘルパーを分離**
  - `src/export/ExportTexture.cpp` を新設し、`SaveFile.cpp` の `SaveTextureToPNG` を移す。戻り値を `bool` にし、`CPUTextureFormat::None` や画素なしは `true`（出力対象なし）として扱い、`Decompress` / WIC 保存失敗時は `false` を返す。DirectXTex の include と `#pragma comment(lib, "DirectXTex.lib")` もここへ移す。
  - `src/export/ExportCommon.cpp` を新設し、`Trim` / `strrstr` / `strcpynosp`、`PAI` / `PAI2` 定数、拡張子処理・パス分割の小さなヘルパー（例: 拡張子が無ければ付加、拡張子除去、ディレクトリ部とファイル名ベースの分離）を置き、`ExportInternal.h` に宣言する。旧 `#define SAFE_RELEASE` などの未使用マクロは移さない。

- [ ] **Step 3: `src/export/ExportModel.cpp` を作成（旧 `SaveFile.cpp` の書き換え）**
  - `git mv src/export/SaveFile.cpp src/export/ExportModel.cpp` の後、全 `CModel::foo` 定義を `ModelExportContext::foo` へ変更し、メンバ参照 `m_xxx` を `m_model.m_xxx`、同クラス内のヘルパー呼び出しは `foo(...)` に変更する。`#include "Model.h"` に加え `"ExportInternal.h"` をインクルードする。
  - `extern CPC* pPC; extern CNPC* pNPC; extern bool g_mPCFlag; extern int g_mPCMotion;` と関連の参照をすべて削除する。
  - `ExportMqo(const char* path, std::string* error)`:
    - 拡張子 `.mqo` を補正し、`fopen(path, "w")` で開く（上書き確認の `CreateFile` + `MessageBox` は削除）。失敗時は `*error` に日本語または英語の理由を設定して `false`。
    - 旧 `saveMQO` の出力内容（ヘッダ、`outputTex`、`outputMesh`、`EOF`）をそのまま維持する。`outputTex` はパス分割ヘルパーで `FPath`（拡張子除去済みフルパス）と `FName`（拡張子除去済みファイル名）相当を作って呼ぶ。
    - 旧 `outputVerFace` の `m_mRootTransform` 乗算（`inv * world * m_mRootTransform * weight`）はそのまま維持する。
  - `ExportX(ewhm::MotionSet set, const char* path, std::string* error)`:
    - `int idx = (int)set; if (idx < 0 || idx >= 4) { *error = ...; return false; }`
    - `if (!m_model.m_motionSetLoaded[idx]) { *error = "Motion set is not loaded"; return false; }`
    - 拡張子 `.x` を補正し、上書き確認なしで `fopen`（失敗時 `*error`）。
    - モーション出力: `std::vector<std::string> names = m_model.GetMotionNamesFromSet(set);` を収集し、各名前について `CMotionElement motionArray[128]; if (!m_model.ApplyMotionFromSet(set, name.c_str(), motionArray)) { *error = ...; fclose; return false; }` として `outputAnimationSet(fd, name.c_str(), motionArray)` を呼ぶ。旧 `nameback`・`m_motions` 走査・`LoadPCMotion` / `LoadNPCMotion` / `SetMotionName` は削除する。
    - `outputAnimationSet(FILE*, const char* nameMotion, const CMotionElement* motionArray)` と `outputAnimationX(FILE* fd, int boneNo, const CMotionElement* motionArray)` にシグネチャを変更し、内部の `m_MotionArray[...]` 参照を `motionArray[...]` に置き換える。
    - `fclose` とエラー時の後始末を徹底する。
  - 旧 `saveMQO` / `saveX` の `MessageBox` 呼び出しがファイル内に残らないことを確認する。

- [ ] **Step 4: `src/export/ExportApi.cpp` を作成し ExportMqo / ExportX を実装**
  ```cpp
  #include "ExportInternal.h"
  #include "InternalAccess.h"
  #include "ewhm/ewhm.h"
  #include <string>

  namespace {
  void LogFailure( const ewhm::ModelAsset& asset, const std::string& msg )
  {
      const ewhm::EngineConfig& cfg = InternalAccess::GetConfig( asset );
      if ( cfg.onLog ) cfg.onLog( ewhm::LogLevel::Error, msg.c_str() );
  }
  }

  ewhm::Result ewhm::ExportMqo( const ModelAsset& asset, const char* path )
  {
      Result result;
      if ( !path || !*path ) { result.ok = false; result.message = "Invalid export path"; }
      else if ( CModel* model = InternalAccess::GetModel( asset ) ) {
          ModelExportContext ctx( *model );
          std::string err;
          if ( !ctx.ExportMqo( path, &err ) ) {
              result.ok = false;
              result.message = err.empty() ? "MQO export failed" : err;
          }
      } else {
          result.ok = false;
          result.message = "Invalid model asset";
      }
      if ( !result.ok ) LogFailure( asset, result.message );
      return result;
  }

  ewhm::Result ewhm::ExportX( const ModelAsset& asset, const char* path, MotionSet motionSet )
  {
      Result result;
      if ( !path || !*path ) { result.ok = false; result.message = "Invalid export path"; }
      else if ( CModel* model = InternalAccess::GetModel( asset ) ) {
          ModelExportContext ctx( *model );
          std::string err;
          if ( !ctx.ExportX( motionSet, path, &err ) ) {
              result.ok = false;
              result.message = err.empty() ? "X export failed" : err;
          }
      } else {
          result.ok = false;
          result.message = "Invalid model asset";
      }
      if ( !result.ok ) LogFailure( asset, result.message );
      return result;
  }
  ```
  `InternalAccess::GetModel` / `GetConfig` の実際のシグネチャは `src/core/InternalAccess.h` を確認して合わせる。

- [ ] **Step 5: `EwhM_Export.vcxproj` にソースを追加**
  `<ClCompile Include="ExportApi.cpp" />` `<ClCompile Include="ExportModel.cpp" />` `<ClCompile Include="ExportTexture.cpp" />` `<ClCompile Include="ExportCommon.cpp" />`、`ExportModel.cpp` は `SaveFile.cpp` の項目と置換。`ExportInternal.h` を `ClInclude` に追加。

- [ ] **Step 6: `WinMain.cpp` の SAVE MQO / SAVE X を Export API へ**
  - `ID_MNU_SAVE`（MQO）:
    - PC のみ対応（NPC の既存警告は維持）。`GetSaveFileName(&sfn)` 成功後、`g_pcAsset` が無ければ失敗メッセージ。
    - 上書き確認をアプリ側で実施: 出力パス（`szFPath` に `.mqo` が無ければ補う）が存在する場合（`GetFileAttributesA != INVALID_FILE_ATTRIBUTES`）、`wsprintf(strmsg, "ファイル %s　を上書きしますか？", targetPath); MessageBox(NULL, strmsg, "セーブファイル上書き", MB_YESNO | MB_ICONQUESTION) == IDNO` なら中止。
    - `ewhm::Result r = ewhm::ExportMqo( *g_pcAsset, szFPath );` が失敗なら既存の「ファイル %s　は正しく処理できませんでした」MessageBox を表示。
  - `ID_MNU_SAVEX`:
    - アクティブ側のアセット（PC: `g_pcAsset` / NPC: `g_npcAsset`）とモーション種類（PC: `g_pcMotionSet` / NPC: `ewhm::MotionSet::Default`）を選択。アセットが無ければ既存の失敗メッセージ。
    - 上書き確認をアプリ側で実施（X と同様に `.x` を補ったパスで `GetFileAttributesA` を見て MessageBox）。
    - `asset->EnsureMotionSet( set )` を呼ぶ（失敗時は結果メッセージを表示して中止または続行。未読込なら ExportX 側でも失敗する）。`ewhm::Result r = ewhm::ExportX( *asset, szFPathx, set );` が失敗なら既存の失敗メッセージ。
    - SAVE X の `SyncLegacyMotionsForExport()` 呼び出しを削除する（SAVE FBX には Task 3 まで残す）。

- [ ] **Step 7: ビルド・動作確認**
  Release x64 / Debug x64 ビルド 0 エラー。`.\x64\Release\ModelTest.exe` を起動し、可能なら SAVE MQO / X を自動操作または手動で実行して出力ファイル（MQO + PNG、X のアニメーションセット）が生成されることを確認。未確認項目は報告に明記する。

- [ ] **Step 8: Commit**
  ```bash
  git add src/core/Model.h src/export src/app ModelTest.vcxproj WinMain.cpp
  git commit -m "MQO/X エクスポータを ModelExportContext へ分離し、ExportMqo / ExportX を実装してアプリの SAVE MQO/X を載せ替え

Co-Authored-By: Claude Code <noreply@anthropic.com>"
  ```

---

### Task 3: FBX エクスポータの分離と ExportFbx 実装、アプリ SAVE FBX の載せ替え

**Files:**
- Modify: `src/export/FbxExport.cpp`（`ModelFbxExporter` のグローバル・MessageBox 除去、`MotionSet` ベースのアニメーション、ASCII/バイナリ選択）
- Delete: `src/export/FbxExport.h`（`SaveFBX` 廃止）
- Modify: `src/export/ExportInternal.h`（FBX 内部関数宣言が必要なら追加）、`src/export/ExportApi.cpp`（`ExportFbx` 実装）
- Modify: `src/export/EwhM_Export.vcxproj`（`FbxExport.h` 項目削除）
- Modify: `WinMain.cpp`（SAVE FBX を公開 API へ、`SyncLegacyMotionsForExport` 削除、include 整理）
- Modify: `src/core/Model.h`（`friend class ModelFbxExporter;` は必要な範囲で残す）

**Interfaces:**
- Consumes: Task 1・2 の `ExportInternal.h` / `SaveTextureToPNG` / `ModelExportContext`、公開 `FbxExportOptions`
- Produces: `ewhm::Result ExportFbx( const ModelAsset&, const char* path, const FbxExportOptions& opt )`、内部 `ModelFbxExporter::Save(const char* path, bool withAnimation, bool ascii, ewhm::MotionSet motionSet, std::string* error)`

- [ ] **Step 1: `src/export/FbxExport.cpp` を分離・改造**
  - `extern CPC* pPC; extern CNPC* pNPC; extern bool g_mPCFlag; extern int g_mPCMotion;` と `#include "FbxExport.h"` を削除。`#include "ExportInternal.h"` を追加。`SaveTextureToPNG` のローカル宣言を削除（`ExportInternal.h` 経由）。`FBXSDK_printf` は失敗時の診断として残してよいが、UI 出力は行わない。
  - `ModelFbxExporter::Save(const char* path, bool withAnimation, bool ascii, ewhm::MotionSet motionSet, std::string* error)` へ変更:
    - パスに `.fbx` が無ければ補う。出力先ディレクトリはパスからファイル名を除いた部分（末尾 `\` または `/` を含む）。テクスチャ PNG は `出力先ディレクトリ + texName + ".png"` に保存（旧 `fpath + texName + ".png"` と同等）。`FPath`/`FName`/`strrstr` による旧分割は新ヘルパーに置換。
    - マテリアル生成部分（旧 1081-1102 行）とメッシュ生成部分は `m_model.` 参照のまま維持。
    - `withAnimation` の場合:
      - `int idx = (int)motionSet; if (idx < 0 || idx >= 4 || !m_model.m_motionSetLoaded[idx]) { if (error) *error = "Motion set is not loaded"; cleanup; return false; }`
      - `std::vector<std::string> names = m_model.GetMotionNamesFromSet( motionSet );`
      - 各名前について `CMotionElement motionArray[128]; if (!m_model.ApplyMotionFromSet(motionSet, name.c_str(), motionArray)) { cleanup; error; return false; }` し、`outputFBXAnimation(fbxScene, nodeMap, name.c_str(), motionArray)` を呼ぶ。
      - 旧 `nameback` / `m_motions` 走査 / `SetMotionName` / `LoadPCMotion` / `LoadNPCMotion` は削除。
    - `outputFBXAnimation(FbxScene*, const std::unordered_map<std::string, FbxNode*>&, const char* motionName, const CMotionElement* motionArray)` に変更。`motionName` を `FbxAnimStack` / `FbxAnimLayer` 名に使い、`m_model.m_MotionArray[...]` 参照を `motionArray[...]` に置換する。
    - 出力フォーマット選択: 旧 MessageBox の質問を削除し、`ascii` が true なら書き出しフォーマット一覧から説明に `"ascii"` を含むインデックスを選ぶ（旧ループをそのまま `if (ascii) { ... }` に）。false なら `fileFormat = 0`（バイナリ）。失敗時は `*error` を設定して後始末。
    - 文字列パスは `std::string` を使い 256 バイト固定バッファの制限を避ける。
  - 旧 `SaveFBX(CModel&, char*, char*, bool)` と `FbxExport.h` を削除する。

- [ ] **Step 2: `ExportApi.cpp` に `ExportFbx` を実装**
  ```cpp
  ewhm::Result ewhm::ExportFbx( const ModelAsset& asset, const char* path, const FbxExportOptions& opt )
  {
      Result result;
      if ( !path || !*path ) { result.ok = false; result.message = "Invalid export path"; }
      else if ( CModel* model = InternalAccess::GetModel( asset ) ) {
          ModelFbxExporter exporter( *model );
          std::string err;
          if ( !exporter.Save( path, opt.withAnimation, opt.ascii, opt.motionSet, &err ) ) {
              result.ok = false;
              result.message = err.empty() ? "FBX export failed" : err;
          }
      } else {
          result.ok = false;
          result.message = "Invalid model asset";
      }
      if ( !result.ok ) LogFailure( asset, result.message );
      return result;
  }
  ```
  `ModelFbxExporter` の定義は `FbxExport.cpp` にあり、`ExportApi.cpp` から使うため `ExportInternal.h` にクラス前方宣言と `Save` を呼べる宣言（例: `bool ExportFbxModel(CModel&, const char*, const FbxExportOptions&, std::string*);` を `FbxExport.cpp` に定義して `ExportApi.cpp` から呼ぶ）を置くか、`ModelFbxExporter` クラス宣言を `ExportInternal.h` へ移す。どちらでもよいが、`ExportApi.cpp` が FBX SDK ヘッダをインクルードしない形にする（`ExportInternal.h` に FbxExportOptions と関数宣言のみ）。

- [ ] **Step 3: `WinMain.cpp` の SAVE FBX を Export API へ**
  - `#include "src/export/FbxExport.h"` を削除。
  - `SyncLegacyMotionsForExport()` の定義と全呼び出しを削除する。
  - `ID_MNU_SAVEFBX`:
    - `withAnim = !(GetKeyState(VK_SHIFT) & 0x8000)` を維持。
    - アクティブ側のアセット（PC: `g_pcAsset` / NPC: `g_npcAsset`）を選択、無ければ失敗メッセージ。
    - `GetSaveFileName(&sfbx)` 成功後、旧 MessageBox と同じ文言「FBX asciiで出力しますか?\nasciiはblenderにインポートできません」「FBX ascii or FBXbinary出力」で IDYES なら `opt.ascii = true`。
    - `opt.withAnimation = withAnim; opt.motionSet = g_mPCFlag ? g_pcMotionSet : ewhm::MotionSet::Default;`
    - `withAnim` が true のとき `asset->EnsureMotionSet( opt.motionSet )` を呼んで読み込む（失敗時は結果メッセージを表示して中止してよい）。
    - `ewhm::Result r = ewhm::ExportFbx( *asset, szFPathfbx, opt );` が失敗なら既存の「ファイル %s　は正しく処理できませんでした」MessageBox を表示。
  - `pPC`/`pNPC` グローバルはボーン表示（`pPC->GetBoneParentNo`）等で引き続き使うため残してよい。Export 用の同期処理は消えていること。

- [ ] **Step 4: `EwhM_Export.vcxproj` と `ExportInternal.h` の更新**
  `FbxExport.h` の ClInclude を削除し、新規ファイルがあれば追加する。

- [ ] **Step 5: ビルド・動作確認**
  Release x64 / Debug x64 ビルド 0 エラー。`.\x64\Release\ModelTest.exe` を起動し、可能なら SAVE FBX（アニメーションあり/なし、ASCII/バイナリ）を実行して出力を確認。未確認項目は報告に明記する。

- [ ] **Step 6: Commit**
  ```bash
  git add src/export src/core/Model.h WinMain.cpp ModelTest.vcxproj
  git commit -m "FBX エクスポータを分離して ExportFbx を実装し、アプリの SAVE FBX を公開 API へ載せ替え

Co-Authored-By: Claude Code <noreply@anthropic.com>"
  ```

---

### Task 4: フェーズ3 全体検証

**Files:** なし（検証と必要な最小修正）

- [ ] **Step 1: 4構成ビルド**
  Debug/Release × x64/Win32 を msbuild でビルドし 0 エラーを確認する。新規警告がこのブランチ由来でないことを確認的に記録する。

- [ ] **Step 2: 依存・残存参照チェック**
  ```bash
  git grep -n "MessageBox\|pPC\|pNPC\|g_mPCFlag\|g_mPCMotion\|LoadPCMotion\|LoadNPCMotion\|SyncLegacyMotionsForExport" -- src/export || true
  git grep -n "fbxsdk\|FBXSDK\|libfbxsdk\|FbxExport\|SaveFBX" -- src/core include/ewhm ModelTest.vcxproj || true
  git grep -n "DirectXTex\|DirectX::" -- src/core include/ewhm || true
  git grep -n "saveMQO\|saveX\|SaveFBX\|outputAnimationSet\|OptimizeVertices" -- src/core src/app WinMain.cpp || true
  ```
  期待: `src/export` に UI・アプリグローバル・旧モーション同期への参照がない。`src/core` / `include/ewhm` / `ModelTest.vcxproj` に FBX SDK 依存がない。Core に DirectXTex 参照がない。旧エクスポート関数参照が Core/アプリに残っていない。
  さらに `EwhM_Core.lib` の未解決シンボルにエクスポート系（`saveMQO` / `saveX` / `output*` 等）が含まれないことを dumpbin（Visual Studio の `dumpbin.exe` フルパス、または `lib /LIST` 等）で確認する。確認できない場合は報告に明記する。

- [ ] **Step 3: アプリのチェックリスト（可能な範囲で自動・残りは手動項目として報告）**
  `.\x64\Release\ModelTest.exe` を起動し:
  - PC / NPC 表示・切替（既存機能）
  - SAVE MQO（PC、テクスチャ PNG が出力先に生成される、MQO の向きが表示と一致）
  - SAVE X（PC: Default と他モーション種類、NPC: Default、アニメーションセットが出力される）
  - SAVE FBX（アニメーションあり/なし、ASCII/バイナリ、PC/NPC、テクスチャ PNG）
  - 4面図・表示・モーション等の既存機能に退行がないこと
  モーダルダイアログの自動化が困難な項目は、正直に未確認として報告する。

- [ ] **Step 4: 問題があれば最小修正してコミット**
  見つかった不具合を最小修正し、ビルドとチェックを再実施。コミットメッセージは日本語＋`Co-Authored-By: Claude Code <noreply@anthropic.com>`。

---

## フェーズ3 完了条件

- [ ] `EwhM_Export` 静的 lib が存在し、ModelTest が参照している
- [ ] `include/ewhm/ewhm.h` の `FbxExportOptions` / `ExportFbx` / `ExportMqo` / `ExportX` が実装され、アプリの SAVE MQO/X/FBX が公開 API 経由で動作する
- [ ] Export ライブラリ内に `MessageBox`・アプリグローバル・旧モーション読込（`LoadPCMotion` / `LoadNPCMotion` / `SetMotionName`）がない
- [ ] `EwhM_Core` は FBX SDK / DirectXTex / UI に依存せず、`EwhM_Export` のみが FBX SDK / DirectXTex に依存する（ModelTest は 4面図 PNG 用に DirectXTex を維持）
- [ ] アニメーション出力は指定 `MotionSet` のライブラリを読み取り専用で使用し、未読込時は失敗 Result を返す
- [ ] x64 Debug/Release（最終的には Win32 も）でビルドでき、SAVE 各形式と既存チェックリストが通る（未確認の目視項目は明記）
