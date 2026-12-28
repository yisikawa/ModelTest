# EwhM_Effect API リファレンス

`EwhM_Effect.dll` の公開 API 仕様です。FFXI のエフェクト（パーティクル）データを読み込み、ホストから渡された Direct3D 11 デバイス・レンダーターゲット・深度バッファへ重ねて描画します。Palladium エフェクトエンジン（DX11 版）を DLL 化したものです。

- **DLL / import lib**: `EwhM_Effect.dll` / `bin\<Platform>\<Configuration>\EwhM_Effect.lib`
- **公開ヘッダ**: `include/ewhm/Effect.h`、`include/ewhm/Export.h`
- **依存**: Windows SDK のみ（D3D11・XAudio2 を使用。リンクは `d3d11.lib` / `d3dcompiler.lib` / `xaudio2.lib` / `ole32.lib` / `winmm.lib`）。`EwhM_Core.dll` など他の EwhM DLL には依存しない（`Effect.h` は `EngineConfig` / `Result` の型を使うため `ewhm.h` を取り込むが、`ewhm.h` は `Effect.h` を取り込まない）。
- **エクスポートマクロ**: `EWHM_EFFECT_API`
- 実行時は `EwhM_Effect.dll` を exe と同じフォルダに置く。

利用条件（同一 MSVC v143 / C++17 / `/MD`、単一スレッド等）は [EwhM_Core.md](EwhM_Core.md) と同じです。ただし `EwhM_Effect` はホストの D3D11 デバイス上に描画するため、device / context をホストから渡す点が Core と異なります。

---

## 型

### `struct EffectCategoryInfo`

エフェクト一覧のカテゴリ情報。

| フィールド | 型 | 内容 |
|---|---|---|
| `name` | `std::string` | カテゴリ名（表示用 ANSI 文字列・CP932） |
| `first` | `int` | このカテゴリの先頭エントリのインデックス（`GetEffect` / `LoadEffect` の番号） |
| `count` | `int` | このカテゴリの件数 |

### `struct EffectEntryInfo`

エフェクト一覧の 1 エントリ。

| フィールド | 型 | 既定値 | 内容 |
|---|---|---|---|
| `category` | `int` | `-1` | 所属カテゴリのインデックス（`-1` はカテゴリ外） |
| `path` | `std::string` | — | `effect_renew.txt` に書かれた相対 DAT パス（例: `ROM\10\9.DAT`） |
| `name` | `std::string` | — | 表示名（ANSI・CP932） |

---

## `class EffectSystem`

エフェクトの読み込み・スケジュール選択・毎フレームの更新・描画・音声再生を担当します。コピー不可です。

```cpp
EffectSystem();
~EffectSystem();
EffectSystem( const EffectSystem& ) = delete;
EffectSystem& operator=( const EffectSystem& ) = delete;
```

デストラクタは `Shutdown()` を呼びます。

### ライフサイクル

```cpp
Result Initialize( const EngineConfig& cfg, ID3D11Device* device, ID3D11DeviceContext* context );
void   Shutdown();
```

