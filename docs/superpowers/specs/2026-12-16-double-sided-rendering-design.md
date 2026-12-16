# ポリゴン両面表示 設計ドキュメント

## 目的

単面（片面）で作られたポリゴンを裏側から見たときも表示できるよう、
操作パネルのチェックボックスで切り替え可能な両面表示モードを追加する。
裏面のライティングは法線を反転して表と同じ陰影になるようにする。

## 決定事項（ユーザー確認済み）

| 項目 | 決定 |
|---|---|
| 切替方式 | 操作パネルに「両面」チェックボックス（`IDC_CHECK3`）を追加。**初期OFF**（従来どおり背面カリング） |
| 裏面の陰影 | `SV_IsFrontFace` で裏面を検出し、ピクセルシェーダで法線を反転して表と同じ陰影にする |
| シャドウパス | 両面ON時はシャドウパスも `CULL_NONE` にして両面化する |

## 採用アプローチと代替案

| 案 | 内容 | 評価 |
|---|---|---|
| **A. ラスタライザ切替＋PSで法線反転（採用）** | `CULL_NONE` ラスタライザステートを追加し、`SV_IsFrontFace` で裏面の法線を反転。 | データ変更なし・ランタイムのみで完結。表裏のライティングも正しくなる。 |
| B. 読み込み時に逆巻き三角形を追加 | インデックスバッファに裏面用の三角形を複製する。 | インデックスが2倍、スキニング／保存処理への影響、輪郭線パスとの整合が複雑。不採用。 |
| C. 常時 CULL_NONE 化のみ | 法線反転なしでラスタライザだけ変更。 | toon のリムライトが裏面全体に強く出て不自然。不採用。 |

## 詳細設計

### 1. ラスタライザステート（Dx.cpp）

既存の `g_pRasterizerNormal` / `g_pRasterizerFlipped` と同様に、
`InitializeShaders()` 内（Dx.cpp 459行付近のラスタライザ生成部）で以下を追加する。

- `g_pRasterizerDoubleSided`
  - `FillMode = D3D11_FILL_SOLID`
  - `CullMode = D3D11_CULL_NONE`
  - `DepthClipEnable = TRUE`
  - `FrontCounterClockwise = FALSE`
- `g_pRasterizerDoubleSidedFlipped`
  - 上記と同じだが `FrontCounterClockwise = TRUE`（`m_FlipFlag` のミラーメッシュ用）

`FrontCounterClockwise` を分ける理由：`CULL_NONE` でも `SV_IsFrontFace` の表裏判定は
`FrontCounterClockwise` に従うため、ミラーメッシュで表裏が反転しないよう既存の
`Normal` / `Flipped` と同じ関係を保つ。

追加するアクセサ：

- `ID3D11RasterizerState* GetRasterizerDoubleSided( void )`
- `ID3D11RasterizerState* GetRasterizerDoubleSidedFlipped( void )`

宣言は既存の `GetRasterizer*` と同じく `Render.h`（51〜55行付近）、
定義は `Dx.cpp`（63〜66行付近のアクセサ群）に追加する。
`ReleaseD3D()`（Dx.cpp 739行付近）で両ステートを `Release()` する。

既存の床専用 `g_pRasterizerFloor`（`CULL_NONE`）はそのまま残す（統合しない）。

### 2. シェーダ（basic_ps.hlsl）

`PS_INPUT` 構造体（36〜43行）に以下を追加する：

```hlsl
bool isFrontFace : SV_IsFrontFace;
```

`SV_IsFrontFace` はラスタライザが供給するピクセルシェーダ専用のシステム値であり、
頂点シェーダ側（`skinning_vs.hlsl`）の修正は不要。

`main()`（113行）の先頭で、既存の `N` の計算直後に反転を追加する：

```hlsl
float3 N = normalize(input.worldNormal);
if (!input.isFrontFace)
    N = -N;
```

`TOON` マクロ側の分岐も同じ `N` を参照するため、個別の変更は不要。
`outline_ps.hlsl` と `skinning_vs.hlsl` は変更しない。

### 3. 描画パスでのラスタライザ選択（Model.cpp）

`extern bool g_mDispBackFace;` を他の extern 宣言（43行付近）に追加する。

`CModel::Rendering()`（712行〜）：

- 772行のラスタライザ選択を次の規則に変更する：

```cpp
if ( g_mDispBackFace ) {
    pCtx->RSSetState( pMesh->m_FlipFlag ? GetRasterizerDoubleSidedFlipped() : GetRasterizerDoubleSided() );
} else {
    pCtx->RSSetState( pMesh->m_FlipFlag ? GetRasterizerFlipped() : GetRasterizerNormal() );
}
```

