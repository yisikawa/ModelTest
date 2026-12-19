# EwhM ライブラリ化 フェーズ2（Core 切り出し・AppRenderer・アプリ載せ替え）Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 設計書の移行フェーズ2を実装する。`EwhM_Core` 静的 lib を新設し、それまで単一アプリに同居していたモデルデータ層を公開 API（`EngineConfig` / `ModelAsset` / `ModelInstance` / `AnimationPlayer` / `Scene`）の裏に移す。DX11 レンダラは ModelTest アプリ内の `AppRenderer`（`src/app/render/`）へ再編し、公開 API だけを使って複数インスタンスを描画する。ModelTest アプリのモデル読込・再生・描画を新 API へ載せ替える。

**Architecture:** Core 内部クラス（`CModel` / `CPC` / `CNPC` / `CMesh` など）は `src/core/` に移し、公開ヘッダ（`include/ewhm/ewhm.h`）には Pimpl 越しの API のみを露出する。`ModelAsset` は不変のモデルデータ（ボーン・メッシュ・テクスチャ・モーション種類別ライブラリ）を保持し、`ModelInstance` がインスタンスごとのポーズ状態・再生状態・スキン行列を持つ。`AppRenderer` は GPU リソースを `ModelAsset` 単位のキャッシュ（`weak_ptr`）で管理し、シェーダーは既存のまま。

**Tech Stack:** C++17 / DirectX 11 / HLSL / MSBuild (v143) / FBX SDK 2020.2.1 / DirectXTex (NuGet)

**この計画の範囲:** 移行フェーズ2のみ（フェーズ3 Export / フェーズ4 Scenario・samples / フェーズ5 仕上げは別計画）。
**前提:** フェーズ1（90d9d54..8c71c33）完了済み。設計書 [../specs/2026-12-18-ewhm-library-redesign-design.md](../specs/2026-12-18-ewhm-library-redesign-design.md) の「移行フェーズ 2」「Core 設計」「アプリ内レンダラ」「アプリ（ModelTest）」に従う。

## Global Constraints

- ビルド検証は必ず msbuild を使用する（ユーザー指示）。msbuild は PATH に無いためフルパスを使う:
  `& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`
  （Debug x64 も各タスクで確認。最終検証は Win32 も含む4構成）
- テストフレームワークは導入しない。各タスクの自動検証はビルド成功、機能検証はアプリ起動による目視。
- アプリはリポジトリルートを作業ディレクトリにして `.\x64\Release\ModelTest.exe` を起動する（hlsl / toon_ramp.bmp / List / .ini を相対パスで参照）。
- 対象は x64（Debug/Release）。Win32 構成もビルド設定を揃える。
- 各タスク終了時点で `ModelTest.exe` がビルドでき、起動・既存機能が動作すること。
- `EwhM_Core` の最終形は Windows SDK と DirectXMath（`include/ewhm/DxMath.h`）のみに依存し、d3d11 / FBX SDK / DirectXTex / UI に依存しない。
- 公開ヘッダ `include/ewhm/ewhm.h` は内部クラス（`CModel` 等）と d3d11 型を露出しない。
- コメント・コミットメッセージは日本語。コミット末尾に `Co-Authored-By: Claude Code <noreply@anthropic.com>`。
- 行番号は計画作成時点（HEAD 8c71c33）のもの。編集でずれた場合は関数名・文字列を目印にする。
- 未コミットの docs ファイル（設計書・計画書・使用ガイド）には触れず、コミットに含めない。

---

### Task 1: 公開ヘッダ `include/ewhm/` の作成と `DxMath.h` の移動

**Files:**
- Create: `include/ewhm/ewhm.h`
- Move: `DxMath.h` → `include/ewhm/DxMath.h`
- Modify: `Dx.h`, `Render.h`, `Model.h`（`DxMath.h` → `ewhm/DxMath.h`）
- Modify: `ModelTest.vcxproj`（`include` をインクルードパスに追加、`DxMath.h` の ClInclude を更新）

**Interfaces:**
- Consumes: なし
- Produces: `ewhm::EngineConfig`, `ewhm::Result`, `ewhm::LogLevel`, `ewhm::LogCallback`, `ewhm::Dno`, `ewhm::ParseDno`, `ewhm::FormatDno`, `ewhm::Transform`, `ewhm::PcLoadout`, `ewhm::NpcDef`, `ewhm::MotionSet`, `ewhm::SkinVertex`, `ewhm::Topology`, `ewhm::SubsetView`, `ewhm::MeshView`, `ewhm::TextureFormat`, `ewhm::TextureView`, `ewhm::ModelAsset`, `ewhm::PlayOptions`, `ewhm::AnimationPlayer`, `ewhm::ModelInstance`, `ewhm::Scene` の宣言（実装は Task 3）。

- [ ] **Step 1: ディレクトリを作成し `DxMath.h` を移動**

```bash
mkdir -p include/ewhm
git mv DxMath.h include/ewhm/DxMath.h
```
`Dx.h`, `Render.h`, `Model.h` の `#include "DxMath.h"` を `#include "ewhm/DxMath.h"` に変更する。`Model.h` には `#include <windows.h>` も追加する（`Dx.h` 経由に依存しないため）。

- [ ] **Step 2: `include/ewhm/ewhm.h` を作成**

