# ModelTest 仕上げ（フェーズ5）Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 設計書 [2026-12-18-ewhm-library-redesign-design.md](../specs/2026-12-18-ewhm-library-redesign-design.md) の移行フェーズ5として、ModelTest アプリに残る旧 API 呼び出し・グローバル変数を除去し、ディレクトリ構成を最終形（`src/app/`、`src/app/shaders/`）へそろえ、使用ドキュメントを最終実装に合わせる。

**Architecture:** アプリの UI コードは `src/app/WinMain.cpp` に移し、ファイルスコープの可変グローバルを `AppState` 構造体 1 つにまとめてウィンドウ／ダイアログの UserData 経由で渡す。`WinMain.cpp` に残る `CModel` / `CPC` / `CNPC` への直接アクセス（`InternalAccess` 経由のボーン親参照）は公開 API `ModelAsset::GetBoneParent` に置き換える。シェーダーと `toon_ramp.bmp` は `src/app/shaders/` へ移し、`AppRenderer` がカレントディレクトリ・リポジトリ内 `src/app/shaders/`・実行ファイル相対位置の順で解決する。

**Tech Stack:** C++17 / MSVC v143 / MSBuild、Win32 UI、DirectX 11、EwhM_Core / EwhM_Export / EwhM_Scenario（静的 lib）、DirectXTex、FBX SDK（Export のみ）。

## Global Constraints

- 対象は x64（Debug/Release）を主とし、Win32（Debug/Release）も既存を維持する。4 構成すべてビルド 0 errors であること（既存のレガシー警告は許容）。
- ビルド確認はリポジトリルートで MSBuild を使う（msbuild は Git Bash の PATH に無い）:
  `& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`
- `EwhM_Core` は Windows SDK と DirectXMath のみに依存（GPU / UI / FBX / DirectXTex 非依存）。公開ヘッダは `include/ewhm/` に集約し、内部クラス（`CModel` / `CPC` / `CNPC`）を公開 API に露出させない。
- アプリ側（`src/app/`）は公開 API のみを使う。`Model.h` / `InternalAccess.h` / `CMesh` / `CPC` / `CNPC` を include・参照しない。
- 実行時の相対パス前提を維持する: `.ini` と `List/` はリポジトリルートに置いたまま、リポジトリルートをカレントディレクトリにして起動する。シェーダー・`toon_ramp.bmp` は `src/app/shaders/` へ移すが、`AppRenderer` の検索でリポジトリルート起動でも見つかること。
- 既存機能を維持する: PC/NPC 切替、同時表示チェックボックス（IDC_CHECK4）、装備・種族・NPC 変更、モーション種類（Def/Att/Em/WS）とモーション選択、再生・一時停止・コマ送り・シーク・スライダー、toon2/toon/両面切替、SAVE MQO/X/FBX・4面図保存、カメラ／ライト操作、リサイズ・F11 全画面、ボーン親表示（IDC_EDIT1/SPIN1→IDC_EDIT2）。
- 外部ライブラリは追加しない。FBX SDK 依存は `EwhM_Export` のみ、DirectXTex は `EwhM_Export` と `ModelTest`（4面図）のみ。
- ブランチは `API` のみ。`master` へはマージしない。コミットメッセージは日本語、末尾に `Co-Authored-By: Claude Code <noreply@anthropic.com>` を付ける。
- 一時テストコードはリポジトリ外（`%TEMP%`）に置き、コミットしない。`.superpowers/sdd/` の台帳・レビュー diff はコミットしない。

---

### Task 1: 公開 API のボーン親アクセサ追加と、アプリからの旧モデル内部アクセス・死んだ旧ヘルパーの除去

**Files:**
- Modify: `include/ewhm/ewhm.h`（`ModelAsset` に `GetBoneParent` 追加）
- Modify: `src/core/EwhMCoreApi.cpp`（`ModelAsset::GetBoneParent` 実装）
- Modify: `WinMain.cpp`（`Model.h` / `InternalAccess.h` / `pPC` / `pNPC` / 旧 Dno 変換 / 未使用ヘルパー / 未使用グローバルを除去）
- Modify: `src/core/InternalAccess.h`（コメントからアプリのレガシー経路の記述を削除）
- Modify: `ModelTest.vcxproj`（`WinMain.h` を `ClInclude` から削除）
- Delete: `WinMain.h`

**Interfaces:**
- Consumes: 既存の `ewhm::ParseDno(std::string_view, Dno*)` / `ewhm::FormatDno(Dno)`（`include/ewhm/ewhm.h`、実装 `src/core/ApiCommon.cpp`）、内部の `CModel::GetBoneParentNo(int)`（`src/core/Model.h:566`）
- Produces: `int ewhm::ModelAsset::GetBoneParent( int boneIndex ) const`（範囲外・モデルなしは `-1`）

- [ ] **Step 1: `ModelAsset::GetBoneParent` を公開 API に追加する**

`include/ewhm/ewhm.h` の `ModelAsset` クラス内、`int GetBoneCount() const;` の直後に追加:

```cpp
    int GetBoneCount() const;
    // ボーン番号の親ボーン番号を返す。範囲外は -1
    int GetBoneParent( int boneIndex ) const;
```

`src/core/EwhMCoreApi.cpp` の `ModelAsset::GetBoneCount()` 実装の直後に追加:

```cpp
int ModelAsset::GetBoneParent( int boneIndex ) const
{
	return ( m_impl && m_impl->model ) ? m_impl->model->GetBoneParentNo( boneIndex ) : -1;
}
```

- [ ] **Step 2: `WinMain.cpp` からモデル内部ヘッダと `pPC` / `pNPC` を除去する**

`WinMain.cpp`:
- `#include "WinMain.h"` は Step 3 の `WinMain.h` 削除に合わせて削除する。
- `#include "Model.h"` と `#include "InternalAccess.h"` を削除する。
- グローバル定義 `CPC *pPC = nullptr;` / `CNPC *pNPC = nullptr;` を削除する。
- 代入箇所を削除する:
  - `WinMain` 内の `pPC = (CPC*)InternalAccess::GetModel( *g_pcAsset );` と `pNPC = g_npcAsset ? (CNPC*)InternalAccess::GetModel( *g_npcAsset ) : nullptr;`
  - `ReloadPcAsset` 内の `pPC = (CPC*)InternalAccess::GetModel(*g_pcAsset);`
  - `ReloadNpcAsset` 内の `pNPC = (CNPC*)InternalAccess::GetModel(*g_npcAsset);`
  - `ShutdownApp` 内の `pPC = nullptr;` / `pNPC = nullptr;`
- `IDC_EDIT1` / `IDC_SPIN1` ハンドラを次のように置き換える（`g_mDispBoneNo` は使わずローカル値で参照する）:

