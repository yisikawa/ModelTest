# EwhM ライブラリ化 フェーズ1（下準備）Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 単一プロジェクト（ModelTest.exe）のまま、C++17 化・DirectX SDK (June 2010) 除去・static 行列の除去・UI 非依存のパス解決・CPU テクスチャ保持・FBX エクスポーター分離を行い、以降のライブラリ切り出し（フェーズ2〜5）の下地を作る。

**Architecture:** 設計書 [docs/superpowers/specs/2026-12-18-ewhm-library-redesign-design.md](../specs/2026-12-18-ewhm-library-redesign-design.md) の「移行フェーズ 1. 下準備」を実装する。新しいライブラリやディレクトリ構成はまだ作らず、既存の `ModelTest.vcxproj` にファイルを追加するだけにとどめる。各タスク終了時点で `ModelTest.exe` は従来どおりビルド・起動でき、機能が維持されていること。

**Tech Stack:** C++ / DirectX 11 / HLSL / Win32 Dialog (resource.rc) / FBX SDK 2020.2.1 / DirectXTex (NuGet) / MSBuild (v143)

**この計画の範囲:** フェーズ1（下準備）のみ。フェーズ2（Core 切り出し・AppRenderer）以降はフェーズ1完了後に別計画として作成する。

## Global Constraints

- ビルド検証は必ず msbuild を使用する（ユーザー指示）:
  - `msbuild ModelTest.sln -p:Configuration=Debug -p:Platform=x64 -m`
  - `msbuild ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`
- テストフレームワークは導入しない（設計書「検証」）。各タスクの自動検証はビルド成功、機能検証はアプリ起動による目視確認。
- アプリはリポジトリルートを作業ディレクトリにして `.\x64\Release\ModelTest.exe` を起動する（hlsl / toon_ramp.bmp / List / .ini を相対パスで参照するため）。
- 対象は x64（Debug/Release）。Win32 構成はビルド設定（`stdcpp17`・DirectX SDK パス除去）を揃えるが、動作確認は x64 を対象とする。
- DirectX SDK (June 2010) と `d3dx11.lib` / `d3dx11.h` に依存しない。DirectX は Windows SDK 同梱分（`d3d11.lib` / `dxgi.lib` / `d3dcompiler.lib`）のみ。
- FBX SDK のパスは全構成で 2020.2.1 に統一する（Release|Win32 の 2020.2 を 2020.2.1 にする）。
- コメント・コミットメッセージは既存コードに合わせて日本語で書く。
- コミット末尾に `Co-Authored-By: Claude Code <noreply@anthropic.com>` を付ける。
- 行番号は計画作成時点（HEAD 90d9d54）のもの。編集で行がずれた場合はコード文字列を目印に探す。
- シェーダーは msbuild ではコンパイルされない（実行時に `D3DCompileFromFile` で読み込む）。シェーダーは今回変更しない。

---

### Task 1: C++17 設定と DirectX SDK (June 2010) / d3dx11 の除去

**Files:**
- Modify: `ModelTest.vcxproj:83-97`（IncludePath / LibraryPath）
- Modify: `ModelTest.vcxproj:108-123, 152-175, 204-219, 248-271`（各 ClCompile）
- Modify: `ModelTest.vcxproj:130, 182, 226, 278`（AdditionalDependencies）
- Modify: `SaveFile.cpp:5`（未使用の `<d3dx11.h>`）

**Interfaces:**
- Consumes: なし
- Produces: 全構成が `/std:c++17` でビルドされる状態。DirectX SDK のインクルード/ライブラリパスと `d3dx11.lib` が存在しない状態。

- [ ] **Step 1: 4 つの ClCompile に `LanguageStandard` を追加**

`ModelTest.vcxproj` の各 `<ClCompile>` ブロック（Debug|Win32 / Release|Win32 / Debug|x64 / Release|x64）の `<WarningLevel>Level3</WarningLevel>` の直後に次の 1 行を追加する（4 箇所すべて）。

```xml
      <LanguageStandard>stdcpp17</LanguageStandard>
```

- [ ] **Step 2: DirectX SDK (June 2010) のパスを除去し、FBX SDK を 2020.2.1 に統一**

`ModelTest.vcxproj` の 4 つの PropertyGroup（83-97 行）を次のとおり書き換える。

Debug|Win32:
```xml
    <IncludePath Condition="'$(Configuration)|$(Platform)'=='Debug|Win32'">C:\Program Files\Autodesk\FBX\FBX SDK\2020.2.1\include;$(IncludePath)</IncludePath>
    <LibraryPath Condition="'$(Configuration)|$(Platform)'=='Debug|Win32'">C:\Program Files\Autodesk\FBX\FBX SDK\2020.2.1\lib\vs2019\x86\debug;$(LibraryPath)</LibraryPath>
```
Release|Win32:
```xml
    <IncludePath>C:\Program Files\Autodesk\FBX\FBX SDK\2020.2.1\include;$(IncludePath)</IncludePath>
    <LibraryPath>C:\Program Files\Autodesk\FBX\FBX SDK\2020.2.1\lib\vs2019\x86\release;$(LibraryPath)</LibraryPath>
```
Debug|x64:
```xml
    <IncludePath>C:\Program Files\Autodesk\FBX\FBX SDK\2020.2.1\include;$(IncludePath)</IncludePath>
    <LibraryPath>C:\Program Files\Autodesk\FBX\FBX SDK\2020.2.1\lib\vs2019\x64\Debug;$(LibraryPath)</LibraryPath>
```
Release|x64:
```xml
    <IncludePath>C:\Program Files\Autodesk\FBX\FBX SDK\2020.2.1\include;$(IncludePath)</IncludePath>
    <LibraryPath>C:\Program Files\Autodesk\FBX\FBX SDK\2020.2.1\lib\vs2019\x64\release;$(LibraryPath)</LibraryPath>
```

- [ ] **Step 3: `d3dx11.lib` を 4 つのリンク設定から除去**

`ModelTest.vcxproj` の 4 箇所の `<AdditionalDependencies>` から `d3dx11.lib;` を削除する。結果は次の 2 パターンになる（Win32 は libfbxsdk が先頭、x64 は末尾）。

```xml
      <AdditionalDependencies>libfbxsdk.lib;d3d11.lib;dxgi.lib;d3dcompiler.lib;dxguid.lib;winmm.lib;odbc32.lib;odbccp32.lib;%(AdditionalDependencies)</AdditionalDependencies>
```
```xml
      <AdditionalDependencies>d3d11.lib;dxgi.lib;d3dcompiler.lib;dxguid.lib;winmm.lib;odbc32.lib;odbccp32.lib;libfbxsdk.lib;%(AdditionalDependencies)</AdditionalDependencies>
```

- [ ] **Step 4: `SaveFile.cpp` から未使用の `<d3dx11.h>` を削除**

`SaveFile.cpp:5` の `#include <d3dx11.h>` を削除する。

- [ ] **Step 5: ビルドして成功を確認（x64 Debug / Release）**