```cpp
#pragma once
#include <cstdint>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "DxMath.h"

namespace ewhm {

// ---- 共通 ----
enum class LogLevel { Info, Warning, Error };
using LogCallback = std::function<void( LogLevel, const char* )>;

struct EngineConfig {
    std::string ffxiDir;          // FFXI のインストール先（ROM\ 等の親。必須）
    std::string listDir;          // List フォルダ（List/Original/... のオリジナルパーツ解決に使用）
    std::string meshRedirectPath; // DAT パスの "ROM" 以前を差し替える置換先（空なら置換しない）
    std::string texRedirectPath;  // テクスチャ用の同上（空なら置換しない）
    LogCallback onLog;
};

struct Result {
    bool ok = true;
    std::string message;
};

// ---- 識別子・設定 ----
// DAT 番号: ROM 種別 * 0x10000 + ディレクトリ * 0x80 + ファイル番号
using Dno = uint32_t;
bool        ParseDno( std::string_view text, Dno* out );   // "ROM-dir-file" 形式
std::string FormatDno( Dno dno );

struct Transform {
    D3DXVECTOR3 pos{ 0.f, 0.f, 0.f };
    float rotY = 0.f;       // 度
    float scale = 1.f;
};

struct PcLoadout {
    int type = 0;           // 種族番号 0-7（ヒュム♂, ヒュム♀, エル♂, エル♀, タル♂, タル♀, ミスラ, ガルカ）
    Dno race = 0, face = 0, head = 0, body = 0;
    Dno hands = 0, legs = 0, feet = 0;
    Dno weaponR = 0, weaponL = 0, weaponRanged = 0;   // 0 は未装備
};

struct NpcDef {
    Dno body = 0;
};

// モーション種類（現行の g_mPCMotion に対応）。NPC は Default のみ
enum class MotionSet { Default, Battle, Emote, WeaponSkill };

// ---- 描画用データ（読み取り専用ビュー。ポインタは ModelAsset の寿命の間有効） ----
struct SkinVertex {                // 既存 CUSTOMVERTEX と同一レイアウト（40 バイト）
    D3DXVECTOR3 pos;               // バインドポーズ焼き込み済みのモデル空間座標
    float       weight;            // このボーンの重み
    uint32_t    boneIndex;         // メッシュ内ボーン番号（MeshView::boneTable で引く）
    D3DXVECTOR3 normal;
    float       u, v;
};

enum class Topology { TriangleList, TriangleStrip };

struct SubsetView {
    Topology topology;
    uint32_t indexStart, indexCount;
    int      texture;              // ModelAsset::GetTexture の番号。-1 はテクスチャなし
};

struct MeshView {
    const SkinVertex* vertices1;
    const SkinVertex* vertices2;
    uint32_t          vertexCount;
    const uint16_t*   indices;
    uint32_t          indexCount;
    const uint16_t*   boneTable;   // メッシュ内ボーン番号 → モデルボーン番号
    uint32_t          boneTableCount;
    bool              mirrored;    // ミラーメッシュ（カリング方向を反転して描く）
    std::vector<SubsetView> subsets;
};

enum class TextureFormat { BC1, BC2, BGRA8 };

struct TextureView {
    const char*    name;
    int            width, height;
    TextureFormat  format;
    const uint8_t* pixels;
    size_t         size;
};

class ModelAsset {
public:
    ~ModelAsset();
    static std::shared_ptr<ModelAsset> LoadPC( const EngineConfig&, const PcLoadout&, Result* );
    static std::shared_ptr<ModelAsset> LoadNPC( const EngineConfig&, const NpcDef&, Result* );
    // 指定種類のモーションを読み込む（読込済みなら何もしない）。Play からも自動で呼ばれる
    Result EnsureMotionSet( MotionSet );
    // 指定種類のモーション名一覧（先頭 3 文字、重複なし）。未読込の種類は空を返す（自動では読み込まない）
    std::vector<std::string> GetMotionNames( MotionSet = MotionSet::Default ) const;
    int GetBoneCount() const;

    int         GetMeshCount() const;
    MeshView    GetMesh( int index ) const;
    int         GetTextureCount() const;
    TextureView GetTexture( int index ) const;

private:
    struct Impl;
    explicit ModelAsset( std::unique_ptr<Impl> impl );
    std::unique_ptr<Impl> m_impl;
    friend class ModelInstance;
    friend class AnimationPlayer;
    friend class Scene;
    friend struct InternalAccess;
};

// ---- インスタンス・アニメーション ----
struct PlayOptions {
    MotionSet set   = MotionSet::Default;
    bool      loop  = false;
    float     speed = 1.0f;   // 1.0 = 現行アプリの再生速度
};

class AnimationPlayer {
public:
    ~AnimationPlayer();
    bool Play( std::string_view motionName, const PlayOptions& = {} );
    void Stop();
    void Seek( double seconds );
    void Advance( double dt );
    void SetSpeed( float speed );
    double GetTime() const;
    double GetDuration() const;
    bool IsPlaying() const;

private:
    struct Impl;
    explicit AnimationPlayer( std::unique_ptr<Impl> impl );
    std::unique_ptr<Impl> m_impl;
    friend class ModelInstance;
};

class ModelInstance {
public:
    ~ModelInstance();
    Transform transform;
    AnimationPlayer& animation();
    const std::shared_ptr<ModelAsset>& GetAsset() const;
    void SetVisible( bool visible );
    bool IsVisible() const;
    const std::vector<D3DXMATRIX>& GetSkinMatrices() const;
    D3DXMATRIX GetWorldMatrix() const;   // transform から算出
    bool GetBoneBounds( D3DXVECTOR3* outMin, D3DXVECTOR3* outMax ) const;

private:
    struct Impl;
    explicit ModelInstance( std::unique_ptr<Impl> impl );
    std::unique_ptr<Impl> m_impl;
    friend class Scene;
    friend class AnimationPlayer;
};

class Scene {
public:
    Scene();
    ~Scene();
    ModelInstance& AddInstance( std::shared_ptr<ModelAsset>, const Transform& );
    void RemoveInstance( ModelInstance& );
    void ReplaceAsset( ModelInstance&, std::shared_ptr<ModelAsset> );
    void Update( double dt );
    const std::vector<ModelInstance*>& GetInstances() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace ewhm
```

- [ ] **Step 3: `ModelTest.vcxproj` を更新**

- 各構成の `<IncludePath>` の先頭（FBX SDK パスより前）に `$(ProjectDir)include;` を追加する。
- `ClInclude Include="DxMath.h"` を `ClInclude Include="include\ewhm\DxMath.h"` に、`ClInclude Include="include\ewhm\ewhm.h"` を追加する。

- [ ] **Step 4: ビルド確認**

Run: `msbuild ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`（PowerShell からはフルパス指定）
Expected: 0 エラー。

- [ ] **Step 5: Commit**

```bash
git add include/ewhm/ewhm.h include/ewhm/DxMath.h Dx.h Render.h Model.h ModelTest.vcxproj
git commit -m "公開ヘッダ include/ewhm/ewhm.h を作成し、DxMath.h を include/ewhm へ移動

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 2: `EwhM_Core` プロジェクトの新設、Core ソースの移動、`EngineConfig` によるパス設定

**Files:**
- Create: `src/core/EwhM_Core.vcxproj`
- Move: `Model.h`, `Model.cpp`, `Model_Mesh.cpp`, `Model_Anim.cpp`, `Model_Common.cpp` → `src/core/`
- Delete: `ModelConfig.h`, `ModelConfig.cpp`
- Create: `src/core/PathUtil.h`, `src/core/PathUtil.cpp`（旧 ModelConfig の GetFileNameFromDno / convert_path を `EngineConfig` 受け取りに変更）
- Create: `src/core/ApiCommon.cpp`（`ParseDno` / `FormatDno` の実装）
- Modify: `ModelTest.sln`（EwhM_Core プロジェクト追加）
- Modify: `ModelTest.vcxproj`（Core ソースを ClCompile から外し `<ProjectReference>` を追加、IncludePath に `src/core` と `.` を追加）
- Modify: `Model.h`, `Model.cpp`, `Model_Common.cpp`, `Model_Mesh.cpp`, `WinMain.cpp`, `Render.cpp`, `SaveFile.cpp`, `FbxExport.cpp`（include と設定受け渡し）

**Interfaces:**
- Consumes: Task 1 の `ewhm::EngineConfig` / `ewhm::Dno` / `ewhm::ParseDno` / `ewhm::FormatDno`
- Produces:
  - `bool GetFileNameFromDno( char* filename, size_t filenameSize, DWORD dno, const ewhm::EngineConfig& cfg );`（`src/core/PathUtil.h`）
  - `bool convert_path( char* path, size_t pathSize, const char* newBase );`（同上）
  - `void CData::SetEngineConfig( const ewhm::EngineConfig* cfg );`（内部）
  - `EwhM_Core.lib` 静的ライブラリ（この時点では旧 GPU コードを内包し、Dx.cpp の関数はアプリ側リンクで解決される過渡状態）

- [ ] **Step 1: `src/core/EwhM_Core.vcxproj` を作成**

ModelTest.vcxproj を元に、`ConfigurationType=StaticLibrary` の最小プロジェクトを作る。全4構成（Debug/Release × Win32/x64）を定義し:
- `<PlatformToolset>v143</PlatformToolset>`、`<CharacterSet>MultiByte</CharacterSet>`
- ClCompile: `<LanguageStandard>stdcpp17</LanguageStandard>`、`<AdditionalOptions>%(AdditionalOptions) /utf-8 /FS</AdditionalOptions>`、Debug は `_DEBUG;_LIB`、Release は `NDEBUG;_LIB`、`<ExceptionHandling>Sync</ExceptionHandling>`
- IncludePath: `$(ProjectDir)..\..\include;$(ProjectDir)..\..;$(ProjectDir);$(IncludePath)`（過渡的にルートの `Dx.h` / `Render.h` を参照するため `..\..` を含める）
- OutDir/IntDir: `$(SolutionDir)$(Platform)\$(Configuration)\core\` など衝突しない場所（`$(ProjectDir)obj\$(Platform)\$(Configuration)\` でも可）
- ClInclude: `Model.h`, `PathUtil.h`
- ClCompile: `Model.cpp`, `Model_Mesh.cpp`, `Model_Anim.cpp`, `Model_Common.cpp`, `PathUtil.cpp`, `ApiCommon.cpp`

ModelTest.sln に EwhM_Core.vcxproj を追加（GUID を新規生成し、4構成の ActiveCfg/Build.0 を設定）。

- [ ] **Step 2: Core ソースを移動し、ビルド設定を更新**

```bash
mkdir -p src/core
git mv Model.h Model.cpp Model_Mesh.cpp Model_Anim.cpp Model_Common.cpp src/core/
git rm ModelConfig.h ModelConfig.cpp
```
ModelTest.vcxproj から上記5つの ClCompile/ClInclude を削除し、`<ProjectReference Include="src\core\EwhM_Core.vcxproj"><Project>{GUID}</Project></ProjectReference>` を追加。ModelTest の IncludePath に `$(ProjectDir)src\core;` を追加（FbxExport.cpp / SaveFile.cpp が内部ヘッダ `Model.h` を一時参照するため）。ModelTest の ClCompile から `ModelConfig.cpp` を削除、ClInclude から `ModelConfig.h` を削除。

- [ ] **Step 3: `src/core/PathUtil.h/.cpp` を作成**

PathUtil.h:
```cpp
#pragma once
#include <cstddef>
#include "ewhm/ewhm.h"

