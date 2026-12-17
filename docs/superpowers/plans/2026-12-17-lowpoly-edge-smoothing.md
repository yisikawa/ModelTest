# ローポリゴンエッジ軽減 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** ローポリゴンキャラクターで目立つポリゴンエッジを、シェーディングの柔軟化（案1）・法線スムージング（案2）・4x MSAA（案4）で軽減する。

**Architecture:** 案1は `basic_ps.hlsl` / `floor_ps.hlsl` の定数・PCF・トゥーンランプ参照のみを変更。案2は `CModel::ConvertMesh()` の法線変換バグ修正と、`CMesh::SmoothNormals()` による同一位置頂点のクリース角付き法線平均化をロード時CPU処理で行う。案4は `Dx.cpp` のスワップチェーン・深度バッファを 4x MSAA に変更する。

**Tech Stack:** C++ / DirectX 11 / HLSL (vs_4_0, ps_4_0) / MSBuild

## Global Constraints

- ビルド検証は必ず msbuild を使用する（ユーザー指示）。MSBuild が PATH にない場合はフルパスで実行:
  `"C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`
- テストフレームワークは存在しない。各タスクの検証は「ビルド成功」＋「HLSL の fxc コンパイル確認」＋「アプリ起動での目視確認」で行う。
- シェーダは msbuild ではコンパイルされない（実行時に `D3DCompileFromFile` で読み込む）。HLSL 変更時は fxc で事前確認する:
  - `"C:\Program Files (x86)\Windows Kits\10\bin\10.0.19041.0\x64\fxc.exe" /T ps_4_0 /E main basic_ps.hlsl`
  - `"C:\Program Files (x86)\Windows Kits\10\bin\10.0.19041.0\x64\fxc.exe" /T ps_4_0 /E main /DTOON=1 basic_ps.hlsl`
  - `"C:\Program Files (x86)\Windows Kits\10\bin\10.0.19041.0\x64\fxc.exe" /T ps_4_0 /E main floor_ps.hlsl`
- アプリは作業ディレクトリをリポジトリルートにして `.\x64\Release\ModelTest.exe` を起動する（hlsl / toon_ramp.bmp / List を相対パスで参照するため）。
- コメント・コミットメッセージは既存コードに合わせて日本語で書く。
- コミット末尾に `Co-Authored-By: Claude Code <noreply@anthropic.com>` を付ける。

---

### Task 1: シェーディングの柔軟化（案1）

**Files:**
- Modify: `basic_ps.hlsl`
- Modify: `floor_ps.hlsl`

**Interfaces:**
- Consumes: 既存のテクスチャスロット（t0/t1/t2, s0/s1/s2）・定数バッファ `CBPerFrame`。レイアウト変更なし。
- Produces: なし（内部定数・関数のみ）

- [ ] **Step 1: basic_ps.hlsl の定数を変更**

`basic_ps.hlsl` の定数ブロック（25-34行）を変更:

```hlsl
static const float shadowMapSize    = 2048.0f;
static const float minShadowBias    = 0.0005f;
static const float slopeShadowBias  = 0.0025f;
static const float specularPower    = 16.0f;
static const float specularStrength = 0.15f;
static const float rimPower         = 1.5f;
static const float rimStrength      = 0.08f;
static const bool  enableGamma      = false;
static const float toonRimModulation = 0.35f;  // 陰側のリム抑制(N・Lの累乗)
static const float toonRimAmount     = 0.30f;  // リム発生の閾値(0..1)
static const float toonRampBlur      = 0.03f;  // トゥーンランプ段差のぼかし幅(UV)
```

- [ ] **Step 2: basic_ps.hlsl の PCF を 5×5 に拡張**

`SampleShadow3x3` 関数（69-88行）を次に置き換える:

```hlsl
float SampleShadowPCF(float2 uv, float depth)
{
    float2 texelSize = float2(1.0f / shadowMapSize, 1.0f / shadowMapSize);
    float shadow = 0.0f;

    [unroll]
    for (int y = -2; y <= 2; ++y)
    {
        [unroll]
        for (int x = -2; x <= 2; ++x)
        {
            shadow += g_texShadow.SampleCmpLevelZero(
                g_samShadow,
                uv + float2((float)x, (float)y) * texelSize,
                depth);
        }
    }

    return shadow / 25.0f;
}
```

`ComputeShadow` 内の呼び出しを `SampleShadowPCF(shadowUV, projCoord.z - bias);` に変更する。

- [ ] **Step 3: basic_ps.hlsl にトゥーンランプぼかし関数を追加**

`ComputeShadow` の直後（104行の直後）に追加:

```hlsl
float3 SampleToonRamp(float u)
{
    // ランプの段差をぼかして、低ポリの面境界でトゥーンの帯が角張るのを抑える
    float3 c = g_texToonRamp.Sample(g_samClamp, float2(u, 0.5f)).rgb * 6.0f;
    c += g_texToonRamp.Sample(g_samClamp, float2(u - toonRampBlur, 0.5f)).rgb * 4.0f;
    c += g_texToonRamp.Sample(g_samClamp, float2(u + toonRampBlur, 0.5f)).rgb * 4.0f;
    c += g_texToonRamp.Sample(g_samClamp, float2(u - 2.0f * toonRampBlur, 0.5f)).rgb;
    c += g_texToonRamp.Sample(g_samClamp, float2(u + 2.0f * toonRampBlur, 0.5f)).rgb;
    return c / 16.0f;
}
```

- [ ] **Step 4: basic_ps.hlsl の TOON 分岐を変更**

TOON 分岐（130-144行）を次に置き換える:

```hlsl
#ifdef TOON
    // セルシェーディング: N・Lをランプテクスチャで階調化(影中は暗部側へ)
    float ndotl        = saturate(dot(N, L));
    float shadowFactor = smoothstep(0.15f, 0.85f, shadow);
    float rampU        = ndotl * shadowFactor;
    float3 band        = SampleToonRamp(rampU);

    float spec = smoothstep(0.3f * specularStrength, 0.8f * specularStrength, specular * shadowFactor) * specularStrength;

    float rimT    = (rim / rimStrength) * pow(ndotl, toonRimModulation);
    float rimToon = smoothstep(toonRimAmount - 0.10f, toonRimAmount + 0.10f, rimT) * rimStrength;

    float3 lighting = band * (lightAmbient.rgb + lightDiffuse.rgb)
                    + spec * lightSpecular.rgb
                    + rimToon * lightDiffuse.rgb;
#else
```

- [ ] **Step 5: floor_ps.hlsl の PCF を 5×5 に拡張**

`SampleShadow3x3`（17-36行）を `SampleShadowPCF` に置き換える（Step 2 と同じコード）。`ComputeShadow` 内の呼び出しを `SampleShadowPCF(shadowUV, projCoord.z - shadowBias);` に変更する。

- [ ] **Step 6: fxc で HLSL をコンパイル確認**

Run:
```bash
FXC="C:/Program Files (x86)/Windows Kits/10/bin/10.0.19041.0/x64/fxc.exe"
"$FXC" /T ps_4_0 /E main basic_ps.hlsl
"$FXC" /T ps_4_0 /E main /DTOON=1 basic_ps.hlsl
"$FXC" /T ps_4_0 /E main floor_ps.hlsl
```
Expected: 3つともコンパイル成功（エラーなし）。

- [ ] **Step 7: msbuild とアプリ起動で確認**

Run: `"C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`
Expected: ビルド成功。リポジトリルートで `.\x64\Release\ModelTest.exe` を起動し、シェーダーエラーのメッセージボックスが出ないこと。toon / toon2 切替でハイライト・影・トゥーン帯が柔らかくなっていることを目視確認。