```cpp
				case IDC_EDIT1:
					GetWindowText(GetDlgItem(in_hWnd, IDC_EDIT1), ComboString, sizeof(ComboString));
					sscanf(ComboString,"%d",&dum1);
					if( dum1>0 && dum1<128 ) {
						if( g_pcAsset ) {
							dum2 = g_pcAsset->GetBoneParent( dum1 );
							sprintf(ComboString,"%d",dum2);
							SetDlgItemText(in_hWnd,IDC_EDIT2,(LPCTSTR)ComboString);
						}
					}
					break;
				case IDC_SPIN1:
					GetWindowText(GetDlgItem(in_hWnd, IDC_EDIT1), ComboString, sizeof(ComboString));
					sscanf(ComboString,"%d",&dum1);
					if( g_pcAsset ) {
						dum2 = g_pcAsset->GetBoneParent( dum1 );
						sprintf(ComboString,"%d",dum2);
						SetDlgItemText(in_hWnd,IDC_EDIT2,(LPCTSTR)ComboString);
					}
					break;
```

- [ ] **Step 3: 旧 Dno 変換・未使用ヘルパー・未使用グローバルを削除する**

`WinMain.cpp`:
- プロトタイプ宣言（`ConvertStr2Dno` / `ConvertStr2Dno2` / `GetFileNameFromDir` / `GetFileNameFromDir2`）と定義（111〜163 行付近）を削除する。
- `GetScreenWidth` / `GetScreenHeight` / `GetWindow` / `AdDrawPolygons` の定義を削除し、メインループの

```cpp
				unsigned long poly = g_appRenderer->Render( g_scene );
				g_appRenderer->Present();
				AdDrawPolygons( poly );
```

  を

```cpp
				Polygons += g_appRenderer->Render( g_scene );
				g_appRenderer->Present();
```

  に変更する（`Polygons` は Task 3 でローカル変数にする）。
- `extern int g_mMotionSpeed;` を削除する。
- `ReadComboDno` を `ewhm::ParseDno` ベースに変更:

```cpp
static ewhm::Dno ReadComboDno( HWND dlg, int id )
{
	char buf[128] = {};
	GetWindowText( GetDlgItem(dlg, id), buf, sizeof(buf) );
	ewhm::Dno dno = 0;
	if ( !ewhm::ParseDno( buf, &dno ) ) return 0;
	return dno;
}
```

- `ApplyPcLoadoutToUI` のループを `ewhm::FormatDno` / `ewhm::ParseDno` に変更:

```cpp
	for ( size_t i = 0; i < sizeof(entries) / sizeof(entries[0]); ++i ) {
		ewhm::Dno dno = *entries[i].field;
		std::string comboString = ewhm::FormatDno( dno ) + ",";
		LRESULT n = SendMessage( GetDlgItem(dlg, entries[i].id), CB_FINDSTRING, 0, (LPARAM)comboString.c_str() );
		if ( n < 0 ) {
			SendMessage( GetDlgItem(dlg, entries[i].id), CB_SETCURSEL, 0, 0 );
			char buf[128] = {};
			GetWindowText( GetDlgItem(dlg, entries[i].id), buf, sizeof(buf) );
			ewhm::Dno parsed = 0;
			if ( ewhm::ParseDno( buf, &parsed ) ) *entries[i].field = parsed;
		} else {
			SendMessage( GetDlgItem(dlg, entries[i].id), CB_SETCURSEL, n, 0 );
		}
	}
```

- 未使用グローバルを削除する:
  - `bool g_mDispBone`（`g_mDispToon` 定義行から削除し `bool g_mDispToon = true,g_mDispToon2 = true;` にする）
  - `int g_mShlBoneTbl[8][2]`、`int g_mDispBoneNo`、`int g_mShlBoneNoR`、`int g_mShlBoneNoL`（コメント行含む）と、`IDC_COMBO1` ハンドラ内の `g_mShlBoneNoR` / `g_mShlBoneNoL` への代入
  - `int g_mPCMotion` とその代入（`WinMain` の `g_mPCMotion = 0;`、`IDC_RADIO1..4` ハンドラの `int newPcMotion` / `g_mPCMotion = newPcMotion;`。`g_pcMotionSet` の設定だけ残す）
  - `static std::string g_pcMotionName;` / `g_npcMotionName;` と、`PlayPcMotion` / `PlayNpcMotion` / `ReloadPcAsset` / `ReloadNpcAsset` 内の代入
- `WinMain.h` を削除し、`ModelTest.vcxproj` の `<ClInclude Include="WinMain.h" />` を削除する。
- `src/core/InternalAccess.h` の先頭コメントを次のように変更する:

```cpp
// Export ライブラリ (ExportApi.cpp) が ModelAsset の内部モデルへアクセスするための内部アクセサ。
// アプリ側からは使用しない（公開 API のみを使う）。
```

- [ ] **Step 4: ビルドとスモークで検証する**

```powershell
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m
```

Expected: `Build succeeded.` / 0 errors。

リポジトリルートで起動スモーク:

```powershell
$p = Start-Process -FilePath ".\x64\Release\ModelTest.exe" -WorkingDirectory (Get-Location) -PassThru
Start-Sleep -Seconds 3
$p.Refresh()
$p.MainWindowTitle
$p.CloseMainWindow() | Out-Null
$p.WaitForExit(5000)
```

Expected: タイトルに `FPS :` を含み、正常終了する。

grep 確認:

```bash
git grep -nE "InternalAccess|Model\.h|pPC|pNPC|ConvertStr2Dno|GetFileNameFromDir|g_mPCMotion|g_mMotionSpeed|WinMain\.h" -- WinMain.cpp || true
```

Expected: 出力なし（`Model.h` は公開ヘッダや docs には残るが `WinMain.cpp` からは消える）。

- [ ] **Step 5: コミット**

```bash
git add include/ewhm/ewhm.h src/core/EwhMCoreApi.cpp src/core/InternalAccess.h WinMain.cpp ModelTest.vcxproj
git rm WinMain.h
git commit -m "ModelTest から旧モデル内部アクセスと未使用ヘルパーを除去し、公開 API に GetBoneParent を追加

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 2: アプリとシェーダーの最終配置への移動、シェーダー解決パスの追加

**Files:**
- Move: `WinMain.cpp` → `src/app/WinMain.cpp`
- Move: `resource.h` → `src/app/resource.h`
- Move: `resource.rc` → `src/app/resource.rc`
- Move: `app.manifest` → `src/app/app.manifest`
- Move: `icon1.ico` → `src/app/icon1.ico`
- Move: `basic_ps.hlsl`, `floor_ps.hlsl`, `floor_vs.hlsl`, `outline_ps.hlsl`, `shadow_vs.hlsl`, `skinning_vs.hlsl`, `toon_ramp.bmp` → `src/app/shaders/`
- Modify: `src/app/WinMain.cpp`（include 修正）
- Modify: `src/app/render/AppRenderer.cpp`（シェーダー・ランプの解決）
- Modify: `ModelTest.vcxproj`（ファイルパス更新、ResourceCompile のインクルードパス追加）

**Interfaces:**
- Consumes: `app::AppRenderer`（`src/app/render/AppRenderer.h`）、Task 1 で更新済みの `WinMain.cpp`
- Produces: `src/app/shaders/` 配下のシェーダー群と `toon_ramp.bmp`。`AppRenderer::Initialize` はカレントディレクトリ→`<cwd>\src\app\shaders`→実行ファイルディレクトリ→実行ファイルから 1〜4 階層上の `src\app\shaders` の順でファイルを探す。

- [ ] **Step 1: ファイルを移動する**

```bash
mkdir -p src/app/shaders
git mv WinMain.cpp src/app/WinMain.cpp
git mv resource.h src/app/resource.h
git mv resource.rc src/app/resource.rc
git mv app.manifest src/app/app.manifest
git mv icon1.ico src/app/icon1.ico
git mv basic_ps.hlsl src/app/shaders/basic_ps.hlsl
git mv floor_ps.hlsl src/app/shaders/floor_ps.hlsl
git mv floor_vs.hlsl src/app/shaders/floor_vs.hlsl
git mv outline_ps.hlsl src/app/shaders/outline_ps.hlsl
git mv shadow_vs.hlsl src/app/shaders/shadow_vs.hlsl
git mv skinning_vs.hlsl src/app/shaders/skinning_vs.hlsl
git mv toon_ramp.bmp src/app/shaders/toon_ramp.bmp
```

`resource.aps` は git 管理外の生成物なので移動・削除しない。`ModelTest.vcproj`（旧形式）と `ReadMe.md` 等は変更しない。

- [ ] **Step 2: `src/app/WinMain.cpp` の include を修正する**

`#include "src/app/render/AppRenderer.h"` を `#include "render/AppRenderer.h"` に変更する（`resource.h` は同一ディレクトリのためそのまま）。Task 1 で削除済みの `WinMain.h` / `Model.h` / `InternalAccess.h` の include が残っていないことを確認する。