bool GetFileNameFromDno( char* filename, size_t filenameSize, DWORD dno, const ewhm::EngineConfig& cfg );
bool convert_path( char* path, size_t pathSize, const char* newBase );
```
PathUtil.cpp は現在の `ModelConfig.cpp` の実装を移す。変更点:
- `ModelConfig` → `ewhm::EngineConfig`、`cfg.listDir` / `cfg.ffxiDir` は同じフィールド名。
- `#define _CRT_SECURE_NO_WARNINGS` を先頭に追加。
- `g_modelConfig` の定義を削除。
- 返り値の `snprintf` 切り詰めチェックを追加（`n < 0 || (size_t)n >= filenameSize` なら `false` を返す）。

- [ ] **Step 4: `ApiCommon.cpp` に `ParseDno` / `FormatDno` を実装**

`include/ewhm/ewhm.h` の宣言に対応する実装を `src/core/ApiCommon.cpp` に書く:
```cpp
#include <windows.h>
#include "ewhm/ewhm.h"
#include <cstdio>
#include <string>

namespace ewhm {

bool ParseDno( std::string_view text, Dno* out )
{
    if ( !out ) return false;
    int type = 1, dir = -1, file = -1;
    const std::string s( text );
    // "ROM-dir-file" または "dir-file" 形式（List/*.lst の先頭列と同じ）
    if ( sscanf( s.c_str(), "%d-%d-%d", &type, &dir, &file ) == 3 ) {
    } else {
        type = 1;
        if ( sscanf( s.c_str(), "%d-%d", &dir, &file ) != 2 ) return false;
    }
    if ( dir < 0 || file < 0 || type < 0 ) return false;
    *out = (Dno)( (DWORD)type * 0x10000 + (DWORD)dir * 0x80 + (DWORD)( file % 0x80 ) );
    return true;
}

std::string FormatDno( Dno dno )
{
    char buf[32];
    snprintf( buf, sizeof(buf), "%u-%u-%u",
              (unsigned)HIWORD( dno ), (unsigned)( LOWORD( dno ) / 0x80 ), (unsigned)( LOWORD( dno ) % 0x80 ) );
    return buf;
}

} // namespace ewhm
```

- [ ] **Step 5: 内部モデルクラスに設定ポインタを追加**

`Model.h` の `CData` に追加:
```cpp
protected:
	// フェーズ2: パス解決設定（ModelAsset が所有する EngineConfig を指す）
	const ewhm::EngineConfig* m_pConfig = nullptr;
public:
	virtual void SetEngineConfig( const ewhm::EngineConfig* cfg ) { m_pConfig = cfg; }
```
`Model.h` は `#include "ewhm/ewhm.h"` を include する。`Model.cpp`:
- 無名の `ResolveDno` テンプレートフリー関数を削除し、`CModel` のメンバーに変更:
```cpp
template <size_t N>
bool ResolveDno( char (&out)[N], DWORD dno ) const
{
	return GetFileNameFromDno( out, N, dno, *m_pConfig );
}
```
- `Model.cpp` / `Model_Common.cpp` の `g_modelConfig` 参照を `m_pConfig->meshRedirectPath` / `m_pConfig->texRedirectPath` に置換し、`#include "ModelConfig.h"` を `#include "PathUtil.h"` に変更。
- `Model_Common.cpp` から `g_mPCMotion` の定義（`int g_mPCMotion = 0;`）を削除する（アプリ側の `WinMain.cpp` に `int g_mPCMotion = 0;` を移す）。

- [ ] **Step 6: 旧アプリ経路に設定を渡す（ビルド維持）**

`WinMain.cpp`:
- `#include "ModelConfig.h"` を `#include "ewhm/ewhm.h"` に変更、`ModelConfig g_modelConfig` 設定箇所を `ewhm::EngineConfig g_engineConfig;` の構築に変更（`ffxiDir` / `listDir` / `meshRedirectPath` / `texRedirectPath` は同じ値を代入）。
- `int g_mPCMotion = 0;` を追加（旧 extern はそのまま）。
- `Render.cpp` の `InitRender()` で `pPC = new CPC;` / `pNPC = new CNPC;` の直後に `pPC->SetEngineConfig(&g_engineConfig); pNPC->SetEngineConfig(&g_engineConfig);` を追加する（`g_engineConfig` を `extern ewhm::EngineConfig g_engineConfig;` で参照）。

`SaveFile.cpp` / `FbxExport.cpp` の `#include "Model.h"` は IncludePath 追加で解決される。

- [ ] **Step 7: ビルド・起動確認**

Release x64 / Debug x64 でビルドし、0 エラー。アプリを起動して PC モデルが従来どおり表示されることを確認する。

- [ ] **Step 8: Commit**

```bash
git add -A src/core include/ewhm ModelTest.sln ModelTest.vcxproj WinMain.cpp Render.cpp SaveFile.cpp FbxExport.cpp
git commit -m "EwhM_Core 静的ライブラリを新設し、モデルデータ層を src/core へ移動して EngineConfig を渡す形に変更

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 3: Core のアセット/インスタンス分離、モーション種類別ライブラリ、公開 API の実装

**Files:**
- Modify: `src/core/Model.h`, `src/core/Model.cpp`, `src/core/Model_Mesh.cpp`, `src/core/Model_Anim.cpp`, `src/core/Model_Common.cpp`
- Create: `src/core/EwhMCoreApi.cpp`
- Modify: `src/core/EwhM_Core.vcxproj`（`EwhMCoreApi.cpp` 追加）
- Modify: `SaveFile.cpp`, `FbxExport.cpp`（`D3D11_PRIMITIVE_TOPOLOGY` → `ewhm::Topology`）
- Create: `src/core/InternalAccess.h`

**Interfaces:**
- Consumes: Task 1–2 の `EngineConfig` / PathUtil / `CModel` 群
- Produces: `ewhm.h` の公開 API すべての実装:
  - `ModelAsset::LoadPC/LoadNPC/EnsureMotionSet/GetMotionNames/GetBoneCount/GetMesh/GetTexture`
  - `AnimationPlayer::Play/Stop/Seek/Advance/SetSpeed/GetTime/GetDuration/IsPlaying`
  - `ModelInstance::animation/GetAsset/SetVisible/IsVisible/GetSkinMatrices/GetWorldMatrix/GetBoneBounds`
  - `Scene::AddInstance/RemoveInstance/ReplaceAsset/Update/GetInstances`
  - `InternalAccess`（`CModel* InternalAccess::GetModel(const ModelAsset&)`、`const EngineConfig& GetConfig(const ModelAsset&)` 等、アプリの旧 Export 経路用の過渡的内部アクセサ）

**実装仕様（必ずこの挙動にする）:**

1. **Topology 化**
   - `CStream::m_PrimitiveType` の型を `ewhm::Topology` にする（`D3D11_PRIMITIVE_TOPOLOGY` を廃止）。`SetData` / `GetPrimitiveType` の型も `ewhm::Topology`。`Model_Mesh.cpp` の `LoadMesh` で `D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP` → `ewhm::Topology::TriangleStrip`、`..._TRIANGLELIST` → `TriangleList`。
   - `Model.cpp` の Rendering/ShadowRendering 内の `IASetPrimitiveTopology` では Topology を D3D11 の値へ変換して渡す。`indexCount` 計算の分岐も Topology で判定。
   - `SaveFile.cpp` / `FbxExport.cpp` / `Model.cpp` の `D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP` 比較をすべて `ewhm::Topology::TriangleStrip` に置換する（`D3D11_PRIMITIVE_TOPOLOGY_*` の残存ゼロにする。`#include <d3d11.h>` は SaveFile/FbxExport ではまだ必要に応じて残してよいが、Core のヘッダからは除去）。