- `Initialize`: `cfg.ffxiDir`（末尾 `\` は内部で補完）を保存し、共通 DAT（`ROM\0\0.DAT`）を読み込み、ホストの device / context でエフェクトレンダラを初期化します。続けて XAudio2 の音声初期化（`InitSoundDS`）を行います（詳細は[音声](#音声-xaudio2)）。`cfg.onLog` が設定されていれば警告・エラーを通知します。
  - device / context が `nullptr`、`cfg.ffxiDir` が空・長すぎる、レンダラ初期化失敗、または同時に 2 個目の `EffectSystem` を初期化しようとした場合は `Result{ false, message }` を返します。
  - XAudio2 の初期化失敗は致命的ではありません。`cfg.onLog( Warning, "XAudio2 initialization failed; continuing without sound" )` を通知し、成功として無音で継続します。
  - 呼び出し元（通常は UI）スレッドを STA にするため、`Initialize` は音声初期化の前に `CoInitializeEx( NULL, COINIT_APARTMENTTHREADED )` を呼びます。これにより `InitSoundDS` 内の MTA 初期化は `RPC_E_CHANGED_MODE` で失敗し、XAudio2 はこの STA 上で動作します（MTA スレッド上ではシェルダイアログ等がブロックするため）。`Shutdown` では、`Initialize` がこのインスタンス自身で初期化を所有した場合（`CoInitializeEx` が成功した場合）にのみ `CoUninitialize` を呼びます（呼び出し元が既に別のモードで初期化済みの場合は呼びません）。
- `Shutdown`: エフェクト破棄（音声のデコードスレッド停止を含む）→ テクスチャキャッシュ破棄 → XAudio2 解放 → 本インスタンスが初期化を所有していれば COM 解放（`CoUninitialize`）→ エフェクトレンダラ解放 → 一覧・内部状態クリアを行います。**device / context を解放する前に呼んでください。** エフェクト未ロード・未初期化でも安全です。`Shutdown` 後に再度 `Initialize` できます。

### エフェクト一覧

```cpp
Result            LoadEffectList( const char* listPath );   // effect_renew.txt (UTF-8)
int               GetCategoryCount() const;
EffectCategoryInfo GetCategory( int index ) const;
int               GetEffectCount() const;
EffectEntryInfo   GetEffect( int index ) const;
```

- `LoadEffectList`: 既存の一覧をクリアしてから `listPath`（カレントディレクトリ基準のパス）を読み込みます。ファイル形式は[エフェクト一覧ファイル](#エフェクト一覧ファイル-effect_rewentxt)を参照。ファイルが開けない・空の場合は `Result{ false, message }` を返し、一覧は空になります。
- `GetCategory` / `GetEffect`: 範囲外のインデックスは既定初期化された値（`name` 等は空、`category = -1`、`first = count = 0`）を返します。
- 一覧の順序・カテゴリは `effect_renew.txt` の記述順をそのまま保持します。

### エフェクト選択・スケジュール

```cpp
Result LoadEffect( int effectIndex, std::string_view schedule = {} );
Result Restart();                               // 現在の index / schedule で先頭から再生し直す
void   UnloadEffect();
int    GetLoadedEffectIndex() const;            // 未ロードは -1
std::string GetLoadedEffectName() const;
std::vector<std::string> GetSchedules() const;  // 4 文字名、DAT 内の出現順
std::string GetSelectedSchedule() const;
Result SetSchedule( std::string_view schedule ); // 現在エフェクトを同じ index で再ロード
```

- `LoadEffect`: 現在のエフェクト・テクスチャキャッシュを破棄し、`ffxiDir + entry.path` の DAT を読み込んでスケジュールを列挙します。
  - `schedule` が空なら既定スケジュールを選択します（`main` → `tgt*` / `trg*` / `trs*` / `tar*` のいずれか → 先頭）。
  - `schedule` を指定する場合は `GetSchedules()` が返す 4 文字名と一致する必要があります。
  - インデックス範囲外・DAT 読込失敗・スケジュール不一致・構築失敗時は `Result{ false, message }` を返し、未ロード状態になります。
- `SetSchedule`: ロード中のエフェクトを同じ index・指定スケジュールで先頭から再ロードします。未ロード時は `Result{ false, "No effect is loaded" }`。
- `Restart`: ロード中の index と選択中スケジュールで先頭から再生し直します（UI の Reset に相当）。未ロード時は失敗します。
- `UnloadEffect`: エフェクト・テクスチャキャッシュ・スケジュール状態をクリアします。何度呼んでも安全です。
- エフェクトは 1 回再生のタイムラインが終端に達すると更新を停止し、残っているパーティクルを描画したまま表示されます（自動ループ・自動アンロードはしません）。最初から見直す場合は `Restart()` を呼びます。
- エフェクト切替・`UnloadEffect`・`Restart` では旧エフェクトが破棄されるため、そのエフェクトの音声も停止します。

### 更新・描画

```cpp
void SetViewProj( const D3DXMATRIX& view, const D3DXMATRIX& proj );
void Update( float dtSeconds );
void Render();
bool IsLoaded() const;
const char* GetDebugLog() const;
```

- `SetViewProj`: ホストの右手系 view / proj 行列（ModelTest と同一のもの）を設定します。ビルボードやカメラ前方ベクトルの計算に使われるため、**毎フレーム `Update` より前に呼んでください。**
- `Update( dtSeconds )`: 内部で 1/60 秒固定ステップを積算し、最大 4 ステップまでエフェクトを進めます（4 ステップに達した場合は余り時間を破棄してスパイラルを防止）。未ロード・未初期化時は何もしません。
- `Render()`: 現在バインドされている RTV / DSV / ビューポートへエフェクトを描画します。クリアやビューポート変更は行いません。グループ描画の前後でパイプライン状態を保存・復元するため、前後のモデル描画や次フレームに影響しません。未ロード・未初期化時は何もしません。
  - 深度テストはホストの深度バッファを共有するため、モデルとの前後関係が正しく描画されます。
  - モデル・床影の後に呼んでください（`AppRenderer` ではエフェクトパスのコールバックとして呼ばれます）。
- `IsLoaded()`: エフェクトがロードされているか。
- `GetDebugLog()`: エンジン内部のデバッグログ（ASCII）へのポインタ。`LoadEffect` のたびにクリアされます。

### `AppRenderer` との統合フック

`src/app/render/AppRenderer.h` はエフェクト統合のための以下の API を提供します（`EwhM_Effect` には依存せず、コールバックのみを受け取ります）。

```cpp
ID3D11Device* Device() const;
ID3D11DeviceContext* Context() const;
void GetViewProj( D3DXMATRIX* outView, D3DXMATRIX* outProj ) const;
using EffectPassCallback = std::function<void( ID3D11DeviceContext* context,
                                                 const D3DXMATRIX& view,
                                                 const D3DXMATRIX& proj )>;