- [ ] **Step 3: `ModelTest.vcxproj` のパスを更新する**

- `<ClCompile Include="WinMain.cpp">` → `<ClCompile Include="src\app\WinMain.cpp">`
- `<ResourceCompile Include="resource.rc" />` → `<ResourceCompile Include="src\app\resource.rc" />`
- `<ClInclude Include="resource.h" />` → `<ClInclude Include="src\app\resource.h" />`（`WinMain.h` は Task 1 で削除済み）
- `<None Include="icon1.ico" />` → `<None Include="src\app\icon1.ico" />`
- `<Manifest Include="app.manifest" />` → `<Manifest Include="src\app\app.manifest" />`
- 4 つの `<ResourceCompile>` ブロック（Debug|Win32 / Release|Win32 / Debug|x64 / Release|x64）それぞれの先頭に追加:

```xml
      <AdditionalIncludeDirectories>$(ProjectDir)src\app;%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>
```

- [ ] **Step 4: `AppRenderer.cpp` にシェーダー・ランプの探索を追加する**

`src/app/render/AppRenderer.cpp` の匿名 namespace 内、`CompileShaderBlob` の直前に追加:

```cpp
//======================================================================
// シェーダー / toon_ramp.bmp の探索パス
//   旧来のカレントディレクトリ直下を最優先し、最終配置の src/app/shaders/ と
//   実行ファイルからの相対位置（x64\Release、Release、samples\bin\x64\Release 等）
//   を順に試す。リポジトリルートを cwd にして起動する運用を維持する。
//======================================================================
std::vector<std::wstring> ShaderSearchDirs()
{
	std::vector<std::wstring> dirs;
	wchar_t buf[MAX_PATH] = {};
	if ( GetCurrentDirectoryW( MAX_PATH, buf ) > 0 ) {
		dirs.push_back( buf );
		dirs.push_back( std::wstring( buf ) + L"\\src\\app\\shaders" );
	}
	if ( GetModuleFileNameW( nullptr, buf, MAX_PATH ) > 0 ) {
		std::wstring dir( buf );
		const size_t slash = dir.find_last_of( L"\\/" );
		if ( slash != std::wstring::npos ) dir.resize( slash );
		dirs.push_back( dir );
		std::wstring up = dir;
		for ( int i = 0; i < 4; ++i ) {
			up += L"\\..";
			dirs.push_back( up + L"\\src\\app\\shaders" );
		}
	}
	return dirs;
}

bool ResolveShaderPath( const wchar_t* name, std::wstring* outPath )
{
	const std::vector<std::wstring> dirs = ShaderSearchDirs();
	for ( size_t i = 0; i < dirs.size(); ++i ) {
		const std::wstring candidate = dirs[i] + L"\\" + name;
		if ( GetFileAttributesW( candidate.c_str() ) != INVALID_FILE_ATTRIBUTES ) {
			*outPath = candidate;
			return true;
		}
	}
	return false;
}
```

`CompileShaderBlob` の先頭（`UINT compileFlags = ...` より前）に追加し、`D3DCompileFromFile` の第 1 引数を `resolved.c_str()` にする:

```cpp
	std::wstring resolved;
	if ( !ResolveShaderPath( file, &resolved ) ) {
		OutputDebugStringW( L"AppRenderer: shader not found: " );
		OutputDebugStringW( file );
		OutputDebugStringW( L"\n" );
		return false;
	}
```

```cpp
	HRESULT hr = D3DCompileFromFile( resolved.c_str(), defines, nullptr, entry, profile,
	                                 compileFlags, 0, outBlob, &pErrBlob );
```

`toon_ramp.bmp` の読み込み（`LoadImageA( nullptr, "toon_ramp.bmp", IMAGE_BITMAP, ... )`）を次のように変更する:

```cpp
			std::wstring rampPath;
			if ( !ResolveShaderPath( L"toon_ramp.bmp", &rampPath ) ) rampPath = L"toon_ramp.bmp";
			HBITMAP hBmp = (HBITMAP)LoadImageW( nullptr, rampPath.c_str(), IMAGE_BITMAP,
			                                    0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION );
```

- [ ] **Step 5: 4 構成ビルドと起動スモークで検証する**

```powershell
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -t:Rebuild -p:Configuration=Release -p:Platform=x64 -m
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -p:Configuration=Debug -p:Platform=x64 -m
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -p:Configuration=Release -p:Platform=Win32 -m
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -p:Configuration=Debug -p:Platform=Win32 -m
```

Expected: すべて 0 errors（レガシー警告のみ）。

リポジトリルートで UI／サンプルのスモークテストを実行する。`%TEMP%\ewhm_phase5_smoke.py` に次の Python スクリプトを作成して実行する（リポジトリ外なのでコミットしない）:

```python
import ctypes, os, subprocess, sys, time
from ctypes import wintypes

u = ctypes.windll.user32
u.FindWindowW.restype = wintypes.HWND
u.FindWindowW.argtypes = [wintypes.LPCWSTR, wintypes.LPCWSTR]
u.GetDlgItem.restype = wintypes.HWND
u.GetDlgItem.argtypes = [wintypes.HWND, ctypes.c_int]
u.SendMessageW.restype = ctypes.c_ssize_t
u.SendMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
u.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
u.GetWindowTextW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]

WM_COMMAND = 0x0111
WM_CLOSE = 0x0010
WM_KEYDOWN = 0x0100
BM_CLICK = 0x00F5
BM_GETCHECK = 0x00F0
CB_SETCURSEL = 0x014E
CBN_SELCHANGE = 1
VK_RIGHT = 0x27

def text(hwnd):
    buf = ctypes.create_unicode_buffer(512)
    u.GetWindowTextW(hwnd, buf, 512)
    return buf.value

def wait_window(cls, prefix, timeout=20.0):
    end = time.time() + timeout
    while time.time() < end:
        h = u.FindWindowW(cls, None) if cls else None
        if h and prefix in text(h):
            return h, text(h)
        time.sleep(0.1)
    return None, ""

def check(cond, msg):
    if not cond:
        print("FAIL:", msg)
        sys.exit(1)
    print("ok:", msg)

main = 0
p = subprocess.Popen([os.path.abspath(r"x64\Release\ModelTest.exe")], cwd=os.getcwd())
try:
    main, title = wait_window("Model Test", "FPS :")
    check(bool(main), "ModelTest main loop started (FPS in title)")
    dlg = u.FindWindowW("#32770", "種族・装備等")
    check(bool(dlg), "ModelTest dialog found")
    cb = u.GetDlgItem(dlg, 1060)
    u.SendMessageW(cb, BM_CLICK, 0, 0)
    check(u.SendMessageW(cb, BM_GETCHECK, 0, 0) == 1, "同時 checkbox toggled on")
    play = u.GetDlgItem(dlg, 1054)
    check(text(play) == "Pause", "initial Play/Pause button is Pause")
    u.SendMessageW(play, BM_CLICK, 0, 0)
    time.sleep(0.2)
    check(text(play) == "Play", "pause click -> Play")
    u.SendMessageW(play, BM_CLICK, 0, 0)
    time.sleep(0.2)
    check(text(play) == "Pause", "resume click -> Pause")
    u.SendMessageW(u.GetDlgItem(dlg, 1035), BM_CLICK, 0, 0)
    time.sleep(0.2)
    combo = u.GetDlgItem(dlg, 1046)
    u.SendMessageW(combo, CB_SETCURSEL, 1, 0)
    u.SendMessageW(dlg, WM_COMMAND, (CBN_SELCHANGE << 16) | 1046, combo)
    time.sleep(0.5)
    check("FPS :" in text(main), "ModelTest alive after control operations")
finally:
    if main:
        u.PostMessageW(main, WM_CLOSE, 0, 0)
    try:
        p.wait(timeout=5)
    except Exception:
        p.kill()
check(p.returncode == 0, "ModelTest clean exit")

win = 0
p2 = subprocess.Popen([os.path.abspath(r"samples\bin\x64\Release\ScenarioSample.exe")], cwd=os.getcwd())
try:
    win, t1 = wait_window("EwhMScenarioSample", "ScenarioSample t=")
    check(bool(win), "ScenarioSample main loop started")
    time.sleep(1.0)
    t2 = text(win)
    check(t2 != t1, "ScenarioSample time advances")
    u.PostMessageW(win, WM_KEYDOWN, VK_RIGHT, 0)
    time.sleep(0.3)
    check("event=" in text(win), "ScenarioSample title has event=")
finally:
    if win:
        u.PostMessageW(win, WM_CLOSE, 0, 0)
    try:
        p2.wait(timeout=5)
    except Exception:
        p2.kill()
check(p2.returncode == 0, "ScenarioSample clean exit")
print("ALL OK")
```

```powershell
python "$env:TEMP\ewhm_phase5_smoke.py"
```

Expected: すべて `ok:` が表示され、最後に `ALL OK`。ModelTest と ScenarioSample の両方がシェーダーを見つけて起動できることで、移動後のパス解決を確認できる。

- [ ] **Step 6: コミット**

```bash
git add -A src/app ModelTest.vcxproj
git status --short
git commit -m "アプリ UI とシェーダーを src/app 配下へ移動し、シェーダー探索パスを追加

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

Expected: `git status` で旧ルートのファイル削除と `src/app/` へのリネームが記録され、シェーダー・WinMain・resource.* の旧パスが残っていない。

---

### Task 3: WinMain の可変グローバルを `AppState` に集約し、ウィンドウ／ダイアログの UserData 経由で渡す

**Files:**
- Modify: `src/app/WinMain.cpp`

**Interfaces:**
- Consumes: Task 1 の `ModelAsset::GetBoneParent`、Task 2 の `src/app/WinMain.cpp` / `render/AppRenderer.h`
- Produces: ファイルスコープの可変グローバルなし。`struct AppState` が `EngineConfig` / `Scene` / `ModelAsset` / `ModelInstance` / `AppRenderer` / 描画フラグ / カメラ・ライト状態を保持する。

- [ ] **Step 1: グローバル定義を `AppState` 構造体へ置き換える**

`src/app/WinMain.cpp` の `#define PAI` 〜 `char execDir[512];` 付近（38〜99 行）を次の構成に置き換える。`ListRace` は const 配列なのでそのまま残す。

```cpp
namespace {

const float kPi           = 3.1415926535897932384626433832795f;
const float kTwoPi        = kPi * 2.0f;
const float kAspectRatio  = 16.f / 9.f;
const char* const kAppName   = "EwhM ver0.1";
const char* const kClassName = "Model Test";

// 旧 WinMain.cpp のファイルスコープ変数をすべて保持するアプリ状態
struct AppState {
    ewhm::EngineConfig engineConfig;
    ewhm::Scene scene;
    std::shared_ptr<ewhm::ModelAsset> pcAsset;
    std::shared_ptr<ewhm::ModelAsset> npcAsset;
    ewhm::ModelInstance* pcInst = nullptr;
    ewhm::ModelInstance* npcInst = nullptr;
    ewhm::PcLoadout pcLoadout;
    ewhm::NpcDef npcDef;
    ewhm::MotionSet pcMotionSet = ewhm::MotionSet::Default;
    app::AppRenderer renderer;
    bool rendererReady = false;
    bool animPaused = false;

    bool dispToon = true;
    bool dispToon2 = true;
    bool dispBackFace = false;
    bool dispBoth = false;
    bool pcActive = true;       // true: PC をアクティブ表示 / false: NPC

    int screenWidth = 1280;
    int screenHeight = 720;
    bool isFullscreen = false;
    RECT windowedRect = {};
    DWORD windowedStyle = 0;

    std::string execDir;
    HWND dialog = nullptr;

    // カメラ・ライト操作の状態
    float eyeScale = 1.f, eyeAlph = 0.f, eyeBeta = 0.f;
    float lightAlph = 0.f, lightBeta = 0.f;
    D3DXVECTOR3 eyeBase{ 0.f, 0.f, 3.f };
    D3DXVECTOR3 lightBaseDir{ -0.3f, -1.f, -0.3f };

    // マウスドラッグの前回位置
    short mousePrevX = -1;
    short mousePrevY = -1;
};

} // namespace

static const LPCTSTR ListRace[] = {
	"1-27-82,ヒューム♂","1-32-58,ヒューム♀",
	"1-37-31,エルヴァーン♂","1-42-4,エルヴァーン♀",
	"1-46-93,タルタル♂","1-46-93,タルタル♀",
	"1-51-89,ミスラ","1-56-59,ガルカ","1-0-0,なし" };
```

置き換え対応表（機械的に置換する）:

| 旧グローバル | `AppState` のフィールド |
|---|---|
| `g_engineConfig` | `app.engineConfig` |
| `g_scene` | `app.scene` |
| `g_pcAsset` / `g_npcAsset` | `app.pcAsset` / `app.npcAsset` |
| `g_pcInst` / `g_npcInst` | `app.pcInst` / `app.npcInst` |
| `g_pcLoadout` / `g_npcDef` | `app.pcLoadout` / `app.npcDef` |
| `g_pcMotionSet` | `app.pcMotionSet` |
| `g_appRenderer` | `app.renderer`（`app.rendererReady` で旧 `!= nullptr` 判定を置き換える） |
| `g_animPaused` | `app.animPaused` |
| `g_mDispToon` / `g_mDispToon2` / `g_mDispBackFace` / `g_mDispBoth` | `app.dispToon` / `app.dispToon2` / `app.dispBackFace` / `app.dispBoth` |
| `g_mPCFlag` | `app.pcActive` |
| `g_mScreenWidth` / `g_mScreenHeight` | `app.screenWidth` / `app.screenHeight` |
| `g_isFullscreen` / `g_windowedRect` / `g_windowedStyle` | `app.isFullscreen` / `app.windowedRect` / `app.windowedStyle` |
| `g_mEyeScale` / `g_mEyeAlph` / `g_mEyeBeta` / `g_mEyebase` | `app.eyeScale` / `app.eyeAlph` / `app.eyeBeta` / `app.eyeBase` |
| `g_mLightAlph` / `g_mLightBeta` / `g_mLightBaseDir` | `app.lightAlph` / `app.lightBeta` / `app.lightBaseDir` |
| `execDir` | `app.execDir` |
| `ffxidir` / `g_meshPath` / `g_texPath` | `WinMain` ローカルの `std::string`（下記 Step 4） |
| `hDlg2` | `app.dialog`（`WinMain` ローカルの `hDlg2` と併用） |
| `hWindow` / `Polygons` / `FPS` | `WinMain` ローカル変数（`polygons` / `fps`） |
| `AppName` / `ClassName` / `ASPECT_RATIO` / `PAI` / `PAI2` | `kAppName` / `kClassName` / `kAspectRatio` / `kPi` / `kTwoPi` |

`WinProc` 内の未使用 static 変数（`alpha` / `beta` / `Delta` / `Step` / `lDrag` / `rDrag`）は削除し、`x1` / `y1` は `app.mousePrevX` / `app.mousePrevY` に置き換える。

- [ ] **Step 2: ヘルパー関数のシグネチャを `AppState` 受け取りに変更する**

各ヘルパーを次のシグネチャにし、本体のグローバル参照を `app.`（または `state.`）に置き換える:

```cpp
static void LoadInitFile( std::string& meshPath, std::string& texPath );
static ewhm::Dno ReadComboDno( HWND dlg, int id );
static std::string GetComboText( HWND dlg, int id );
static void LoadPcLoadoutFromUI( HWND dlg, ewhm::PcLoadout& lo );
static void ApplyPcLoadoutToUI( HWND dlg, ewhm::PcLoadout& lo );
static std::string RebuildMotionCombo( HWND dlg, int comboId, const std::vector<std::string>& names,
                                       const std::string& desired );
static ewhm::ModelInstance* GetActiveInstance( AppState& app );
static ewhm::AnimationPlayer* GetActivePlayer( AppState& app );
static void UpdateAppCameraEye( AppState& app );
static void UpdateAppLightDirection( AppState& app );
static void InitAppRendererState( AppState& app );
static void PlayPcMotion( AppState& app, const std::string& name );
static void PlayNpcMotion( AppState& app, const std::string& name );
static void ApplyInstanceVisibility( AppState& app );
static void ApplyPauseSpeedToPlayers( AppState& app );
static std::string EnsureExportPath( const char* path, const char* ext );
static bool ConfirmExportOverwrite( const std::string& targetPath );
static void ShutdownApp( AppState& app );
static void UpdateAnimControlState( AppState& app, HWND hWnd );
static void ReloadPcAsset( AppState& app, HWND dlg );
static void ReloadNpcAsset( AppState& app, HWND dlg );
bool ChangeInventory( HWND in_hWnd, const char* execDir, char* RaceName );
static void ToggleFullscreen( AppState& app, HWND hWnd );
```

主な変更内容:

- `LoadInitFile` は `.ini` の `MESH_PATH` / `TEX_PATH` を `std::string` へ読み込むだけにする（旧 `ffxidir` 代入は直後にレジストリで上書きされていたため不要）。

```cpp
static void LoadInitFile( std::string& meshPath, std::string& texPath )
{
	std::ifstream ifs( ".ini" );
	if ( !ifs.is_open() ) return;
	std::string line;
	while ( std::getline( ifs, line ) ) {
		const size_t pos = line.find( '=' );
		if ( pos == std::string::npos ) continue;
		std::string key = line.substr( 0, pos );
		std::string val = line.substr( pos + 1 );
		key.erase( key.find_last_not_of( " \t\r\n" ) + 1 );
		key.erase( 0, key.find_first_not_of( " \t\r\n" ) );
		val.erase( val.find_last_not_of( " \t\r\n" ) + 1 );
		val.erase( 0, val.find_first_not_of( " \t\r\n" ) );
		if ( key == "MESH_PATH" ) meshPath = val;
		else if ( key == "TEX_PATH" ) texPath = val;
	}
}
```

- `UpdateAppCameraEye(AppState& app)` は `app.eyeAlph` / `app.eyeBeta` / `app.eyeScale` / `app.eyeBase` を使い、`app.renderer.camera` を更新する。先頭の null ガードは `if ( !app.rendererReady ) return;` にする。
- `UpdateAppLightDirection(AppState& app)` は `app.lightAlph` / `app.lightBeta` / `app.lightBaseDir` を使って `app.renderer.light.direction` を更新する。先頭ガードは `if ( !app.rendererReady ) return;`。
- `InitAppRendererState(AppState& app)` は `if ( !app.rendererReady ) return;` にし、`app.renderer.camera` / `light` / `options` に `app.dispToon2` 等を反映する。
- `PlayPcMotion` / `PlayNpcMotion` は `app.pcInst` / `app.npcInst`、`app.pcMotionSet`、`app.animPaused` を使う。
- `ApplyInstanceVisibility(AppState& app)` は `app.dispBoth` / `app.pcActive` / `app.pcInst` / `app.npcInst` を使う。
- `ApplyPauseSpeedToPlayers(AppState& app)` は `app.animPaused` / `app.dispBoth` / `app.pcInst` / `app.npcInst` を使い、アクティブ側は `GetActivePlayer(app)` で取得する。
- `ShutdownApp(AppState& app)`:

```cpp
static void ShutdownApp( AppState& app )
{
	std::vector<ewhm::ModelInstance*> instances = app.scene.GetInstances();
	for ( size_t i = 0; i < instances.size(); ++i ) {
		if ( instances[i] ) app.scene.RemoveInstance( *instances[i] );
	}
	app.pcInst = nullptr;
	app.npcInst = nullptr;
	app.pcAsset.reset();
	app.npcAsset.reset();
	app.renderer.Shutdown();
	app.rendererReady = false;
}
```

- `UpdateAnimControlState(AppState& app, HWND hWnd)` は `app.animPaused` と `GetActivePlayer(app)` を使う。
- `ReloadPcAsset(AppState& app, HWND dlg)` は `app.pcLoadout` / `app.engineConfig` / `app.pcMotionSet` / `app.scene` / `app.pcAsset` / `app.pcInst` を使う。`ReloadNpcAsset` も同様に `app.npcDef` / `app.npcAsset` / `app.npcInst` を使う。
- `ChangeInventory(HWND in_hWnd, const char* execDir, char* RaceName)` は引数の `execDir` を使う（本体の `sprintf(ListName, "...%s...", execDir, ...)` はそのまま）。
- `ToggleFullscreen(AppState& app, HWND hWnd)` は `app.isFullscreen` / `app.windowedRect` / `app.windowedStyle` を使う。