2. **モーション種類別ライブラリ**
   - `CModel` に `CList m_motionSets[4];`（インデックスは `MotionSet` の順: 0 Default, 1 Battle, 2 Emote, 3 WeaponSkill）を追加。CList のコンストラクタ/デストラクタで初期化・解放されることを確認し、`~CModel` で各リストを解放する。
   - 既存の `LoadMotionFromFile(char*)` / `LoadDefaultMotion()` / `LoadPCMotion(int)` のロジックを、出力先 `CList& dest` を取る内部関数に一般化する:
     - `HRESULT LoadMotionFromFileTo( char* FileName, CList& dest );`
     - `bool LoadDefaultMotionTo( CList& dest );`
     - `bool LoadPCMotionTo( int motionType, CList& dest );`（基本モーション＋ motionType に応じた追加分を dest へ。switch の中身は現行 `LoadPCMotion` と同一。Default(0)/Battle(1)/Emote(2)/WS(3) の内容は現行どおり＝case 1/2 のみ追加あり、case 3 は基本のみ）
     - 既存 `LoadMotionFromFile` / `LoadDefaultMotion` / `LoadPCMotion(int)` は、`m_motions` と `m_MotionArray` を使う旧経路（アプリの SaveFile/FbxExport が使う）として残し、内部で `*To(..., m_motions)` を呼ぶ形にする。
   - NPC 用: `LoadNPCMotionTo( CList& dest )` を追加（現行 `LoadNPCMotion` は `GetFileNameFromDno(GetBody())` で `LoadMotionFromFile` し `SetMotion3FromList`。To 版は `LoadMotionFromFileTo(file, dest)` まで）。旧 `LoadNPCMotion` は残す。
   - `bool EnsureMotionSetLoaded( ewhm::MotionSet set )`（`CModel` の仮想メソッド）:
     - 既に `m_motionSets[idx]` が読込済み（`bool m_motionSetLoaded[4]`）なら true。
     - PC: `LoadPCMotionTo((int)set, m_motionSets[idx])`（Default=0 を基本モーションとして含む。Design: 種類ごとの内容は基本＋追加分）。
     - NPC: Default のみ `LoadNPCMotionTo(m_motionSets[0])`、他は false。
     - 既存の `m_motionSets` 以外（`m_motions`）には触れない。
   - `CModel::ApplyMotionFromSet( ewhm::MotionSet set, const char* motionName, CMotionElement* motionArray )`:
     - `m_motionSets[idx]` を走査し、`strncmp(motionName, frame->m_Name, 3) == 0` の全フレームについて、各要素を `motionArray[boneNo].CopyMotionElement(elem)` する（現行 `SetMotion3FromList(0, ...)` と同じ。Type==0 はコピー）。見つかったら true。呼び出し前に `motionArray[0..127].InitData()` を 128 個すべてリセットする。
   - モーション名一覧 `GetMotionNamesFromSet( ewhm::MotionSet set )`: `m_motionSets[idx]` を走査し先頭 3 文字を重複なく出現順に列挙。
   - `CMotionElement::InitData()` が 128 個すべてに対して安全に呼べること（`nullptr` 初期化など）を確認する。

3. **アセット/インスタンス状態の分離**
   - `Model.h` に内部構造体を追加:
     ```cpp
     struct CModelPoseState {
         D3DXMATRIX     m_boneWorld[128];    // アセットルート変換込みのボーンワールド
         CMotionElement m_motionArray[128];  // アクティブモーション
         float          m_timeInternal = 0.f; // 内部単位（秒×3000）
         CModelPoseState();
         ~CModelPoseState();
     };
     ```
   - `CModel` に、アセットの状態を変えずにインスタンス状態でポーズを評価するメソッドを追加:
     - `void EvaluatePose( CModelPoseState& st ) const;`
       現行 `DynamicTransform`（`m_Bones[i].m_mTransform * m_MotionArray[i].GetMotionMatrix(m_Time, &m_Bones[i].m_mTransform)` → 親の `m_mWorld` 乗算 → 最後に全ボーンへ `m_mRootTransform` 乗算）と同じ計算を、アセットの `m_Bones` の `m_mTransform`/`m_mParent`/`m_mRootTransform` と `st.m_motionArray` を使って `st.m_boneWorld[i]` に書く。`m_Bones[i].m_mWorld` は変更しない。
     - `void ComputeBindPose( CModelPoseState& st ) const;`
       バインドポーズのワールド行列（`InitialTransform()` 直後の `m_Bones[i].m_mWorld`）に `m_mRootTransform` を掛けたものを `st.m_boneWorld[i]` に入れる。`st.m_motionArray` は全 `InitData()`。
     - 既存 `DynamicTransform()` は従来どおり `m_Bones[i].m_mWorld` を更新する（旧レンダラ/Export 用に残す）。
   - `ModelInstance::Impl` が持つもの:
     ```cpp
     std::shared_ptr<ModelAsset> asset;
     bool visible = true;
     CModelPoseState state;
     std::vector<D3DXMATRIX> skinMatrices;
     AnimationPlayer player;
     ```
     - 生成時に asset モデルの `ComputeBindPose(state)` を実行し、`skinMatrices` を計算（`m_Bones[i].m_mInvTrans * state.m_boneWorld[i]`、i=0..m_nBone-1）。
     - `UpdatePose()`: `assetModel->EvaluatePose(state)` → `skinMatrices[i] = m_mInvTrans * state.m_boneWorld[i]` を再計算。
     - `GetSkinMatrices()` は `skinMatrices` 参照を返す。
     - `GetWorldMatrix()`: `transform` から `S * R_y * T`（`D3DXMatrixScaling * D3DXMatrixRotationY(rotY * PI/180) * D3DXMatrixTranslation`）を返す。
     - `GetBoneBounds`: `m_nBone <= 0` なら false。全ボーンの `state.m_boneWorld[i]` の平行移動成分を `GetWorldMatrix()` で変換し min/max を返す（余白なし）。
   - `AnimationPlayer::Impl`: `ModelInstance::Impl*` を持ち、現在セット、モーション名、ループ、速度、playing、`durationInternal` を保持。
     - `Play(name, opt)`: asset の `EnsureMotionSet(opt.set)` → motionArray 128 個を `InitData()` → `ApplyMotionFromSet`（失敗なら false）→ `durationInternal` = 配列 128 個の `GetFinalTime()` 最大値 → time=0、speed/loop 保存、playing=true、ポーズ評価して skin 更新、true。
     - `Stop()`: playing=false（時刻・ポーズ維持）。
     - `Seek(seconds)`: `internal = seconds * 3000`。loop かつ duration>0 なら正の `fmod`、非 loop なら `[0, duration]` にクランプ。即時ポーズ評価。
     - `Advance(dt)`: playing なら `internal += dt * 3000 * speed`。loop かつ duration>0 なら正の `fmod`、非 loop なら duration にクランプ。時間が変わったフレームはポーズ評価して skin 更新。
     - `SetSpeed(speed)`: 保存。`GetTime() = internal / 3000`、`GetDuration() = durationInternal / 3000`、`IsPlaying()`。
   - `Scene::Impl`: `std::vector<std::unique_ptr<ModelInstance>> owned; std::vector<ModelInstance*> ptrs;`
     - `AddInstance`: インスタンス生成・transform 設定・追加して参照を返す。
     - `RemoveInstance`: 一致するものを ptrs と owned から削除（存在しなければ何もしない）。
     - `ReplaceAsset`: 旧 AnimationPlayer の状態（セット・名前・内部時刻・loop・speed・playing）を取得 → asset 差し替え・state 再構築。`newAsset->EnsureMotionSet(set)` を試し、同名モーションがあれば `ApplyMotionFromSet` で適用し同じ内部時刻（loop は duration で剰余）・速度・ループ・playing を復元、無ければ `ComputeBindPose` に戻し playing=false。transform・visible は維持。ポーズ再評価。
     - `Update(dt)`: 全インスタンスの `animation().Advance(dt)` を呼ぶ。