void SetEffectPass( EffectPassCallback callback );
```

- `Device()` / `Context()`: `EffectSystem::Initialize` に渡す device / context を取得します。
- `GetViewProj`: `Render` が使う右手系の view / proj 行列と同じものを返します。`SetViewProj` に渡します。
- `SetEffectPass`: `Render( scene )` のパス順（シャドウ → モデル → 床影）の最後、床影の描画後にコールバックが呼ばれます。**`SaveOrthographicViews`（4面図保存）ではコールバックは呼ばれません**（4面図にエフェクトは含まれません）。

---

## 音声 (XAudio2)

- `Initialize` が XAudio2 を初期化し、エフェクト再生中（`Render` 内のフレーム描画）に音声要素が再生を開始します。v1 は音声 ON 固定で、ミュート・音量調整の UI / API はありません。
- XAudio2 の初期化に失敗した場合（音声デバイスなし等）は `cfg.onLog` に `Warning` を通知するだけで、`Initialize` は成功し無音のまま動作を継続します。
- 音声ファイルは `EngineConfig::ffxiDir` 配下から解決されます。該当ファイルが見つからない場合は無音です（エラーにしません）。
- エフェクト切替・`SetSchedule`・`Restart`・`UnloadEffect` では旧エフェクトが破棄されるため、その音声も停止します。
- `Shutdown` で音声のデコードスレッド停止と XAudio2 の解放を行います。エフェクト再生中に終了してもクリーンに終了できます。

---

## エフェクト一覧ファイル (`effect_renew.txt`)

Palladium と同じ形式の UTF-8 テキストファイルです（BOM あり・なしの両方に対応）。リポジトリ直下に同梱されています。

```text
*EFFECT INFO
//白魔法
ROM\10\9.DAT,ケアル
ROM\10\10.DAT,ケアルII
//黒魔法
ROM\11\1.DAT,ファイア
```

- `*EFFECT INFO` で始まる行でエントリ定義セクションに入り、他の `*` 行で抜けます。セクション外のエントリ行は無視されます。
- `/` で始まる行はコメントです。セクション内の `//` で始まり、カンマを含まない空でない行は**カテゴリ見出し**になります（カンマを含むコメント行は無視）。
- セクション内の `path,name` 行（カンマ区切り）が 1 エントリです。`path` は `EngineConfig::ffxiDir` からの相対 DAT パス、`name` は表示名です。
- 名前は Palladium と同じ `Utf8ToAnsi` 変換で ANSI（CP932）に変換して保持します（変換失敗時は元の文字列のまま）。
- 上限はカテゴリ 16 件・エントリ 4096 件です。カテゴリ名・名前は 63 文字、パスは 255 文字を超えると切り詰められます。