Run:
```powershell
msbuild ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m
msbuild ModelTest.sln -p:Configuration=Debug -p:Platform=x64 -m
```
Expected: 両方ビルド成功（0 エラー）。C++17 化でコンパイルエラーが出た場合（例: `register` キーワード等）は、挙動を変えない最小の修正で解消する。

- [ ] **Step 6: 動作確認**

リポジトリルートで `.\x64\Release\ModelTest.exe` を起動し、PC モデルが表示され、モーション再生・装備変更が従来どおり動くことを確認する。

- [ ] **Step 7: Commit**

```bash
git add ModelTest.vcxproj SaveFile.cpp
git commit -m "ビルドを C++17 にし、DirectX SDK (June 2010) と d3dx11 への参照を除去

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 2: `CMotionElement` の static 行列返却を出力引数化し、`GetScreenPosition` を削除

**Files:**
- Modify: `Model.h:368-373`（`CMotionElement` 宣言）
- Modify: `Model.h:482`（`CData::GetScreenPosition` 宣言削除）
- Modify: `Model_Anim.cpp:590-840`（6 関数）
- Modify: `Model.cpp:641`（`GetMotionMatrix` 呼び出し）
- Modify: `SaveFile.cpp:1066-1079, 1752-1755`（`GetAnimationMatrix` 呼び出し）
- Modify: `Model_Common.cpp:980-1025`（`GetScreenPosition` 定義削除）

**Interfaces:**
- Consumes: なし
- Produces:
  - `virtual void CMotionElement::GetMotionMatrix( float time, D3DXMATRIX* iMatrix, D3DXMATRIX* oMatrix )`
  - `virtual void CMotionElement::GetMotionMatrix2( float time, D3DXMATRIX* oMatrix )`
  - `virtual void CMotionElement::GetAnimationMatrix( int keyNo, D3DXMATRIX* iMatrix, D3DXMATRIX* oMatrix )`
  - `virtual void CMotionElement::GetMotionScaling( float time, D3DXMATRIX* oMatrix )`
  - `virtual void CMotionElement::GetMotionTranslate( float time, D3DXMATRIX* oMatrix )`
  - `virtual void CMotionElement::GetMotionRotation( float time, D3DXMATRIX* oMatrix )`
  - （いずれも関数内 `static D3DXMATRIX` を廃止し、`oMatrix` に書き込む）

- [ ] **Step 1: `Model.h` の宣言を差し替える**

`Model.h:368-373` を次のように変更:

```cpp
	virtual void GetMotionMatrix(float time, D3DXMATRIX *iMatrix, D3DXMATRIX *oMatrix);
	virtual void GetMotionMatrix2(float time, D3DXMATRIX *oMatrix);
	virtual void GetAnimationMatrix(int keyNo, D3DXMATRIX *iMatrix, D3DXMATRIX *oMatrix);
	virtual void GetMotionScaling(float time, D3DXMATRIX *oMatrix);
	virtual void GetMotionTranslate( float time, D3DXMATRIX *oMatrix );
	virtual void GetMotionRotation( float time, D3DXMATRIX *oMatrix );
```

- [ ] **Step 2: `GetScreenPosition` の宣言を削除する**

`Model.h:482` の `virtual bool	GetScreenPosition( D3DXVECTOR4 &pos );` の行を削除する。

- [ ] **Step 3: `Model_Anim.cpp` の 6 関数を書き換える（`static` を出力引数へ）**

`GetMotionScaling`（590-620 行）:
```cpp
void CMotionElement::GetMotionScaling( float time, D3DXMATRIX *oMatrix )
{
	unsigned long KeyNum = m_ScalingKeyNum;
	KEYSCALING *pKeys = m_pScalingKeys;

	float fTime = (float)fmod( time, (float)pKeys[KeyNum-1].Time );

	// 現在の時間がどのキー近辺にあるか？
	unsigned long i = 0;
	for ( i = 0; i < KeyNum; i++ ) if ( fTime <= (float)pKeys[i].Time ) break;

	// 前後のキーを設定
	unsigned long Key0 = (i == 0) ? (0) : (i - 1);
	unsigned long Key1 = (i == KeyNum) ? (0) : (i);

	// 前のフレーム時間と後ろのフレーム時間
	float fTime1 = (float)pKeys[Key0].Time;
	float fTime2 = (float)pKeys[Key1].Time;

	// 線形補完
	float LerpValue = 0;
	if ( fTime1 != fTime2 ) LerpValue = (fTime - fTime1)  / (fTime2 - fTime1);

	D3DXVECTOR3 vScale;
	D3DXVec3Lerp( &vScale, &pKeys[Key0].Scale, &pKeys[Key1].Scale, LerpValue );
	D3DXMatrixScaling( oMatrix, vScale.x, vScale.y, vScale.z );
}
```

`GetMotionTranslate`（625-655 行）: 同様に `static D3DXMATRIX Matrix;` を削除し、シグネチャを `void CMotionElement::GetMotionTranslate( float time, D3DXMATRIX *oMatrix )`、`D3DXMatrixTranslation( &Matrix, ... )` を `D3DXMatrixTranslation( oMatrix, vPos.x, vPos.y, vPos.z );` に変え、`return &Matrix;` を削除する。

`GetMotionRotation`（660-702 行）: 同様に `static D3DXMATRIX Matrix;` を削除し、シグネチャを `void CMotionElement::GetMotionRotation( float time, D3DXMATRIX *oMatrix )`、`D3DXMatrixRotationQuaternion( &Matrix, &quat );` を `D3DXMatrixRotationQuaternion( oMatrix, &quat );` に変え、`return &Matrix;` を削除する。

`GetAnimationMatrix`（706-723 行）:
```cpp
void CMotionElement::GetAnimationMatrix(int keyNo, D3DXMATRIX *iMatrix, D3DXMATRIX *oMatrix)
{
	D3DXVECTOR3 vCT(0.f, 0.f, 0.f);
	D3DXMatrixIdentity(oMatrix);

	if ((m_RotationKeyNum + m_TranslateKeyNum + m_ScalingKeyNum) <= 0) return;

	KEYROTATION		*pKeys1 = m_pRotationKeys;
	KEYTRANSLATION	*pKeys2 = m_pTranslateKeys;
	KEYSCALING		*pKeys3 = m_pScalingKeys;

	D3DXVec3TransformCoord(&vCT, &vCT, iMatrix);
	D3DXMatrixTransformation(oMatrix, &vCT, &pKeys1[keyNo].Quat, &pKeys3[keyNo].Scale, &vCT, &pKeys1[keyNo].Quat, &pKeys2[keyNo].Pos);
}
```

`GetMotionMatrix`（728-781 行）: `static D3DXMATRIX oMatrix;` を削除し、シグネチャを `void CMotionElement::GetMotionMatrix(float time, D3DXMATRIX *iMatrix, D3DXMATRIX *oMatrix)` にする。本体の `D3DXMatrixIdentity(&oMatrix)` → `D3DXMatrixIdentity(oMatrix)`、`D3DXMatrixTransformation(&oMatrix, ...)` → `D3DXMatrixTransformation(oMatrix, ...)` に置換し、`return &oMatrix;` をすべて削除する（早期 return は `return;` にする）。

`GetMotionMatrix2`（785-840 行）: `static D3DXMATRIX oMatrix;` を削除し、シグネチャを `void CMotionElement::GetMotionMatrix2(float time, D3DXMATRIX *oMatrix)` にする。本体の `D3DXMatrixIdentity(&oMatrix)` / `D3DXMatrixTransformation(&oMatrix, ...)` を `oMatrix` に置換し、`return &oMatrix;` を削除する（早期 return は `return;` にする）。

- [ ] **Step 4: `Model.cpp:641` の呼び出しを更新**

`CModel::DynamicTransform` 内を次のように変更:
```cpp
	for (i = 0; i<m_nBone; i++) {
		D3DXMATRIX motion;
		m_MotionArray[i].GetMotionMatrix(m_Time, &m_Bones[i].m_mTransform, &motion);
		m_Bones[i].m_mWorld = m_Bones[i].m_mTransform;
		m_Bones[i].m_mWorld *= motion;
	}
