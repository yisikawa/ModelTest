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
| `ModelTest` | exe | Win32 UI、DX11 レンダラ（参照実装）、4面図 PNG、Effect タブ、PC／NPC Schedule エフェクト | 上記すべて、d3d11、DirectXTex |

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
List/Effect/ScheduleEffects/  モデル別 Schedule エフェクトカタログ（pc_schedules.txt / npc_schedules.txt）
tools/EffectScheduleGen/      カタログ生成ツール（EffectScheduleGen.cpp、build_gen.bat、run_gen.bat）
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
- `ModelInstance::GetBoneWorldMatrix( boneIndex, &m )` で指定ボーンのワールド行列（ボーンのモデル空間行列 × `GetWorldMatrix()`）を取得できます。範囲外・`out == nullptr`・無効アセットは `false` を返します。ボーン名は公開されていないため番号（`0`〜`GetBoneCount()-1`）で指定します。エフェクトをボーンに追従させる際に使います。
- `ModelInstance::GetBoneModelMatrices( out, maxCount )` で現在ポーズの各ボーンのモデル空間行列（`GetWorldMatrix()` を乗算する前、最大 128 件）をまとめて書き出せます。書き出した件数を返します（`out == nullptr`・`maxCount <= 0`・無効アセットは `0`）。エフェクトの対象モデル別変換コンテキスト（`EffectSystem::SetTargetBoneMatrices`）へ渡すスロット行列に使います。
- `ModelAsset::GetBaseDatPath()` でモデル本体 DAT の `ffxiDir` 相対パス（PC はレースベースモデル DAT、NPC は本体 DAT。例: `ROM\32\58.DAT`）を取得できます。エフェクトのターゲットスケジュール DAT と対象モデル別変換コンテキスト DAT（`EffectSystem::SetTargetModelDat`）に使います。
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
- Effect タブ向けのインスタンスは 1 つの `EffectSystem` で最大 `EffectSystem::kMaxActiveEffects`（8）件のエフェクトを同時に再生できます（モデルスケジュールエフェクト用の PC／NPC スロットは別枠）。各エフェクトはハンドル（`EffectHandle`）で識別します。
- エフェクトはカテゴリに応じて PC / NPC モデルに追従します（`SetTargetTransforms`）。カテゴリ名（CP932）が `アビリティー` / `アイテム` なら PC、それ以外は NPC です（`ActiveEffectInfo::targetIsPc`）。
- ターゲットスケジュール（op `0x3C`、例: Cure の `shwh`）は常時有効で、`SetTargetScheduleDat` で設定した PC ベースモデル DAT → 共有 `ROM\0\0.DAT` の順で解決・再生されます。PC ベースモデル DAT にしか無い `shwh` 等を再生するには設定が必要です。
- 対象モデル別変換コンテキスト: 対象モデルのベース DAT の type-0x29 ボーンチャンクから変換テーブルと外部値を読み込み（`SetTargetModelDat`）、毎フレーム渡す現在ポーズのモデル空間ボーン行列（`SetTargetBoneMatrices`）をスロットとして使います。黒魔法ファイア等の魔法本体が対象モデルの胴ボーン基準の位置から発生します。未設定時は組み込み既定 `'tar '` コンテキストへフォールバックします。
- モデルスケジュールエフェクト: 事前生成カタログ（`List/Effect/ScheduleEffects/*.txt`）を `LoadScheduleEffectList` / `AppendScheduleEffectList` で読み込み、`StartScheduleEffect` / `StopScheduleEffect` で PC／NPC タブの Schedule 再生に連動してモデルベース DAT の Schedule エフェクトを再生します（PC／NPC 各 1 スロット、Effect タブとは独立）。

### 初期化・一覧・複数インスタンス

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

// 再生開始（entryIndex は GetEffect の番号。schedule 省略時は既定スケジュール）
ewhm::EffectHandle handle = 0;
r = effects.AddEffect( entryIndex, &handle );
if ( !r.ok ) {
    // r.message を表示（範囲外・上限 8 件・DAT 読込失敗・スケジュール不一致など）
}

// 再生中の一覧（生成順）
std::vector<ewhm::ActiveEffectInfo> active = effects.GetActiveEffects();
// active[i].handle / effectIndex / name / schedule / targetIsPc