- [ ] **Step 3: ウィンドウ／ダイアログプロシージャを UserData 経由にする**

`WinProc` の先頭:

```cpp
LRESULT CALLBACK WinProc( HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam )
{
	AppState* app = nullptr;
	if ( msg == WM_NCCREATE ) {
		CREATESTRUCT* cs = reinterpret_cast<CREATESTRUCT*>( lParam );
		app = static_cast<AppState*>( cs->lpCreateParams );
		SetWindowLongPtr( hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>( app ) );
	} else {
		app = reinterpret_cast<AppState*>( GetWindowLongPtr( hWnd, GWLP_USERDATA ) );
	}
	if ( !app ) return DefWindowProc( hWnd, msg, wParam, lParam );
```

`WinProc` 内の旧グローバル参照は `app->...` に置き換える。主な箇所:
- `WM_SIZE`: `if ( wParam != SIZE_MINIMIZED && app->rendererReady )` で `app->screenWidth` / `app->screenHeight` 更新と `app->renderer.Resize(nw, nh)`。
- `WM_KEYDOWN` F11: `ToggleFullscreen( *app, hWnd )`。
- `WM_MOUSEWHEEL`: 先頭 `if ( !app->rendererReady ) break;`、`app->eyeScale`、`UpdateAppCameraEye( *app )`。
- `WM_MOUSEMOVE`: 一時変数 `short x2 = LOWORD(lParam), y2 = HIWORD(lParam);` とし、`app->mousePrevX` / `app->mousePrevY`、`app->screenWidth`、`app->eyeAlph` / `eyeBeta` / `lightAlph` / `lightBeta`、`UpdateAppCameraEye( *app )` / `UpdateAppLightDirection( *app )`、末尾で `app->mousePrevX = x2; app->mousePrevY = y2;`。
- `WM_COMMAND`: `ID_MNU_SAVE` / `ID_MNU_SAVEFBX` / `ID_MNU_SAVEX` は `app->pcActive` / `app->pcAsset` / `app->npcAsset` / `app->pcMotionSet` / `app->engineConfig` 等を使う。`ID_MNU_SAVE4VIEW` は `app->rendererReady && app->renderer.SaveOrthographicViews( app->scene, outDir )`。`ID_MNU_INVENT` は `ShowWindow( app->dialog, SW_SHOW )`。

`Dlg2Proc` の先頭:

```cpp
LRESULT CALLBACK Dlg2Proc( HWND in_hWnd, UINT in_Message, WPARAM in_wParam, LPARAM in_lParam )
{
	if ( in_Message == WM_INITDIALOG ) {
		SetWindowLongPtr( in_hWnd, DWLP_USER, (LONG_PTR)in_lParam );
	}
	AppState* app = reinterpret_cast<AppState*>( GetWindowLongPtr( in_hWnd, DWLP_USER ) );
	if ( !app ) return FALSE;
```

`Dlg2Proc` 内の旧グローバル参照は `app->...` に置き換える。主な箇所:
- `WM_INITDIALOG`: `app->dispToon2 = false;` / `app->dispToon = false;` / `app->dispBackFace = false;` / `app->dispBoth = false;` / `app->pcActive = true;`、`ChangeInventory( in_hWnd, app->execDir.c_str(), RaceName )`、NPC リストのパスは `app->execDir.c_str()` を使う。
- `WM_TIMER`: `UpdateAnimControlState( *app, in_hWnd )`。
- `IDC_COMBO1`: `ChangeInventory( in_hWnd, app->execDir.c_str(), RaceName )`、`ReloadPcAsset( *app, in_hWnd )`（`g_mShlBoneTbl` への代入は Task 1 で削除済み）。
- `IDC_COMBO8` / `IDC_COMBO9`: `PlayPcMotion( *app, ComboString )` / `PlayNpcMotion( *app, ComboString )`、`UpdateAnimControlState( *app, in_hWnd )`。
- `IDC_COMBO31`: `ReloadNpcAsset( *app, in_hWnd )`。
- `IDC_RADIO1..4`: `app->pcMotionSet` を設定し、`app->pcAsset` / `app->pcMotionSet` を使って一覧更新・再生・`UpdateAnimControlState( *app, in_hWnd )`。
- `IDC_RADIO8` / `IDC_RADIO9`: `app->pcActive`、`app->pcInst` / `app->npcInst`、`app->animPaused`、`ApplyInstanceVisibility( *app )`、`UpdateAnimControlState( *app, in_hWnd )`。
- `IDC_CHECK4`: `app->dispBoth = ...`、`ApplyInstanceVisibility( *app )`、`ApplyPauseSpeedToPlayers( *app )`、`UpdateAnimControlState( *app, in_hWnd )`。
- `IDC_CHECK1..3`: `app->dispToon2` / `app->dispToon` / `app->dispBackFace` を反転し、`if ( app->rendererReady ) app->renderer.options.*` を更新。
- `IDC_EDIT1` / `IDC_SPIN1`: `app->pcAsset->GetBoneParent(...)`（Task 1 のコードの `g_pcAsset` を `app->pcAsset` に置換）。
- `IDC_BTN_ANIM_PLAY` / `PREV` / `NEXT` / `FIRST` / `LAST`、`WM_HSCROLL`（スライダー）: `app->animPaused`、`ApplyPauseSpeedToPlayers( *app )`、`GetActivePlayer( *app )`、`UpdateAnimControlState( *app, in_hWnd )`。

- [ ] **Step 4: `WinMain` を `AppState` ローカル変数で書き換える**

`int __stdcall WinMain(...)` の先頭で `AppState app;` を宣言し、次のように置き換える:

```cpp
	HKEY hKey;
	char dirBuf[512] = {};
	GetCurrentDirectory( sizeof(dirBuf), dirBuf );
	app.execDir = dirBuf;
	std::string meshPath, texPath;
	LoadInitFile( meshPath, texPath );

	std::string ffxiDir;
	{
		char regBuf[512] = {};
		if ( ERROR_SUCCESS == RegOpenKeyEx( HKEY_LOCAL_MACHINE,
			"SOFTWARE\\PlayOnline\\InstallFolder", 0, KEY_READ | KEY_WOW64_32KEY, &hKey ) ) {
			DWORD dwData = sizeof( regBuf );
			DWORD dwType = REG_SZ;
			RegQueryValueEx( hKey, "0001", NULL, &dwType, (LPBYTE)regBuf, &dwData );
			RegCloseKey( hKey );
			regBuf[sizeof(regBuf) - 1] = '\0';
			ffxiDir = regBuf;
		}
		if ( ffxiDir.empty() ) {
			MessageBox( NULL, "FinalFantasyXIをインストールしているPCで起動してください。！", "FF XI がインストールされてません", MB_OK );
			return -1;
		}
	}
	if ( ffxiDir.back() != '\\' ) ffxiDir.push_back( '\\' );
	app.engineConfig.ffxiDir          = ffxiDir;
	app.engineConfig.listDir          = app.execDir + "\\List";
	app.engineConfig.meshRedirectPath = meshPath;
	app.engineConfig.texRedirectPath  = texPath;
```