```

- [ ] **Step 5: `SaveFile.cpp` の `GetAnimationMatrix` 呼び出しを更新**

`SaveFile.cpp:1066-1079` を次のように変更:
```cpp
			D3DXMATRIX iMatrix;
			if (keyNum > 0) {
				D3DXMATRIX animMat;
				m_MotionArray[tboneNo].GetAnimationMatrix(k, &m_Bones[tboneNo].m_mTransform, &animMat);
				iMatrix = m_Bones[tboneNo].m_mTransform;
				iMatrix *= animMat;
			} else {
				iMatrix = m_Bones[i].m_mTransform;
			}
```

`SaveFile.cpp:1752-1755`（`outputAnimationX` 内）を次のように変更:
```cpp
		if (keyNum > 0) {
			D3DXMATRIX animMat;
			m_MotionArray[tboneNo].GetAnimationMatrix(i, &m_Bones[tboneNo].m_mTransform, &animMat);
			iMatrix = m_Bones[tboneNo].m_mTransform;
			iMatrix *= animMat;
		}
```

- [ ] **Step 6: `GetScreenPosition` の定義を削除**

`Model_Common.cpp` の 999-1025 行（`bool CData::GetScreenPosition( D3DXVECTOR4 &pos ) { ... }`）を削除する。直前のコメントブロック（980-998 行の関数説明）も合わせて削除してよい。

- [ ] **Step 7: ビルドして成功を確認**

Run: `msbuild ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`
Expected: ビルド成功（0 エラー）。

- [ ] **Step 8: 動作確認**

アプリを起動し、モーション再生が従来どおり動くこと、SAVE X / SAVE FBX（アニメーションあり）で書き出したファイルにアニメーションが含まれること（従来出力と同等）を確認する。

- [ ] **Step 9: Commit**

```bash
git add Model.h Model_Anim.cpp Model.cpp SaveFile.cpp Model_Common.cpp
git commit -m "CMotionElement の static 行列返却を出力引数化し、未使用の GetScreenPosition を削除

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 3: UI 非依存のパス解決（`ModelConfig` / `GetFileNameFromDno` / `convert_path`）

**Files:**
- Create: `ModelConfig.h`
- Create: `ModelConfig.cpp`
- Modify: `WinMain.cpp:30, 94-101, 121-191, 334 付近`（関数・配列を削除し、設定を構築）
- Modify: `Model.cpp:15, 38, 46-47, 273-275` および `GetFileNameFromDno` 呼び出し約 30 箇所
- Modify: `Model_Common.cpp:13, 41-42, 474-490, 505-507`
- Modify: `Model_Mesh.cpp:12`
- Modify: `ModelTest.vcxproj`（`ModelConfig.cpp` / `ModelConfig.h` を追加）

**Interfaces:**
- Consumes: なし
- Produces:
  - `struct ModelConfig { std::string ffxiDir; std::string listDir; std::string meshRedirectPath; std::string texRedirectPath; };`
  - `extern ModelConfig g_modelConfig;`
  - `bool GetFileNameFromDno( char* filename, size_t filenameSize, DWORD dno, const ModelConfig& cfg );`
  - `bool convert_path( char* path, size_t pathSize, const char* newBase );`

- [ ] **Step 1: `ModelConfig.h` を作成**

```cpp
#pragma once
#include <windows.h>
#include <cstddef>
#include <string>

// フェーズ1: グローバル設定（フェーズ2で ewhm::EngineConfig に置き換える）
struct ModelConfig {
    std::string ffxiDir;          // FFXI インストール先（末尾に '\\' を含む）
    std::string listDir;          // List フォルダ（例: <execDir>\List）
    std::string meshRedirectPath; // DAT パスの "ROM" 以前を差し替える置換先（空なら置換しない）
    std::string texRedirectPath;  // テクスチャ用の同上（空なら置換しない）
};

extern ModelConfig g_modelConfig;

// Dno から DAT ファイルのフルパスを解決する（UI 非依存）
// 戻り値: 解決できた場合 true
bool GetFileNameFromDno( char* filename, size_t filenameSize, DWORD dno, const ModelConfig& cfg );

// DAT パス中の "ROM" 以前を newBase に置き換える（空なら置換しない）
bool convert_path( char* path, size_t pathSize, const char* newBase );
```

- [ ] **Step 2: `ModelConfig.cpp` を作成**