- [ ] **Step 8: Commit**

```bash
git add basic_ps.hlsl floor_ps.hlsl
git commit -m "シェーダーのハイライト・トゥーン帯・影を柔らかくする

スペキュラ/リムを緩和し、PCFを5x5へ拡張、トゥーンランプ参照をぼかす。

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 2: ConvertMesh の法線変換修正（案2・前段）

**Files:**
- Modify: `Model.cpp`（`CModel::ConvertMesh()` 内、法線変換部）

**Interfaces:**
- Consumes: `m_Bones[pMesh->m_pBoneTbl[indx]].m_mWorld`（既存のバインドポーズ行列）、`CUSTOMVERTEX::n`（生のローカル法線）、`CUSTOMVERTEX::b1`（ボーン重み）
- Produces: VB1/VB2 に格納されるバインドポーズ空間の法線（`pV1->n` / `pV2->n`）

- [ ] **Step 1: 法線変換を回転のみ＋重み付けに修正**

`Model.cpp` の `CModel::ConvertMesh()`（926行〜）内のループで、次の2箇所:

```cpp
			n1.x = pV1->n.x; n1.y = pV1->n.y; n1.z = pV1->n.z;
			D3DXVec3TransformCoord(&n1, &n1, &mat);
```
を
```cpp
			n1.x = pV1->n.x; n1.y = pV1->n.y; n1.z = pV1->n.z;
			// 法線は方向ベクトルなので並進成分を含めず回転のみ適用し、ボーン重みを乗じる
			D3DXVec3TransformNormal(&n1, &n1, &mat);
			n1 *= pV1->b1;
```
に変更。同様に
```cpp
			n2.x = pV2->n.x; n2.y = pV2->n.y; n2.z = pV2->n.z;
			D3DXVec3TransformCoord(&n2, &n2, &mat);
```
を
```cpp
			n2.x = pV2->n.x; n2.y = pV2->n.y; n2.z = pV2->n.z;
			D3DXVec3TransformNormal(&n2, &n2, &mat);
			n2 *= pV2->b1;
```
に変更。

- [ ] **Step 2: ゼロ法線のフォールバックを追加**

続く正規化:
```cpp
			pos = (p1 + p2); norm = n1 + n2;
			D3DXVec3Normalize(&norm, &norm);
```
を
```cpp
			pos = (p1 + p2); norm = n1 + n2;
			if ( D3DXVec3LengthSq(&norm) > 1e-8f ) {
				D3DXVec3Normalize(&norm, &norm);
			} else {
				norm = D3DXVECTOR3(0.0f, 1.0f, 0.0f);	// 法線なし（クロス等）のフォールバック
			}
```
に変更。

- [ ] **Step 3: msbuild とアプリ起動で確認**

Run: `"C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`
Expected: ビルド成功。アプリ起動で陰影が不自然でないこと（複数種族・装備で確認）。

- [ ] **Step 4: Commit**

```bash
git add Model.cpp
git commit -m "ConvertMesh の法線変換から並進成分を除去し重み付けする

TransformCoord は並進を加算するため法線がバインド位置の影響を受けていた。
TransformNormal に変更し、2ボーン頂点は重み付けして加算する。

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 3: 法線スムージング（案2・本命）

**Files:**
- Modify: `Model.h`（`CMesh` に `SmoothNormals` 宣言を追加）
- Modify: `Model_Mesh.cpp`（`#include <cmath>` 追加、`CMesh::SmoothNormals()` 実装）
- Modify: `Model.cpp`（`ConvertMesh()` の変換ループ直後で呼び出し）

**Interfaces:**
- Consumes: Task 2 修正後の `m_pCPUVertices[i].p`（バインドポーズ位置）と `m_pCPUVertices[i].n`（バインドポーズ法線）、`m_pCPUVertices2`
- Produces: `void CMesh::SmoothNormals( void )` — `m_pCPUVertices` / `m_pCPUVertices2` の法線をスムージング済みに上書き（VBアップロード前に呼ぶ）