// スケジュール（DAT 内の 4 文字名）の列挙・切替（インスタンスごと）
std::vector<std::string> schedules = effects.GetSchedules( handle );
r = effects.SetEffectSchedule( handle, schedules.back() );

// Reset（全インスタンスを同じ index・スケジュールで先頭から再生し直す）
r = effects.RestartAllEffects();

// 個別解除 / 全解除
effects.RemoveEffect( handle );
effects.RemoveAllEffects();
```

- 1 回再生のタイムラインは終端で停止し、自動ループ・自動除去はしません（Reset = `RestartEffect()` / `RestartAllEffects()` で先頭から再生し直します）。終端後も残ったパーティクルと、op `0x3C` / `0x3B` で生成したサブスケジュールは更新を継続します。
- 追加・スケジュール切替・再読込は先頭から再生されます。失敗時は `Result{ false, message }` を返します。追加失敗は他の再生中インスタンスに影響しません。`SetEffectSchedule` / `RestartEffect` の再読込に失敗した場合はそのインスタンスが除去されます。
- `RemoveAllEffects()` は Effect タブの再生中の全インスタンスと共有デバッグログをクリアします（ターゲットスケジュール DAT とターゲット行列は保持。PC／NPC のモデルスケジュールスロットは停止しません）。テクスチャキャッシュと内部ポインタテーブルは、Effect タブのインスタンスと PC／NPC スロットのすべてが空になった時点（`CleanupIfEmpty`）でのみクリアされるため、スロットが再生中は `RemoveAllEffects` / `RemoveEffect` 後も保持されます。

### モデル追従（ターゲット行列）

```cpp
// renderRoot: ルート追従なら GetWorldMatrix()、ボーン追従なら GetBoneWorldMatrix()
D3DXMATRIX pcTarget, npcTarget;
D3DXMatrixIdentity( &pcTarget );
D3DXMatrixIdentity( &npcTarget );
if ( pcInst ) {
    if ( boneIndex < 0 || !pcInst->GetBoneWorldMatrix( boneIndex, &pcTarget ) )
        pcTarget = pcInst->GetWorldMatrix();          // Root またはボーン範囲外
}
if ( npcInst ) {
    if ( boneIndex < 0 || !npcInst->GetBoneWorldMatrix( boneIndex, &npcTarget ) )
        npcTarget = npcInst->GetWorldMatrix();
}
effects.SetTargetTransforms( pcTarget, npcTarget );
```

- ホストは PC・NPC 両方の行列を毎フレーム `SetViewProj` / `Update` の前（`Render` まで）に渡します。各インスタンスは `targetIsPc` に応じて `pcWorld` か `npcWorld` を描画ルート行列に使います。既定は両方単位行列です。
- カテゴリ `アビリティー` / `アイテム` → PC、それ以外（カテゴリ外を含む）→ NPC です。判定は一覧のカテゴリ名で行うため、`effect_renew.txt` のカテゴリ名を変えると追従先も変わります。
- 行列は描画時に各パーティクルの行列へ乗算されます。`0x3C` で生成したターゲットスケジュールのサブスケジュールツリー（その子孫を含む）には `pcWorld`、メインエフェクトと `0x03` / `0x3B` のサブスケジュールにはインスタンスのカテゴリ行列（`targetIsPc` に応じた `pcWorld` / `npcWorld`）が適用されます。同時表示の ON/OFF で処理は変わりません（対象モデルが無い側は単位行列）。
- エフェクト DAT にボーン指定は無いため、ボーン追従はホストが `Bone` 番号から選んだ `GetBoneWorldMatrix()` の結果を渡す方式です。番号がモデルのボーン数以上なら Root（`GetWorldMatrix()`）にフォールバックします。

### 対象モデル別変換コンテキスト（胴ボーン発生位置）

```cpp
// PC / NPC モデルの読み込み時・再読込時に呼ぶ（ffxiDir 相対パス）
if ( pcAsset ) {
    effects.SetTargetModelDat( true, pcAsset->GetBaseDatPath().c_str() );
    effects.SetTargetModelDat( false, npcAsset->GetBaseDatPath().c_str() );  // NPC が無ければ不要
}

