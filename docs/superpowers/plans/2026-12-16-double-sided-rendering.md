# ポリゴン両面表示 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 操作パネルの「両面」チェックボックスで単面ポリゴンの裏側も表示できるようにし、裏面は法線反転により表と同じ陰影で描画する。

**Architecture:** `CULL_NONE` のラスタライザステート（通常用とミラーメッシュ用の2種）を追加し、`CModel::Rendering()` と `CModel::ShadowRendering()` でグローバルフラグ `g_mDispBackFace` により切替える。ピクセルシェーダは `SV_IsFrontFace` で裏面を検出して法線を反転する。モデルデータと出力処理は変更しない。

**Tech Stack:** C++ / DirectX 11 / HLSL (vs_4_0, ps_4_0) / MSBuild / Win32 Dialog (resource.rc)

## Global Constraints

- ビルド検証は必ず msbuild を使用する（ユーザー指示）: `msbuild ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`
- テストフレームワークは存在しない。各タスクの検証は「ビルド成功」＋「アプリ起動しての目視確認」で行う。
- シェーダは msbuild ではコンパイルされない（実行時に `D3DCompileFromFile` で読み込む）。HLSL を変更したら必ずアプリを起動し、コンパイルエラーのメッセージボックスが出ないことを確認する。
- アプリは作業ディレクトリをリポジトリルートにして `.\x64\Release\ModelTest.exe` を起動する（hlsl / toon_ramp.bmp / List を相対パスで参照するため）。
- コメント・コミットメッセージは既存コードに合わせて日本語で書く。
- コミット末尾に `Co-Authored-By: Claude Code <noreply@anthropic.com>` を付ける。

---

### Task 1: 両面描画用ラスタライザステートの追加

**Files:**
- Modify: `Dx.cpp:28-32`（グローバル変数）
- Modify: `Dx.cpp:63-66`（アクセサ）
- Modify: `Dx.cpp:480-487`（`InitShaders()` 内のラスタライザ生成部の直後）
- Modify: `Dx.cpp:751-754`（`ReleaseD3D()` の解放部）
- Modify: `Render.h:51-55`（`GetRasterizer*` 宣言）

**Interfaces:**
- Consumes: なし（既存の `D3D11_RASTERIZER_DESC rd`（Dx.cpp:462-487）を流用）
- Produces:
  - `ID3D11RasterizerState* GetRasterizerDoubleSided( void )` — `CULL_NONE` / `FrontCounterClockwise = FALSE`
  - `ID3D11RasterizerState* GetRasterizerDoubleSidedFlipped( void )` — `CULL_NONE` / `FrontCounterClockwise = TRUE`（`m_FlipFlag` のミラーメッシュ用）

- [ ] **Step 1: グローバル変数を追加**

`Dx.cpp` の `g_pRasterizerFloor` の宣言（32行）の直後に追加:

```cpp
static ID3D11RasterizerState*   g_pRasterizerDoubleSided        = nullptr;
static ID3D11RasterizerState*   g_pRasterizerDoubleSidedFlipped = nullptr;
```

- [ ] **Step 2: アクセサを追加**

`Dx.cpp` の `GetRasterizerFrontCullFlipped` の定義（66行）の直後に追加:

```cpp
ID3D11RasterizerState*  GetRasterizerDoubleSided( void )        { return g_pRasterizerDoubleSided; }
ID3D11RasterizerState*  GetRasterizerDoubleSidedFlipped( void ) { return g_pRasterizerDoubleSidedFlipped; }
```

- [ ] **Step 3: ラスタライザステートを生成**

`Dx.cpp` の `InitShaders()` 内、床用ラスタライザ生成:

```cpp
	rd.FrontCounterClockwise = FALSE;
	rd.CullMode              = D3D11_CULL_NONE;
	g_pD3DDevice->CreateRasterizerState( &rd, &g_pRasterizerFloor );
```

の直後（487行の直後）に追加:

```cpp
	//==============================================================================
	// 両面描画用ラスタライザーステート（CULL_NONE）
	// ミラーメッシュ(m_FlipFlag)でも SV_IsFrontFace の表裏判定が正しく保たれるよう、
	// FrontCounterClockwise を Normal/Flipped と同じ関係で2種用意する。
	//==============================================================================
	rd.FillMode              = D3D11_FILL_SOLID;
	rd.DepthClipEnable       = TRUE;
	rd.CullMode              = D3D11_CULL_NONE;
	rd.FrontCounterClockwise = FALSE;
	g_pD3DDevice->CreateRasterizerState( &rd, &g_pRasterizerDoubleSided );

	rd.FrontCounterClockwise = TRUE;
	g_pD3DDevice->CreateRasterizerState( &rd, &g_pRasterizerDoubleSidedFlipped );
```

