# EwhM ライブラリ 使用方法

EwhM（ModelTest）のモデルデータ・アニメーション・シナリオ・エクスポート機能を、別の C++ アプリケーションから利用するためのガイドです。

> **状態（2026-12-28）**
> このドキュメントは移行フェーズ1〜5完了後の最終実装（`EwhM_Core` / `EwhM_Scenario` / `EwhM_Export` / `EwhM_Effect` / `include/ewhm/` / ModelTest / ScenarioSample）に合わせた内容です。

## 目次

1. [構成と依存](#構成と依存)
2. [初期化（EngineConfig）](#初期化engineconfig)
3. [モデルの読み込みと表示](#モデルの読み込みと表示)
4. [アニメーション](#アニメーション)
5. [ホスト側で描画する](#ホスト側で描画する)
6. [エフェクト](#エフェクト)
7. [シナリオ](#シナリオ)
8. [エクスポート](#エクスポート)
9. [制約・注意点](#制約注意点)
10. [実装状況](#実装状況)

---

## 構成と依存

| モジュール | 種別 | 役割 | 依存 |
|---|---|---|---|
| `EwhM_Core` | DLL | モデルデータ、DAT 読込・パス解決、`.lst` 解析、ボーン/アニメーション評価、描画用データの提供、数学、設定 | Windows SDK、DirectXMath のみ（GPU・UI・FBX 非依存） |
| `EwhM_Scenario` | DLL | シナリオデータ、JSON 読み書き、タイムライン実行 | Core |
| `EwhM_Export` | DLL | FBX / MQO / X 出力、テクスチャ PNG | Core、FBX SDK、DirectXTex |
| `EwhM_Effect` | DLL | FFXI エフェクト（Palladium エンジン）の読込・更新・描画、音声再生（XAudio2） | Windows SDK（D3D11、XAudio2）のみ |
| `ModelTest` | exe | Win32 UI、DX11 レンダラ（参照実装）、4面図 PNG、Effect タブ | 上記すべて、d3d11、DirectXTex |

- 公開ヘッダは `include/ewhm/` に集約されます。内部クラス（`CModel` など）は公開されず、描画用データは読み取り専用のビュー構造体で提供されます。
- **`EwhM_Core` / `EwhM_Scenario` / `EwhM_Export` は描画 API に依存しません。** 描画に必要なデータ（頂点・インデックス・スキン行列・テクスチャ画素・サブセット情報）を提供し、描画そのものはホストアプリの責務です。`EwhM_Effect` は例外で、ホストから渡された D3D11 device / context 上にエフェクトを描画します（device やスワップチェーンの作成・管理はホスト側）。
- FBX SDK / DirectXTex は `EwhM_Export` に閉じ込められているため、エクスポートを使わないホストはリンク不要です。
- 使用するには次の手順で DLL を利用します。
  - `include/ewhm/` をインクルードパスに追加する。
  - 使用するモジュールの import lib（`bin\<Platform>\<Configuration>\EwhM_*.lib`）をリンクする。
  - `bin\<Platform>\<Configuration>\EwhM_*.dll` を exe と同じフォルダに配置する。
  - `EwhM_Export` を使う場合は `libfbxsdk.dll` も exe と同じフォルダに置く。
  - `EwhM_Effect` を使う場合は `EwhM_Effect.dll` を exe と同じフォルダに置く（他の EwhM DLL への依存はない）。エフェクト一覧 `effect_renew.txt` を用意する。
- ホストは同一の MSVC v143・C++17・`/MD`（Debug は `/MDd`）・同じ構成（Debug/Release、Win32/x64）でビルドします（CRT や構成が一致しないと DLL 境界を越える `std::string` / `std::vector` / `std::function` などが正しく受け渡しできません）。
- `src/core/` の内部ヘッダ（`Model.h` / `InternalAccess.h`）は include しないでください。公開 API は `include/ewhm/` のヘッダのみで提供されます。
- 言語標準は C++17 です。

### ディレクトリ構成

```
include/ewhm/       公開ヘッダ（ewhm.h、Scenario.h、DxMath.h、Export.h、Effect.h）
bin/<Platform>/<Configuration>/  DLL と import lib の出力先（EwhM_*.dll / EwhM_*.lib）
src/core/           モデルデータ・ローダ・パス解決・アニメーション評価・描画用データ（EwhM_Core）
src/scenario/       シナリオデータ・JSON・ランナー（EwhM_Scenario）
src/export/         FBX/MQO/X エクスポート・テクスチャ PNG（EwhM_Export）
src/effect/         エフェクトエンジン（Palladium DX11 由来）と公開 API 実装（EwhM_Effect）
effect_renew.txt    エフェクト一覧（UTF-8、Palladium 形式）
src/app/            ModelTest の UI（WinMain.cpp、resource.*、app.manifest、icon1.ico）
src/app/render/     DX11 レンダラ（参照実装）・4面図（AppRenderer）
src/app/shaders/    HLSL・toon_ramp.bmp
samples/ScenarioSample/  検証用の最小ホストアプリ（AppRenderer を取り込む）
samples/scenario.json    サンプルシナリオ
```

- シェーダーと `toon_ramp.bmp` は `src/app/shaders/` にあります。`AppRenderer` はカレントディレクトリ、カレントディレクトリ配下の `src/app/shaders/`、実行ファイルディレクトリ、実行ファイルから 1〜4 階層上の `src/app/shaders/` の順で探索します。ModelTest / ScenarioSample はリポジトリルートをカレントディレクトリにして起動する想定です（`.ini` と `List/` もリポジトリルートから読みます）。

## 初期化（EngineConfig）

```cpp
#include <ewhm/ewhm.h>

ewhm::EngineConfig cfg;

// FFXI のインストール先（ROM\ 等の親）。末尾に '\\' を付ける
cfg.ffxiDir = "C:\\Program Files\\PlayOnline\\SquareEnix\\FINAL FANTASY XI\\";

// List フォルダ（List/Original/... のオリジナルパーツ解決に使用）
cfg.listDir = "C:\\apps\\MyHost\\List";

// DAT パスの "ROM" 以前を差し替える置換先（空なら置換しない）
cfg.meshRedirectPath = "";   // 例: "C:\\ffxi_data\\"
cfg.texRedirectPath  = "";   // 例: "C:\\ffxi_tex\\"

// ログ通知（ライブラリは MessageBox 等の UI を出さない）
cfg.onLog = []( ewhm::LogLevel level, const char* message ) {
    // MyHost のロガーへ出力
};
```

- `ffxiDir` は必須です。`ROM1`〜`ROM9` と `ROM\254\...` などの DAT はここから解決されます。
- オリジナルパーツ（Dno の上位ワード 254 以上）は `listDir` 配下の `.lst` から解決されます。
- パス解決の挙動は、従来の ModelTest アプリの `.ini`（`MESH_PATH` / `TEX_PATH`）とレジストリ（`HKLM\SOFTWARE\PlayOnline\InstallFolder`）による設定を、ホストが `EngineConfig` に詰めて渡す形になります。

### 結果型

読み込み・保存などの失敗は `ewhm::Result`（`ok` と `message`）と `EngineConfig::onLog` で通知されます。

```cpp
ewhm::Result result;
auto asset = ewhm::ModelAsset::LoadPC( cfg, loadout, &result );
if ( !asset ) {
    // result.message を参照
}
```

### エクスポート関数の利用

エクスポート関数は結果を返すだけで、`MessageBox` 等の UI を出しません。FBX の ASCII/バイナリ選択などの確認ダイアログはホスト側の責務です。

```cpp
ewhm::FbxExportOptions opt;
opt.withAnimation = true;
opt.ascii = false;
opt.motionSet = ewhm::MotionSet::Default;  // 事前に EnsureMotionSet で読込済みであること
ewhm::Result r = ewhm::ExportFbx( *asset, "out\\model.fbx", opt );
```

### Dno の表記

モデルの装備指定は `List/*.lst` の先頭列と同じ `"ROM-dir-file"` 表記（例 `"1-27-82"`）の文字列で指定します。`"0-0-0"` は未装備です。

```cpp
ewhm::PcLoadout loadout;
loadout.type = 0;                 // 種族番号 0-7（ヒューム♂, ヒューム♀, エル♂, エル♀, タル♂, タル♀, ミスラ, ガルカ）
ewhm::Dno dno = 0;
ewhm::ParseDno( "1-12-34", &dno );  // bool ParseDno(std::string_view, Dno*)
loadout.race = dno;
ewhm::ParseDno( "1-12-35", &dno );
loadout.face = dno;
// hands / legs / feet / weaponR / weaponL / weaponRanged も同様。0 は未装備

ewhm::NpcDef npc;
ewhm::ParseDno( "1-20-5", &npc.body );

auto pc  = ewhm::ModelAsset::LoadPC ( cfg, loadout, &result );
auto npcAsset = ewhm::ModelAsset::LoadNPC( cfg, npc, &result );
```

上記の Dno 値は表記例です。`ParseDno` / `FormatDno` で文字列と `Dno` を相互変換できます。

## モデルの読み込みと表示

`ModelAsset` は読み込み済みのモデルデータ（ボーン・メッシュ・マテリアル・テクスチャ・モーション）を保持します。複数の `ModelInstance` で共有できます。

```cpp
#include <ewhm/ewhm.h>

ewhm::Scene scene;

ewhm::Transform t;
t.pos = { 0.f, 0.f, 0.f };
t.rotY = 0.f;    // 度
t.scale = 1.f;

ewhm::ModelInstance& player = scene.AddInstance( pc, t );

// モーションを再生
player.animation().Play( "idl", { ewhm::MotionSet::Default, true, 1.0f } );
```

- `ModelInstance::transform` はそのまま変更できます（`GetWorldMatrix()` が transform からワールド行列を算出）。
- `ModelAsset::GetBoneParent( boneIndex )` で親ボーン番号を取得できます（範囲外は `-1`）。`GetBoneCount()` と併用します。
- 装備変更などでアセットを差し替える場合は `Scene::ReplaceAsset` を使います。再生中のモーション名・時刻・ループ・速度・transform・表示状態を引き継ぎます（新しいアセットに同名モーションが無い場合は停止）。
- 検証用の最小ホスト `samples/ScenarioSample` が `src/app/render/` の参照レンダラを取り込み、`samples/scenario.json` を再生します。

### フレーム更新

```cpp
void Frame( double dt )   // dt は秒
{
    scene.Update( dt );        // 再生の前進とボーン行列の更新

    // Draw( scene );          // ホストの描画処理（後述）
}
```

- インスタンス生成直後（`Update` 前）はバインドポーズで、`GetSkinMatrices` / `GetBoneBounds` はその状態を返します。
- シナリオ（`ScenarioRunner`）を使う場合は、ホストは `runner.Update(dt)` を呼び、`scene.Update(dt)` を直接呼びません。

## アニメーション

```cpp
ewhm::AnimationPlayer& anim = player.animation();

// モーション種類ごとの一覧（先頭 3 文字の名前、重複なし）。
// Default は読込時に読み込まれる。未読込の種類は空を返す（自動では読み込まない）
std::vector<std::string> names = pc->GetMotionNames( ewhm::MotionSet::Battle );

// 追加のモーション種類を明示的に読み込む（Play からも自動で読み込まれる）
ewhm::Result r = pc->EnsureMotionSet( ewhm::MotionSet::Battle );

ewhm::PlayOptions opt;
opt.set   = ewhm::MotionSet::Battle;
opt.loop  = true;
opt.speed = 1.0f;            // 1.0 = 現行アプリの再生速度
bool started = anim.Play( "atk", opt );   // モーションが無い・読込失敗時は false

anim.SetSpeed( 1.5f );
anim.Seek( 0.5 );            // 秒
anim.Stop();                 // 現在ポーズを保持して停止
double t    = anim.GetTime();     // 秒
double dur  = anim.GetDuration(); // 秒
bool playing = anim.IsPlaying();
```

- モーション種類は `MotionSet::Default` / `Battle` / `Emote` / `WeaponSkill` です。NPC は `Default` のみです。
- モーション名は現行 UI と同じく、モーションフレーム名の先頭 3 文字で、同名の複数フレーム（部位別）をまとめて 1 モーションとして扱います。
- 時間単位は秒です。内部キー時刻は `秒 × 3000 × speed` で換算されます（speed 1.0 で現行の `g_mMotionSpeed = 3000` と同じ再生速度）。
- v1 は単一モーションの再生・ループ・シークのみで、モーションブレンド／クロスフェードはありません。

## ホスト側で描画する

`EwhM_Core` は描画 API を持たないため、ホストが DX11 などで描画します。流れは次のとおりです（`ModelTest` の `src/app/render/` にある `AppRenderer` が参照実装です）。

### 1. メッシュデータを取得する

```cpp
const int meshCount = asset->GetMeshCount();
for ( int m = 0; m < meshCount; ++m ) {
    ewhm::MeshView mesh = asset->GetMesh( m );
    // mesh.vertices1 / mesh.vertices2 : 2 ボーンブレンドの頂点対
    // mesh.vertexCount, mesh.indices, mesh.indexCount
    // mesh.boneTable[メッシュ内ボーン番号] -> モデルボーン番号
    // mesh.mirrored : カリング方向を反転して描く
    // mesh.subsets : 表示判定（DispLevel）済みのサブセット
}
```

`MeshView` / `SkinVertex` の構成は次のとおりです。

| フィールド | 内容 |
|---|---|
| `SkinVertex::pos` | バインドポーズ焼き込み済みのモデル空間座標 |
| `SkinVertex::weight` | このボーンの重み |
| `SkinVertex::boneIndex` | メッシュ内ボーン番号（`MeshView::boneTable` で引く） |
| `SkinVertex::normal` | 法線 |
| `SkinVertex::u, v` | UV |
| `MeshView::vertices1` / `vertices2` | 頂点 i は `vertices1[i]`（ボーン1）と `vertices2[i]`（ボーン2）の組 |
| `MeshView::indices` | `uint16_t` のインデックス配列 |
| `MeshView::boneTable` | メッシュ内ボーン番号 → モデルボーン番号 |
| `MeshView::mirrored` | ミラーメッシュ（`FrontCounterClockwise` を反転して描く。両面表示時は CULL_NONE） |
| `MeshView::subsets` | `Topology`（`TriangleList` / `TriangleStrip`）、`indexStart`、`indexCount`、`texture`（`-1` はテクスチャなし） |

- `SkinVertex` は既存 `CUSTOMVERTEX` と同一レイアウトの **40 バイト**です。2 ボーンブレンド用に VB1（`vertices1` 用）と VB2（`vertices2` 用）の 2 スロットを用意します。
- 焼き込み済み頂点はアセット内で不変なので、GPU バッファはアセットごとに 1 回作れば再アップロード不要です（IMMUTABLE で作成できます）。
- `MeshView` / `TextureView` のポインタは `ModelAsset` の寿命の間有効です。

### 2. ボーン行列（スキン行列）を組む

```cpp
const std::vector<D3DXMATRIX>& skin = instance.GetSkinMatrices(); // モデルのボーン番号順、最大 128

// メッシュごとのボーンパレット（シェーダーへ送る boneMatrices[]）
for ( uint32_t i = 0; i < mesh.boneTableCount; ++i ) {
    palette[i] = skin[ mesh.boneTable[i] ];
}
```

- `GetSkinMatrices()` は `m_mInvTrans × m_mWorld`（要素数は `GetBoneCount()`、最大 128）です。
- アセット固有のルート変換（`MirrorY`・接地オフセット）は含まれますが、**インスタンスの transform は含まれません**。描画時は `GetWorldMatrix()` をワールド行列（`matWorld`）として別に掛けます。
- シェーダーでは `localPos × boneMatrices[boneIndex] × weight` を 2 ボーン分ブレンドし、最後に `× matWorld` を掛けます（参照実装 `skinning_vs.hlsl`）。
- シェーダーへ送るボーンパレットは最大 128 要素です。

### 3. テクスチャを用意する

```cpp
const int texCount = asset->GetTextureCount();
for ( int i = 0; i < texCount; ++i ) {
    ewhm::TextureView tex = asset->GetTexture( i );
    // tex.name / tex.width / tex.height / tex.format / tex.pixels / tex.size
}
```

- `TextureFormat` は `BC1`（DXT1）、`BC2`（DXT3）、`BGRA8`（パレット展開済み）です。BC1/BC2 はそのまま圧縮テクスチャとして、BGRA8 は `width*height*4` の画素として SRV を作成できます。
- サブセットの `texture` フィールドが `ModelAsset::GetTexture` の番号に対応します（`-1` はテクスチャなし）。

### 4. 描画順（参照実装と同じ）

1. 可視インスタンスごとに `GetWorldMatrix()` を `matWorld` に設定し、メッシュごとに `boneTable` でボーンパレットを組む
2. 可視インスタンスの `GetBoneBounds()` を合成した AABB からライト視錐台を算出し（余白・床までの far 確保は参照実装の `UpdateShadowLightMatrices` と同じ）、シャドウパスで全インスタンスを描画する
3. メインパスで全インスタンスを描画する（トゥーン/Phong、輪郭線、両面）
4. 床シャドウ有効時は床シャドウキャッチャーを描画する

```cpp
D3DXVECTOR3 bbMin, bbMax;
if ( instance.GetBoneBounds( &bbMin, &bbMax ) ) {
    // 現在ポーズのボーン位置を包含するワールド空間 AABB（余白なし。余白は描画側で付ける）
}
```

- `GetInstances()` で `Scene` 内の全 `ModelInstance*` を取得できます。`IsVisible()` が false のインスタンスは描画しません。
- 描画オプション（トゥーン、輪郭線、両面、シャドウ、床シャドウ）、カメラ、ライトはライブラリではなくホスト（参照実装では `AppRenderer`）が持ちます。
- 座標系・数学型は既存アプリと同一（右手系、ワールド基準はデータ基準（手前 +X、上 −Y）、`DxMath.h` の D3DX 互換型）です。ライト方向は現行どおり光の進行方向で、シェーダーでは `L = -lightDir` として扱います。

## エフェクト

`EwhM_Effect`（`include/ewhm/Effect.h`、`ewhm::EffectSystem`）は FFXI のエフェクトデータを読み込み、ホストの D3D11 デバイス上でモデルと同じカメラ・同じ深度バッファに重ねて描画します。Palladium エフェクトエンジン（DX11 版）を DLL 化したモジュールで、`EwhM_Core.dll` など他の EwhM DLL には依存しません。

- 公開 API の詳細は [EwhM_Effect API リファレンス](api/EwhM_Effect.md) を参照してください。
- エフェクト DAT は `EngineConfig::ffxiDir` 基準で解決されます（`meshRedirectPath` / `texRedirectPath` は適用されません）。
- エフェクト一覧は `effect_renew.txt`（UTF-8、Palladium 形式、リポジトリ直下に同梱）を使います。ModelTest では `.ini` の任意キー `EFFECT_PATH` でパスを変更できます（未指定時はカレントディレクトリ基準で `effect_renew.txt`）。

### 初期化・一覧・選択

```cpp
#include <ewhm/Effect.h>
#include "app/render/AppRenderer.h"   // src/app/render/ の参照レンダラを使う場合

// renderer: Initialize 済みの app::AppRenderer、cfg: ffxiDir 等を設定済みの ewhm::EngineConfig
ewhm::EffectSystem effects;
ewhm::Result r = effects.Initialize( cfg, renderer.Device(), renderer.Context() );
if ( !r.ok ) {
    // r.message を表示し、エフェクト機能を無効のまま（アプリは継続）
}

r = effects.LoadEffectList( "effect_renew.txt" );
if ( !r.ok ) {
    // 一覧を読み込めない旨を表示（モデル表示は通常どおり続行）
}

// 一覧の取得
const int catCount = effects.GetCategoryCount();
for ( int i = 0; i < catCount; ++i ) {
    ewhm::EffectCategoryInfo cat = effects.GetCategory( i );   // cat.first から cat.count 件
}
for ( int i = 0; i < effects.GetEffectCount(); ++i ) {
    ewhm::EffectEntryInfo entry = effects.GetEffect( i );      // entry.path / entry.name
}

// 選択（entryIndex は GetEffect の番号。schedule 省略時は既定スケジュール）
r = effects.LoadEffect( entryIndex );

// スケジュール（DAT 内の 4 文字名）の列挙・切替
std::vector<std::string> schedules = effects.GetSchedules();
r = effects.SetSchedule( schedules.back() );

// Reset（同じエフェクト・スケジュールで先頭から再生） / 停止
r = effects.Restart();
effects.UnloadEffect();
```

- 1 回再生のタイムラインは終端で停止し、自動ループ・自動アンロードはしません（Reset = `Restart()` で先頭から再生し直します）。
- エフェクト切替・スケジュール切替・`Restart` は先頭から再生されます。失敗時は `Result{ false, message }` を返します。

### AppRenderer との統合（`SetEffectPass` / `GetViewProj`）

`src/app/render/AppRenderer.h` にはエフェクト統合のためのフックがあります。

- `Device()` / `Context()`: `EffectSystem::Initialize` に渡す device / context。
- `GetViewProj( &view, &proj )`: `Render` と同じ右手系 view / proj 行列を取得。
- `SetEffectPass( callback )`: `Render( scene )` のシャドウ → モデル → 床影の後に呼ばれるコールバックを登録。`SaveOrthographicViews`（4面図保存）では呼ばれません。

```cpp
// コールバック登録: 床影の後に effects.Render() を呼ぶ
renderer.SetEffectPass( [&effects]( ID3D11DeviceContext*, const D3DXMATRIX&, const D3DXMATRIX& ) {
    effects.Render();
} );

// 毎フレーム: SetViewProj → Update → (Render はコールバック経由)
void Frame( app::AppRenderer& renderer, ewhm::Scene& scene, ewhm::EffectSystem& effects,
           double dt, const float clearColor[4] )
{
    scene.Update( dt );

    D3DXMATRIX view, proj;
    renderer.GetViewProj( &view, &proj );
    effects.SetViewProj( view, proj );    // Update より前に毎フレーム呼ぶ
    effects.Update( (float)dt );           // 内部で 1/60 秒固定ステップ（最大 4 ステップ/回）

    renderer.Clear( clearColor );
    renderer.Render( scene );              // 内部で effectPass コールバック = effects.Render()
    renderer.Present();
}
```

- `Render()` は現在バインド中の RTV / DSV / ビューポートへ描画し、前後でパイプライン状態を保存・復元します。モデルの深度バッファを共有するため前後関係が正しく描画されます。
- 終了時は device / context の解放前に `effects.Shutdown()` を呼び、その後に `renderer.Shutdown()` を呼びます。

### 音声

- 音声は XAudio2 で再生されます（`Initialize` 内で初期化、`Shutdown` で解放）。v1 は音声 ON 固定で、ミュート・音量調整の UI / API はありません。
- XAudio2 の初期化に失敗した場合は `cfg.onLog( Warning, "XAudio2 initialization failed; continuing without sound" )` を通知するだけで、成功として無音のまま継続します。音声ファイルが見つからない場合も無音です。
- エフェクト切替・スケジュール切替・`Restart`・`UnloadEffect` では旧エフェクトが破棄されるため、その音声も停止します。

### 制約

- **単一インスタンス**: エンジンがプロセス全体のグローバル状態を使うため、同時に `Initialize` できる `EffectSystem` はプロセス内で 1 個のみです（`Shutdown` 後の再 `Initialize` は可能）。
- **メインスレッドのみ**: UI / D3D スレッドから単一スレッドで呼び出します（スレッドセーフではありません）。
- **device / context の所有権**: device / context はホストが所有し、`Initialize` から `Shutdown` まで有効である必要があります。
- **配置（v1）**: エフェクトはワールド原点 `(0, 0, 0)` に配置されます（モデルへの追従・アタッチなし）。同時再生は 1 エフェクトのみです。
- **描画対象**: 4面図・シャドウパスにはエフェクトは描画されません。

## シナリオ

シナリオは JSON で表現します。用語は **actor**（モデル定義＋初期配置）と **cue**（時刻付きアクション）です。

```json
{
  "actors": [
    { "id": "pc1", "kind": "pc", "type": 0,
      "race": "1-12-34", "face": "1-12-35", "head": "1-12-36", "body": "1-12-37",
      "hands": "1-12-38", "legs": "1-12-39", "feet": "1-12-40",
      "weaponR": "1-12-41", "weaponL": "0-0-0", "weaponRanged": "0-0-0",
      "transform": { "pos": [0, 0, 0], "rotY": 0 } },
    { "id": "npc1", "kind": "npc", "body": "1-20-5",
      "transform": { "pos": [2, 0, 0], "rotY": 180 } }
  ],
  "cues": [
    { "time": 0.0, "actor": "pc1", "action": "play", "motion": "idl", "loop": true },
    { "time": 0.5, "actor": "pc1", "action": "play", "set": "battle", "motion": "atk" },
    { "time": 1.5, "actor": "pc1", "action": "moveTo", "to": [1, 0, 2], "duration": 1.0 },
    { "time": 2.0, "actor": "npc1", "action": "face", "target": "pc1" },
    { "time": 3.0, "actor": "pc1", "action": "event", "name": "wave" }
  ]
}
```

- actor の装備値（`race` 〜 `weaponRanged`、NPC の `body`）は `List/*.lst` の先頭列と同じ `"ROM-dir-file"` 表記です。`"0-0-0"` は未装備、`type` は種族番号 0-7 の整数です。
- `set` は `default` / `battle` / `emote` / `ws`（省略時 `default`）。
- cue は `time`（秒、0 以上）の昇順で評価されます。同時刻の cue はファイル順です。

| action | 追加フィールド | 内容 |
|---|---|---|
| `play` | `motion`, `set`（既定 default）, `loop`（既定 false）, `speed`（既定 1.0） | モーション再生を開始する |
| `stop` | — | 現在のモーションを停止し、現在ポーズを保持する |
| `moveTo` | `to` [x,y,z], `duration`（秒）, `easing`（`linear` / `smooth`、既定 linear） | 現在位置から補間移動する |
| `rotateTo` | `rotY`（度）, `duration`（秒）, `easing`（既定 linear） | 現在の rotY から補間回転する |
| `setTransform` | `pos`, `rotY`, `scale`（いずれも省略可。省略した項目は変更しない） | 即時設定する |
| `face` | `target`（actor id） | target の現在位置の方向へ rotY を向ける |
| `visible` | `visible`（真偽値） | 表示/非表示を切り替える |
| `event` | `name` | ホストへイベント通知する（`actor` 省略可） |

- 同一 actor で `moveTo` / `rotateTo` が時間的に重なった場合は、後から始まる cue がその開始時刻で前の補間を打ち切り、その時点の補間値を始点として引き継ぎます。`setTransform` も同様です。

### ScenarioRunner の使い方

```cpp
#include <ewhm/Scenario.h>

ewhm::ScenarioRunner runner( scene, cfg );

runner.SetEventCallback( []( const char* actor, const char* name ) {
    // "wave" などのイベント通知を受け取る
} );

ewhm::Result r = runner.LoadFile( "scenario.json" );
runner.Play();

void Frame2( double dt )
{
    runner.Update( dt );   // シナリオ時刻の前進・cue 適用・Scene::Update まで一括
    // Draw( scene );
}
```

- `LoadFile` は自身が以前に生成したインスタンスを破棄し、`actors` に従って `Scene` にインスタンスを生成・初期配置します（ホストが独自に追加したインスタンスには触れません）。
- actor → `ModelAsset` の解決は既定で `ModelAsset::LoadPC` / `LoadNPC`（`EngineConfig` 使用）です。`ScenarioRunner` の `AssetResolver` で差し替え可能です。
- `Update(dt)` はシナリオ時刻の前進・cue の適用・`Scene::Update(dt)` の呼び出し（再生の前進とボーン行列の更新）までを一括で行います。ホストは `runner.Update(dt)` の後に自分の描画処理で `Scene` を描きます。シナリオを使わない場合のみ、ホストが `scene.Update(dt)` を直接呼びます（併用しない）。
- `SetSpeed` はシナリオ時刻の進み方を変え、シナリオ時刻に紐づくモーション再生も同じ倍率で進みます（モーション自体の基準速度は各 `play` cue の `speed`）。`Pause` 中は `Update(dt)` を呼んでもシナリオ時刻・モーション時刻とも進めない（`Play` で再開）。
- `Seek(t)` は先頭からキューを再適用して決定的に状態を復元し、ボーン行列の再評価まで行います。`moveTo` / `rotateTo` は時刻から補間値を解析的に算出し、`play` のモーション時刻は `(t - cue.time) × cue.speed`（loop 時はデュレーションで剰余、非 loop 時は末尾でクランプ）です。`stop` 後は停止時点のモーション時刻を保持します。
- `event` は再生の前進時にのみ発火し、`Seek` では発火しません。
- `Reset()` は状態を初期化します。シナリオをプログラムから編集する場合は、`GetScenario()` で actors/cues を変更した後に `Reset` → `Seek` で再適用します。
- シナリオ編集を JSON で行う場合は、ファイルを編集して `Reload` → `Seek` で反映します。
- `GetScenario()` / `SaveFile()` でシナリオデータの読み書きができます。JSON 入出力はモジュール内の最小実装で、外部依存はありません。

## エクスポート

```cpp
// FBX
ewhm::FbxExportOptions opt;
opt.withAnimation = true;
opt.ascii         = false;
opt.motionSet     = ewhm::MotionSet::Default;   // 出力するモーション種類
ewhm::Result r = ewhm::ExportFbx( *asset, "out\\model.fbx", opt );

// MQO（アニメーションなし）
ewhm::Result r2 = ewhm::ExportMqo( *asset, "out\\model.mqo" );

// X（アニメーションセット付き）
ewhm::Result r3 = ewhm::ExportX( *asset, "out\\model.x", ewhm::MotionSet::Default );
```

- アニメーション出力（FBX の `withAnimation`、X のアニメーションセット）は、指定された `MotionSet` のモーションライブラリ（基本モーション＋その種類の追加分）に含まれる全モーションを、先頭 3 文字の名前ごとにまとめて出力します。
- `MotionSet` は事前に `ModelAsset::EnsureMotionSet` で読み込んでおく必要があります。未読込の場合は失敗（`Result`）を返します。
- MQO 出力はアニメーションを含みません。
- テクスチャ PNG は、GPU からの読み戻しではなく Core の CPU テクスチャデータから生成されます（描画環境を必要としません）。BC1 / BC2 は DirectXTex で RGBA8 に展開して保存します。
- 4面図 PNG は描画を使うため Export には含まれず、ホスト（参照実装では ModelTest アプリの `SaveOrthographicViews`）側の機能です。

## 制約・注意点

- **描画はホストの責務**: `EwhM_Core` / `EwhM_Scenario` / `EwhM_Export` は描画 API に依存せず、GPU リソースも作成しません。DX11 レンダラは `ModelTest` の `src/app/render/` にある参照実装（`AppRenderer`）をソースごと取り込んで利用するか、ホストで実装します。`EwhM_Effect` はホストから渡された device / context に描画しますが、device・スワップチェーン・レンダーターゲットの管理はホスト側です。
- **単一スレッド**: `ModelAsset` の読込・`EnsureMotionSet` を含め、ライブラリは単一スレッドからの呼び出しを前提とします。`EffectSystem` もメインスレッド（UI / D3D スレッド）からのみ呼び出し、同時に 1 インスタンスだけ使用します。
- **エフェクトの制約（v1）**: エフェクトはワールド原点に配置され、同時再生は 1 個のみで、モデルへの追従・複数同時再生には未対応です。音声は ON 固定（ミュート UI なし）で、XAudio2 初期化失敗時は警告ログのみで無音継続します。詳細は [docs/api/EwhM_Effect.md](api/EwhM_Effect.md) を参照してください。
- **メッセージボックスを出さない**: 失敗は `Result` と `EngineConfig::onLog` で通知します。
- **モデルアセットの共有と不変性**: 焼き込み済み頂点・テクスチャ・モーションライブラリは `ModelAsset` が保持し、複数の `ModelInstance` で共有できます。装備変更などは新しい `ModelAsset` を読み込んで `Scene::ReplaceAsset` で差し替えます。
- **モーションブレンドなし**: v1 は単一モーションの再生・ループ・シークのみです（ハード切替）。
- **ポインタの有効期間**: `MeshView` / `TextureView` のポインタは `ModelAsset` の寿命の間有効です。`GetSkinMatrices()` の参照は次に `Update` されるまでの間有効です。
- **シナリオ専用 GUI エディタはない**: JSON の手編集＋`Reload` で代替します。
- **第三者の配布**: 現行 `LICENSE` は商用利用・再配布を禁止しています。第三者へ配布する場合は見直しが必要です。

## 実装状況

2026-12-28 時点で移行フェーズ1〜5および Palladium エフェクト統合が完了しています。

- `EwhM_Core`: モデル・モーション読込、公開 API（`EngineConfig` / `ModelAsset` / `ModelInstance` / `AnimationPlayer` / `Scene`）、描画用データビュー、`ParseDno` / `FormatDno`、`ModelAsset::GetBoneParent`。
- `EwhM_Scenario`: 最小 JSON 入出力、`Scenario`、`ScenarioRunner`。
- `EwhM_Export`: `ExportFbx` / `ExportMqo` / `ExportX` とテクスチャ PNG（GPU 非依存）。
- `EwhM_Effect`: Palladium エフェクトエンジン（DX11）の取り込み、公開 API（`EffectSystem`）、XAudio2 音声再生。
- `ModelTest`: UI と `AppRenderer`（`src/app/`、`src/app/render/`、`src/app/shaders/`）。旧モデル内部アクセスとグローバル状態は除去済み。操作パネルに Effect タブ（カテゴリ / エフェクト一覧 / Schedule / Reset / 停止 / ステータス）を追加。
- `samples/ScenarioSample` と `samples/scenario.json` で複数モデルの同時表示とシナリオ再生を検証できます（ScenarioSample は `EwhM_Effect` をリンクしません）。

詳細な設計は [設計書](superpowers/specs/2026-12-18-ewhm-library-redesign-design.md) を参照してください。

## API リファレンス

モジュールごとの API 仕様は以下を参照してください。

- [EwhM_Core API リファレンス](api/EwhM_Core.md)
- [EwhM_Scenario API リファレンス](api/EwhM_Scenario.md)
- [EwhM_Export API リファレンス](api/EwhM_Export.md)
- [EwhM_Effect API リファレンス](api/EwhM_Effect.md)
- [API リファレンス一覧](api/README.md)