```cpp
#include "ModelConfig.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include <algorithm>

ModelConfig g_modelConfig;

namespace {

static const char* kOriginRace[] = {
    "ヒューム♂","ヒューム♀",
    "エルヴァーン♂","エルヴァーン♀",
    "タルタル♂","タルタル♀",
    "ミスラ","ガルカ" };
static const char* kOriginParts[] = {
    "種族","顔","頭","胴","両手","両脚","両足",
    "右手武器","左手武器","遠隔武器" };

// .lst の 1 ファイルから "<prefix>ファイル名" の行を探し、カンマ以降を返す
bool FindPartsNameInList( const std::string& lstPath, const char* keyPrefix, std::string* outName )
{
    FILE* fd = fopen( lstPath.c_str(), "r" );
    if ( !fd ) return false;
    char line[512];
    bool found = false;
    const size_t prefixLen = strlen( keyPrefix );
    while ( fgets( line, sizeof(line), fd ) != nullptr ) {
        size_t len = strlen( line );
        while ( len > 0 && ( line[len-1] == '\n' || line[len-1] == '\r' ) ) line[--len] = '\0';
        if ( strncmp( line, keyPrefix, prefixLen ) != 0 ) continue;
        const char* comma = strchr( line, ',' );
        if ( !comma ) continue;
        ++comma;
        while ( *comma == ' ' ) ++comma;
        if ( *comma == '\0' ) continue;
        *outName = comma;
        found = true;
        break;
    }
    fclose( fd );
    return found;
}

// listDir 直下の *.lst をファイル名順に走査する
bool ScanDirForPartsName( const std::string& dir, const char* keyPrefix, std::string* outName )
{
    WIN32_FIND_DATAA wfd = {};
    HANDLE h = FindFirstFileA( (dir + "\\*.lst").c_str(), &wfd );
    if ( h == INVALID_HANDLE_VALUE ) return false;
    std::vector<std::string> files;
    do {
        if ( !(wfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ) files.push_back( wfd.cFileName );
    } while ( FindNextFileA( h, &wfd ) );
    FindClose( h );
    std::sort( files.begin(), files.end() );
    for ( const std::string& name : files ) {
        if ( FindPartsNameInList( dir + "\\" + name, keyPrefix, outName ) ) return true;
    }
    return false;
}

} // namespace

bool GetFileNameFromDno( char* filename, size_t filenameSize, DWORD dno, const ModelConfig& cfg )
{
    if ( !filename || filenameSize == 0 ) return false;
    filename[0] = '\0';
    const DWORD no = LOWORD( dno );
    const WORD  hi = HIWORD( dno );

    // ROM1〜ROM9
    if ( hi >= 1 && hi <= 9 ) {
        char rom[16];
        if ( hi == 1 ) strcpy( rom, "ROM" );
        else snprintf( rom, sizeof(rom), "ROM%u", (unsigned)hi );
        snprintf( filename, filenameSize, "%s%s\\%u\\%u.dat",
                  cfg.ffxiDir.c_str(), rom, (unsigned)(no / 0x80), (unsigned)(no % 0x80) );
        return true;
    }

    // オリジナルパーツ（上位ワード 254 以上）: listDir 配下の .lst から行を引く
    char key[64];
    std::string partsName;
    if ( hi == 254 ) {
        snprintf( key, sizeof(key), "254-%u-%u,", (unsigned)(no / 0x80), (unsigned)(no % 0x80) );
        if ( !ScanDirForPartsName( cfg.listDir, key, &partsName ) ) return false;
        snprintf( filename, filenameSize, "%s\\Original\\NPC\\%s", cfg.listDir.c_str(), partsName.c_str() );
        return true;
    }
    if ( hi >= 255 ) {
        const int raceIdx  = (int)hi - 255;
        const int partsIdx = (int)(no / 0x80);
        if ( raceIdx < 0 || raceIdx > 7 || partsIdx < 1 || partsIdx > 9 ) return false;
        snprintf( key, sizeof(key), "%u-%u-%u,", (unsigned)hi, (unsigned)partsIdx, (unsigned)(no % 0x80) );
        const std::string lst = cfg.listDir + "\\" + kOriginRace[raceIdx] + kOriginParts[partsIdx] + ".lst";
        if ( !FindPartsNameInList( lst, key, &partsName ) ) return false;
        snprintf( filename, filenameSize, "%s\\Original\\%s\\%s\\%s",
                  cfg.listDir.c_str(), kOriginRace[raceIdx], kOriginParts[partsIdx], partsName.c_str() );
        return true;
    }
    return false;
}

bool convert_path( char* path, size_t pathSize, const char* newBase )
{
    if ( !path || !newBase || newBase[0] == '\0' ) return false;
    const char* rel = strstr( path, "ROM" );
    if ( !rel ) return false;
    char tmp[1024];
    const int n = snprintf( tmp, sizeof(tmp), "%s%s", newBase, rel );
    if ( n < 0 || (size_t)n >= sizeof(tmp) || (size_t)n >= pathSize ) return false;
    memcpy( path, tmp, (size_t)n + 1 );
    return true;
}
```

- [ ] **Step 3: `WinMain.cpp` から旧実装を削除し、設定を構築する**

- `WinMain.cpp:30` の `BOOL GetFileNameFromDno(LPSTR filename,DWORD dwID);` を削除。
- `WinMain.cpp:94-101` の `OriginRace` / `OriginParts` 配列を削除（`ModelConfig.cpp` へ移動済み）。
- `WinMain.cpp:121-191` の `GetFileNameFromDno` 定義を削除。
- `WinMain.cpp` の include 部に `#include "ModelConfig.h"` を追加。
- `WinMain` 内の ffxidir 末尾 `\` 補正（330-334 行）の直後に追加:
```cpp
	g_modelConfig.ffxiDir          = ffxidir;
	g_modelConfig.listDir          = std::string(execDir) + "\\List";
	g_modelConfig.meshRedirectPath = g_meshPath;
	g_modelConfig.texRedirectPath  = g_texPath;
```

- [ ] **Step 4: `Model.cpp` を新関数へ切り替える**

- include 部に `#include "ModelConfig.h"` を追加。
- 15 行の `BOOL GetFileNameFromDno(...)` 宣言、38 行の `extern bool convert_path(...)`、46-47 行の `extern char g_meshPath[];` / `extern char g_texPath[];` を削除。
- include の直後にローカルラッパーを追加（既存の 2 引数呼び出しをそのまま使えるようにする）:
```cpp
template <size_t N>
static bool ResolveDno( char (&out)[N], DWORD dno )
{
	return GetFileNameFromDno( out, N, dno, g_modelConfig );
}
```
- `Model.cpp` 内の `GetFileNameFromDno(` をすべて `ResolveDno(` に置換する（約 30 箇所、1220 行〜1595 行。引数は `(FileName, dno)` のまま）。
- 273-275 行を次のように変更:
```cpp
	if ( !g_modelConfig.meshRedirectPath.empty() ) {
		convert_path( path, sizeof(path), g_modelConfig.meshRedirectPath.c_str() );
	}
```

- [ ] **Step 5: `Model_Common.cpp` を新関数へ切り替える**

- include 部に `#include "ModelConfig.h"` を追加。
- 13 行の `BOOL GetFileNameFromDno(...)` 宣言、41-42 行の `extern char g_meshPath[];` / `extern char g_texPath[];`、474-490 行の `convert_path` 定義を削除。
- 505-507 行を次のように変更:
```cpp
	if ( !g_modelConfig.texRedirectPath.empty() ) {
		convert_path( path, sizeof(path), g_modelConfig.texRedirectPath.c_str() );
	}
```

- [ ] **Step 6: `Model_Mesh.cpp` の古い宣言を削除**

`Model_Mesh.cpp:12` の `extern bool convert_path(char *path, const char *target);` を削除する（未使用）。

- [ ] **Step 7: 新規ファイルを `ModelTest.vcxproj` に追加**

`<ItemGroup>` の `<ClCompile Include="Model_Anim.cpp" />` の直後に追加:
```xml
    <ClCompile Include="ModelConfig.cpp" />
```
`<ClInclude Include="Model.h" />` の直後に追加:
```xml
    <ClInclude Include="ModelConfig.h" />
```

- [ ] **Step 8: ビルドして成功を確認**

Run:
```powershell
msbuild ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m
msbuild ModelTest.sln -p:Configuration=Debug -p:Platform=x64 -m
```
Expected: 0 エラー。

- [ ] **Step 9: 動作確認**

アプリを起動し、PC（各装備コンボ選択）・NPC の読み込みが従来どおり動くこと、`.ini` に `TEX_PATH` を設定した場合にテクスチャが置換先から読まれること、を確認する。

- [ ] **Step 10: Commit**