- ウィンドウ作成は `CreateWindowEx( ..., &app )` にして lpParam に `&app` を渡す（`kClassName` / `kAppName` を使う）。ウィンドウサイズ計算・`hWindow` はローカル変数。
- ダイアログ作成は `HWND hDlg2 = CreateDialogParam( (HINSTANCE)GetWindowLongPtr(hWindow, GWLP_HINSTANCE), MAKEINTRESOURCE(IDD_DIALOG2), NULL, (DLGPROC)Dlg2Proc, (LPARAM)&app );` にし、直後に `app.dialog = hDlg2;`。
- `g_appRenderer = new app::AppRenderer();` と `delete` を削除し、`app.renderer.Initialize( hWindow, app.screenWidth, app.screenHeight )` を使う。成功後に `app.rendererReady = true;`。失敗時は `ShutdownApp( app )` → `timeEndPeriod(1)` → `return false;`。

```cpp
	if ( !app.renderer.Initialize( hWindow, app.screenWidth, app.screenHeight ) ) {
		MessageBox( NULL, "Direct3D の初期化に失敗しました。", "Error", MB_OK | MB_ICONERROR );
		ShutdownApp( app );
		timeEndPeriod( 1 );
		return false;
	}
	app.rendererReady = true;
	InitAppRendererState( app );
```

- PC/NPC 読み込みは `app.engineConfig` / `app.pcLoadout` / `app.npcDef` / `app.pcAsset` / `app.npcAsset` / `app.scene` / `app.pcInst` / `app.npcInst` を使う。失敗時の `ShutdownApp( app )` に変更。
- 初期モーションは `app.pcMotionSet = ewhm::MotionSet::Default;` にして `g_mPCMotion = 0;` は削除（Task 1 で削除済みなら不要）。`RebuildMotionCombo( hDlg2, ... )`、`PlayPcMotion( app, sel )`、`PlayNpcMotion( app, sel )`、`UpdateAnimControlState( app, hDlg2 )`。
- メインループの FPS カウンタ（`cnt` / `BeforeTime` / `LastFrameTime` / `FPS`）と `Polygons` は `WinMain` のローカル変数（`unsigned long polygons = 0;` / `unsigned long fps = 0;`）にする（ループ内 `static DWORD cnt...` もローカルへ）。
- ループ内の `g_scene.Update(dt)` → `app.scene.Update(dt)`、`g_pcInst` → `app.pcInst`、`g_appRenderer` → `app.renderer`、`AppName` → `kAppName`、`Polygons` → `polygons`、`FPS` → `fps`。
- 終了時 `ShutdownApp( app )`。

- [ ] **Step 5: ビルド・スモーク・自動 UI テストで検証する**

4 構成ビルド（Task 2 と同じコマンド）で 0 errors を確認し、Task 2 で作成した `%TEMP%\ewhm_phase5_smoke.py` をリポジトリルートから再実行する:

```powershell
python "$env:TEMP\ewhm_phase5_smoke.py"
```

Expected: `ALL OK`（同時チェック、Play/Pause、NPC ラジオ、モーション変更、ScenarioSample 起動がすべて成功）。

グローバル残存確認:

```bash
git grep -nE "^\s*(static\s+)?(bool|int|long|float|char|std::string|std::shared_ptr|ewhm::|app::|HWND|DWORD|RECT|D3DXVECTOR3)[^;(]*g_(m|pc|npc|app|is|anim|engine)|^\s*char\s+(ffxidir|execDir)|g_mEye|g_mLight|g_isFullscreen|g_windowed" -- src/app/WinMain.cpp || true
```

Expected: 出力なし（`ListRace` と関数ローカル変数のみ残る）。

- [ ] **Step 6: コミット**

```bash
git add src/app/WinMain.cpp
git commit -m "WinMain のグローバル状態を AppState に集約し UserData 経由で渡す

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 4: 使用ドキュメントと公開ヘッダコメントを最終実装に合わせる

**Files:**
- Modify: `docs/ewhm-library-usage.md`
- Modify: `include/ewhm/ewhm.h`（`ScenarioRunner` クラスコメントの `SetSpeed` の記述を実装に合わせる）

**Interfaces:**
- Consumes: Task 1 の `ModelAsset::GetBoneParent`、Task 2/3 の最終ディレクトリ構成・起動方法、Phase 2〜4 の実装済み API
- Produces: なし（ドキュメント・コメントのみ）

- [ ] **Step 1: ヘッダコメントの `SetSpeed` 記述を実装に合わせる**

`include/ewhm/ewhm.h` の `ScenarioRunner` クラスコメント（228 行付近）:

```cpp
// - Pause 中の Update では時刻・モーションとも進めない。SetSpeed はシナリオとモーションの双方に掛かる。
```

を実際の挙動（`m_speed` はシナリオ時刻に掛かり、シナリオ時刻に紐づくモーション再生も同じ倍率で進む。モーション自体の基準速度は各 `play` cue の `speed`）に合わせて変更する:

```cpp
// - Pause 中の Update では時刻・モーションとも進めない。SetSpeed はシナリオ時刻の進み方を変え、
//   シナリオ時刻に紐づくモーション再生も同じ倍率で進む（モーション自体の基準速度は各 play cue の speed）。
```

- [ ] **Step 2: `docs/ewhm-library-usage.md` の古い記述を修正する**

1. 冒頭の注意書き（5〜7 行）を、最終実装に合わせた内容へ差し替える:

```markdown
> **状態（2026-12-19）**
> このドキュメントは移行フェーズ1〜5完了後の最終実装（`EwhM_Core` / `EwhM_Scenario` / `EwhM_Export` / `include/ewhm/` / ModelTest / ScenarioSample）に合わせた内容です。
```

2. 「構成と依存」のモジュール表の下に、最終ディレクトリ構成を追記する:

```markdown
### ディレクトリ構成

```
include/ewhm/       公開ヘッダ（ewhm.h、Scenario.h、DxMath.h）
src/core/           モデルデータ・ローダ・パス解決・アニメーション評価・描画用データ（EwhM_Core）
src/scenario/       シナリオデータ・JSON・ランナー（EwhM_Scenario）
src/export/         FBX/MQO/X エクスポート・テクスチャ PNG（EwhM_Export）
src/app/            ModelTest の UI（WinMain.cpp、resource.*、app.manifest、icon1.ico）
src/app/render/     DX11 レンダラ（参照実装）・4面図（AppRenderer）
src/app/shaders/    HLSL・toon_ramp.bmp
samples/ScenarioSample/  検証用の最小ホストアプリ（AppRenderer を取り込む）
samples/scenario.json    サンプルシナリオ
```

- シェーダーと `toon_ramp.bmp` は `src/app/shaders/` にあります。`AppRenderer` はカレントディレクトリ、カレントディレクトリ配下の `src/app/shaders/`、実行ファイルディレクトリ、実行ファイルから 1〜4 階層上の `src/app/shaders/` の順で探索します。ModelTest / ScenarioSample はリポジトリルートをカレントディレクトリにして起動する想定です（`.ini` と `List/` もリポジトリルートから読みます）。
```

3. `#include <ewhm/EngineConfig.h>   // ヘッダ名はフェーズ2で確定` を `#include <ewhm/ewhm.h>` に変更する。

