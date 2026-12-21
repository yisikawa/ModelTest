# EwhM_Export API リファレンス

`EwhM_Export.dll` の公開 API 仕様です。`ModelAsset` を FBX / MQO / X 形式へ書き出します。

- **DLL / import lib**: `EwhM_Export.dll` / `bin\<Platform>\<Configuration>\EwhM_Export.lib`
- **公開ヘッダ**: `include/ewhm/ewhm.h`・`include/ewhm/Export.h`
- **依存**: `EwhM_Core.dll`、FBX SDK 2020.2.1 (`libfbxsdk.dll`)、DirectXTex(DLL 内に静的に組み込み)
- **エクスポートマクロ**: `EWHM_EXPORT_API`
- 実行時は `EwhM_Export.dll`・`EwhM_Core.dll`・`libfbxsdk.dll` を exe と同じフォルダに置く(または PATH で解決できるようにする)。

利用条件(同一 MSVC v143 / C++17 / `/MD`、単一スレッド、内部ヘッダを include しない等)は [EwhM_Core.md](EwhM_Core.md) と同じです。ホストは FBX SDK のヘッダ・lib を直接リンクする必要はありません(`EwhM_Export.lib` が import lib)。

---

## 型

### `struct FbxExportOptions`

| フィールド | 型 | 既定値 | 内容 |
|---|---|---|---|
| `withAnimation` | `bool` | `true` | アニメーションを出力するか。 |
| `ascii` | `bool` | `false` | `true` で ASCII FBX、`false` でバイナリ FBX。 |
| `motionSet` | `MotionSet` | `Default` | `withAnimation == true` のとき出力するモーション種類。 |

### `struct Result`

`ExportMqo` 等が返す結果(`EwhM_Core` と同じ型)。

| フィールド | 型 | 内容 |
|---|---|---|
| `ok` | `bool` | 成功なら `true`。 |
| `message` | `std::string` | 失敗時のメッセージ。成功時は空。 |

---

## 関数

```cpp
Result ExportFbx( const ModelAsset& asset, const char* path, const FbxExportOptions& opt = {} );
Result ExportMqo( const ModelAsset& asset, const char* path );
Result ExportX( const ModelAsset& asset, const char* path, MotionSet motionSet = MotionSet::Default );
```

### 共通の挙動

- `asset` は有効な `ModelAsset`(読み込み済み)であること。呼び出し中は `asset` を生存させる。
- `path` が `nullptr` または空文字列の場合は `ok = false`・`"Invalid export path"` を返す。`asset` から内部モデルを取得できない場合は `ok = false`・`"Invalid model asset"`。
- 拡張子が指定と一致しない場合(大文字小文字を区別しない)、拡張子を補って出力する。
  - `ExportFbx` → `.fbx`、`ExportMqo` → `.mqo`、`ExportX` → `.x`
- 失敗時は `ok = false` と `message` を返し、`asset` に保存されている `EngineConfig::onLog` に `LogLevel::Error` で同じメッセージを通知する(コールバック未設定なら通知なし)。成功時は `message` は空。
- 出力先ディレクトリは存在している必要がある。開けない場合は失敗を返す。
- 関数はダイアログ等の UI を表示しない。上書き確認や ASCII/バイナリの選択はホストの責務。
- テクスチャ PNG は GPU から読み戻さず `EwhM_Core` の CPU テクスチャデータから生成する(描画環境不要)。BC1 / BC2 は DirectXTex で RGBA8 に展開して保存する。出力先ディレクトリへ、形式ごとの命名規則で書き出される(下記)。
- 4面図 PNG の保存は `EwhM_Export` に含まれない(描画を使うため、ホスト側の機能)。

### `ExportFbx( asset, path, opt )`

FBX(FBX SDK)として書き出す。