- 輪郭線パス（801〜827行）は変更しない。従来どおり `CULL_FRONT` の押し出し背面描画を行う。
  （805行の `GetRasterizerFrontCull*` の選択もそのまま）

`CModel::ShadowRendering()`（840行〜）：

- 888行のラスタライザ選択を `Rendering()` と同じ規則に変更する
  （ON時は `GetRasterizerDoubleSidedFlipped()` / `GetRasterizerDoubleSided()`）。

4面図保存（`SaveOrthographicViews` in Render.cpp）は `pModel->Rendering()` を呼ぶため、
チェック状態がそのまま保存画像にも反映される（Render.cpp の変更は不要）。

### 4. UI・グローバルフラグ（WinMain.cpp / resource.h / resource.rc）

- `WinMain.cpp` の 41 行付近に `bool g_mDispBackFace = false;` を追加する。
- `Dlg2Proc` の WM_COMMAND に以下を追加する（`IDC_CHECK2` ハンドラの近く）：

```cpp
case IDC_CHECK3:
    g_mDispBackFace = g_mDispBackFace ? false : true;
    break;
```

- `WM_INITDIALOG`（780行付近）でチェックボックスの初期状態を OFF に揃える
  （`g_mDispBackFace = false;` と `BM_SETCHECK 0`。既存 `IDC_CHECK1` / `IDC_CHECK2` と同様）。
- `resource.h` に `#define IDC_CHECK3 1059` を追加する（既存の最終コントロール ID 1058 の次）。
- `resource.rc` の `IDD_DIALOG2` に「両面」チェックボックスを追加する：

```rc
CONTROL         "両面",IDC_CHECK3,"Button",BS_AUTOCHECKBOX | WS_TABSTOP,131,11,30,10
```

- 既存の「toon2」（65,11,29,10）「toon」（100,11,28,10）と並ぶ位置に収めるため、
  ダイアログ幅を `153` から `175` 程度に拡張する（`IDD_DIALOG2 DIALOGEX` の定義行 85行）。
- ReadMe.md の「表示切替」の説明に「両面」を追記する。

## 挙動・エッジケース

- **閉じたメッシュ**：`CULL_NONE` でも深度テストにより手前の表の面が優先されるため、
  見た目は実質変化しない（オーバードローは増えるが閲覧用途では問題にならない）。
- **単面ポリゴン**：裏側からも表示され、反転法線により表と同じ陰影になる。
  toon のリムライトが裏面全体に異常発光することもない。
- **ミラーメッシュ（`m_FlipFlag`）**：`DoubleSidedFlipped` で `FrontCounterClockwise = TRUE` とし、
  `SV_IsFrontFace` の表裏判定が正しく保たれる。
- **輪郭線（toon2）**：押し出し背面を `CULL_FRONT` で描く既存方式のまま。
  単面ポリゴンを裏から見た場合は押し出しが奥方向になり輪郭が出ない（既知の許容事項）。
- **シャドウ**：両面ON時はシャドウパスも `CULL_NONE`。単面ポリゴンの裏側から光が当たる
  場合も影を落とす。閉じたメッシュは最終深度が同じため実質変化しない。
- **アルファテスト**：`clip(tex.a - 0.1f)` はそのまま有効。
- **4面図保存**：チェック状態が保存画像に反映される。

## 非目標

- ポリゴン単位・マテリアル単位の両面フラグ判定は行わない（全メッシュ一律のグローバル切替）。
- 輪郭線パスの押し出し方向の反転や、両面時の輪郭線の見た目調整は行わない。
- FBX / MQO / X-file 出力への影響はなし（出力処理は変更しない）。

## リスク

- `SV_IsFrontFace` の表裏判定が期待と逆になる場合、裏面の陰影が表と入れ替わる。
  両面ONで表・裏・ミラーメッシュ（PC/NPC の鏡像パーツ）を目視確認する。
- チェックボックス追加でダイアログのレイアウトが崩れる可能性がある。起動して確認する。
- シャドウパスの `CULL_NONE` 化で影のノイズが増える可能性がある。単面ポリゴンと
  通常キャラクターで影を確認する。

## 検証方法

1. `msbuild ModelTest.sln -p:Configuration=Debug -p:Platform=x64 -m` と
   `msbuild ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m` でビルド成功を確認する。
2. 両面OFFで従来の見た目から変化がないことを確認する（回帰確認）。
3. 両面ONで単面ポリゴン（マント・スカート内側など）の裏側が表示され、
   陰影が表と同等であることを確認する。
4. toon ON/OFF、toon2 ON/OFF、シャドウ、4面図保存それぞれで動作確認する。