4. **ModelAsset の実装（`EwhMCoreApi.cpp`）**
   - `ModelAsset::Impl`:
     ```cpp
     ewhm::EngineConfig config;        // 値コピー
     std::unique_ptr<CPC>  pc;
     std::unique_ptr<CNPC> npc;
     CModel* model = nullptr;          // pc.get() または npc.get()
     bool isPC = false;
     std::vector<CMaterial*> textures;          // GetTexture 用（有効なテクスチャデータを持つもの）
     std::unordered_map<const CMaterial*, int> textureIndex;
     ```
   - `LoadPC(cfg, loadout, result)`:
     1. `Impl` を `unique_ptr` で確保（`config` のアドレスを安定させるため、`Impl` を作ってから `SetEngineConfig(&impl->config)` を設定）。`CPC` 生成。`SetType(loadout.type)`、`SetRace` 等の全セッター（`PcLoadout` の 0 は未装備値としてそのまま渡す。既存セッターの挙動を確認し合わせる）。
     2. 現行 `InitRender` の PC 初期化相当: `InitTransform()`、`MirrorY()`、`GetWorldPosition(Pos); Post=Pos; Translation(0, Post.y - Pos.y, 0)`、`LoadPCParts()`、`InitialTransform()`、`ConvertMesh()`。
     3. `LoadPCParts()` 後、Asset の Default モーションを `EnsureMotionSetLoaded(MotionSet::Default)` で `m_motionSets[0]` へ読み込む。`LoadPCParts` が false なら失敗 Result。
     4. `m_Materials` を走査し `GetTextureData().format != CPUTextureFormat::None` のマテリアルを出現順に `textures` / `textureIndex` へ登録。
     5. `result->ok=true`、`std::shared_ptr<ModelAsset>` を返す。失敗時は null、《`result->ok=false; result->message=...`》、`onLog` にも通知。
   - `LoadNPC(cfg, npc, result)`:
     1. `CNPC` 生成、`SetEngineConfig`、`SetBody(npc.body)`。
     2. 現行 `InitRender` の NPC 相当（`InitTransform()`、`MirrorY()`、`Translation(0, Post.y - Pos.y, 0)` 相当、`LoadNPC()`、`InitialTransform()`、`ConvertMesh()`）。既存コードの変換と同一結果になるようにする。
     3. `EnsureMotionSetLoaded(Default)`（NPC は Default のみ）。`LoadNPC()` 内で旧 `LoadMotionFromFile` が `m_motions` へも読み込むが、種類別リストとは独立。
     4. textures 構築、返却。
   - `GetMesh(index)`:
     - `m_Meshs` を先頭から数え、index 番目の `CMesh*` から `MeshView` を構築。
     - `vertices1 = reinterpret_cast<const SkinVertex*>(mesh->m_pCPUVertices); vertices2 = ...m_pCPUVertices2; vertexCount = mesh->m_NumVertices; indices = mesh->m_pCPUIndices; indexCount = mesh->m_NumIndex; boneTable = mesh->m_pBoneTbl; boneTableCount = mesh->m_mBoneNum; mirrored = mesh->m_FlipFlag;`
     - `static_assert(sizeof(CUSTOMVERTEX) == sizeof(SkinVertex) && sizeof(CUSTOMVERTEX) == 40);` を置く。
     - `subsets`: `mesh->m_Streams` を走査。表示判定 `model->IsPC() && dispLevel != 0 && dispLevel < mesh->GetDispCheck()` は除外。`SubsetView{ pStream->m_PrimitiveType, GetIndexStart(), (TriangleStrip ? GetFaceCount()+2 : GetFaceCount()*3), textureIndexにあるならその番号、無ければ -1 }`。index 範囲外は空の MeshView。
   - `GetTexture(index)`: `TextureView{ mat->m_Name, data.width, data.height, data.format, data.pixels.data(), data.pixels.size() }`。範囲外は `{nullptr,0,0,TextureFormat::BGRA8,nullptr,0}`。
   - `EnsureMotionSet(set)`: `model->EnsureMotionSetLoaded(set)` の結果を `Result` で返す（NPC で Default 以外は失敗 Result）。
   - `GetMotionNames(set)`: `model->GetMotionNamesFromSet(set)`。
   - `GetBoneCount()`: `model->m_nBone`。
   - `InternalAccess`（`src/core/InternalAccess.h`、アプリの SaveFile/FbxExport 用の過渡的内部ヘッダ）:
     ```cpp
     #pragma once
     #include "ewhm/ewhm.h"
     class CModel;
     struct InternalAccess {
         static CModel* GetModel( const ewhm::ModelAsset& asset );
         static const ewhm::EngineConfig& GetConfig( const ewhm::ModelAsset& asset );
     };
     ```
     `GetModel` は `asset.m_impl->model` を返す（`ModelAsset` の `friend struct InternalAccess;` でアクセス）。`GetConfig` は `asset.m_impl->config` を返す。実装は `EwhMCoreApi.cpp` に置く。

5. **Core 内のグローバル除去（このタスクでできる範囲）**
   - `CModel` に `bool m_isPC = false;` と `bool IsPC() const { return m_isPC; }` を追加。`LoadPC` 側で true、NPC で false を設定（`SetIsPC(bool)` など）。
   - `Model_Mesh.cpp` の `prtVertex` / `prtFace` / `prtMaterialList` 等の `g_mPCFlag` 参照を `CMesh` の `bool m_isPC` メンバー（`LoadMeshFromFile` で `pMesh->SetIsPC(m_isPC)`）に置換。`SaveFile.cpp`/`FbxExport.cpp` は従来どおりアプリ側 `g_mPCFlag` を使う。
   - `Model.cpp`/`Model_Common.cpp`/`Model_Mesh.cpp` から不要なグローバル extern（`g_mPCFlag` など）を削除する。描画コード `Rendering`/`ShadowRendering` はまだ Core に残っており `g_mView` 等を参照するため、Task 6 で除去するまでは `extern` を残してよい。ただし新設する API 実装コードからは描画グローバルを参照しない。
   - `CData::LoadTextureFromFile` はこの時点では CPU データ保持＋GPU 生成のまま（Task 6 で GPU 生成を除去）。`Model.cpp::Rendering` も旧アプリが使うため残す。

6. **ビルド確認**
   - Release x64 / Debug x64 で 0 エラー。アプリは旧経路のまま従来どおり起動・表示できること。

- [ ] **Commit**