- [ ] **Step 4: 解放処理を追加**

`Dx.cpp` の `ReleaseD3D()` 内、`g_pRasterizerFrontCull` の解放（752行）の直後に追加:

```cpp
	if ( g_pRasterizerDoubleSidedFlipped ) { g_pRasterizerDoubleSidedFlipped->Release(); g_pRasterizerDoubleSidedFlipped = nullptr; }
	if ( g_pRasterizerDoubleSided )        { g_pRasterizerDoubleSided->Release();        g_pRasterizerDoubleSided        = nullptr; }
```

- [ ] **Step 5: 宣言を追加**

`Render.h` の `GetRasterizerFrontCullFlipped` の宣言（55行）の直後に追加:

```cpp
ID3D11RasterizerState* GetRasterizerDoubleSided( void );
ID3D11RasterizerState* GetRasterizerDoubleSidedFlipped( void );
```

- [ ] **Step 6: ビルドして成功を確認**

Run: `msbuild ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`
Expected: ビルド成功（0 エラー、警告は既存分のみ）。

- [ ] **Step 7: Commit**

```bash
git add Dx.cpp Render.h
git commit -m "両面描画用ラスタライザステートを追加（CULL_NONE）

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 2: 「両面」チェックボックスとグローバルフラグの追加

**Files:**
- Modify: `WinMain.cpp:41`（グローバル変数定義）
- Modify: `WinMain.cpp:780-784`（`WM_INITDIALOG` の初期化）
- Modify: `WinMain.cpp:1202-1204`（`WM_COMMAND` の `IDC_CHECK2` ハンドラの直後）
- Modify: `resource.h:25`（`IDC_CHECK2` の定義の直後）
- Modify: `resource.rc:85`（ダイアログ幅）
- Modify: `resource.rc:118-119`（チェックボックス追加）

**Interfaces:**
- Consumes: なし
- Produces:
  - `bool g_mDispBackFace`（`WinMain.cpp` で定義、初期値 `false`）— Task 4 で `Model.cpp` から `extern bool g_mDispBackFace;` で参照する
  - `IDC_CHECK3`（`resource.h` で `1059` として定義）— 「両面」チェックボックス

- [ ] **Step 1: グローバル変数を追加**

`WinMain.cpp` の `g_mDispToon` 定義（41行）の直後に追加:

```cpp
bool	g_mDispBackFace = false;	// ポリゴン両面表示（true: CULL_NONE＋裏面法線反転）
```

- [ ] **Step 2: コントロールIDを追加**

`resource.h` の `#define IDC_CHECK2 1045`（25行）の直後に追加:

```cpp
#define IDC_CHECK3                      1059
```

- [ ] **Step 3: ダイアログ幅を拡張しチェックボックスを追加**

`resource.rc` の `IDD_DIALOG2` 定義行（85行）を変更:

変更前:
```rc
IDD_DIALOG2 DIALOGEX 5, 100, 153, 380
```

変更後:
```rc
IDD_DIALOG2 DIALOGEX 5, 100, 175, 380
```

続いて `resource.rc` の toon / toon2 チェックボックス（118-119行）:

```rc
    CONTROL         "toon2",IDC_CHECK1,"Button",BS_AUTOCHECKBOX | WS_TABSTOP,65,11,29,10
    CONTROL         "toon",IDC_CHECK2,"Button",BS_AUTOCHECKBOX | WS_TABSTOP,100,11,28,10
```

の直後に追加:

```rc
    CONTROL         "両面",IDC_CHECK3,"Button",BS_AUTOCHECKBOX | WS_TABSTOP,131,11,30,10
```

- [ ] **Step 4: 初期化処理を追加**

`WinMain.cpp` の `WM_INITDIALOG` 内、`g_mDispToon = false;`（784行）の直後に追加:

```cpp
            SendMessage(GetDlgItem(in_hWnd, IDC_CHECK3), BM_SETCHECK, (WPARAM)0, 0L);
			g_mDispBackFace = false;
```

- [ ] **Step 5: チェック切替ハンドラを追加**

`WinMain.cpp` の `WM_COMMAND` 内 `IDC_CHECK2` ハンドラ:

```cpp
				case IDC_CHECK2:
					g_mDispToon = g_mDispToon?false:true;
					break;
```

の直後に追加:

```cpp
				case IDC_CHECK3:
					g_mDispBackFace = g_mDispBackFace?false:true;
					break;
```

- [ ] **Step 6: ビルドして成功を確認**

Run: `msbuild ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`
Expected: ビルド成功（0 エラー、警告は既存分のみ）。

- [ ] **Step 7: アプリを起動してチェックボックスの表示を確認**

Run: リポジトリルートで `.\x64\Release\ModelTest.exe` を起動
Expected: 操作パネルの toon / toon2 の右隣に「両面」チェックボックスが文字切れなく表示される。ON/OFF してもこの時点では描画に変化はない（Task 4 未実施のため）。

- [ ] **Step 8: Commit**

```bash
git add WinMain.cpp resource.h resource.rc
git commit -m "「両面」チェックボックスと g_mDispBackFace フラグを追加

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 3: ピクセルシェーダで裏面の法線を反転

**Files:**
- Modify: `basic_ps.hlsl:36-43`（`PS_INPUT` 構造体）
- Modify: `basic_ps.hlsl:113-117`（`main()` 冒頭）

**Interfaces:**
- Consumes: なし
- Produces: `SV_IsFrontFace` が `false`（裏面）のとき `worldNormal` を反転した法線を、基本シェーダと `TOON` 版シェーダの両方のライティング計算（`ComputeHalfLambert` / `ComputeBlinnSpecular` / `ComputeRim` / toon 分岐）に使用する。

- [ ] **Step 1: `PS_INPUT` に `SV_IsFrontFace` を追加**

`basic_ps.hlsl` の構造体:

```hlsl
struct PS_INPUT
{
    float4 position     : SV_POSITION;
    float2 texcoord     : TEXCOORD0;
    float3 worldPos     : TEXCOORD1;
    float3 worldNormal  : TEXCOORD2;
    float4 posLightSpace: TEXCOORD3;
};
```

を以下に変更:

```hlsl
struct PS_INPUT
{
    float4 position     : SV_POSITION;
    float2 texcoord     : TEXCOORD0;
    float3 worldPos     : TEXCOORD1;
    float3 worldNormal  : TEXCOORD2;
    float4 posLightSpace: TEXCOORD3;
    bool   isFrontFace  : SV_IsFrontFace;
};
```

`SV_IsFrontFace` はラスタライザが供給するピクセルシェーダ専用のシステム値なので、`skinning_vs.hlsl` の変更は不要。

- [ ] **Step 2: `main()` で裏面の法線を反転**

`basic_ps.hlsl` の `main()` 冒頭:

```hlsl
float4 main(PS_INPUT input) : SV_TARGET
{
    float3 N = normalize(input.worldNormal);
    float3 L = normalize(-lightDir.xyz);
```

を以下に変更:

```hlsl
float4 main(PS_INPUT input) : SV_TARGET
{
    float3 N = normalize(input.worldNormal);
    if (!input.isFrontFace)
        N = -N;
    float3 L = normalize(-lightDir.xyz);
```

`TOON` マクロ側の分岐も同じ `N` を参照するため個別の変更は不要。`outline_ps.hlsl` は変更しない。

- [ ] **Step 3: ビルドして成功を確認**

Run: `msbuild ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`
Expected: ビルド成功（0 エラー、警告は既存分のみ）。msbuild は HLSL をコンパイルしないため、次のステップで実行時コンパイルを確認する。

- [ ] **Step 4: アプリを起動してシェーダのコンパイルを確認**

Run: リポジトリルートで `.\x64\Release\ModelTest.exe` を起動
Expected: 「PS Compile Error」「ToonPS Compile Error」のメッセージボックスが出ず、モデルが従来どおり表示される（`basic_ps.hlsl` は通常版と `TOON` 版の2回コンパイルされる）。背面カリングのままなので見た目に変化はない。

- [ ] **Step 5: Commit**

```bash
git add basic_ps.hlsl
git commit -m "ピクセルシェーダで裏面の法線を反転（SV_IsFrontFace）

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 4: 両面切替を描画パスへ配線し、ReadMe を更新

**Files:**
- Modify: `Model.cpp:43`（`extern` 宣言）
- Modify: `Model.cpp:771-772`（`CModel::Rendering()` のラスタライザ選択）
- Modify: `Model.cpp:888`（`CModel::ShadowRendering()` のラスタライザ選択）
- Modify: `ReadMe.md:36`（表示切替の説明）

**Interfaces:**
- Consumes:
  - `bool g_mDispBackFace`（Task 2、`WinMain.cpp` で定義）
  - `ID3D11RasterizerState* GetRasterizerDoubleSided( void )` / `GetRasterizerDoubleSidedFlipped( void )`（Task 1）
  - 裏面法線反転シェーダ（Task 3）
- Produces: `g_mDispBackFace == true` のとき、メインパスとシャドウパスが `CULL_NONE` のラスタライザで描画される。`false` のときは従来と同一。

- [ ] **Step 1: `extern` 宣言を追加**

`Model.cpp` の:

```cpp
extern	bool		g_mDispToon,g_mDispToon2,g_mDispBone;
```

の直後に追加:

```cpp
extern	bool		g_mDispBackFace;
```

- [ ] **Step 2: `CModel::Rendering()` のラスタライザ選択を変更**

`Model.cpp` の `CModel::Rendering()` 内:

```cpp
		// ---- カリング方向（ミラーメッシュは反転） ----
		pCtx->RSSetState( pMesh->m_FlipFlag ? GetRasterizerFlipped() : GetRasterizerNormal() );
```

を以下に変更:

```cpp
		// ---- カリング方向（ミラーメッシュは反転、両面表示時はCULL_NONE） ----
		if ( g_mDispBackFace ) {
			pCtx->RSSetState( pMesh->m_FlipFlag ? GetRasterizerDoubleSidedFlipped() : GetRasterizerDoubleSided() );
		} else {
			pCtx->RSSetState( pMesh->m_FlipFlag ? GetRasterizerFlipped() : GetRasterizerNormal() );
		}
```

輪郭線パス（802-827行）の `GetRasterizerFrontCull*` の選択は変更しない。

- [ ] **Step 3: `CModel::ShadowRendering()` のラスタライザ選択を変更**

`Model.cpp` の `CModel::ShadowRendering()` 内、`pCtx->VSSetConstantBuffers( 1, 1, &pCBO );` のブロックの直後にある:

```cpp
		pCtx->RSSetState( pMesh->m_FlipFlag ? GetRasterizerFlipped() : GetRasterizerNormal() );
```

を以下に変更:

```cpp
		// ---- カリング方向（ミラーメッシュは反転、両面表示時はCULL_NONE） ----
		if ( g_mDispBackFace ) {
			pCtx->RSSetState( pMesh->m_FlipFlag ? GetRasterizerDoubleSidedFlipped() : GetRasterizerDoubleSided() );
		} else {
			pCtx->RSSetState( pMesh->m_FlipFlag ? GetRasterizerFlipped() : GetRasterizerNormal() );
		}
```

- [ ] **Step 4: ReadMe を更新**

`ReadMe.md` の表示切替の行:

```markdown
| 表示切替 | PC / NPC / toon2（輪郭線）/ toon（トゥーンシェーディング）の切替ラジオボタン |
```

を以下に変更:

```markdown
| 表示切替 | PC / NPC の切替ラジオボタン、toon2（輪郭線）/ toon（トゥーンシェーディング）/ 両面（裏面も表示）のチェックボックス |
```

- [ ] **Step 5: ビルドして成功を確認（Release / Debug）**

Run: `msbuild ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`
Expected: ビルド成功（0 エラー、警告は既存分のみ）。

Run: `msbuild ModelTest.sln -p:Configuration=Debug -p:Platform=x64 -m`
Expected: ビルド成功（0 エラー、警告は既存分のみ）。

- [ ] **Step 6: 目視で機能を確認**

Run: リポジトリルートで `.\x64\Release\ModelTest.exe` を起動し、以下を確認する。

- 両面OFF: 従来どおり単面ポリゴンの裏側は見えない（回帰なし）。
- 両面ON: 単面ポリゴン（マント内側・スカート内側など）を裏から見ると表示される。
- 両面ON: 裏面の陰影が表と同じ見え方になる（リムライトが裏面全体に強く光らない）。
- toon ON / OFF の両方で上記が成り立つ。
- toon2 ON: 閉じたメッシュの輪郭線が従来どおり表示される。
- シャドウ: 床の影が表示され、単面ポリゴンの裏側から光が当たる向きでも影が落ちる。
- 4面図保存（メニュー「4面図を保存」）: 両面ONのとき `back.png` などの裏側ビューにも単面ポリゴンが表示される。
- ミラーメッシュ（`m_FlipFlag` のパーツ）: 両面ONで表裏の陰影が逆転していない。

- [ ] **Step 7: Commit**

```bash
git add Model.cpp ReadMe.md
git commit -m "両面表示をメインパス・シャドウパスへ配線し、ReadMeを更新

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```