---

## 制約・注意点

- **単一インスタンス**: エンジンがプロセス全体のグローバル状態を使うため、同時に存在して `Initialize` できる `EffectSystem` はプロセス内で 1 個だけです（`Shutdown` 前の 2 個目の `Initialize` は失敗します）。`Shutdown` 後の再 `Initialize` は可能です。
- **メインスレッドのみ**: UI / D3D スレッド（単一スレッド）から呼び出してください。スレッドセーフではありません。
- **device / context の所有権**: device / context はホストが所有し、`Initialize` から `Shutdown` まで有効である必要があります。`Shutdown` は device / context の解放前・レンダラの `Shutdown` 前に呼んでください（ModelTest では `effects->Shutdown()` → `effects.reset()` → `renderer.Shutdown()` の順）。
- **描画先**: `Render()` は呼び出し時点でバインドされている RTV / DSV / ビューポートを使います。スワップチェーンやテクスチャは作成しません。MSAA 4x の RTV と深度バッファ（D24S8）を共有して描画できます。
- **配置と同時再生数（v1）**: エフェクトはワールド原点 `(0, 0, 0)` に配置されます（モデルへの追従・アタッチは未対応）。同時に再生できるエフェクトは 1 個で、別のエフェクトを選ぶと置き換わります。
- **DAT 解決**: エフェクト DAT は `EngineConfig::ffxiDir` 基準で解決します。`meshRedirectPath` / `texRedirectPath` はモデル用のため適用しません。`ffxiDir` は空にできません。
- **記述の文字列**: 一覧のカテゴリ名・表示名は ANSI（CP932）です。
- **4面図・影**: シャドウパスや 4面図（`SaveOrthographicViews`）にエフェクトは含まれません。
- **時間進行**: 更新は 1/60 秒固定ステップです（Palladium 単体版と同じ時間進行）。1 回再生の末尾で自動ループしません。
- **その他の非ゴール（v1）**: 音量・ミュート UI、複数エフェクト同時再生、モデルボーンへのアタッチは対象外です。

---

## ホスト統合例

`AppRenderer` を使う DX11 ホストでの最小構成です（ModelTest の `src/app/WinMain.cpp` と同じ流れ）。