```bash
git add -A src/core SaveFile.cpp FbxExport.cpp
git commit -m "Core 内部をアセット/インスタンス分離とモーション種類別ライブラリへ拡張し、公開 API を実装

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 4: `AppRenderer` の作成（Core 公開 API だけを使う参照レンダラ）

**Files:**
- Create: `src/app/render/AppRenderer.h`, `src/app/render/AppRenderer.cpp`
- Modify: `ModelTest.vcxproj`（`src/app/render/AppRenderer.cpp/.h` を追加）

**Interfaces:**
- Consumes: Task 3 の公開 API（`ewhm::Scene`, `ModelInstance`, `ModelAsset`, `MeshView`, `SkinVertex`, `TextureView`, `GetSkinMatrices`, `GetWorldMatrix`, `GetBoneBounds`）
- Produces:
  ```cpp
  namespace app {
  struct Camera {
      D3DXVECTOR3 eye{ 0.f, 1.1f, 3.f }, at{ 0.f, 1.1f, 0.f }, up{ 0.f, 1.f, 0.f };
      float fovY = 0.785398f;
      float nearZ = 0.1f, farZ = 400.f;
  };
  struct Light {
      D3DXVECTOR3 direction{ -0.3f, -1.f, -0.3f }; // 進行方向（正規化して CB へ）
      float diffuse[4]{ 0.8f,0.8f,0.8f,1.f }, ambient[4]{ 0.5f,0.5f,0.5f,1.f }, specular[4]{ 0.5f,0.5f,0.5f,1.f };
  };
  struct RenderOptions {
      bool toon = true, outline = true, doubleSided = false, shadows = true, floorShadow = true;
  };
  class AppRenderer {
  public:
      AppRenderer();
      ~AppRenderer();
      bool Initialize( HWND hwnd, int width, int height );
      void Shutdown();
      bool Resize( int width, int height );
      void Clear( const float clearColor[4] );
      unsigned long Render( ewhm::Scene& scene );
      void Present();
      bool SaveOrthographicViews( ewhm::Scene& scene, const char* outDir );
      int Width() const; int Height() const;
      Camera camera;
      Light  light;
      RenderOptions options;
  private:
      struct Impl;
      std::unique_ptr<Impl> m_impl;
  };
  } // namespace app
  ```
- [ ] **実装内容**

1. Dx.cpp のデバイス/スワップチェーン/MSAA 4x/RTV/DSV/シェーダー/toon_ramp/サンプラー/ラスタライザステート/シャドウマップ/床シャドウ/定数バッファ（CBPerFrame/CBPerObject）/CreateVB/CreateIB のコードを AppRenderer の `Impl` のメンバーへ移す。初期化は `Initialize(HWND, width, height)`（HWND から SwapChain 作成、MSAA 4x、シェーダーは相対パス読み込み）。`Resize` は旧 `ResizeRenderTarget` 相当。`Clear` は ClearRenderTargetView/ClearDepthStencilView 相当。`Present` は `SwapChain->Present(1,0)`。
2. シェーダー入力レイアウト: 既存 `skinning_vs.hlsl` は VB1/VB2 の 2 スロット。`Dx.cpp` の `InitShaders` の InputLayout 定義をそのまま移す。VB ストライドは `sizeof(ewhm::SkinVertex)`（40）。
3. GPU リソースキャッシュ:
   ```cpp
   struct MeshGpu { ID3D11Buffer* vb1; ID3D11Buffer* vb2; ID3D11Buffer* ib; };
   struct AssetGpu {
       std::weak_ptr<ewhm::ModelAsset> asset;
       std::vector<MeshGpu> meshes;
       std::vector<ID3D11ShaderResourceView*> textures;
   };
   std::unordered_map<const ewhm::ModelAsset*, AssetGpu> cache;
   ```
   - 描画時に `const std::shared_ptr<ewhm::ModelAsset>& asset = instance.GetAsset();` からキャッシュを引き、無ければ `GetMeshCount()/GetMesh()` の `MeshView` から VB1/VB2/IB を IMMUTABLE で作成（VB1 = `vertices1` の `vertexCount*40`、VB2 = `vertices2`、IB = `indices` の `indexCount*2`）。`GetTextureCount()/GetTexture()` から SRV を作成（`BC1`→`DXGI_FORMAT_BC1_UNORM`、`BC2`→`BC2_UNORM`、`BGRA8`→`B8G8R8A8_UNORM`。pitch は `TextureView` から計算: BC1 `((w+3)/4)*8`、BC2 `((w+3)/4)*16`、BGRA8 `w*4`）。
   - 毎フレーム描画前に `asset.expired()` のキャッシュを解放・削除する（レンダラは `shared_ptr` を持って延命しない）。
4. `Render(ewhm::Scene& scene)`:
   - 旧 `CModel::Rendering`（Model.cpp:717-847）と `CModel::ShadowRendering`（849-928）と `Render.cpp::UpdateShadowLightMatrices` / `Rendering` の処理を AppRenderer メンバーへ移す。
   - CBPerFrame: `matView`（`camera` から LookAtLH）、`matProj`（PerspectiveFovLH(camera.fovY, width/height, camera.nearZ, camera.farZ)）、`lightDir`（`light.direction` 正規化）、各 light 色、`eyePos`、`matLightView`/`matLightProj`。
   - 可視インスタンス（`IsVisible()`）を `scene.GetInstances()` から集める。
   - シャドウ行列（`options.shadows` 有効時）: 可視インスタンスの `GetBoneBounds(&min,&max)` を全インスタンス分合成（どれも false なら旧フォールバック: `lightPosition = at + 1.5f * (-lightDir)`, `LookAtLH`, Ortho 4x4/0.1/10）。合成後、旧 `UpdateShadowLightMatrices` と同じ余白（maxExt*0.35、最低 0.5）→ 境界球 → `dist = radius + 1.0` → `lightPosition = center + dist * (-lightDir)` → `LookAtLH`（`direction.y` が 0.99 超なら up=(0,0,1)）→ `Ortho(radius*2, radius*2, 0.1, farZ)`（`farZ = dist + radius + max(0,center.y) + 2`）。
   - Shadow パス: 可視インスタンスごとに、メッシュごとに `boneTable` で `skin[boneTable[i]]` をパレットへコピー、`matWorld = GetWorldMatrix()`、VB/IB バインド、`subsets` ごとに `IASetPrimitiveTopology`（Topology を D3D11 の値へ変換）・`DrawIndexed(indexCount, indexStart, 0)`。ラスタライザは `mirrored` で Flipped、両面なら DoubleSided/Flipped（旧と同じ）。シャドウ VS が `matWorld` を掛ける実装か確認（`skinning_vs.hlsl:65` は `mul(bonePos, matWorld)`）。`shadow_vs.hlsl` が掛けていない場合は `matWorld` を掛けるよう更新する（旧は単位行列だったため）。
   - メインパス: 可視インスタンス×メッシュ×サブセット。CBPerObject はメッシュごとに `matWorld = GetWorldMatrix()`、パレットは `skin[boneTable[i]]`。PS は toon/Phong 切替。SRV は `SubsetView::texture` が -1 なら nullptr、それ以外はキャッシュ SRV。輪郭線パスは `options.outline` のとき旧 Rendering 806-838 行相当を Outline VS/PS と前面カリングで実行。両面は `options.doubleSided` でラスタライザ切替。`options.shadows=false` では影なし（シャドウ SRV を白/深度1テクスチャ等で代替するか、PS に影無効を渡す）。
   - 床シャドウ: `options.floorShadow` のとき旧 `RenderFloorShadow` を描画（CBPerFrame は直前の内容）。
   - 描画ポリゴン数を合算して返す。
   - メッシュの `mirrored` と両面の組み合わせは旧 `Model.cpp:773-777` と同じ 4 状態。
5. `SaveOrthographicViews(ewhm::Scene& scene, const char* outDir)`:
   - 旧 `Render.cpp:320-504` を移す。対象は可視インスタンス（通常 1 体）。バインドポーズで描くため、一時的な `ewhm::Scene tmp;` に対象インスタンスのアセット・`Transform` をコピーした新規インスタンスを追加する（`AddInstance` 直後はバインドポーズ）。`options.shadows=false` 相当で影無効、正射影 `orthoSize=2.8f, near=0.1, far=20`、4 方向（front/back/left/right、eye は旧コードと同じ ±5、at は `{0,1.1,0}`）、1024×1024 オフスクリーン RT に描画し横反転 PNG 保存。カメラ・オプションは保存/復元。終了時にメイン RTV/DSV/ビューポートを復元。
6. `AppRenderer.h` に d3d11 型を出さない（`HWND` 用の `<windows.h>` と `ewhm/ewhm.h` は include 可）。Pimpl。`ModelTest.vcxproj` に追加。`Dx.h`/`Render.h` に依存しない。

- [ ] **ビルド確認**
  Release x64 / Debug x64 で 0 エラー（旧 WinMain は旧 Render.cpp を使ったままなので、新ファイルがコンパイルできることの確認）。
- [ ] **Commit**

```bash
git add src/app/render ModelTest.vcxproj
git commit -m "公開 API から描画する AppRenderer を src/app/render に実装

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 5: ModelTest アプリ（WinMain / UI）の新 API・AppRenderer への載せ替え

**Files:**
- Modify: `WinMain.cpp`
- Modify: `Render.cpp`, `Render.h`（残る Camera/Light の初期化・4面図呼び出しの載せ替え）
- Modify: `Dx.h` / `Dx.cpp`（WinMain からの直接呼び出しを AppRenderer 経由に）
- Modify: `ModelTest.vcxproj`

**Interfaces:**
- Consumes: Task 3 の公開 API、Task 4 の `app::AppRenderer`
- Produces: ModelTest アプリが `ewhm::EngineConfig` / `ModelAsset` / `ModelInstance` / `AnimationPlayer` / `Scene` / `AppRenderer` で動作する状態。旧 Export（SaveFile/FbxExport）はアプリ側グローバル `pPC`/`pNPC`/`g_mPCFlag`/`g_mPCMotion` を経由して従来どおり動作（フェーズ3で Export API に置き換えるまでの過渡措置）。

**実装仕様:**

1. **アプリ状態**
   - `WinMain.cpp` に追加:
     ```cpp
     ewhm::Scene g_scene;
     std::shared_ptr<ewhm::ModelAsset> g_pcAsset, g_npcAsset;
     ewhm::ModelInstance* g_pcInst = nullptr;
     ewhm::ModelInstance* g_npcInst = nullptr;
     ewhm::PcLoadout g_pcLoadout;
     ewhm::NpcDef g_npcDef;
     ewhm::MotionSet g_pcMotionSet = ewhm::MotionSet::Default;
     app::AppRenderer* g_appRenderer = nullptr;
     ```
   - 既存の `extern CPC* pPC; extern CNPC* pNPC;` は残し、アセット生成・差し替えのたびに `pPC = (CPC*)InternalAccess::GetModel(*g_pcAsset);` / `pNPC = (CNPC*)InternalAccess::GetModel(*g_npcAsset);` で更新する。
   - `g_mPCFlag` は旧どおりアプリ側で維持し、PC/NPC 切替時に `SetVisible` を更新（PC 表示中は `g_pcInst->SetVisible(true); g_npcInst->SetVisible(false);`、逆も同様）。初期状態は PC 表示。
   - `g_mPCMotion` は旧 Export 用に `g_pcMotionSet` と同期。