// 毎フレーム: scene.Update の後、SetTargetTransforms / Update の前に呼ぶ
D3DXMATRIX pcBones[128], npcBones[128];
const int pcBoneCount = pcInst ? pcInst->GetBoneModelMatrices( pcBones, 128 ) : 0;
const int npcBoneCount = npcInst ? npcInst->GetBoneModelMatrices( npcBones, 128 ) : 0;
effects.SetTargetBoneMatrices( true, pcBones, pcBoneCount );
effects.SetTargetBoneMatrices( false, npcBones, npcBoneCount );
```

- `SetTargetModelDat( targetIsPc, relDatPath )`: 対象モデル（`true` = PC、`false` = NPC）の変換用モデルベース DAT を設定します。DAT 内の type-0x29 ボーンチャンクの変換テーブル（128 エントリ）と外部値を読み込みます。`NULL` / 空文字列で解除、同じパスなら何もしません。失敗時は `cfg.onLog( Warning, ... )` を通知して `Result{ false, message }` を返します。
- `SetTargetBoneMatrices( targetIsPc, boneModelMatrices, boneCount )`: 対象モデルの現在ポーズのモデル空間ボーン行列をスロットへ設定します。`boneCount` は 0〜128 にクランプ、`NULL` または `boneCount <= 0` でスロットを解除します。`Update()` の前に毎フレーム呼んでください。
- フォールバック: その側のモデル DAT が未読込、またはスロットが未設定の間は組み込み既定 `'tar '` コンテキスト（旧挙動）へフォールバックします。準備済みでスロット番号が範囲外の場合は単位変換になります。
- 参照する対象側: Effect タブのインスタンスは `targetIsPc`（アビリティー／アイテム = PC、その他 = NPC）の側を使います。Effect タブの op `0x3C` ターゲットスケジュールのサブツリーは PC 側のコンテキストへ切り替わります。モデルスケジュールエフェクトの PC／NPC スロットは各スロットの側を使い、スロット内の `0x3C` サブツリーもスロット側を維持します。

### ターゲットスケジュール（PC ベース DAT）

```cpp
// PC モデルの読み込み後・再読込後に呼ぶ（ffxiDir 相対パス）
if ( pcAsset ) {
    ewhm::Result r = effects.SetTargetScheduleDat( pcAsset->GetBaseDatPath().c_str() );
    // 失敗時は警告ログ済み。r.ok == false ならステータス表示など
}
```

- タイムライン op `0x3C`（`shwh` 等）のターゲットスケジュールは常時有効です（AltanaView の "Play target's schedules" ON 相当）。解決順は **ターゲットスケジュール DAT の type-7 → 共有 `ROM\0\0.DAT` の type-7** で、どちらにも無ければ no-op です。ターゲット DAT 未設定時は共有 DAT のみ参照します。Effect タブのエフェクトでは `0x3C` の後いったんメインタイムラインを保留し、ホストが `ResolveTargetScheduleHolds( delaySeconds )` を呼んで指定した秒数の経過後に続きの命令を実行します。保留中も `0x3C` のターゲットスケジュールは更新を続けます。モデルスケジュールスロットの `0x3C` は従来どおりタイムラインを終端します。
- 見つかった場合はサブスケジュールを生成します。Effect タブのエフェクトでは親タイムラインを保留し、`ResolveTargetScheduleHolds` で指定した時間後に続く命令（本体グループ生成や 0x03 サブスケジュール、例: ファイアの炎・ケアルの `tgt0`）を実行します。保留は内部の 1/60 固定ステップで進み、`delaySeconds <= 0` なら次フレームからそのまま続行します。モデルスケジュールスロットでは従来どおり親タイムラインを終端（done）とし、以降はサブスケジュールが進行します。親 done 後も毎フレーム更新を継続します。サブ内の op `0x03` は参照元ファイル（ターゲット DAT または共有 DAT）→ 共有 DAT の順で解決されます。ターゲット DAT の type `0x20` テクスチャもキャッシュに登録されます。
- 異なるパスへ変更する場合、`SetTargetScheduleDat` は旧 DAT を参照するサブスケジュールが残らないよう**先に Effect タブの再生中の全エフェクトを解除**してから切り替えます（PC／NPC のモデルスケジュールスロットは停止しません）。同じパスなら何もしません（再生中を維持）。`NULL` / 空文字列で解除します（このときも先に Effect タブの全エフェクトを解除）。
- 読み込み失敗時は `cfg.onLog( Warning, "Failed to load target schedule DAT: ..." )` を通知し `Result{ false, message }` を返します。ターゲットスケジュールは無効（共有 DAT のみ）となり、エフェクト本体は通常再生できます。
- `Update()` の後に `TakeTargetScheduleEvents()` を呼ぶと、前回呼び出し以降に op `0x3C` で開始されたターゲットスケジュール名（4 文字、例: `"shwh"`）の一覧を取得できます（取得と同時にキューはクリア）。ModelTest はこれを使って PC モデルの同名スケジュールを非ループで 1 回再生します（最終ポーズを保持）。続けて `ResolveTargetScheduleHolds( delaySeconds )` を呼ぶと、Effect タブのインスタンスの `0x3C` による保留を解除します。ModelTest は開始に成功した PC ターゲットスケジュールのモーション尺（`pcInst->animation().GetDuration()`、例: ファイアの `shbk` は 3.016667 秒）を渡し、詠唱モーションが終わってから本体パーティクルが再生されるようにしています。ホストでも同じように `pcInst->animation().Play( name, { pcScheduleSet, false, 1.0f, true } )` で PC モーション・エフェクトを同期し、その尺を渡してください。モデルスケジュールエフェクト（下記）の `0x3C` で開始されたものも同じキューに記録されます。

### モデルスケジュールエフェクト（PC／NPC の Schedule 再生）

PC／NPC タブの Schedule 再生で、モーションと一緒にモデルのベース DAT の type-7 Schedule のエフェクトを再生するための機能です。モデル × Schedule ごとの事前生成カタログを読み込み、PC 用／NPC 用の 2 スロットで再生します。Effect タブの一覧（`effect_renew.txt`）・インスタンスとは独立しています。

```cpp
// 初期化・LoadEffectList の後: モデルスケジュール用カタログを読み込む（pc → npc の順に追記）
effects.AppendScheduleEffectList( "List\\Effect\\ScheduleEffects\\pc_schedules.txt" );
effects.AppendScheduleEffectList( "List\\Effect\\ScheduleEffects\\npc_schedules.txt" );