```bash
git add ModelConfig.h ModelConfig.cpp Model.cpp Model_Common.cpp Model_Mesh.cpp WinMain.cpp ModelTest.vcxproj
git commit -m "DAT パス解決を ModelConfig ベースの UI 非依存実装にし、convert_path のバッファ処理を修正

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 4: `g_mPCMotion` を `LoadPCMotion` の引数化

**Files:**
- Modify: `Model.h:662`
- Modify: `Model.cpp:1376, 1384`
- Modify: `Render.cpp:275`
- Modify: `SaveFile.cpp`（`LoadPCMotion()` 呼び出し 4 箇所と `extern int g_mPCMotion;`）
- Modify: `WinMain.cpp`（`LoadPCMotion()` 呼び出し約 25 箇所）

**Interfaces:**
- Consumes: なし
- Produces: `virtual bool CPC::LoadPCMotion( int motionType );`（`motionType` は 0:通常 1:戦闘 2:エモート 3:WS。旧 `g_mPCMotion` と同じ値）

- [ ] **Step 1: `Model.h` の宣言を変更**

`Model.h:662` を次のように変更:
```cpp
	virtual	bool	LoadPCMotion( int motionType );
```

- [ ] **Step 2: `Model.cpp` の定義を変更**

`Model.cpp:1376` の `bool CPC::LoadPCMotion()` を `bool CPC::LoadPCMotion( int motionType )` にし、1384 行の `switch (g_mPCMotion) {` を `switch (motionType) {` に変更する。`g_mPCMotion` の extern 宣言（Model.cpp:50）は不要になるので削除する。

- [ ] **Step 3: 呼び出し側を置換**

- `Render.cpp:275`: `if (!pPC->LoadPCMotion(g_mPCMotion)) return false;`
- `WinMain.cpp`: `pPC->LoadPCMotion()` をすべて `pPC->LoadPCMotion(g_mPCMotion)` に置換する（`LoadNPCMotion()` は変更しない）。
- `SaveFile.cpp`: include の後に `extern int g_mPCMotion;` を追加し、`pPC->LoadPCMotion()` をすべて `pPC->LoadPCMotion(g_mPCMotion)` に置換する（1327, 1333, 1466, 1472 行）。

- [ ] **Step 4: ビルドして成功を確認**

Run: `msbuild ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`
Expected: 0 エラー。

- [ ] **Step 5: 動作確認**

アプリを起動し、PC のモーション種類（通常 / 戦闘 / エモート / WS）のラジオボタンを切り替えて、それぞれのモーション一覧が切り替わること、SAVE FBX が選択中の種類で出力されることを確認する。

- [ ] **Step 6: Commit**

```bash
git add Model.h Model.cpp Render.cpp SaveFile.cpp WinMain.cpp
git commit -m "g_mPCMotion を CPC::LoadPCMotion の引数化

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 5: `CMaterial` の CPU テクスチャ保持と、テクスチャ PNG 出力の CPU データ化

**Files:**
- Modify: `Model.h:240-266`（`CPUTextureFormat` / `CPUTextureData` 追加、`CMaterial` に保持とアクセサ追加）
- Modify: `Model_Mesh.cpp:97-157`（`CMaterial` アクセサ追加）
- Modify: `Model_Common.cpp:493-594`（`LoadTextureFromFile`）
- Modify: `SaveFile.cpp:21-35`（`SaveTextureToPNG` 差し替え）
- Modify: `SaveFile.cpp:1237, 1551, 1583, 2240`（呼び出し）

**Interfaces:**
- Consumes: Task 1〜4 の状態
- Produces:
  - `enum class CPUTextureFormat { None, BC1, BC2, BGRA8 };`
  - `struct CPUTextureData { int width; int height; CPUTextureFormat format; int pitch; std::vector<unsigned char> pixels; };`
  - `void CMaterial::SetTextureData( const CPUTextureData& data );`
  - `const CPUTextureData& CMaterial::GetTextureData( void ) const;`
  - `static void SaveTextureToPNG( const char* path, const CPUTextureData& tex );`

- [ ] **Step 1: `Model.h` に型を追加し、`CMaterial` を拡張する**

`CMaterial` クラス宣言（Model.h:240 付近）の直前に追加:
```cpp
enum class CPUTextureFormat { None, BC1, BC2, BGRA8 };

struct CPUTextureData {
	int                        width  = 0;
	int                        height = 0;
	CPUTextureFormat           format = CPUTextureFormat::None;
	int                        pitch  = 0;   // BC1/BC2: ブロック行バイト数、BGRA8: width*4
	std::vector<unsigned char> pixels;      // BC1/BC2 はブロックデータ、BGRA8 は width*height*4
};
```

`CMaterial` の protected メンバー（`m_FaceCount` の直後）に追加:
```cpp
	CPUTextureData		m_TextureData;
```
`CMaterial` の public メソッド（`GetTexture` の近く）に追加:
```cpp
	virtual void SetTextureData( const CPUTextureData& data );
	virtual const CPUTextureData& GetTextureData( void ) const;
```

- [ ] **Step 2: `Model_Mesh.cpp` にアクセサ実装を追加**

`CMaterial::GetTexture` の定義（Model_Mesh.cpp:154-157）の直後に追加:
```cpp
//======================================================================
//		テクスチャデータ設定（CPU 側）
//======================================================================
void CMaterial::SetTextureData( const CPUTextureData& data )
{
	m_TextureData = data;
}

//======================================================================
//		テクスチャデータ取得（CPU 側）
//======================================================================
const CPUTextureData& CMaterial::GetTextureData( void ) const
{
	return m_TextureData;
}
```

- [ ] **Step 3: `Model_Common.cpp` の `LoadTextureFromFile` を CPU データ保持＋そこからの GPU 生成に変更**

`Model_Common.cpp:542-587`（`D3D11_TEXTURE2D_DESC texDesc = {};` から `pMaterial->SetTexture( pSRV ); pSRV->Release(); break;` まで）を次に置き換える:

```cpp
				// CPU 側テクスチャデータを保持する
				CPUTextureData cpuTex;
				cpuTex.width  = (int)xx;
				cpuTex.height = (int)yy;
				if( fourCC == 'DXT3' ) {
					cpuTex.format = CPUTextureFormat::BC2;
					cpuTex.pitch  = ((int)xx + 3) / 4 * 16;
					const size_t bytes = (size_t)cpuTex.pitch * (((int)yy + 3) / 4);
					const BYTE* src = (const BYTE*)(pdat + pos + 33 + 0x28 + 12);
					cpuTex.pixels.assign( src, src + bytes );
				} else if( fourCC == 'DXT1' ) {
					cpuTex.format = CPUTextureFormat::BC1;
					cpuTex.pitch  = ((int)xx + 3) / 4 * 8;
					const size_t bytes = (size_t)cpuTex.pitch * (((int)yy + 3) / 4);
					const BYTE* src = (const BYTE*)(pdat + pos + 33 + 0x28 + 12);
					cpuTex.pixels.assign( src, src + bytes );
				} else {
					cpuTex.format = CPUTextureFormat::BGRA8;
					cpuTex.pitch  = (int)xx * 4;
					cpuTex.pixels.resize( (size_t)xx * yy * 4 );
					BYTE  *idx = (BYTE* )(pdat+pos+33+0x28+0x400);
					DWORD *pal = (DWORD*)(pdat+pos+33+0x28);
					DWORD *pp  = (DWORD*)cpuTex.pixels.data();
					for( DWORD jy=0; jy<yy; jy++ )
						for( DWORD jx=0; jx<xx; jx++ )
							pp[(yy-jy-1)*xx+jx] = pal[idx[jy*xx+jx]];
				}
				pMaterial->SetTextureData( cpuTex );

				D3D11_TEXTURE2D_DESC texDesc = {};
				texDesc.Width            = xx;
				texDesc.Height           = yy;
				texDesc.MipLevels        = 1;
				texDesc.ArraySize        = 1;
				texDesc.SampleDesc.Count = 1;
				texDesc.Usage            = D3D11_USAGE_DEFAULT;
				texDesc.BindFlags        = D3D11_BIND_SHADER_RESOURCE;

				const CPUTextureData& stored = pMaterial->GetTextureData();
				if( stored.format == CPUTextureFormat::BC2 )      texDesc.Format = DXGI_FORMAT_BC2_UNORM;
				else if( stored.format == CPUTextureFormat::BC1 ) texDesc.Format = DXGI_FORMAT_BC1_UNORM;
				else                                              texDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;

				D3D11_SUBRESOURCE_DATA initData = {};
				initData.pSysMem     = stored.pixels.data();
				initData.SysMemPitch = stored.pitch;

				ID3D11Texture2D *pTex2D = nullptr;
				hr = GetDevice()->CreateTexture2D( &texDesc, &initData, &pTex2D );
				if( FAILED(hr) ) break;

				ID3D11ShaderResourceView *pSRV = nullptr;
				hr = GetDevice()->CreateShaderResourceView( pTex2D, nullptr, &pSRV );
				pTex2D->Release();
				if( FAILED(hr) ) break;

				pMaterial->SetTexture( pSRV );
				pSRV->Release();
				break;
```

- [ ] **Step 4: `SaveFile.cpp` の `SaveTextureToPNG` を CPU データ対応に差し替える**

`SaveFile.cpp:21-35` の `SaveTextureToPNG` を次に置き換える:

```cpp
static void SaveTextureToPNG(const char* path, const CPUTextureData& tex)
{
    if (tex.format == CPUTextureFormat::None || tex.pixels.empty()) return;

    DirectX::Image img = {};
    img.width  = (size_t)tex.width;
    img.height = (size_t)tex.height;
    img.rowPitch  = (size_t)tex.pitch;
    img.slicePitch = tex.pixels.size();
    img.pixels = const_cast<uint8_t*>(tex.pixels.data());
    img.format = (tex.format == CPUTextureFormat::BC1) ? DXGI_FORMAT_BC1_UNORM
               : (tex.format == CPUTextureFormat::BC2) ? DXGI_FORMAT_BC2_UNORM
               : DXGI_FORMAT_B8G8R8A8_UNORM;

    DirectX::ScratchImage converted;
    if (tex.format == CPUTextureFormat::BC1 || tex.format == CPUTextureFormat::BC2) {
        if (FAILED(DirectX::Decompress(img, DXGI_FORMAT_R8G8B8A8_UNORM, converted))) return;
        img = *converted.GetImage(0, 0, 0);
    } else {
        // BGRA8 → RGBA8 変換
        if (FAILED(converted.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, (size_t)tex.width, (size_t)tex.height, 1, 1))) return;
        const DirectX::Image* dst = converted.GetImage(0, 0, 0);
        if (!dst) return;
        for (int y = 0; y < tex.height; ++y) {
            const uint8_t* s = tex.pixels.data() + (size_t)y * tex.pitch;
            uint8_t* d = dst->pixels + (size_t)y * dst->rowPitch;
            for (int x = 0; x < tex.width; ++x) {
                d[x*4+0] = s[x*4+2];
                d[x*4+1] = s[x*4+1];
                d[x*4+2] = s[x*4+0];
                d[x*4+3] = s[x*4+3];
            }
        }
        img = *dst;
    }

    wchar_t wpath[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH);
    DirectX::SaveToWICFile(img, DirectX::WIC_FLAGS_NONE, GUID_ContainerFormatPng, wpath);
}
```

- [ ] **Step 5: `SaveFile.cpp` の呼び出し 4 箇所を更新する**

1237, 1551, 1583, 2240 行の次の形の 1 行を、
```cpp
{ if (pMaterial->m_pTexture) { ID3D11Resource* pRes = nullptr; pMaterial->m_pTexture->GetResource(&pRes); SaveTextureToPNG(texpath, pRes); pRes->Release(); } }
```
（空白・改行は行により多少異なる）次の 1 行に置き換える:
```cpp
SaveTextureToPNG(texpath, pMaterial->GetTextureData());
```

- [ ] **Step 6: ビルドして成功を確認**

Run:
```powershell
msbuild ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m
msbuild ModelTest.sln -p:Configuration=Debug -p:Platform=x64 -m
```
Expected: 0 エラー。

- [ ] **Step 7: 動作確認**

アプリを起動し、モデルの見た目が従来どおり（テクスチャ表示）であること、SAVE MQO / X / FBX で出力された PNG が従来と同じ内容であること（BC1・BC2・パレット形式のモデルで確認できる範囲で）を確認する。

- [ ] **Step 8: Commit**

```bash
git add Model.h Model_Mesh.cpp Model_Common.cpp SaveFile.cpp
git commit -m "CMaterial に CPU テクスチャデータを保持し、テクスチャ PNG を CPU データから生成

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 6: FBX 出力をエクスポーターへ分離し、`Model.h` から `<fbxsdk.h>` を外す

**Files:**
- Create: `FbxExport.h`
- Create: `FbxExport.cpp`
- Modify: `Model.h:7, 271-337, 343-379, 405-434, 530-631`（include 除去・friend 追加・FBX 宣言削除・構造体移動）
- Modify: `SaveFile.cpp:19, 219-359, 361-552, 554-1396`（FBX 実装を削除）
- Modify: `WinMain.cpp:1545-1563`（呼び出しを `SaveFBX()` へ）
- Modify: `ModelTest.vcxproj`（`FbxExport.cpp` / `FbxExport.h` を追加）

**Interfaces:**
- Consumes: Task 1〜5 の状態
- Produces:
  - `bool SaveFBX( CModel& model, char* FPath, char* FName, bool withAnimation = true );`（`FbxExport.h`、FBX SDK 非依存の宣言）
  - `class ModelFbxExporter`（`FbxExport.cpp` 内。`CModel`, `CMesh`, `CBone`, `CMotionElement` の friend）

- [ ] **Step 1: `FbxExport.h` を作成**

```cpp
#pragma once

class CModel;

// FBX 形式でモデルを出力する（FBX SDK 依存は FbxExport.cpp に閉じる）
bool SaveFBX( CModel& model, char* FPath, char* FName, bool withAnimation = true );
```

- [ ] **Step 2: `FbxExport.cpp` に移動するコードの骨組みを作成**

```cpp
#define _CRT_SECURE_NO_WARNINGS
#include <fbxsdk.h>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <algorithm>
#include "DxMath.h"
#include "Model.h"
#include "FbxExport.h"

using namespace fbxsdk;

// グローバル（フェーズ1では既存のものを参照）
extern bool    g_mPCFlag;
extern class CPC*  pPC;
extern class CNPC* pNPC;

// Model_Common.cpp の共通ヘルパー
int Trim(char *s);
char* strrstr(const char* string, const char* pattern);
char* strcpynosp(char* string1, char* string2);

static const float PAI = (3.1415926535897932384626433832795f);

struct MeshContext {
	std::vector<int>           vertexRemap;
	std::vector<WELDED_VERTEX> weldedVertices;
};

struct PartMeshSource {
	CMesh*      mesh;
	MeshContext meshContext;
	int         baseIndex;
};

struct PartMeshContext {
	std::vector<PartMeshSource> sources;
	std::vector<WELDED_VERTEX>  weldedVertices;
};

// ---- FBX 変換ヘルパー（SaveFile.cpp 554-615 行から移動）----
FbxAMatrix D3DXM2FbxAM(const D3DXMATRIX& d3dxMatrix);
D3DXVECTOR3 D3DXMat2Trans(const D3DXMATRIX& d3dxMatrix);
D3DXVECTOR3 D3DXMat2Scale(const D3DXMATRIX& d3dxMatrix);
D3DXVECTOR3 D3DXMat2Euler(const D3DXMATRIX& mat);

class ModelFbxExporter
{
public:
	explicit ModelFbxExporter( CModel& model ) : m_model( model ) {}
	bool Save( char* FPath, char* FName, bool withAnimation );
private:
	void OptimizeVerticesForMesh( CMesh* pMesh, MeshContext& ctx, bool enable );
	bool outputFBXVertex( FbxMesh* pfbxMesh );
	bool outputFBXFace( FbxMesh* pfbxMesh, FbxLayerElementMaterial* pMaterialElement );
	bool outputFBXVertexForMesh( FbxMesh* pfbxMesh, const MeshContext& ctx );
	bool outputFBXFaceForMesh( FbxMesh* pfbxMesh, CMesh* pMesh, FbxLayerElementMaterial* pMatElem, const MeshContext& ctx );
	bool createFBXBoneNodes( FbxNode* pRootNode, FbxScene* pScene, FbxNode*& outRootBoneNode,
	                         std::vector<FbxNode*>& outBoneNodes, FbxPose* bindPose );
	bool outputFBXBone( FbxNode* pRootNode, FbxScene* pScene, FbxMesh* pMesh );
	bool SetFBXBone2VerNo( FbxCluster* pCBCluster, int boneNo );
	int  countBone2VerForMesh( int boneNo, const MeshContext& ctx );
	bool SetFBXBone2VerNoForMesh( FbxCluster* pCluster, int boneNo, CMesh* pMesh, const MeshContext& ctx );
	bool attachFBXSkinToMesh( FbxScene* pScene, FbxMesh* pfbxMesh, CMesh* srcMesh, int meshIdx,
	                          FbxNode* rootBoneNode, const std::vector<FbxNode*>& boneNodes, const MeshContext& ctx );
	void OptimizeVerticesForPart( const std::vector<CMesh*>& meshes, PartMeshContext& ctx, bool enable );
	bool outputFBXVertexForPart( FbxMesh* pfbxMesh, const PartMeshContext& ctx );
	bool outputFBXFaceForPart( FbxMesh* pfbxMesh, FbxLayerElementMaterial* pMatElem, const PartMeshContext& ctx );
	int  countBone2VerForPart( int boneNo, const PartMeshContext& ctx );
	bool SetFBXBone2VerNoForPart( FbxCluster* pCluster, int boneNo, const PartMeshContext& ctx );
	bool attachFBXSkinToPart( FbxScene* pScene, FbxMesh* pfbxMesh, int partsNo,
	                          FbxNode* rootBoneNode, const std::vector<FbxNode*>& boneNodes, const PartMeshContext& ctx );
	bool outputFBXAnimation( FbxScene* pScene, const std::unordered_map<std::string, FbxNode*>& nodeMap );

	CModel& m_model;
};

bool SaveFBX( CModel& model, char* FPath, char* FName, bool withAnimation )
{
	ModelFbxExporter exporter( model );
	return exporter.Save( FPath, FName, withAnimation );
}
```

- [ ] **Step 3: `SaveFile.cpp` から FBX 実装を `FbxExport.cpp` へ移す**

移動対象（SaveFile.cpp の現行行番号）:
- `CModel::OptimizeVerticesForMesh`（219-359 行）
- `CModel::outputFBXVertex`（361-391 行）
- `CModel::outputFBXFace`（392-473 行）
- `CModel::outputFBXVertexForMesh`（474-502 行）
- `CModel::outputFBXFaceForMesh`（503-552 行）
- `D3DXM2FbxAM` / `D3DXMat2Trans` / `D3DXMat2Scale` / `D3DXMat2Euler`（554-615 行）
- `CModel::createFBXBoneNodes`（616-658 行）
- `CModel::outputFBXBone`（659-720 行）
- `CModel::SetFBXBone2VerNo`（721-752 行）
- `CModel::countBone2VerForMesh`（753-764 行）
- `CModel::SetFBXBone2VerNoForMesh`（765-786 行）
- `CModel::attachFBXSkinToMesh`（787-825 行）
- `CModel::OptimizeVerticesForPart`（826-840 行）
- `CModel::outputFBXVertexForPart`（841-867 行）
- `CModel::outputFBXFaceForPart`（868-920 行）
- `CModel::countBone2VerForPart`（921-932 行）
- `CModel::SetFBXBone2VerNoForPart`（933-957 行）
- `CModel::attachFBXSkinToPart`（958-995 行）
- `CModel::outputFBXAnimation`（996-1168 行）
- `CModel::saveFBX`（1170-1396 行）

手順:
1. 上記の各行範囲を SaveFile.cpp から切り出し、FbxExport.cpp の `ModelFbxExporter` のメソッド定義として貼る。
2. メソッド名の定義部分 `CModel::X(` を `ModelFbxExporter::X(` に置換する（宣言の戻り値型どおり。`OptimizeVerticesForMesh` / `OptimizeVerticesForPart` は `void`、`countBone2VerForMesh` / `countBone2VerForPart` は `int`、それ以外は `bool`）。`saveFBX` は `bool ModelFbxExporter::Save(char* FPath, char* FName, bool withAnimation)` にする。
3. メソッド本体中の CModel メンバー参照を次の規則で置換する（`pMesh->...` 等の他オブジェクトのメンバーは変更しない）:

| 旧 | 新 |
|---|---|
| `m_Bones` | `m_model.m_Bones` |
| `m_nBone` | `m_model.m_nBone` |
| `m_Meshs` | `m_model.m_Meshs` |
| `m_Materials` | `m_model.m_Materials` |
| `m_MotionArray` | `m_model.m_MotionArray` |
| `m_MotionName` | `m_model.m_MotionName` |
| `m_vertexRemap` | `m_model.m_vertexRemap` |
| `m_weldedVertices` | `m_model.m_weldedVertices` |
| `OptimizeVertices(`（関数呼び出し） | `m_model.OptimizeVertices(` |
| `totalVertex()` | `m_model.totalVertex()` |
| `countBone2Ver(` | `m_model.countBone2Ver(` |

注意: `pPC->...` / `pNPC->...` / `g_mPCFlag` は SaveFile.cpp と同様にグローバルを参照したまま残す。`D3DXM2FbxAM` 等 4 関数は宣言どおり `FbxExport.cpp` のグローバル関数として定義を置く。
4. SaveFile.cpp から `using namespace fbxsdk;`（19 行）を削除する。
5. SaveFile.cpp に残す `CModel::OptimizeVertices`（55-218 行）は X/MQO 出力でも使われるため変更しない。

- [ ] **Step 4: `Model.h` を FBX SDK 非依存にする**

- 7 行の `#include <fbxsdk.h>` を削除する（`<unordered_map>` も FBX 宣言でしか使っていなければ削除してよい）。
- `CMesh`（271 行〜）、`CMotionElement`（343 行〜）、`CBone`（405 行〜）、`CModel`（530 行〜）のクラス内にそれぞれ追加:
```cpp
	friend class ModelFbxExporter;
```
- `CModel` 宣言から FBX 関連メンバーを削除する: 574 行 `saveFBX`、582-586 行（`outputFBXVertex` 〜 `outputFBXAnimation`）、605-630 行（`OptimizeVerticesForMesh` 〜 `attachFBXSkinToPart`）。
- `MeshContext` / `PartMeshSource` / `PartMeshContext`（514-528 行）を削除する（`FbxExport.cpp` へ移動済み）。`WELDED_VERTEX`（505-512 行）は `CModel::m_weldedVertices` と X/MQO 出力で使うので残す。

- [ ] **Step 5: `WinMain.cpp` の呼び出しを `SaveFBX()` に変更**

- include 部に `#include "FbxExport.h"` を追加。
- 1549 行付近: `if (!pPC->saveFBX(szFPathfbx, szFNamefbx, withAnim))` → `if (!SaveFBX(*pPC, szFPathfbx, szFNamefbx, withAnim))`
- 1557 行付近: `if (!pNPC->saveFBX(szFPathfbx, szFNamefbx, withAnim))` → `if (!SaveFBX(*pNPC, szFPathfbx, szFNamefbx, withAnim))`

- [ ] **Step 6: 新規ファイルを `ModelTest.vcxproj` に追加**

`<ClCompile Include="Dx.cpp">` の近くに追加:
```xml
    <ClCompile Include="FbxExport.cpp" />
```
`<ClInclude Include="Dx.h" />` の近くに追加:
```xml
    <ClInclude Include="FbxExport.h" />
```

- [ ] **Step 7: ビルドして成功を確認**

Run:
```powershell
msbuild ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m
msbuild ModelTest.sln -p:Configuration=Debug -p:Platform=x64 -m
```
Expected: 0 エラー。`Model.h` は FBX SDK を include していない状態でコンパイルが通ること。アクセスエラーが出た場合は、該当クラス（例: `CData`）に `friend class ModelFbxExporter;` を追加する。

- [ ] **Step 8: 動作確認**

アプリを起動し、ID_MNU_SAVEFBX で PC と NPC の FBX 出力（Shift なし: アニメーションあり / Shift 押下: なし、ascii / binary の選択ダイアログ）が従来どおり動作し、出力ファイルが生成されることを確認する。SAVE MQO / SAVE X も従来どおり動作することを確認する。

- [ ] **Step 9: Commit**

```bash
git add FbxExport.h FbxExport.cpp Model.h SaveFile.cpp WinMain.cpp ModelTest.vcxproj
git commit -m "FBX 出力を ModelFbxExporter へ分離し、Model.h から fbxsdk.h を除去

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 7: フェーズ1 全体検証

**Files:**
- なし（検証のみ。不具合があれば該当タスクへ戻って修正）

**Interfaces:**
- Consumes: Task 1〜6 の成果物
- Produces: フェーズ1 完了の確認結果（x64 Debug/Release ビルド成功＋アプリのチェックリスト通過）

- [ ] **Step 1: 全構成でビルド**

Run:
```powershell
msbuild ModelTest.sln -p:Configuration=Debug -p:Platform=x64 -m
msbuild ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m
msbuild ModelTest.sln -p:Configuration=Debug -p:Platform=Win32 -m
msbuild ModelTest.sln -p:Configuration=Release -p:Platform=Win32 -m
```
Expected: すべて 0 エラー（Win32 は FBX SDK 2020.2.1 とローカル DirectXTex パッケージの有無に依存するが、パス設定が正しいことを確認する）。

- [ ] **Step 2: 既存アプリのチェックリスト（設計書「検証」）を実施**

`.\x64\Release\ModelTest.exe` をリポジトリルートから起動し、次を確認する:
- 起動 → PC / NPC モデル表示
- 装備変更（種族・顔・頭・胴・両手・両脚・両足・武器R/L・遠隔）
- モーション種類切替（通常 / 戦闘 / エモート / WS）・モーション選択
- 再生・シーク
- toon / toon2 / 両面切替
- SAVE MQO / X / FBX（テクスチャ PNG 含む）・4面図保存
- リサイズ / F11 全画面

- [ ] **Step 3: 残存参照の確認**

Run:
```powershell
git grep -n "d3dx11\|DirectX SDK" -- "*.cpp" "*.h" "*.vcxproj"
git grep -n "fbxsdk.h" -- "*.cpp" "*.h"
```
Expected: `d3dx11` / `DirectX SDK` は何もヒットしない。`fbxsdk.h` は `FbxExport.cpp` の 1 箇所のみ。

- [ ] **Step 4: 不具合があれば修正してコミット**

修正が発生した場合は新しいコミットにまとめ、ビルドとチェックリストを再実施する。

```bash
git add <修正したファイル>
git commit -m "フェーズ1 検証で見つかった不具合を修正

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

## フェーズ1 完了条件

- [ ] `Model.h` は `<fbxsdk.h>` を include しない
- [ ] 全構成が C++17（`stdcpp17`）で、DirectX SDK (June 2010) / `d3dx11` に依存しない
- [ ] `GetFileNameFromDno` / `convert_path` は UI（ダイアログ・コンボボックス）に依存しない
- [ ] `CMotionElement` に関数内 `static D3DXMATRIX` が無い
- [ ] `CMaterial` が CPU テクスチャデータを持ち、SaveFile のテクスチャ PNG は GPU 読み戻しを使わない
- [ ] `g_mPCMotion` は `LoadPCMotion` の引数として渡される
- [ ] x64 Debug/Release でビルドでき、アプリのチェックリストが通る