2. **初期化**
   - `InitD3D`・`InitRender` の代わりに:
     1. `g_engineConfig` を構築（既存の ffxidir / execDir / g_meshPath / g_texPath から）。
     2. `g_appRenderer = new app::AppRenderer(); g_appRenderer->Initialize(hWindow, g_mScreenWidth, g_mScreenHeight);` 失敗時は終了。
     3. UI コンボから `PcLoadout` を構築（旧 `Inventory_init` 相当。`ConvertStr2Dno2(ComboString)` の戻り値を `Dno` として各フィールドへ）し、`g_pcAsset = ewhm::ModelAsset::LoadPC(g_engineConfig, g_pcLoadout, &res)`。失敗時は既存同様 MessageBox で通知。
     4. NPC コンボ（IDC_COMBO31）から `g_npcDef.body` を構築し `LoadNPC`。
     5. `g_scene.AddInstance(g_pcAsset, {}); g_scene.AddInstance(g_npcAsset, {});`（Transform は既定 identity。`MirrorY`/接地変換は Core のアセットルート変換に内包）。カメラ初期値は旧グローバルと同じ（`at={0,1.1,0}`, `eye=at+(0,0,3)`, `up=(0,1,0)`, `fovY=PAI/4`, near=0.1, far=400）。ライトは旧 `Create3DSpace` の値（direction=normalize(-0.3,-1,-0.3)、diffuse/ambient/specular の値）。
     6. モーションコンボを `GetMotionNames(set)` から構築。初期モーション名は旧 `"idl"`（無ければ先頭）を `Play(name, {g_pcMotionSet, true, 1.0f})` で再生。NPC も `"idl"` を再生。
     7. `g_appRenderer->options.outline = g_mDispToon2; options.toon = g_mDispToon; options.doubleSided = g_mDispBackFace;`（WM_INITDIALOG で false にしている既存挙動を維持）。

3. **メインループ**
   - `dt` を `timeGetTime()` の前回との差 / 1000 で計算し、`g_scene.Update(dt)` を呼ぶ。
   - `g_appRenderer->Clear(clearColor); unsigned long poly = g_appRenderer->Render(g_scene); g_appRenderer->Present();` を実行。`AdDrawPolygons(poly)`。
   - FPS ウィンドウタイトルの `pPC->GetWorldPosition(PosPC)` は `g_pcInst->transform.pos` に置換。

4. **UI ハンドラ（`Dlg2Proc`）**
   - **装備変更**（種族・顔・頭・胴・両手・両脚・両足・武器R/L・遠隔、NPC 本体）:
     - 該当フィールドを `g_pcLoadout`（または `g_npcDef`）へ更新（`ConvertStr2Dno2(ComboString)` 等。旧 `Inventory_init`/`InventoryReverce` のロジックを `PcLoadout` 版に移植）。
     - `auto newAsset = ModelAsset::LoadPC(g_engineConfig, g_pcLoadout, &res);` 失敗時は MessageBox で通知し旧アセットを維持。
     - `newAsset->EnsureMotionSet(g_pcMotionSet);`（失敗は無視）→ `g_scene.ReplaceAsset(*g_pcInst, newAsset);`。
     - `g_pcAsset = newAsset; pPC = (CPC*)InternalAccess::GetModel(*g_pcAsset);`。モーションコンボ（IDC_COMBO8）を `GetMotionNames(g_pcMotionSet)` で再構築し、現在選択中（ReplaceAsset が維持）を選択。モーションが無ければ先頭を `Play`。
     - NPC 変更: `g_npcDef.body` 更新 → `LoadNPC` → `ReplaceAsset(*g_npcInst, newAsset)` → `g_npcAsset`/`pNPC` 更新 → コンボ再構築。
   - **モーション種類（RADIO1-4）**: `g_pcMotionSet` を Default/Battle/Emote/WeaponSkill へ設定し `g_mPCMotion = 0/1/2/3` を同期。`g_pcAsset->EnsureMotionSet(g_pcMotionSet)` → コンボ再構築 → 先頭を `Play(name, {set, true, 1.0f})`。
   - **モーション選択（IDC_COMBO8/9）**: `Play(ComboString, {g_pcMotionSet, true, 1.0f})`（NPC は `{Default, true, 1.0f}`）。
   - **再生コントロール（IDC_BTN_ANIM_PLAY / PREV / NEXT / FIRST / LAST、スライダー WM_HSCROLL）**:
     - アクティブインスタンス（`g_mPCFlag ? g_pcInst : g_npcInst`）の `AnimationPlayer& anim` を操作する。
     - 再生/一時停止: 旧 `g_mAnimPlaying` のトグル相当。速度 1.0 固定として `SetSpeed(0.0f)` で凍結／`SetSpeed(1.0f)` で再開する（`Advance` は playing が true のまま時間が進まなくなる）。ボタンラベル表示はアプリ側の `g_animPaused` フラグで管理。
     - PREV/NEXT: 1/30 秒（旧 100 内部単位）を `Seek(anim.GetTime() ∓ 1.0/30.0)`。再生は一時停止。loop の剰余・非 loop のクランプは `Seek` 側の仕様による。FIRST: `Seek(0)`。LAST: `Seek(GetDuration())` 相当（旧 `maxT - 1` 内部単位の近似でよい）。
     - スライダー: 既存の表示（`int viewT / int maxT`）を維持するため、内部単位相当 = `GetTime()*3000`, `GetDuration()*3000` として範囲・位置・表示を計算する。WM_HSCROLL は `anim.Seek(pos / 3000.0)`。
   - **表示切替（IDC_CHECK1/2/3）**: `g_mDispToon2`/`g_mDispToon`/`g_mDispBackFace` を維持し `g_appRenderer->options` に反映。旧 IDC_CHECK1 の `LoadPCMotion`/`LoadNPCMotion` 呼び出しは不要のため削除（IDC_CHECK3 は既存の BN_CLICKED 判定を維持）。
   - **PC/NPC 切替（RADIO8/9）**: `g_mPCFlag` 更新、両インスタンスの `SetVisible` 更新、`UpdateAnimControlState`。
   - **ボーン表示（IDC_EDIT1/SPIN1）**: 旧 `pPC->GetBoneParentNo(...)` は `InternalAccess::GetModel` 経由で継続（`pPC` グローバルは内部モデルを指すためそのままでも可）。クラッシュしないこと。

5. **カメラ・ライト・リサイズ**
   - `WinProc` の WM_MOUSEMOVE / WM_MOUSEWHEEL / WM_MBUTTON のカメラ操作、右ドラッグのライト回転、WM_SIZE の `ResizeRenderTarget`/`UpdateProjection` を `g_appRenderer->camera` / `g_appRenderer->light` / `g_appRenderer->Resize(nw,nh)` に置き換える。数学は旧コードと同じ（`eyeMat = matS * matX * matY; eye = TransformNormal(eyebase, eyeMat) + at`）。`g_mEyeAlph`/`g_mEyeBeta`/`g_mEyeScale`/`g_mLightAlph`/`g_mLightBeta` はアプリ側グローバルとして保持し、変更後に `camera.eye` / `light.direction` を再計算する。`g_mAt`/`g_mUp`/`g_mEyebase` は `camera` のフィールドへ移す（またはアプリ側変数として保持し renderer へ反映）。`g_mFov`/`g_mAspect`/`g_mNear_z`/`g_mFar_z` は camera フィールドと画面サイズから算出。`g_mLightbase` はアプリのライト基準方向。
   - 旧 `WM_SIZE` は `GetSwapChain()` の確認を `g_appRenderer && g_appRenderer->Resize(nw, nh)` に置換。`g_mScreenWidth/Height` はアプリ計算用に更新を続ける。

6. **4面図保存メニュー**
   - `ID_MNU_SAVE4VIEW`: 現在のアクティブインスタンス対象に `g_appRenderer->SaveOrthographicViews(g_scene, outDir)` を呼ぶ（非表示インスタンスは描かれない）。メッセージは既存のまま。