```cpp
#include <memory>
#include <string>
#include <ewhm/Effect.h>
#include "app/render/AppRenderer.h"

struct Host {
    ewhm::EngineConfig cfg;          // ffxiDir 等を設定済みであること
    app::AppRenderer    renderer;
    std::unique_ptr<ewhm::EffectSystem> effects;
};

// 初期化: renderer.Initialize の後（モデル読み込み後など）に呼ぶ
void InitEffects( Host& host )
{
    if ( !host.cfg.onLog ) {
        host.cfg.onLog = []( ewhm::LogLevel level, const char* msg ) {
            const char* tag = "Info";
            if ( level == ewhm::LogLevel::Warning ) tag = "Warning";
            else if ( level == ewhm::LogLevel::Error ) tag = "Error";
            std::string line = std::string( "[Effect][" ) + tag + "] " + ( msg ? msg : "" ) + "\n";
            OutputDebugStringA( line.c_str() );
        };
    }

    host.effects = std::make_unique<ewhm::EffectSystem>();
    ewhm::Result r = host.effects->Initialize(
        host.cfg, host.renderer.Device(), host.renderer.Context() );
    if ( !r.ok ) {
        // エラーを表示（アプリは継続）。Effect 機能は無効のまま
        host.effects.reset();
        return;
    }

    r = host.effects->LoadEffectList( "effect_renew.txt" );
    if ( !r.ok ) {
        // 一覧を読み込めない旨を表示（モデル表示は通常どおり継続）
    }

    // モデル・床影の後に effects->Render() を呼んでもらう
    host.renderer.SetEffectPass(
        [&host]( ID3D11DeviceContext*, const D3DXMATRIX&, const D3DXMATRIX& ) {
            if ( host.effects ) host.effects->Render();
        } );
}

// Effect タブで一覧の行が選ばれたとき（entryIndex は GetEffect の番号）
void SelectEffect( Host& host, int entryIndex, std::string_view schedule = {} )
{
    if ( !host.effects ) return;
    ewhm::Result r = host.effects->LoadEffect( entryIndex, schedule );
    // r.ok / r.message をステータス表示へ
}

// 毎フレーム
void Frame( Host& host, ewhm::Scene& scene, double dt, const float clearColor[4] )
{
    scene.Update( dt );

    // 更新前にレンダラと同じ view / proj を渡す
    D3DXMATRIX view, proj;
    host.renderer.GetViewProj( &view, &proj );
    if ( host.effects ) {
        host.effects->SetViewProj( view, proj );
        host.effects->Update( (float)dt );   // 内部で 1/60 固定ステップ
    }

    host.renderer.Clear( clearColor );
    host.renderer.Render( scene );           // 内部で床影の後に SetEffectPass のコールバックが実行される
    host.renderer.Present();
}

// 終了: device / context の解放前に Shutdown する
void ShutdownHost( Host& host )
{
    if ( host.effects ) {
        host.effects->Shutdown();
        host.effects.reset();
    }
    host.renderer.Shutdown();
}
```

一覧から選択肢を作る場合は `GetCategoryCount()` / `GetCategory()` / `GetEffectCount()` / `GetEffect()` を使います。ロード中のスケジュールは `GetSchedules()` で列挙し、`SetSchedule()` で切り替え、Reset ボタンでは `Restart()`、停止ボタンでは `UnloadEffect()` を呼びます。

---

## エラー処理のまとめ

| 状況 | 挙動 |
|---|---|
| `Initialize` 失敗（2 重初期化・null device/context・`ffxiDir` 不正・レンダラ初期化失敗） | `Result{ false, message }` を返し、未初期化のまま |
| XAudio2 初期化失敗 | `cfg.onLog( Warning, ... )` のみ。`Initialize` は成功し無音で継続 |
| `LoadEffectList` 失敗（ファイルなし・空） | `Result{ false, message }`。一覧は空 |
| `LoadEffect` 失敗（範囲外・DAT 読込失敗・スケジュール不一致・構築失敗） | 現在のエフェクトを破棄して未ロードにし、`Result{ false, message }` を返す |
| `SetSchedule` 失敗（未ロード・スケジュール不一致含む） | `Result{ false, message }` を返す（スケジュール不一致時は未ロードになる） |
| `Restart` 失敗（未ロード） | `Result{ false, message }` を返す |
| 範囲外の `GetCategory` / `GetEffect` | 既定値（空文字列・`category = -1` 等）を返す |
| 未ロード時の `Update` / `Render` | 何もしない |
| 音声ファイルなし | 無音で継続（エラーにしない） |