4. Dno の例（96〜97 行）を `ParseDno` の実際のシグネチャに合わせる:

```cpp
ewhm::PcLoadout loadout;
loadout.type = 0;                 // 種族番号 0-7（ヒューム♂, ヒューム♀, エル♂, エル♀, タル♂, タル♀, ミスラ, ガルカ）
ewhm::Dno dno = 0;
ewhm::ParseDno( "1-12-34", &dno );  // bool ParseDno(std::string_view, Dno*)
loadout.race = dno;
loadout.face = dno;               // 実際は各部位の Dno を ParseDno で変換して設定する
// hands / legs / feet / weaponR / weaponL / weaponRanged も同様。0 は未装備
```

5. `#include <ewhm/Scene.h>` を `#include <ewhm/ewhm.h>` に変更する。

6. 「モデルの読み込みと表示」の箇条書きに `GetBoneParent` を追記する:

```markdown
- `ModelAsset::GetBoneParent( boneIndex )` で親ボーン番号を取得できます（範囲外は `-1`）。`GetBoneCount()` と併用します。
```

7. `Scene` の箇条書きにある「`samples/` は `src/app/render/` の参照レンダラを取り込んで使います（フェーズ4で追加）」を `samples/ScenarioSample` の説明に更新する:

```markdown
- 検証用の最小ホスト `samples/ScenarioSample` が `src/app/render/` の参照レンダラを取り込み、`samples/scenario.json` を再生します。
```

8. `SetSpeed` の記述（329 行）を修正する:

```markdown
- `SetSpeed` はシナリオ時刻の進み方を変え、シナリオ時刻に紐づくモーション再生も同じ倍率で進みます（モーション自体の基準速度は各 `play` cue の `speed`）。`Pause` 中は `Update(dt)` を呼んでもシナリオ時刻・モーション時刻とも進めない（`Play` で再開）。
```

9. 最後の「現時点の実装状況」セクションを最終状態に差し替える:

```markdown
## 実装状況

2026-12-19 時点で移行フェーズ1〜5が完了しています。

- `EwhM_Core`: モデル・モーション読込、公開 API（`EngineConfig` / `ModelAsset` / `ModelInstance` / `AnimationPlayer` / `Scene`）、描画用データビュー、`ParseDno` / `FormatDno`、`ModelAsset::GetBoneParent`。
- `EwhM_Scenario`: 最小 JSON 入出力、`Scenario`、`ScenarioRunner`。
- `EwhM_Export`: `ExportFbx` / `ExportMqo` / `ExportX` とテクスチャ PNG（GPU 非依存）。
- `ModelTest`: UI と `AppRenderer`（`src/app/`、`src/app/render/`、`src/app/shaders/`）。旧モデル内部アクセスとグローバル状態は除去済み。
- `samples/ScenarioSample` と `samples/scenario.json` で複数モデルの同時表示とシナリオ再生を検証できます。

詳細な設計は [設計書](superpowers/specs/2026-12-18-ewhm-library-redesign-design.md) を参照してください。
```

- [ ] **Step 3: 記載内容の整合性を確認する**

```bash
git grep -nE "EngineConfig\.h|Scene\.h|予定仕様|フェーズ2で確定|フェーズ4で追加|双方に掛かる|同じ倍率がかかります|SetSpeed はシナリオとモーション" -- docs/ewhm-library-usage.md include/ewhm/ewhm.h || true
```

Expected: 出力なし。

- [ ] **Step 4: コミット**

```bash
git add docs/ewhm-library-usage.md include/ewhm/ewhm.h
git commit -m "使用ドキュメントと ScenarioRunner コメントを最終実装に合わせて更新

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 5: 最終検証（4構成ビルド・残存参照・UI／サンプル自動テスト）

**Files:**
- なし（検証のみ。問題が見つかった場合は該当タスクのファイルを修正して再検証・コミットする）

**Interfaces:**
- Consumes: Task 1〜4 のすべての成果物
- Produces: フェーズ5完了の検証記録

- [ ] **Step 1: 4 構成をクリーンビルドする**

リポジトリルートで:

```powershell
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -t:Rebuild -p:Configuration=Release -p:Platform=x64 -m
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -t:Rebuild -p:Configuration=Debug -p:Platform=x64 -m
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -t:Rebuild -p:Configuration=Release -p:Platform=Win32 -m
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -t:Rebuild -p:Configuration=Debug -p:Platform=Win32 -m
```

Expected: 4 構成とも 0 errors。`EwhM_Core` / `EwhM_Scenario` / `EwhM_Export` / `ScenarioSample` は新規警告 0、ModelTest は既存のレガシー警告のみ。

- [ ] **Step 2: 構成・依存・残存グローバルの grep 確認**

```bash
# アプリから旧モデル内部・グローバルへの参照が無い
git grep -nE "InternalAccess|Model\.h|\bCModel\b|\bCPC\b|\bCNPC\b|GetBoneParentNo|g_m[a-zA-Z]|g_pcAsset|g_npcAsset|g_appRenderer|g_engineConfig|g_mPCFlag|ffxidir|execDir" -- src/app || true

# 旧ルート配置が残っていない（すべて失敗すれば OK）
ls WinMain.cpp WinMain.h resource.rc resource.h app.manifest icon1.ico *.hlsl toon_ramp.bmp 2>/dev/null || true

# 最終配置の確認
git ls-files src/app include/ewhm src/core src/scenario src/export samples | sort

# 公開ヘッダに内部クラスが露出していない
git grep -nE "CModel|CMesh|CMaterial|CPC|CNPC|fbxsdk|d3d11|ID3D11" -- include/ewhm || true
```

Expected: 1 つ目・4 つ目は出力なし、2 つ目は出力なし、3 つ目は `src/app/WinMain.cpp` / `src/app/resource.*` / `src/app/render/AppRenderer.*` / `src/app/shaders/*`（HLSL と `toon_ramp.bmp`）/ `include/ewhm/ewhm.h` 等が存在する。

- [ ] **Step 3: 自動スモークテストを最終確認として再実行する**

```powershell
python "$env:TEMP\ewhm_phase5_smoke.py"
```

Expected: `ALL OK`。
- ModelTest: ウィンドウ起動（タイトルに `FPS :`）、ダイアログ検出、`同時` チェック ON、Play→`Play` / Pause→`Pause` の表示切替、NPC ラジオ切替、PC モーション変更後も生存、正常終了。
- ScenarioSample: 起動・タイトル `ScenarioSample t=`、時刻前進、`event=` 表示、キー入力後も生存、正常終了。

- [ ] **Step 4: 作業ツリーの確認**

```bash
git status --short
```

Expected: 追跡ファイルの変更有りはコミット済みでクリーン（`.superpowers/sdd/` の台帳・レビュー diff のみ未追跡または無視）。一時テストスクリプトは `%TEMP%` にありリポジトリ内に残っていない。

- [ ] **Step 5: 問題があれば修正して再コミット**

検証で失敗した場合は原因を修正し、該当タスクの検証コマンドを再実行してコミットする。すべて通過した場合は追加コミット不要。