7. **SAVE メニュー（MQO / X / FBX）**
   - 既存の `pPC->saveMQO/saveX`、`SaveFBX(*pPC / *pNPC, ...)` をそのまま維持（`pPC`/`pNPC` は `InternalAccess` で更新済み）。FBX アニメーション出力は内部 `pPC->m_motions` を使う旧経路のままでよい（フェーズ3で Export API に載せ替え）。

8. **終了処理**
   - `UnInitRender()` の `SAFE_DELETE(pPC)` をやめる（`ModelAsset` が所有）。`g_scene` をクリア、`g_appRenderer->Shutdown(); delete g_appRenderer;`。旧 `InitD3D()`/`ReleaseD3D()`/`GetSwapChain()->Present()`/Clear 呼び出しを AppRenderer に置換する。

- [ ] **ビルド・動作確認**
  Release x64 / Debug x64 で 0 エラー。アプリを起動し、PC/NPC 切替・装備変更・モーション種別/選択・再生・シーク・toon/両面・SAVE 各形式・4面図・リサイズ/F11 が従来どおり動くことを確認（可能な範囲でスモークテストし、未確認項目は報告）。
- [ ] **Commit**

```bash
git add WinMain.cpp Render.cpp Render.h Dx.h Dx.cpp ModelTest.vcxproj src/app
git commit -m "ModelTest アプリを公開 API と AppRenderer へ載せ替え

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 6: Core の GPU 依存除去と旧レンダラ（Dx.cpp / Render.cpp）の撤去

**Files:**
- Modify: `src/core/Model.h`, `Model.cpp`, `Model_Mesh.cpp`, `Model_Common.cpp`, `Model_Anim.cpp`
- Modify: `src/core/EwhM_Core.vcxproj`
- Delete: `Dx.cpp`, `Dx.h`, `Render.cpp`, `Render.h`
- Modify: `ModelTest.vcxproj`
- Modify: `SaveFile.cpp`, `FbxExport.cpp`（必要なら調整）

**Interfaces:**
- Consumes: Task 3〜5 の状態
- Produces: `EwhM_Core` が d3d11 / Dx.h / Render.h / FBX SDK / DirectXTex に依存しない最終形。`ModelAsset` は CPU データのみ保持。

- [ ] **Step 1: Core から GPU メンバー・描画処理を除去**
  - `CMesh`: `m_lpVB1` / `m_lpVB2` / `m_lpIB` を削除。コンストラクタ/デストラクタの `SAFE_RELEASE` を削除。`LoadMesh` の `CreateIB/CreateVB` 呼び出しと `GetContext()->Map` による VB/IB アップロードを削除（CPU コピー生成と `Conv*` 処理は残す）。`LoadMeshFromFile`（Model.cpp のメッシュ追加判定）を `m_lpVB1 == NULL` から `m_pCPUVertices == nullptr || m_pCPUVertices2 == nullptr`（または `m_NumVertices == 0`）に変更。`m_VBSize`/`m_IBSize` は残してよい。
  - `CMaterial`: `m_pTexture` と `SetTexture`/`GetTexture` を削除（`m_TextureData` と `SetTextureData/GetTextureData` は残す）。
  - `CData`: `m_pInputLayout`/`m_pVertexShader` を削除（コンストラクタ初期化も）。`LoadTextureFromFile` から `GetDevice()->CreateTexture2D/CreateShaderResourceView` と GPU 生成コードを削除し、`pMaterial->SetTextureData(cpuTex)` までとする（CPU データ構築ロジックはそのまま）。
  - `CModel`: `Rendering()`/`ShadowRendering()` の実装と宣言を削除。`ConvertMesh()` から VB1/VB2 への `Map/memcpy/Unmap` アップロードを削除し、CPU 頂点の焼き込み＋`SmoothNormals` までとする。
  - `Model.cpp`/`Model_Common.cpp`/`Model_Mesh.cpp`/`Model_Anim.cpp` から `#include "Dx.h"` / `#include "Render.h"` を削除。`Model.h` から `D3D11_*`/`ID3D11*` 型を一切なくす。

- [ ] **Step 2: 旧レンダラファイルを撤去**
  - `Dx.cpp`/`Dx.h`/`Render.cpp`/`Render.h` を `git rm`。残存参照がないか grep で確認し、あれば AppRenderer 側へ移す。

- [ ] **Step 3: SaveFile.cpp / FbxExport.cpp の Core 参照を調整**
  - `OptimizeVertices` 等の `m_PrimitiveType` は Task 3 で `ewhm::Topology` 化済み。`pPC->m_motions`/`m_MotionArray`/`LoadPCMotion(g_mPCMotion)`/`SetMotionName` 等の旧経路が Core に残っていることを確認。
  - `FbxExport.cpp` の `#include "Dx.h"` 等、不要な include を整理。`Model.h` から GPU 型が消えてもコンパイルできること。

- [ ] **Step 4: `EwhM_Core.vcxproj` を依存最小化**
  - IncludePath から `$(ProjectDir)..\..` を外す（`include` と `src/core` のみ）。
  - d3d11.lib 等のリンク依存を追加しない。`ModelTest.vcxproj` から削除ファイルを除去。

- [ ] **Step 5: ビルド・動作確認**
  Release x64 / Debug x64 で 0 エラー。アプリ起動でモデル表示・モーション再生・テクスチャ表示・SAVE 各形式・4面図を確認。

- [ ] **Step 6: Commit**

```bash
git add -A src/core Dx.cpp Dx.h Render.cpp Render.h ModelTest.vcxproj SaveFile.cpp FbxExport.cpp
git commit -m "Core から GPU 依存と旧描画コードを除去し、旧 Dx/Render レンダラを撤去

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 7: フェーズ2 全体検証

**Files:** なし（検証と必要な最小修正）

- [ ] **Step 1: 4構成ビルド**
  Debug/Release × x64/Win32 をビルドし、0 エラーを確認する。

- [ ] **Step 2: アプリのチェックリスト**
  `.\x64\Release\ModelTest.exe` を起動し、以下を確認:
  - 起動 → PC / NPC モデル表示（PC/NPC 切替）
  - 装備変更（種族・顔・頭・胴・両手・両脚・両足・武器R/L・遠隔、NPC 本体）で表示が切り替わる
  - モーション種類切替（通常 / 戦闘 / エモート / WS）、モーション選択、再生・一時停止・コマ送り・シーク、スライダー表示
  - toon / toon2（輪郭線）/ 両面切替
  - カメラ操作（左ドラッグ回転、ホイールズーム、中ドラッグ上下）、右ドラッグでライト方向変更
  - SAVE MQO / X / FBX（テクスチャ PNG 含む、アニメーションあり/なし）
  - 4面図保存（front/back/left/right PNG）
  - リサイズ / F11 全画面

- [ ] **Step 3: 依存・残存参照チェック**
  ```bash
  git grep -n "D3D11_\|ID3D11\|d3d11" -- src/core include/ewhm || true
  git grep -n "Dx.h\|Render.h\|CModel::Rendering\|ShadowRendering" -- src/core include/ewhm || true
  git grep -n "g_mView\|g_mProjection\|g_mLight\|g_mEye\|g_mAt\|g_mUp" -- src/core || true
  ```
  Expected: `src/core` と `include/ewhm` に d3d11・旧 Dx/Render 参照・旧描画グローバルへの参照が残っていないこと（旧 Export 経路用に明示したものを除き、Core の公開 API 実装からは参照しない）。

- [ ] **Step 4: 問題があれば修正してコミット**
  見つかった不具合を最小修正し、ビルドとチェックリストを再実施。コミットメッセージは日本語＋Co-Authored-By。

---

## フェーズ2 完了条件

- [ ] `EwhM_Core` 静的 lib が存在し、ModelTest アプリが参照している
- [ ] `include/ewhm/ewhm.h` の公開 API（EngineConfig / ModelAsset / AnimationPlayer / ModelInstance / Scene）が実装され、アプリがそれを使ってモデル読込・再生・差し替えを行う
- [ ] `AppRenderer` が公開 API のみで `Scene` を描画し、複数インスタンス・合成 AABB のシャドウフィット・GPU キャッシュ（weak_ptr 失効で解放）を実装している
- [ ] `EwhM_Core` が d3d11 / UI / FBX SDK / DirectXTex に依存しない
- [ ] 4面図保存が AppRenderer を使って動作する
- [ ] x64 Debug/Release（最終的には Win32 も）でビルドでき、アプリのチェックリストが通る