- [ ] **Step 1: Model.h に宣言を追加**

`CMesh` の `virtual HRESULT LoadMesh(...)` の宣言（323行）の直後に追加:

```cpp
	virtual void SmoothNormals( void );
```

- [ ] **Step 2: Model_Mesh.cpp にインクルードとヘルパー型・実装を追加**

`Model_Mesh.cpp` 先頭の `#include "Model.h"` の直後に追加:

```cpp
#include <cmath>
```

`Conv2Vertex2` の実装終わり（508行の直後）に追加:

```cpp
//======================================================================
//		法線スムージング用の位置キー（量子化座標）
//======================================================================
struct SmoothPosKey {
	int x, y, z;
	bool operator==( const SmoothPosKey &o ) const { return x == o.x && y == o.y && z == o.z; }
};
struct SmoothPosKeyHash {
	size_t operator()( const SmoothPosKey &k ) const {
		return (size_t)((unsigned)k.x * 73856093u)
		     ^ (size_t)((unsigned)k.y * 19349663u)
		     ^ (size_t)((unsigned)k.z * 83492791u);
	}
};

//======================================================================
//		法線スムージング
//
//		同一位置にある重複頂点（UVシームや法線分割で複製された頂点）の
//		法線を、クリース角(60°)以内のもの同士で平均化する。
//		クリース角を超えるハードエッジは保持される。
//		ConvertMesh() がバインドポーズ座標・法線へ変換した後に呼ぶこと。
//======================================================================
void CMesh::SmoothNormals( void )
{
	static const float kCreaseCos = 0.5f;     // 60度以内をスムージング対象にする
	static const float kPosScale  = 2000.0f;  // 位置の量子化スケール（1/2000 ワールド単位）

	if ( m_NumVertices == 0 || m_pCPUVertices == nullptr ) return;

	const unsigned long n = m_NumVertices;
	std::vector<D3DXVECTOR3> orig( n );
	std::unordered_map<SmoothPosKey, std::vector<unsigned long>, SmoothPosKeyHash> groups;

	for ( unsigned long i = 0; i < n; i++ ) {
		CUSTOMVERTEX &v = m_pCPUVertices[i];
		D3DXVECTOR3 nrm( v.n.x, v.n.y, v.n.z );
		if ( D3DXVec3LengthSq( &nrm ) <= 1e-8f ) {
			// 法線なし（クロス等）は対象外
			orig[i] = D3DXVECTOR3( 0.0f, 0.0f, 0.0f );
			continue;
		}
		D3DXVec3Normalize( &nrm, &nrm );
		orig[i] = nrm;
		SmoothPosKey key = {
			(int)std::lroundf( v.p.x * kPosScale ),
			(int)std::lroundf( v.p.y * kPosScale ),
			(int)std::lroundf( v.p.z * kPosScale )
		};
		groups[key].push_back( i );
	}

	for ( auto &kv : groups ) {
		const std::vector<unsigned long> &g = kv.second;
		if ( g.size() < 2 ) continue;  // 重複なし
		for ( unsigned long i : g ) {
			D3DXVECTOR3 sum( 0.0f, 0.0f, 0.0f );
			for ( unsigned long j : g ) {
				if ( D3DXVec3Dot( &orig[i], &orig[j] ) >= kCreaseCos )
					sum += orig[j];
			}
			if ( D3DXVec3LengthSq( &sum ) > 1e-8f ) {
				D3DXVec3Normalize( &sum, &sum );
				m_pCPUVertices[i].n = sum;
				if ( m_pCPUVertices2 ) m_pCPUVertices2[i].n = sum;
			}
		}
	}
}
```

- [ ] **Step 3: ConvertMesh から呼び出す**

`Model.cpp` の `ConvertMesh()` 内、頂点変換の `for` ループ終了直後（`// 変換結果を VB1 / VB2 にアップロード` ブロックの直前）に追加:

```cpp
		// 法線スムージング（同一位置の重複頂点をクリース角内で平均化）
		pMesh->SmoothNormals();
```

- [ ] **Step 4: msbuild とアプリ起動で確認**

Run: `"C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`
Expected: ビルド成功。アプリ起動で目視確認:
- 滑らかな面（肌・布・丸い防具）の陰影の面境界が減っていること
- 鎧の角など硬いエッジが保持されていること
- toon2 の輪郭線が破綻していないこと

- [ ] **Step 5: Commit**

```bash
git add Model.h Model_Mesh.cpp Model.cpp
git commit -m "同一位置頂点の法線をクリース角付きでスムージングする

UVシーム等で複製された頂点の法線を60度以内で平均化し、
ハードエッジは保持する。ConvertMesh の変換直後に適用する。

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 4: MSAA 4x（案4）

**Files:**
- Modify: `Dx.cpp`（グローバル定数、`InitD3D()` スワップチェーン設定、`InitRenderTarget()` 深度バッファ設定）

**Interfaces:**
- Consumes: なし
- Produces: スワップチェーン・深度バッファが 4x MSAA で作成される（既存のアクセサ・RT/DSV 取得 API は変更なし）

- [ ] **Step 1: MSAA サンプル数定数を追加**

`Dx.cpp` のグローバル変数ブロック末尾（43行の `g_pBlendAlpha` 宣言の直後）に追加:

```cpp

// MSAA サンプル数（D3D11 では 4x が全レンダーターゲットフォーマットで保証される）
static const UINT kMsaaSampleCount = 4;
```

- [ ] **Step 2: スワップチェーンのサンプル数を変更**

`Dx.cpp` の `InitD3D()` 内:
```cpp
	sd.SampleDesc.Count                           = 1;
	sd.SampleDesc.Quality                         = 0;
```
を
```cpp
	sd.SampleDesc.Count                           = kMsaaSampleCount;
	sd.SampleDesc.Quality                         = 0;
```
に変更。

- [ ] **Step 3: 深度バッファのサンプル数を変更**

`Dx.cpp` の `InitRenderTarget()` 内:
```cpp
	depthDesc.SampleDesc.Count   = 1;
	depthDesc.SampleDesc.Quality = 0;
```
を
```cpp
	depthDesc.SampleDesc.Count   = kMsaaSampleCount;
	depthDesc.SampleDesc.Quality = 0;
```
に変更。

- [ ] **Step 4: msbuild とアプリ起動で確認**

Run: `"C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`
Expected: ビルド成功。アプリ起動でシルエット・輪郭線のジャギーが減っていること。ウィンドウリサイズ後も正常に描画されること。4面図保存が動作すること。

- [ ] **Step 5: Commit**

```bash
git add Dx.cpp
git commit -m "スワップチェーンと深度バッファを4x MSAAにする

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```

---

### Task 5: ReadMe 更新と最終確認

**Files:**
- Modify: `ReadMe.md`

**Interfaces:**
- Consumes: なし
- Produces: なし

- [ ] **Step 1: ReadMe の DX11 レンダリング記述を更新**

`ReadMe.md` の主な機能の「DX11 レンダリング」行を変更:

```markdown
- **DX11 レンダリング**: Phong 反射モデル＋5×5 PCF シャドウマップ＋法線スムージング＋4x MSAA による高品質描画。
```

- [ ] **Step 2: 最終ビルドと全モード確認**

Run: `"C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`
Expected: ビルド成功。アプリ起動し、toon / toon2 / 両面 / Phong の各組み合わせで表示崩れがないこと。

- [ ] **Step 3: Commit**

```bash
git add ReadMe.md
git commit -m "ReadMeにレンダリング機能の更新内容を反映

Co-Authored-By: Claude Code <noreply@anthropic.com>"
```