// PC の Schedule を再生するとき（モーション再生と合わせて呼ぶ）
ewhm::Result r = effects.StartScheduleEffect( pcAsset->GetBaseDatPath().c_str(), "shwh", true );
// NPC は targetIsPc = false（NPC スロット）
r = effects.StartScheduleEffect( npcAsset->GetBaseDatPath().c_str(), "shwh", false );

// Stop・別 Schedule への切替・モデル再読込のとき
effects.StopScheduleEffect( true );    // PC スロットを停止（NPC は false）
```

- カタログは `LoadScheduleEffectList`（置き換え）／`AppendScheduleEffectList`（追記）で読み込みます。`GetScheduleEffectCount` / `GetScheduleEffect` で内容を列挙でき、`FindScheduleEffect( baseDatRelPath, schedule4 )` でエントリ番号を引けます（`baseDatRelPath` は `/` を `\` と同一視した大文字小文字無視、`schedule4` は 4 文字完全一致。無ければ `-1`）。
- `StartScheduleEffect( baseDatRelPath, schedule4, targetIsPc )` は、検証を通過した場合に同じスロットで再生中のエフェクトを停止して置き換えます。別スロット・Effect タブのインスタンスには影響しません。開始前に `effectPlayable` を検査し、次の場合はスロットを変更せず `Result{ false, message }` を返します（カタログ非掲載・エフェクトなしへ切り替えるときに旧エフェクトを残さないため、呼び出し側で先に `StopScheduleEffect` を呼んでください。ModelTest は切替時に Stop してから Start します）。
  - `"EffectSystem is not initialized"`: 未初期化。
  - `"Schedule effect not found: <baseDat> <schedule>"`: カタログに該当なし（Schedule コンボの表示名と 4 文字名が一致しない場合も含む）。
  - `"Schedule effect has no visible effect: <schedule>"`: エフェクトなし（`effectPlayable == false`）。
  - 通過後に対象スロットを停止して、カタログの `sourceDat`（空なら `baseDat`）の DAT を直接読み込みます。PC `(Battle)` 専用 Schedule は `sourceDat = ROM\10\0.DAT` で音声チャンク等を解決します。読み込み・構築に失敗した場合は対象スロットを停止したまま `"Failed to load schedule effect: <DAT> <schedule>"` を返します。
- `StopScheduleEffect( targetIsPc )` は指定スロットのエフェクトを破棄します（音声も停止）。未初期化・再生なしでも安全です。`Shutdown` でも両スロットは停止します。
- Effect タブとの独立性: スロットは `GetActiveEffects` に現れず、同時再生数（`kMaxActiveEffects` = 8 件）にも数えません。`RemoveEffect` / `RemoveAllEffects` / `RestartAllEffects` / `SetEffectSchedule`・カテゴリ切替・`SetTargetScheduleDat`（PC ベース DAT の差し替え）では停止しないため、Effect タブの再生と PC／NPC の Schedule 再生を同時に行えます。
- 追従行列: PC スロットは `SetTargetTransforms` の `pcWorld`、NPC スロットは `npcWorld` に描画されます。スロット内の `0x3C` サブスケジュールも同じスロットの行列を使います。API にカテゴリ判定・ボーン指定はないので、ホストが `pcInst` の Transform（または Bone）行列を渡してください。ModelTest は PC／NPC それぞれのモデルのルート Transform（`ModelInstance::GetWorldMatrix()`）を `SetTargetTransforms` に渡します（Effect タブの Bone コンボは廃止。胴ボーン発生位置は対象モデル別変換コンテキスト `SetTargetModelDat` / `SetTargetBoneMatrices` で処理します）。
- op `0x3C` の解決: スロット再生では、まず自モデルのベース DAT の type-7 → 共有 `ROM\0\0.DAT` の type-7 の順で解決し、どちらにも無い場合のみ `SetTargetScheduleDat` で設定されたターゲットスケジュール DAT（未設定なら共有のみ）を参照し、それでも無ければ no-op です。子サブスケジュールにも同じ解決モードが継承されます。
- op `0x57` の解決: スロット再生（`targetScheduleOwnFile = true`）では、`0x03` と同様にタイムラインを継続したままサブスケジュールを生成します。探索順は自モデルのベース DAT（`sourceDat` を含む読み込み DAT）の type-7 → PC スロットの場合は `SetScheduleContextDats` で設定したコンテキスト DAT（PC のロード済みパーツ／武器 DAT）の type-7 → 共有 `ROM\0\0.DAT` の type-7 です（例: NPC `ati0` の `0x57 skaz` → モデル DAT 内の type-7 `skaz` → `0x0A skaz` → type-`0x3D` チャンクの soundNo で発音。PC `gur1` の `0x57 sdam` はロード済み胴 DAT 等から解決）。Effect タブの `0x57` は従来どおり `worldContext` のみ参照します。
- `SetScheduleContextDats( relDatPaths, count )`: PC モデルスケジュールの `0x57` 用コンテキスト DAT を差し替えます。既存の PC スロットを停止してから読み込み直します。`count <= 0` または NULL でクリア。読み込めた DAT が 0 件の場合は失敗を返します。ModelTest は `PcLoadout` のパーツ／武器 DNO から構築した相対 DAT パスを起動時と PC 再読込時に設定します。
- `Update` / `Render` は Effect タブのインスタンスと一緒にスロットも処理するため、ホスト側で追加の呼び出しは不要です。

### スケジュールエフェクトカタログの生成

カタログは `tools/EffectScheduleGen/EffectScheduleGen.cpp` で生成します（9 列 TSV・UTF-8・LF。旧 8 列形式も読み込み可能）。生成物は `List/Effect/ScheduleEffects/pc_schedules.txt` と `npc_schedules.txt` で、リポジトリにコミットされています。**手編集せず、必ず生成ツールで再生成してください。**

- **対象モデル**: PC はヒューム♂・ヒューム♀・エルヴァーン♂・エルヴァーン♀・タルタル♂・タルタル♀・ミスラ・ガルカの 8 種族（`ListRace` の「なし」（`1-0-0`）は対象外。タルタル♂♀は共通のベース DAT `ROM\46\93.DAT` に集約）。NPC は `List/NPC_ROM1.lst`〜`List/NPC_ROM9.lst` の全モデル（ベース DAT で重複排除）。
- **対象 Schedule**: 各モデルの画面の Schedule コンボに表示されるもの。PC は (Basic)（`ModelAsset::GetScheduleNames(MotionSet::Default)`）と (Battle)（`MotionSet::Battle`）を対象とし、(Basic) に無い (Battle) 専用 Schedule（例: `ati0` / `atf0`）は共通 `ROM\10\0.DAT` の type-7 チャンクを解析して `sourceDat = ROM\10\0.DAT` として記録します。PC の (Emote) / (WS) で追加表示される Schedule はカタログ対象外（再生してもモーションのみ）。NPC は `MotionSet::Default` のみです。エフェクト内容が空の Schedule は `effectPlayable = 0` として記録されます。
- **前提**: `EwhM_Core` を Release x64 でビルドし、`bin\x64\Release\EwhM_Core.lib` と `EwhM_Core.dll` が存在していること（ツールは `ModelAsset::LoadPC` / `LoadNPC` / `GetBaseDatPath` / `GetScheduleNames` を使います）。`build_gen.bat` は Visual Studio 2022 の `vcvars64.bat` を呼び出します（既定のパスは Community 版向け。Professional / Enterprise など別エディションでは `build_gen.bat` の `VCVARS_DIR` をインストール先に合わせて書き換えてください）。FFXI のインストール先が必要です（FFXI データが無い環境では再生成せず同梱の生成物を使用）。
- **手順**:
  1. `tools\EffectScheduleGen\build_gen.bat` を実行し、`tools\EffectScheduleGen\bin\EffectScheduleGen.exe` をビルドします（`EwhM_Core.dll` が exe と同じフォルダへコピーされます。`tools/EffectScheduleGen/bin/` は `.gitignore` 対象です）。
  2. `tools\EffectScheduleGen\run_gen.bat [ffxiDir] [repoRoot]` を実行し、カタログを再生成します。引数省略時は ffxiDir = `C:\Program Files (x86)\PlayOnline\SquareEnix\FINAL FANTASY XI`、repoRoot = リポジトリルートです。
  3. `tools\EffectScheduleGen\bin\EffectScheduleGen.exe --verify List\Effect\ScheduleEffects\pc_schedules.txt`（`npc_schedules.txt` も同様）で、各非コメント行が 1 エントリとして解釈できることを確認します。
- ModelTest は起動時にカレントディレクトリ基準で `List\Effect\ScheduleEffects\pc_schedules.txt` と `npc_schedules.txt` を `AppendScheduleEffectList` で読み込みます。存在しない・読み込めない・0 件の場合は無視され、モデル Schedule の再生はモーションのみになります。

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

// 毎フレーム: ターゲット行列設定 → SetViewProj → Update → (Render はコールバック経由)
void Frame( app::AppRenderer& renderer, ewhm::Scene& scene, ewhm::EffectSystem& effects,
           ewhm::ModelInstance* pcInst, ewhm::ModelInstance* npcInst, int boneIndex,
           double dt, const float clearColor[4] )
{
    scene.Update( dt );

    // PC / NPC の追従先行列（boneIndex < 0 は Root = インスタンス Transform）
    D3DXMATRIX pcTarget, npcTarget;
    D3DXMatrixIdentity( &pcTarget );
    D3DXMatrixIdentity( &npcTarget );
    if ( pcInst && ( boneIndex < 0 || !pcInst->GetBoneWorldMatrix( boneIndex, &pcTarget ) ) )
        pcTarget = pcInst->GetWorldMatrix();
    if ( npcInst && ( boneIndex < 0 || !npcInst->GetBoneWorldMatrix( boneIndex, &npcTarget ) ) )
        npcTarget = npcInst->GetWorldMatrix();
    effects.SetTargetTransforms( pcTarget, npcTarget );

    // 対象モデルの現在ポーズのモデル空間ボーン行列（対象モデル別変換コンテキストのスロット）
    D3DXMATRIX pcBones[128], npcBones[128];
    const int pcBoneCount = pcInst ? pcInst->GetBoneModelMatrices( pcBones, 128 ) : 0;
    const int npcBoneCount = npcInst ? npcInst->GetBoneModelMatrices( npcBones, 128 ) : 0;
    effects.SetTargetBoneMatrices( true, pcBones, pcBoneCount );
    effects.SetTargetBoneMatrices( false, npcBones, npcBoneCount );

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
- 同時に複数再生している場合、各エフェクトの音声は XAudio2 の複数ボイスで同時に再生されます。
- XAudio2 の初期化に失敗した場合は `cfg.onLog( Warning, "XAudio2 initialization failed; continuing without sound" )` を通知するだけで、成功として無音のまま継続します。音声ファイルが見つからない場合も無音です。
- `RemoveEffect` / `RemoveAllEffects` / `RestartEffect` / `RestartAllEffects` / `SetEffectSchedule` / ターゲット DAT のパス変更・解除では旧エフェクトが破棄されるため、その音声も停止します。

### 制約

- **単一インスタンス**: エンジンがプロセス全体のグローバル状態を使うため、同時に `Initialize` できる `EffectSystem` はプロセス内で 1 個のみです（`Shutdown` 後の再 `Initialize` は可能）。
- **メインスレッドのみ**: UI / D3D スレッドから単一スレッドで呼び出します（スレッドセーフではありません）。
- **device / context の所有権**: device / context はホストが所有し、`Initialize` から `Shutdown` まで有効である必要があります。
- **同時再生数・配置**: Effect タブのインスタンスの同時再生は最大 `kMaxActiveEffects`（8）件です（PC／NPC のモデルスケジュールスロットは別枠）。既定の描画ルート行列は単位行列（ワールド原点）で、`SetTargetTransforms` で渡した PC / NPC の行列（Transform またはボーン行列）へカテゴリ別に追従します（スロットは PC スロット = PC 行列、NPC スロット = NPC 行列）。
- **ターゲットスケジュール**: 常時有効です。PC ベースモデル DAT にしか無いスケジュール（`shwh` 等）は `SetTargetScheduleDat` で PC ベース DAT を設定しないと再生されません（共有 DAT のみ参照）。
- **対象モデル別変換コンテキスト**: モデルベース DAT の type-0x29 ボーンチャンクが無い・読み込めない場合や、`SetTargetBoneMatrices` 未設定の間は組み込み既定 `'tar '` コンテキストへフォールバックします（旧挙動）。ホストはモデル再読込時に `SetTargetModelDat` を更新し、毎フレーム `SetTargetBoneMatrices` を呼ぶ必要があります。
- **モデルスケジュールエフェクト**: PC／NPC 各 1 スロットで、Effect タブの同時再生数（8 件）とは別枠です。事前生成カタログが必要で、カタログに無い・`effectPlayable = false` の Schedule はエフェクトなし（モーションのみ）になります。スロットの `0x3C` はまず自モデルのベース DAT → 共有 `ROM\0\0.DAT` の順で解決し、どちらにも無い場合のみ `SetTargetScheduleDat` で設定されたターゲットスケジュール DAT（未設定なら共有のみ）を参照し、それでも無ければ no-op です。スロットの `0x57` は自モデルのベース DAT（`sourceDat` 含む）の type-7 → PC スロットの場合は `SetScheduleContextDats` のコンテキスト DAT → 共有 `ROM\0\0.DAT` の順で解決します。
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
- **エフェクトの制約**: 同時再生は最大 8 件（`EffectSystem::kMaxActiveEffects`）です。エフェクトはカテゴリに応じて PC（`アビリティー` / `アイテム`）または NPC（その他）の描画ルート行列に追従し、ボーン追従はホストが `ModelInstance::GetBoneWorldMatrix` の結果を `SetTargetTransforms` に渡して行います。op `0x3C` のターゲットスケジュールは常時有効で、PC ベースモデル DAT（`ModelAsset::GetBaseDatPath`）を `SetTargetScheduleDat` に設定します。対象モデル別変換コンテキストは、同じく `ModelAsset::GetBaseDatPath` の type-0x29 チャンクを `SetTargetModelDat` に、毎フレームの `ModelInstance::GetBoneModelMatrices` を `SetTargetBoneMatrices` に渡して使います（未設定時は既定 `'tar '` へフォールバック）。音声は ON 固定（ミュート UI なし）で、XAudio2 初期化失敗時は警告ログのみで無音継続します。詳細は [docs/api/EwhM_Effect.md](api/EwhM_Effect.md) を参照してください。
- **メッセージボックスを出さない**: 失敗は `Result` と `EngineConfig::onLog` で通知します。
- **モデルアセットの共有と不変性**: 焼き込み済み頂点・テクスチャ・モーションライブラリは `ModelAsset` が保持し、複数の `ModelInstance` で共有できます。装備変更などは新しい `ModelAsset` を読み込んで `Scene::ReplaceAsset` で差し替えます。
- **モーションブレンドなし**: v1 は単一モーションの再生・ループ・シークのみです（ハード切替）。
- **ポインタの有効期間**: `MeshView` / `TextureView` のポインタは `ModelAsset` の寿命の間有効です。`GetSkinMatrices()` の参照は次に `Update` されるまでの間有効です。
- **シナリオ専用 GUI エディタはない**: JSON の手編集＋`Reload` で代替します。
- **第三者の配布**: 現行 `LICENSE` は商用利用・再配布を禁止しています。第三者へ配布する場合は見直しが必要です。

## 実装状況

2026-12-28 時点で移行フェーズ1〜5、Palladium エフェクト統合（第2段階: 複数同時再生・モデル追従・ターゲットスケジュール）、モデル別・Schedule 別エフェクト事前生成（第3段階）が完了しています。

- `EwhM_Core`: モデル・モーション読込、公開 API（`EngineConfig` / `ModelAsset` / `ModelInstance` / `AnimationPlayer` / `Scene`）、描画用データビュー、`ParseDno` / `FormatDno`、`ModelAsset::GetBoneParent` / `GetBaseDatPath`、`ModelInstance::GetBoneWorldMatrix` / `GetBoneModelMatrices`。
- `EwhM_Scenario`: 最小 JSON 入出力、`Scenario`、`ScenarioRunner`。
- `EwhM_Export`: `ExportFbx` / `ExportMqo` / `ExportX` とテクスチャ PNG（GPU 非依存）。
- `EwhM_Effect`: Palladium エフェクトエンジン（DX11）の取り込み、ハンドルベースの複数インスタンス公開 API（`EffectSystem`、最大 8 件）、カテゴリ別モデル追従（`SetTargetTransforms`）、対象モデル別変換コンテキスト（`SetTargetModelDat` / `SetTargetBoneMatrices`、type-0x29 ボーンチャンク＋モデル空間ボーン行列、未設定時は既定 `'tar '` へフォールバック）、ターゲットスケジュール（`SetTargetScheduleDat`、op `0x3C` 常時有効）、XAudio2 音声再生（複数同時再生）、モデルスケジュールエフェクト（`LoadScheduleEffectList` / `AppendScheduleEffectList` / `GetScheduleEffectCount` / `GetScheduleEffect` / `FindScheduleEffect` / `StartScheduleEffect` / `StopScheduleEffect`、`ScheduleEffectEntryInfo`、PC／NPC スロット、`targetScheduleOwnFile` による own-file `0x3C` 解決）。
- `ModelTest`: UI と `AppRenderer`（`src/app/`、`src/app/render/`、`src/app/shaders/`）。旧モデル内部アクセスとグローバル状態は除去済み。操作パネルに Effect タブ（カテゴリ / エフェクト一覧の複数選択 / Bone / Schedule / Reset / 停止 / ステータス）を追加。PC／NPC タブの Schedule 再生でカタログに基づくスケジュールエフェクトをモーションと同時再生。
- `samples/ScenarioSample` と `samples/scenario.json` で複数モデルの同時表示とシナリオ再生を検証できます（ScenarioSample は `EwhM_Effect` をリンクしません）。

詳細な設計は [設計書](superpowers/specs/2026-12-18-ewhm-library-redesign-design.md) を参照してください。

## API リファレンス

モジュールごとの API 仕様は以下を参照してください。

- [EwhM_Core API リファレンス](api/EwhM_Core.md)
- [EwhM_Scenario API リファレンス](api/EwhM_Scenario.md)
- [EwhM_Export API リファレンス](api/EwhM_Export.md)
- [EwhM_Effect API リファレンス](api/EwhM_Effect.md)
- [API リファレンス一覧](api/README.md)
