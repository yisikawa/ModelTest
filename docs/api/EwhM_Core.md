# EwhM_Core API リファレンス

`EwhM_Core.dll` の公開 API 仕様です。モデルデータの読み込み、アニメーション再生、シーン管理、描画用データの提供を行います。

- **DLL / import lib**: `EwhM_Core.dll` / `bin\<Platform>\<Configuration>\EwhM_Core.lib`
- **公開ヘッダ**: `include/ewhm/ewhm.h`、`include/ewhm/Export.h`、`include/ewhm/DxMath.h`
- **依存**: Windows SDK、DirectXMath のみ(GPU・UI・FBX 非依存)
- **エクスポートマクロ**: `EWHM_CORE_API`(公開シンボル)、`EWHM_CORE_INTERNAL_API`(内部用・ホストからは使用しない)。なお `Export.h` には他モジュール用の `EWHM_EXPORT_API` / `EWHM_SCENARIO_API` / `EWHM_EFFECT_API`（`EwhM_Effect.dll` の公開シンボル）も定義されている。

使用手順の全体像は [docs/ewhm-library-usage.md](../ewhm-library-usage.md) を参照してください。

---

## 利用条件

- ホストは同一の MSVC v143・C++17・`/MD`(Debug は `/MDd`)・同じ構成(Debug/Release、Win32/x64)でビルドする。DLL は exe と同じフォルダに置く。
- 単一スレッドから呼び出すこと。
- ライブラリは `MessageBox` 等の UI を出さない。エラーは `Result` と `EngineConfig::onLog` で通知される。
- `src/core/` の内部ヘッダ(`Model.h` / `InternalAccess.h`)は include しないこと。
- 座標系は右手系。ワールド基準はデータ基準（手前 +X、上 −Y）。`DxMath.h` の `D3DXVECTOR3` / `D3DXMATRIX` 等(D3DX 互換)を公開型に使用する。

---

## 共通型

### `enum class LogLevel { Info, Warning, Error }`

ログの種別。

### `using LogCallback = std::function<void( LogLevel, const char* )>`

ログ通知コールバック。`message` ポインタはコールバック実行中のみ有効。

### `struct EngineConfig`

読み込み・動作設定。`ModelAsset::LoadPC` / `LoadNPC` や `ScenarioRunner` の構築時に値コピーされる。