- `opt.withAnimation == false`: メッシュ・マテリアル・テクスチャ参照のみ出力する。
- `opt.withAnimation == true`: `opt.motionSet` のモーションライブラリ(基本モーション + その種類の追加分)に含まれる全モーションを、先頭 3 文字の名前ごとにまとめたアニメーションセットとして出力する。
- `opt.motionSet` は事前に `asset.EnsureMotionSet( opt.motionSet )` で読み込んでおく必要がある。未読込の場合は失敗(`"Motion set is not loaded"`)を返す。
- テクスチャ PNG は出力先ディレクトリに `<テクスチャ名>.png` として書き出される(FBX のテクスチャパスはこのファイルと同一ディレクトリを参照する形で設定される)。

### `ExportMqo( asset, path )`

Metasequoia(MQO)形式として書き出す。**アニメーションは含まない**。

- テクスチャ PNG は出力先ディレクトリに `<出力ファイル名(拡張子なし)>%02d.png`(例: `model00.png`)として書き出される。

### `ExportX( asset, path, motionSet )`

DirectX X-file 形式として書き出す。アニメーションセット付き。

- `motionSet` のモーションライブラリに含まれる全モーションを先頭 3 文字の名前ごとにまとめて出力する。
- `motionSet` は事前に `asset.EnsureMotionSet( motionSet )` で読み込んでおく必要がある。未読込の場合は失敗(`"Motion set is not loaded"`)を返す。
- テクスチャ PNG は出力先ディレクトリに `<テクスチャ名>.png` として書き出される。

---

## 失敗時のメッセージ例

`Result::message` に設定され得る文字列:

| 状況 | メッセージ |
|---|---|
| `path` が null / 空 | `Invalid export path` |
| `asset` から内部モデルを取得できない | `Invalid model asset` |
| 対象モーションセットが未読込 | `Motion set is not loaded` |
| テクスチャ PNG の保存失敗 | `Failed to save texture PNG: <path>` |
| FBX マネージャ/シーン/エクスポータの作成・初期化・書き出し失敗 | `Failed to create FBX manager` / `Failed to create FBX scene` / `Failed to create FBX exporter` / `Failed to initialize FBX exporter` / `FBX export failed` 等 |
| モーション適用失敗 | `Failed to apply motion: <name>` |
| MQO / X 出力内部の失敗 | 既定のフォールバックとして `MQO export failed` / `X export failed` / `FBX export failed` |

---

## 使用例

```cpp
#include <ewhm/ewhm.h>

ewhm::Result res;
auto asset = ewhm::ModelAsset::LoadPC( cfg, loadout, &res );
if ( !asset ) return;

// アニメーションを含む FBX(Default は読み込み時に読込済み)
ewhm::FbxExportOptions opt;
opt.withAnimation = true;
opt.ascii = false;
opt.motionSet = ewhm::MotionSet::Default;
ewhm::Result r1 = ewhm::ExportFbx( *asset, "out\\model.fbx", opt );

// アニメーションなしの FBX
ewhm::FbxExportOptions noAnim;
noAnim.withAnimation = false;
ewhm::Result r1b = ewhm::ExportFbx( *asset, "out\\model_static.fbx", noAnim );

// MQO(アニメーションなし)
ewhm::Result r2 = ewhm::ExportMqo( *asset, "out\\model.mqo" );

// X(アニメーションセット付き)
if ( asset->EnsureMotionSet( ewhm::MotionSet::Default ).ok ) {
    ewhm::Result r3 = ewhm::ExportX( *asset, "out\\model.x", ewhm::MotionSet::Default );
}
```

`ExportFbx` のアニメーション出力を `Battle` 等にする場合は、事前に `asset->EnsureMotionSet( MotionSet::Battle )` を成功させてから `opt.motionSet = MotionSet::Battle` を指定する。

---

## 制約・注意点

- 単一スレッドから呼び出すこと。
- `libfbxsdk.dll` が実行時に解決できる必要がある(FBX 出力時)。
- 出力ファイルと同一ディレクトリにテクスチャ PNG が書き出されるため、書き込み可能なディレクトリを指定すること。
- 4面図 PNG は本 DLL の機能ではない(ホスト側で保存する)。
- モーションブレンドは出力されない。モーションは先頭 3 文字の名前ごとにまとめたセットとして出力される。