| フィールド | 型 | 内容 |
|---|---|---|
| `ffxiDir` | `std::string` | FFXI インストール先(`ROM\` 等の親)。必須。末尾 `\` 付きを前提(無い場合は利用側で付ける)。 |
| `listDir` | `std::string` | `List` フォルダ。オリジナルパーツ(Dno 上位ワード 254 以上)の `.lst` 解決に使用。 |
| `meshRedirectPath` | `std::string` | メッシュ DAT パスの `ROM` 以前を差し替える置換先。空なら置換しない。 |
| `texRedirectPath` | `std::string` | テクスチャ DAT パスの同上。空なら置換しない。 |
| `onLog` | `LogCallback` | ログ通知。未設定(`nullptr`)でも動作する。 |

### `struct Result`

処理結果。

| フィールド | 型 | 内容 |
|---|---|---|
| `ok` | `bool` | 成功なら `true`(既定値)。 |
| `message` | `std::string` | 失敗時のメッセージ。成功時は空。 |

### `using Dno = uint32_t` と `ParseDno` / `FormatDno`

DAT 番号。値は `ROM種別 * 0x10000 + ディレクトリ * 0x80 + ファイル番号`。

```cpp
bool        ParseDno( std::string_view text, Dno* out );
std::string FormatDno( Dno dno );
```

- `ParseDno`: `"ROM-dir-file"` または `"dir-file"` 形式を解釈する(`dir-file` のとき ROM 種別は 1)。`dir` / `file` / `type` が負、または書式不正なら `false` を返し `*out` を変更しない。`out == nullptr` も `false`。ファイル番号は `file % 0x80` が格納される。
- `FormatDno`: `"ROM-dir-file"` 形式の文字列を返す。

### `struct Transform`

| フィールド | 型 | 既定値 | 内容 |
|---|---|---|---|
| `pos` | `D3DXVECTOR3` | `(0,0,0)` | 位置 |
| `rotY` | `float` | `0` | Y 軸回転(度) |
| `scale` | `float` | `1` | 一様スケール |

### `struct PcLoadout`

PC の装備・外見定義。`Dno` の `0` は未装備。

| フィールド | 型 | 内容 |
|---|---|---|
| `type` | `int` | 種族番号 0-7(ヒュム♂, ヒュム♀, エル♂, エル♀, タル♂, タル♀, ミスラ, ガルカ)。 |
| `race`, `face`, `head`, `body`, `hands`, `legs`, `feet` | `Dno` | 各パーツ。 |
| `weaponR`, `weaponL`, `weaponRanged` | `Dno` | 武器。 |

### `struct NpcDef`

| フィールド | 型 | 内容 |
|---|---|---|
| `body` | `Dno` | NPC の body DAT。 |

### `enum class MotionSet { Default, Battle, Emote, WeaponSkill }`

モーション種類。`Default` は読み込み時に自動で読み込まれる。PC は全種類、NPC は `Default` のみ対応。

### `struct PlayOptions`

| フィールド | 型 | 既定値 | 内容 |
|---|---|---|---|
| `set` | `MotionSet` | `Default` | 再生するモーション種類。 |
| `loop` | `bool` | `false` | ループ再生するか。 |
| `speed` | `float` | `1.0f` | 再生速度。`1.0` が現行アプリの再生速度。 |

---

## 描画用ビュー

`ModelAsset` が保持する読み取り専用データへのビュー。ポインタは `ModelAsset` の寿命の間有効。

### `struct SkinVertex`

既存 `CUSTOMVERTEX` と同一レイアウトの **40 バイト**。

| フィールド | 型 | 内容 |
|---|---|---|
| `pos` | `D3DXVECTOR3` | バインドポーズ焼き込み済みのモデル空間座標 |
| `weight` | `float` | このボーンの重み |
| `boneIndex` | `uint32_t` | メッシュ内ボーン番号(`MeshView::boneTable` でモデルボーン番号に変換) |
| `normal` | `D3DXVECTOR3` | 法線 |
| `u`, `v` | `float` | UV |

### `enum class Topology { TriangleList, TriangleStrip }`

### `struct SubsetView`

| フィールド | 型 | 内容 |
|---|---|---|
| `topology` | `Topology` | プリミティブ種別 |
| `indexStart` | `uint32_t` | `MeshView::indices` 内の開始位置 |
| `indexCount` | `uint32_t` | インデックス数 |
| `texture` | `int` | `ModelAsset::GetTexture` のインデックス。`-1` はテクスチャなし |

### `struct MeshView`

| フィールド | 型 | 内容 |
|---|---|---|
| `vertices1` | `const SkinVertex*` | ボーン 1 側の頂点配列 |
| `vertices2` | `const SkinVertex*` | ボーン 2 側の頂点配列(頂点 i は `vertices1[i]` と `vertices2[i]` の組) |
| `vertexCount` | `uint32_t` | 頂点数 |
| `indices` | `const uint16_t*` | インデックス配列 |
| `indexCount` | `uint32_t` | インデックス数 |
| `boneTable` | `const uint16_t*` | メッシュ内ボーン番号 → モデルボーン番号 |
| `boneTableCount` | `uint32_t` | `boneTable` の要素数 |
| `mirrored` | `bool` | ミラーメッシュ(カリング方向を反転して描く) |
| `subsets` | `std::vector<SubsetView>` | 描画サブセット(PC では表示レベルでフィルタ済み) |

### `enum class TextureFormat { BC1, BC2, BGRA8 }`

`BC1` = DXT1、`BC2` = DXT3、`BGRA8` = パレット展開済み。

### `struct TextureView`

| フィールド | 型 | 内容 |
|---|---|---|
| `name` | `const char*` | テクスチャ名 |
| `width`, `height` | `int` | 幅・高さ |
| `format` | `TextureFormat` | 画素形式 |
| `pixels` | `const uint8_t*` | 画素データ |
| `size` | `size_t` | `pixels` のバイト数 |

---

## `class ModelAsset`

読み込み済みモデルデータ(ボーン・メッシュ・テクスチャ・モーション)を保持する不変オブジェクト。`std::shared_ptr` で管理し、複数の `ModelInstance` で共有できる。コピー不可。

### 生成

```cpp
static std::shared_ptr<ModelAsset> LoadPC ( const EngineConfig& cfg, const PcLoadout& loadout, Result* result );
static std::shared_ptr<ModelAsset> LoadNPC( const EngineConfig& cfg, const NpcDef& npcDef, Result* result );
```

- `LoadPC`: `loadout.type` が 0-7 以外なら失敗。PC パーツの読込、`MirrorY`・接地補正、メッシュのバインドポーズ焼き込みを行う。`MotionSet::Default` の読込に失敗した場合は警告ログのみで、アセットは返す。
- `LoadNPC`: NPC モデルを読み込む。`Default` モーション読込失敗は警告のみ。
- 失敗時は `nullptr` を返し、`result` があれば `ok = false`・`message` を設定し、`cfg.onLog` に `LogLevel::Error` で通知する。
- 成功時は `result` があれば `ok = true`・`message` をクリアして `shared_ptr` を返す。

### モーション

```cpp
Result EnsureMotionSet( MotionSet set );
```

指定種類のモーションを読み込む(読み込み済みなら何もしない)。失敗時は `ok = false` とメッセージを返す。

- `"ModelAsset is empty"`: アセットが無効
- `"NPC models only support the Default motion set"`: NPC に `Default` 以外を指定
- `"Failed to load motion set"`: 読み込み失敗

```cpp
std::vector<std::string> GetMotionNames( MotionSet set = MotionSet::Default ) const;
```

指定種類のモーション名一覧(モーションフレーム名の先頭 3 文字、重複なし)。未読込の種類は空を返し、自動では読み込まない。

### ボーン

```cpp
int GetBoneCount() const;
int GetBoneParent( int boneIndex ) const;
```

`GetBoneParent` はボーン番号の親ボーン番号を返す。範囲外・無効なアセットでは `-1`。

### モデル本体 DAT

```cpp
std::string GetBaseDatPath() const;
```

モデル本体 DAT の `EngineConfig::ffxiDir` 相対パスを返します（先頭の区切り文字なし。例: `ROM\32\58.DAT`）。

- PC（`LoadPC`）: `PcLoadout::race` から解決したレースベースモデル DAT の相対パス。
- NPC（`LoadNPC`）: `NpcDef::body` の本体 DAT の相対パス。
- パスを取得できなかった場合・無効なアセットでは空文字列を返します。
- 返すパスは `EwhM_Effect` の `EffectSystem::SetTargetScheduleDat` にそのまま渡せます（op `0x3C` のターゲットスケジュール解決元）。

### メッシュ・テクスチャ

```cpp
int         GetMeshCount() const;
MeshView    GetMesh( int index ) const;
int         GetTextureCount() const;
TextureView GetTexture( int index ) const;
```

- `GetMesh`: 範囲外は既定初期化された `MeshView`(ポインタは `nullptr`、`subsets` は空)を返す。PC ではストリームの表示レベル(`DispLevel`)による非表示サブセットを除外する。`TriangleStrip` の `indexCount` は `面数 + 2`、`TriangleList` は `面数 * 3`。
- `GetTexture`: 範囲外は `name = nullptr`・サイズ 0 の `TextureView` を返す。有効なテクスチャデータを持つマテリアルのみ列挙される。

---

## `class AnimationPlayer`

`ModelInstance::animation()` で取得する。単一モーションの再生・ループ・シークを提供する(モーションブレンドなし)。

### 再生制御

```cpp
bool Play( std::string_view motionName, const PlayOptions& opt = {} );
void Stop();
void Seek( double seconds );
void Advance( double dt );
void SetSpeed( float speed );
double GetTime() const;
double GetDuration() const;
bool IsPlaying() const;
```

- `Play`: 対象 `MotionSet` を自動で読み込む(`EnsureMotionSet`)。`motionName` の先頭 3 文字で照合し、モーションが無い・読込失敗時は `false` を返し、再生状態・ポーズを変更しない。成功時は時刻 0 から再生を開始し、ポーズを即時評価する。
- `Stop`: 再生を停止し、現在ポーズと時刻を保持する。
- `Seek(seconds)`: 指定時刻のポーズを即時評価する。`loop` 時はデュレーションで正の剰余、非 `loop` 時は `[0, duration]` にクランプ。再生中フラグは変更しない。
- `Advance(dt)`: 再生中のみ時刻を `dt * 3000 * speed` 内部単位で進め、正規化してポーズを再評価する。通常は `Scene::Update(dt)` から呼ばれる。
- `SetSpeed(speed)`: 再生速度を変更する(`Advance` の進行量に掛かる)。
- `GetTime`: 現在時刻(秒)。`GetDuration`: 現在モーションの長さ(秒)。`IsPlaying`: 再生中か。
- 時間単位は秒。内部キー時刻は `秒 × 3000 × speed` で換算される。

---

## `class ModelInstance`

`Scene` が所有するインスタンス。`Scene::AddInstance` で生成する。

### メンバ・メソッド

```cpp
Transform transform;                       // 直接変更可能
AnimationPlayer& animation();
const std::shared_ptr<ModelAsset>& GetAsset() const;
void SetVisible( bool visible );
bool IsVisible() const;
const std::vector<D3DXMATRIX>& GetSkinMatrices() const;
D3DXMATRIX GetWorldMatrix() const;
bool GetBoneBounds( D3DXVECTOR3* outMin, D3DXVECTOR3* outMax ) const;
bool GetBoneWorldMatrix( int boneIndex, D3DXMATRIX* out ) const;
int GetBoneModelMatrices( D3DXMATRIX* out, int maxCount ) const;
```

- `transform`: 位置・`rotY`(度)・スケール。変更すると即座に `GetWorldMatrix` / `GetBoneBounds` に反映される(スキン行列には含まれない)。
- `animation()`: このインスタンスの `AnimationPlayer`。
- `GetAsset()`: 関連付けられたアセット。
- `SetVisible` / `IsVisible`: 表示状態。描画側が参照する。非表示でも `Scene::Update` のアニメーション進行は行われる。
- `GetSkinMatrices()`: モデルのボーン番号順のスキン行列(`m_mInvTrans × m_mWorld`、要素数は `GetBoneCount()`、最大 128)。アセット固有のルート変換(`MirrorY`・接地補正)は含むが、インスタンスの `transform` は含まない。描画時は `GetWorldMatrix()` を別に `matWorld` として掛ける。参照は次にポーズが更新(`Update` / `Play` / `Seek` / `ReplaceAsset` 等)されるまで有効。
- `GetWorldMatrix()`: `transform` から `Scaling * RotationY * Translation` を算出して返す。
- `GetBoneBounds(outMin, outMax)`: 現在ポーズのボーン位置(ルートからの並進成分)を `GetWorldMatrix()` で変換したワールド空間 AABB を返す。`transform` 込み・余白なし。アセットが無い・ボーンが無い場合は `false`。`outMin` / `outMax` は省略可。
- `GetBoneWorldMatrix(boneIndex, out)`: 現在ポーズの指定ボーンのモデル空間行列に `GetWorldMatrix()` を乗じたワールド行列を `*out` に書き出し、`true` を返す。
  - 対象は `0 <= boneIndex < GetBoneCount()` のボーン番号。ボーン名は公開されないため番号で指定する（例: `ModelInstance::GetBoneWorldMatrix` の結果を `EwhM_Effect` の `EffectSystem::SetTargetTransforms` に渡すと Bone 追従になる）。
  - `boneIndex` が範囲外、`out` が `nullptr`、アセットが無い・ボーンが無い場合は `false` を返し、`*out` を変更しない。
  - ポーズは現在の状態（バインドポーズまたは `Scene::Update` / `Play` / `Seek` で評価されたポーズ）を反映する。参照ではなく値を返すため、次にポーズが更新されても書き出した行列は変化しない。
- `GetBoneModelMatrices(out, maxCount)`: 現在ポーズの各ボーンのモデル空間行列（`GetWorldMatrix()` を乗算する前、アセット固有のルート変換込み）をボーン番号順に `out[0..n-1]` へ書き出し、書き出した数 `n` を返す。
  - `n = min(GetBoneCount(), maxCount, 128)`。インスタンスの `transform`（`GetWorldMatrix()`）は含まない。
  - `EwhM_Effect` の対象モデル別変換コンテキスト（`EffectSystem::SetTargetBoneMatrices`）へ渡す、胴ボーン等を基準とするグループ変換のスロット用。毎フレーム `SetTargetBoneMatrices` の前に呼ぶ。
  - `out == nullptr`、`maxCount <= 0`、アセットが無い・ボーンが無い場合は `0` を返し何も書き出さない。

---

## `class Scene`

`ModelInstance` を所有・管理する。

### メソッド

```cpp
Scene();
~Scene();
ModelInstance& AddInstance( std::shared_ptr<ModelAsset> asset, const Transform& transform );
void RemoveInstance( ModelInstance& instance );
void ReplaceAsset( ModelInstance& instance, std::shared_ptr<ModelAsset> newAsset );
void Update( double dt );
const std::vector<ModelInstance*>& GetInstances() const;
```

- `AddInstance`: インスタンスを生成してシーンに追加し、参照を返す。初期状態はバインドポーズ(`Update` 前でも `GetSkinMatrices` / `GetBoneBounds` はその状態を返す)。`asset` が `nullptr` でもインスタンスは生成できる。返す参照は `RemoveInstance` または `Scene` の破棄まで有効。
- `RemoveInstance`: 指定インスタンスを破棄してシーンから除去する。シーンに属さないインスタンスを渡した場合は何もしない。破棄後は参照・ポインタが無効になる。
- `ReplaceAsset`: インスタンスのアセットを差し替える。`transform`・表示状態は維持し、再生中のモーション名・種類・時刻・ループ・速度・再生中フラグを新アセットへ引き継ぐ。新アセットで同じモーションが再生できない(存在しない・モーションセット読込失敗)場合は再生を停止してバインドポーズに戻す(名前等はクリア)。`newAsset` が `nullptr` の場合も停止・バインドポーズになる。
- `Update(dt)`: 全インスタンスの `AnimationPlayer::Advance(dt)` を呼び、アニメーションを進める。`dt` は秒。
- `GetInstances()`: 追加順の全 `ModelInstance*` を返す。参照は次の `AddInstance` / `RemoveInstance` まで有効。

`ScenarioRunner` と併用する場合はホストが `Scene::Update` を直接呼ばず、`ScenarioRunner::Update` に任せる。

---

## 使用例

```cpp
#include <ewhm/ewhm.h>

ewhm::EngineConfig cfg;
cfg.ffxiDir = "C:\\Program Files\\PlayOnline\\SquareEnix\\FINAL FANTASY XI\\";
cfg.listDir = "C:\\apps\\MyHost\\List";
cfg.onLog = []( ewhm::LogLevel level, const char* msg ) { /* ログ出力 */ };

ewhm::PcLoadout loadout;
loadout.type = 0;
ewhm::ParseDno( "1-27-82", &loadout.race );
ewhm::ParseDno( "1-27-87", &loadout.face );
// ... 他パーツ

ewhm::Result res;
auto asset = ewhm::ModelAsset::LoadPC( cfg, loadout, &res );
if ( !asset ) return;

ewhm::Scene scene;
ewhm::ModelInstance& inst = scene.AddInstance( asset, ewhm::Transform{} );
inst.animation().Play( "idl", { ewhm::MotionSet::Default, true, 1.0f } );

// フレームループ
void Frame( double dt )
{
    scene.Update( dt );
    // 描画: GetInstances() → GetWorldMatrix() / GetSkinMatrices() / GetMesh() / GetTexture()
}
```

---

## エラー処理のまとめ

| 状況 | 挙動 |
|---|---|
| `LoadPC` / `LoadNPC` 失敗 | `nullptr` を返す。`result->ok = false`、`message` 設定、`cfg.onLog(Error, ...)` 通知 |
| `EnsureMotionSet` 失敗 | `Result{ ok=false, message }` を返す。ログ通知はしない |
| `AnimationPlayer::Play` 失敗 | `false` を返し、既存の再生状態・ポーズを維持 |
| 範囲外の `GetMesh` / `GetTexture` / `GetBoneParent` | 既定値(`MeshView{}` / 空 `TextureView` / `-1`)を返す。`GetBoneCount` 等は 0 |
| `GetBoneWorldMatrix` の範囲外・`out == nullptr`・無効アセット | `false` を返し `*out` を変更しない |
| `GetBoneModelMatrices` の `out == nullptr`・`maxCount <= 0`・無効アセット | `0` を返し何も書き出さない（`maxCount`・ボーン数が 128 を超える場合は 128 件まで） |
| `GetBaseDatPath` が取得できない・無効アセット | 空文字列を返す |
| `AddInstance` に `nullptr` アセット | インスタンス生成可(ポーズ・スキン行列は空) |
