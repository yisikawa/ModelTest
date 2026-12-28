# Palladium エフェクトエンジン統合設計（EwhM_Effect / 単一画面オーバーレイ）

- 日付: 2026-12-28
- 対象: ModelTest / EwhM（Effect ブランチ）、Palladium DX11 ブランチ（9184bdd）
- 状態: 設計ドラフト（承認待ち）

## 1. 意図と背景

ModelTest で FFXI のモデルとエフェクトを同じワールド・同じ画面に重ねて表示できるようにする。

D:\projects\Palladium は AltanaView のエフェクトチャンネルエンジンを Direct3D 11 に移植した単体ビューアで、将来の ModelTest 統合を前提に以下を備えている。

- デバイス注入型の `EffectRenderer`（device/context を外部から受け取り、グループ描画の前後でパイプライン状態を保存/復元する）
- ModelTest の `include/ewhm/DxMath.h` と互換の D3DX 互換数学層（`dx11_math.h`）
- 座標系はデータ基準（手前 +X、上 −Y、右手系）
- エンジン単体のヘッドレステスト

ModelTest 側も先の修正で座標系をデータ基準（手前 +X、上 −Y、RH ビュー/プロジェクション）に統一済みであり、両者の座標系は一致している。

採用方式は検討の結果 **案A（`EwhM_Effect` DLL として統合）＋ ①（単一画面オーバーレイ）** とする。

## 2. ゴール / 非ゴール / アンチゴール

### ゴール

- `EwhM_Effect.dll`（x64 / Win32、Debug / Release）を新設し、ModelTest から利用できる公開 API `include/ewhm/Effect.h` を提供する。
- ModelTest のビューポートで、キャラクターと同じカメラ・同じ深度バッファにエフェクトを重ねて描画できる。
- ModelTest の操作パネルに `Effect` タブを追加し、カテゴリ・エフェクト一覧・スケジュール選択・停止ができる。
- エフェクトは 1/60 秒固定ステップで更新する（Palladium 単体版の更新速度と一致）。
- 音声（XAudio2）を再生する。XAudio2 の初期化に失敗した場合は警告ログのみで無音継続する（非致命的）。
- 4面図保存・シャドウパスにはエフェクトを含めない。
- Palladium 単体版は比較・回帰確認用としてリポジトリ外にそのまま残す。
- 既存の EwhM_Core / EwhM_Scenario / EwhM_Export の API・ABI と挙動を変更しない。

### 非ゴール（今回変更しない）

- エフェクトのモデルへの追従（ボーン位置・インスタンス `Transform` へのアタッチ）、複数エフェクトの同時再生（第2段階で対応）。
- 音量・ミュート等の音声 UI（v1 は音声 ON 固定。XAudio2 未初期化時は無音）。
- AltanaView 固定カメラ（fov 1.0 / 4:3 / 800×600）の再現、分割ビューポート、別ウィンドウ表示。
- エフェクトの影、シャドウマップへの寄与、4面図へのエフェクト描画。
- Palladium のエンジンアルゴリズム・見た目の変更、エフェクトごとの補正。
- Palladium 単体版（D:\projects\Palladium）の改修。ModelTest 側へは DX11 ブランチ 9184bdd のエンジンソースをコピーして取り込む。
- ModelTest UI の大規模な再構成。

### アンチゴール

- 別プロセス・別ウィンドウ前提の統合（同一カメラ・同一深度の重ね合わせができない）。
- `palladium.h` やエンジンのグローバル状態を公開ヘッダ／公開 API に露出すること。
- EwhM_Core に D3D11 依存を持ち込むこと（`Effect.h` は `ewhm.h` から include しない）。
- 性能のためにエフェクトの見た目やエンジン式を変更すること。

## 3. 制約

- MSVC v143 / C++17 / MultiByte / `/MD`（Debug は `/MDd`）/ `/utf-8` / `/FS` / `/wd4251`。ModelTest と同一の 4 構成（Debug/Release × Win32/x64）でビルドできること。
- Windows SDK 10.0 のみ使用（DirectX SDK 不使用）。依存ライブラリは `d3d11.lib` / `d3dcompiler.lib` / `xaudio2.lib` / `ole32.lib` / `winmm.lib`。
- 出力先は `bin/<Platform>/<Configuration>/EwhM_Effect.dll` と `.lib`。ModelTest の既存 PostBuild が `EwhM_*.dll` を exe 隣へコピーするので変更不要。
- エフェクトの DAT は `EngineConfig::ffxiDir` 基準で解決する（Palladium 単体版と同じ。`meshRedirectPath` / `texRedirectPath` はモデル用なので適用しない）。
- `EffectSystem` は UI/D3D スレッドから単一スレッドで呼ぶ。Palladium エンジンのグローバル状態を使うため、プロセス内で同時に 1 インスタンスのみ（2 個目の `Initialize` は失敗させる）。
- エフェクトのワールド配置は原点（PC の既定位置 (0,0,0)）。カメラは ModelTest の RH カメラ（fovY π/4、near 0.1、far 400、ウィンドウ aspect）。
- Palladium 単体リポジトリは変更しない。取り込んだソースには出自（Palladium DX11 9184bdd）をファイル先頭コメントと ReadMe に明記する。

## 4. 検討した方式

| 案 | 内容 | 評価 |
|---|---|---|
| **A（採用）** | `EwhM_Effect` DLL を新設し、Palladium エンジンを ModelTest へ取り込む | 既存の EwhM の DLL 分離方針・将来計画（`EWHM_EFFECT_API` の予約）と一致。ScenarioSample 等ほかのホストからも再利用可能 |
| B | Palladium エンジンを ModelTest.exe へ直接コンパイル | DLL 境界が不要な反面、EwhM の「ライブラリはホストから使える」構成から外れ再利用できない |
| C | Palladium を別プロセス／別ウィンドウのまま並べる | 変更は最小だが、同一カメラ・同一深度での重ね合わせができない |

描画画面の方式（実測: ModelTest 単体 GPU 3D 約 38% / 1280×720 MSAA 4x、Palladium 単体 GPU 3D 約 3.1〜3.8% / 800×600 MSAA 1x）:

| 方式 | 評価 |
|---|---|
| **① 単一画面オーバーレイ（採用）** | 深度共有でモデルとの前後関係が正しく、カメラ追従も自然。スワップチェーン 1 本・Present 1 回。エフェクト追加分は通常数%〜十数%（画面全体を覆う重い効果時） |
| ② 同一ウィンドウ内の分割ビューポート | AltanaView 固定カメラの再現には向くが、深度共有ができず、分割 UI・追加 RT・合成パスが必要 |
| ③ 別ウィンドウ／別プロセス | GPU 合計は約 42〜45%、WS +34〜40MB、データ二重読み込み。カメラ・深度を共有できない |

## 5. 全体アーキテクチャ

```
+--------------------------- ModelTest.exe (Win32 UI) ---------------------------+
| WinMain / AppState                                                             |
|   - 操作パネル（PC / NPC / 表示 / Effect タブ）                                |
|   - EffectSystem の生成・破棄、Effect タブの制御                               |
|   - フレームループ: GetViewProj -> SetViewProj -> Update -> Render -> Present   |
|                                                                                |
| AppRenderer（既存 DX11 レンダラ）                                              |
|   - device / context / swapchain / RTV / DSV（MSAA 4x、D24S8）                 |
|   - Pass: シャドウ -> モデル -> 床影 -> [effectPass コールバック]              |
|   - 既存: GetDevice / GetContext / GetViewProj / SetEffectPass を追加          |
+-----------------------------------------+--------------------------------------+
                                          | EwhM_Effect.dll（公開 API）
                                          v
+--------------------------- EwhM_Effect.dll ------------------------------------+
| EffectSystem（EwhMEffectApi.cpp: 公開 API の実装）                            |
|   - 初期化（EngineConfig / device / context / EffectRenderer）                 |
|   - effect_renew.txt ローダ、エフェクト選択・スケジュール・更新・描画          |
|   - 1/60 固定ステップの Update アキュムレータ                                  |
|                                                                                |
| Palladium エンジン（Palladium DX11 9184bdd からコピー）                        |
|   effect_data / effect_elements / effect_runtime / effect_channel              |
|   ffxi_file / palladium_util / sound（XAudio2 音声再生）                        |
|   effect_renderer（EffectRenderer: デバイス注入・状態保存/復元）               |
+-----------------------------------------+--------------------------------------+
                                          ^ 型のみ
                                  include/ewhm/ewhm.h (EngineConfig / Result)
```

## 6. 公開 API 設計（`include/ewhm/Effect.h`）

- `include/ewhm/Export.h` に `EWHM_EFFECT_API` を追加（既存マクロと同じ形式。`EWHM_EFFECT_EXPORTS` 定義時のみ dllexport）。
- `include/ewhm/Effect.h` は `ewhm.h` を include する（`EngineConfig` / `Result` / `D3DXMATRIX` を利用）。`ewhm.h` からは include しない（EwhM_Core 利用者に D3D11 を要求しないため）。device/context は前方宣言で受ける。
- エフェクト一覧は `effect_renew.txt` の順序・カテゴリをそのまま保持する。

```cpp
// include/ewhm/Effect.h（概形）
#pragma once
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include "ewhm.h"

struct ID3D11Device;
struct ID3D11DeviceContext;

namespace ewhm {

struct EffectCategoryInfo {
    std::string name;       // カテゴリ名（表示用 ANSI 文字列）
    int first = 0;          // GetEffect / 一覧内の先頭インデックス
    int count = 0;          // 件数
};

struct EffectEntryInfo {
    int category = -1;      // 所属カテゴリ（-1: カテゴリ外）
    std::string path;       // effect_renew.txt の相対 DAT パス
    std::string name;       // 表示名
};

class EWHM_EFFECT_API EffectSystem {
public:
    EffectSystem();
    ~EffectSystem();
    EffectSystem(const EffectSystem&) = delete;
    EffectSystem& operator=(const EffectSystem&) = delete;

    // device/context は呼び出し側が所有し、Shutdown まで有効であること
    Result Initialize(const EngineConfig& cfg, ID3D11Device* device, ID3D11DeviceContext* context);
    void Shutdown();

    Result LoadEffectList(const char* listPath);   // effect_renew.txt (UTF-8)
    int GetCategoryCount() const;
    EffectCategoryInfo GetCategory(int index) const;
    int GetEffectCount() const;
    EffectEntryInfo GetEffect(int index) const;

    // schedule が空なら既定選択（main -> tgt*/trg*/trs*/tar* -> 先頭）
    Result LoadEffect(int effectIndex, std::string_view schedule = {});
    Result Restart();                              // 現在の index / schedule で先頭から再生し直す
    void UnloadEffect();
    int GetLoadedEffectIndex() const;              // 未ロードは -1
    std::string GetLoadedEffectName() const;
    std::vector<std::string> GetSchedules() const; // 4 文字名、DAT 内の出現順
    std::string GetSelectedSchedule() const;
    Result SetSchedule(std::string_view schedule);  // 現在エフェクトを同じ index で再ロード

    // 毎フレーム: 更新前に呼ぶ。RH の view/proj（ModelTest と同一）を渡す
    void SetViewProj(const D3DXMATRIX& view, const D3DXMATRIX& proj);
    void Update(float dtSeconds);                  // 内部で 1/60 固定ステップ
    void Render();                                 // 現在バインド中の RTV/DSV へ描画

    bool IsLoaded() const;
    const char* GetDebugLog() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

}
```

### API の振る舞い

- `Initialize`: `cfg.ffxiDir` を末尾 `\` 付きで保存し、`EffectRenderer` を device/context で初期化する。共通 DAT（`ROM\0\0.DAT`）を読み込む。続けて `InitSoundDS(NULL)` を呼び、失敗した場合は `cfg.onLog` に Warning を出すだけで `Result` は成功のまま無音継続する（`hwnd` 引数は未使用）。device/context が null または描画側の初期化失敗なら `Result{false, message}`。2 回目の `Initialize`（未 `Shutdown`）は失敗。ログは `cfg.onLog` にも流す。
- `LoadEffectList`: Palladium の読み込み規則をそのまま移植する（UTF-8/BOM、`*EFFECT INFO`、`//` 行のうちカンマなしをカテゴリ名、`path,name` 行。名前は既存の `Utf8ToAnsi` で ANSI 化）。再読込時は一覧をクリアして置き換える。ファイルなし・空は失敗 `Result`（アプリは継続）。
- `LoadEffect(index, schedule)`: 現在のエフェクトを破棄（`g_pEffect.reset()`、`g_textureCache.Clear()`、`g_debugLog` クリア）し、`ffxiDir + entry.path` を読み込む。スケジュール列挙→選択（指定があればそれが存在すること。存在しなければ失敗して未ロードのまま）→ `FindMainChunk` 相当で構築→テクスチャ登録。成功で `Result{true}`。どの `HWND` も触らない（タイトル設定・パネル同期は行わない）。
- `SetSchedule`: ロード中の index を指定スケジュールで再ロードする。未ロードなら失敗。
- `Restart`: ロード中の index と選択中スケジュールで `LoadEffect` し直す（先頭から再生）。未ロードなら失敗。
- `UnloadEffect`: エフェクト・テクスチャキャッシュ・スケジュール状態をクリア。何度呼んでも安全。
- 1 回再生のタイムラインが終端に達した後は Palladium 単体版と同じく `UpdateEffectWithDt` が早期 return し、`DrawEffectFrame` は残っているパーティクルをそのまま描画し続ける（自動ループ・自動アンロードはしない）。ユーザーは UI の Reset で先頭から再生し直す（設計判断）。
- `SetViewProj`: `GfxSetViewProj` に渡す。ビルボード・ground 補正が `GetEffectViewMatrix` / カメラ基底を参照するため、**`Update` より前に毎フレーム呼ぶ**。
- `Update(dtSeconds)`: `accumulator += dtSeconds`。`accumulator >= 1/60` の間、最大 4 ステップまで `UpdateEffectFrame(g_pEffect.get())`（内部 dt = 1/60）を実行する。4 ステップに達した場合は残りを破棄（スパイラル防止）。未ロード時は何もしない。Palladium 単体版（30fps ループで 1/60 更新を 2 回/フレーム）と同じ時間進行になる。
- `Render`: 未ロード／未初期化なら何もしない。`DrawEffectFrame(g_pEffect.get())` を呼ぶ。`EffectRenderer` がグループ単位で ModelTest の状態を保存/復元する。クリアやビューポート変更はしない（呼び出し側の RTV/DSV/ビューポートを使う）。
- `Shutdown`: エフェクト破棄（`SoundElement`/`WaveBuffer` のデコードスレッド停止を含む）→テクスチャキャッシュ破棄→`CleanUpDS()`（XAudio2 解放）→`EffectRenderer` 解放→グローバル状態クリアの順。device/context 解放前に呼ぶこと。デストラクタからも呼ぶ。`CleanUpDS` は `InitSoundDS` 未成功でも安全に呼べる。
- 音声は `DrawEffectFrame` 内で `SoundElement` が再生を開始する既存動作のまま（エフェクト切替・停止・Reset では旧 `Effect` 破棄により該当音声も停止する）。音声ファイルは `g_ffxiDir` 配下の `sound...` を既存の `LoadSe` で解決する（見つからなければ無音）。
- 文字列: 一覧の名前は Palladium パネルと同じ変換結果（ANSI/CP932）を返す。エンジン内ログは ASCII。

## 7. 描画統合（単一画面オーバーレイ）

### AppRenderer の追加

- `ID3D11Device* GetDevice() const;` / `ID3D11DeviceContext* GetContext() const;`（アプリ内での EffectSystem 初期化用）
- `void GetViewProj(D3DXMATRIX* outView, D3DXMATRIX* outProj) const;` — `Render` が使う RH の view/proj と同じものを計算する（カメラ・width/height から）。
- `using EffectPassCallback = std::function<void(ID3D11DeviceContext* context, const D3DXMATRIX& view, const D3DXMATRIX& proj)>;`
  `void SetEffectPass(EffectPassCallback cb);`
  - 既定は空。ScenarioSample は未設定のまま（EwhM_Effect へのリンク不要、`AppRenderer.cpp` に `Effect.h` は include しない）。
- `Render(scene)` のパス順:
  1. シャドウパス（既存）
  2. `DrawMain`（モデル、既存）
  3. `DrawFloorShadow`（床影、既存）
  4. `effectPass(context, view, proj)`（設定時のみ）
  - `SaveOrthographicViews` はコールバックを呼ばない（4面図にエフェクトは入らない）。
- `Clear` / `Present` / `Resize` は変更なし。EffectSystem は RTV/DSV を保持しないのでリサイズ処理不要。

### フレームループ（WinMain）

```
double dt = ...;
app.scene.Update(dt);
D3DXMATRIX view, proj;
app.renderer.GetViewProj(&view, &proj);
if (app.effects) {
    app.effects->SetViewProj(view, proj);
    app.effects->Update((float)dt);
}
app.renderer.Clear(clearColor);
polygons += app.renderer.Render(app.scene);   // 内部で floor の後に effectPass
app.renderer.Present();
```

`SetEffectPass` に設定するコールバックは `app.effects->Render()` を呼ぶだけ。`ModelTest` のウィンドウタイトルのポリゴン数は従来どおりモデルのみ（エフェクト分は加算しない）。

### 描画互換性の要点

- ModelTest の RTV/DSV は MSAA 4x（R8G8B8A8_UNORM / D24_UNORM_S8_UINT）。EffectRenderer のテクスチャは 1x だが、MSAA ターゲットへの標準シェーダ描画は問題ない。グループ描画の前後で状態を保存/復元するので、モデル・シャドウ・床影・次フレームに影響しない。
- 深度テストはモデルの深度バッファを共有するため、モデルの前後関係が正しく出る。床影の後に描くので、地面付近のエフェクトが床影に暗く染められない。
- カメラは ModelTest の RH カメラを共有する（オービット・ズーム・パンに追従）。AltanaView 固定カメラ（fov 1.0 / 4:3）との画角一致は v1 の非ゴール。
- パーティクルの深度順ソート（`BuildRenderList`）が使うカメラ前方ベクトルは、Palladium では固定値 `GetDefaultCameraForward()` にフォールバックしている。ModelTest のカメラは任意方向に回るため、**保存中の view 行列から現在のカメラ前方を求めて `BuildRenderList` に渡す**（`DrawEffectGroup` の呼び出し箇所を修正。AltanaView のカメラ角度では従来と同一の結果になる。フォールバックの既定ベクトルは renderer 未初期化時のみ）。これは統合に伴う最小限のエンジン修正であり、見た目の変更ではない（設計判断）。
- 4面図（`SaveOrthographicViews`）とシャドウパスにはエフェクトを描かない。

## 8. ModelTest アプリ側の統合

### 初期化・破棄

- `AppState` に `std::unique_ptr<ewhm::EffectSystem> effects;` を追加。
- 初期化順: `renderer.Initialize` → `InitAppRendererState` → `engineConfig` 確定後（既存のモデル読み込み後でよい）に
  `effects = make_unique<ewhm::EffectSystem>();`
  `Initialize(app.engineConfig, app.renderer.GetDevice(), app.renderer.GetContext())`
  → 成功なら `LoadEffectList(listPath)`。失敗は致命的にしない（`onLog` に記録し、Effect タブは「一覧を読み込めません」表示、モデル表示は通常どおり）。
- `renderer.SetEffectPass(...)` を登録。
- `ShutdownApp` で `scene` のインスタンス削除より前に `effects->Shutdown()` → `effects.reset()` → その後 `renderer.Shutdown()`。
- 起動時のエフェクト自動ロードは行わない（既定の表示は従来どおりモデルのみ。Effect タブで選択したときにロード）。

### 一覧ファイル（`.ini` / リポジトリ）

- Palladium の `effect_renew.txt`（UTF-8、約 36KB）を ModelTest リポジトリ直下へコピーする。
- `.ini` に任意キー `EFFECT_PATH` を追加（`LoadInitFile` を拡張）。未指定時は `effect_renew.txt`（カレントディレクトリ基準）。パスは既存の `MESH_PATH` / `TEX_PATH` と同列に扱う。
- エフェクト DAT は `EngineConfig::ffxiDir` 基準（Palladium 単体版と同じ）。`meshRedirectPath` / `texRedirectPath` は適用しない。

### Effect タブ（操作パネル `IDD_DIALOG2`）

- タブを 4 つにする: `PC` / `NPC` / `表示` / `Effect`（`TabPage` に `TAB_EFFECT = 3` を追加、`InitMainTabs` / `ShowTabPage` の配列と上限を更新）。Effect タブは `pcActive` やインスタンス表示を変更しない。
- コントロール（`src/app/resource.h` / `resource.rc` に追加）:
  - `IDC_COMBO_EFFECT_CATEGORY`（CBS_DROPDOWNLIST）: カテゴリ一覧。選択を変えると下のリストをそのカテゴリのエントリに差し替える（再生中のエフェクトはそのまま）。
  - `IDC_LIST_EFFECT`（LISTBOX、`LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_TABSTOP`）: 選択中カテゴリのエフェクト。表示は Palladium パネルと同じ「DAT パス（.DAT を除く）+ 空白 + 名前」（例: `ROM\10\9 ケアル`）。`LBN_SELCHANGE` で即 `LoadEffect(entryIndex)`（ダブルクリック不要）。
  - `IDC_COMBO_EFFECT_SCHEDULE`（CBS_DROPDOWNLIST）: ロード中エフェクトのスケジュール（4 文字名）。変更で `SetSchedule(name)`。プログラムからの populate 中は再入防止フラグを立てる。
  - `IDC_BTN_EFFECT_RESET`（「Reset」）: `Restart()`（同じエフェクト／スケジュールを先頭から再生）。
  - `IDC_BTN_EFFECT_STOP`（「停止」）: `UnloadEffect()`。
  - `IDC_STATIC_EFFECT_STATUS`: ロード中のエフェクト名 / 「未選択」 / エラー内容。
- 再生終了後はそのままの状態で停止して表示が残る（自動ループなし）。同じ行の再選択では `LBN_SELCHANGE` が発火しないため、もう一度見る場合は Reset ボタンを使う。エフェクトやスケジュールを切り替えた場合も先頭から再生される。
- ロード失敗時はステータスにエラーを表示し、クラッシュしない。一覧読込失敗時はコントロールを無効化してステータス表示。
- レイアウトはタブ内（約 194 DLU 幅 × 約 330 DLU 高）に収める。例: カテゴリ y≈34、リスト y≈52（高さ ≈170）、スケジュール y≈232、停止ボタン y≈256、ステータス y≈278。文言・正確な座標は実装時に調整してよい。

## 9. EwhM_Effect 内部の取り込み・適合作業

### 取り込むファイル（`src/effect/`、Palladium DX11 9184bdd からコピー）

- コピーする: `effect_data.cpp`、`effect_elements.cpp/.h`、`effect_runtime.cpp`、`effect_channel.cpp/.h`、`ffxi_file.cpp`、`palladium_util.cpp`、`effect_renderer.cpp/.h`、`sound.cpp/.h`、`palladium.h`、`chunk_view.h`、`effect_altana_default_context.h`
- コピーしない: `palladium_main.cpp`（一覧読み込みを API 実装へ抽出）、`dx11_gfx.cpp/.h`（単体ホスト）、`panel.cpp`（UI は ModelTest 側で実装）、`dx11_math.h`（EwhM の `DxMath.h` を使用）、`Palladium.rc` / `tests/`（比較用に Palladium 側に残す。必要ならテストは将来移植）
- 新規: `src/effect/EwhM_Effect.vcxproj`、`src/effect/EwhMEffectApi.cpp`（公開 API・一覧ローダ・グローバル定義・更新アキュムレータ・ライフサイクル）

### 数学ヘッダの共通化

- `include/ewhm/DxMath.h` に次を追加（既存の薄いラッパと同じ形式で DirectXMath を呼ぶ）:
  - `D3DXMatrixLookAtRH`
  - `D3DXMatrixPerspectiveFovRH`
  - `D3DXMatrixRotationYawPitchRoll`
  - `typedef D3DXMATRIX D3DMATRIX;`（エンジンソースが使用。Palladium の `dx11_math.h` にあった互換エイリアス）
- Palladium ソースの `#include "dx11_math.h"` を `#include "ewhm/DxMath.h"` に置換する。Palladium 内部ヘルパ `D3DXMatrixToXM` は EwhM 版には無いので、使用箇所を `XMStoreFloat4x4( &out, XMMatrix...( XMLoadFloat4x4( &in ) ) )` 形式へ置換する。挙動・数式は変更しない。

### ヘッダ・グローバルの整理

- `palladium.h` は DLL 内部ヘッダとし、ホスト専用の宣言・グローバルを削除する:
  - 削除: `g_pSwapChain` / `g_pRTV` / `g_pDSV` / `g_bSetupOK` / `g_bD3DReady` / `g_hwndMain` / `g_hwndPanel` / `g_hwndSchedule` / `g_hFontPanel` / `g_panelUpdating`、`InitD3D` / `CleanUpD3D` / `RenderFrame` / HUD / パネル関数、`initWinMain` 相当の一覧ロード（`LoadEffect` の HWND/タイトル依存部分は API へ移植）
  - 残す: エンジン関数宣言（`EnumerateSchedules` / `ChooseDefaultSchedule` / `Gfx*` / `UpdateEffectFrame` / `DrawEffectFrame` / サウンド関数など）と、グローバル（`g_ffxiDir` / `g_pEffectRenderer` / `g_textureCache` / `g_effectFile` / `g_sharedFile` / `g_sharedReady` / `g_pEffect` / `g_schedules` / `g_scheduleCount` / `g_selectedSchedule` / `g_debugLog`）。一覧配列（`g_categories` / `g_effectNames` 等）は `EwhMEffectApi.cpp` で定義する。
- `ffxi_file.cpp`: `InitFFXIDataFolder()` のレジストリ参照と `MessageBox`（日本語リテラル）は DLL では使わない。`g_ffxiDir` は `Initialize` が `EngineConfig::ffxiDir` で設定する。`InitSharedFile()` は `LoadDirect("ROM\\0\\0.DAT")` をそのまま使う。
- `effect_data.cpp`: `RefreshScheduleCombo()`（`g_hwndSchedule` に `SendMessageA` する UI 関数）は削除。エンジンから UI を触る箇所を残さない。スケジュール列挙・既定選択・選択名保持は残し、API は `g_schedules` / `g_scheduleCount` / `g_selectedSchedule` を読む。
- `palladium_util.cpp`: `LogAppend` / `g_debugLog` は残す（`GetDebugLog` で参照可能）。`DebugPrintf` は `OutputDebugStringA` のまま。
- `sound.cpp` / `sound.h`: エンジンが参照するためそのまま DLL に含める。v1 で音声を有効化する: `EffectSystem::Initialize` から `InitSoundDS(NULL)` を呼び、`Shutdown` でエフェクト破棄後に `CleanUpDS()` を呼ぶ。失敗時は無音のまま継続（エラーにしない）。`InitSoundDS` は呼び出しスレッドで `CoInitializeEx(COINIT_MULTITHREADED)` を行うため、ModelTest のファイルダイアログ等の動作を実機確認する。Palladium の WinMain にあった音声初期化失敗の `MessageBox` は DLL に持ち込まない。音声 UI（ミュート等）は v1 では設けない。
- 日本語リテラルを含むエンジンソースは `ffxi_file.cpp` の `InitFFXIDataFolder` のみ（削除する）。それ以外はコメントのみなので `/utf-8` ビルドで問題ない。
- **x64 対応の必須修正**: `effect_data.cpp` のリング要素コマンド引数が `(DWORD)(UINT_PTR)(rec + 4)` と 32bit に切り詰められ、`effect_elements.cpp` 側でポインタとして逆参照される（list2 `0x3A` を使用するリング要素でクラッシュ）。引数を `UINT_PTR`（ポインタサイズ）で受け渡すよう修正する。Win32 でも挙動は変わらない。

### ビルド設定（EwhM_Effect.vcxproj）

- `ConfigurationType = DynamicLibrary`、`CharacterSet = MultiByte`、`PlatformToolset = v143`、4 構成。
- `PreprocessorDefinitions`: `_WINDLL;EWHM_EFFECT_EXPORTS;`（Debug は `_DEBUG`、Release は `NDEBUG`）。
- `AdditionalOptions`: `%(AdditionalOptions) /utf-8 /FS /wd4251`。
- `RuntimeLibrary`: Debug `MultiThreadedDebugDLL`、Release `MultiThreadedDLL`。
- `LanguageStandard`: `stdcpp17`。`ExceptionHandling`: `Sync`。
- `IncludePath`: `$(ProjectDir)..\..\include;$(ProjectDir);$(IncludePath)`。
- `AdditionalDependencies`: `d3d11.lib;d3dcompiler.lib;xaudio2.lib;ole32.lib;winmm.lib;%(AdditionalDependencies)`。
- `OutDir`: `$(ProjectDir)..\..\bin\$(Platform)\$(Configuration)\`、`IntDir`: `$(ProjectDir)obj\$(Platform)\$(Configuration)\`、`TargetName`: `EwhM_Effect`。
- `ModelTest.sln` に追加し、`ModelTest.vcxproj` から `ProjectReference` する（x64/Win32 ともに）。`ScenarioSample` からは参照しない。

## 10. ドキュメント更新

- `ReadMe.md`: 主な機能にエフェクト表示・音声再生を追記、操作パネル表に Effect タブを追記、ディレクトリ構成に `src/effect/` と `EwhM_Effect.dll`、`effect_renew.txt`、`.ini` の `EFFECT_PATH`、エフェクトは原点配置（v1）・音声は ON 固定の注記。
- `docs/ewhm-library-usage.md`: モジュール表に `EwhM_Effect`、利用例（`EffectSystem` の初期化・一覧・選択・SetViewProj/Update/Render、AppRenderer の `SetEffectPass` 例）、依存 DLL の配置、単一インスタンス・メインスレッド制約、音声（XAudio2、失敗時は無音継続）の説明。
- `docs/api/EwhM_Effect.md` を新設し、`EffectSystem` / 構造体 / 振る舞い / 制約を記載。`docs/api/README.md` からリンク。
- 取り込んだ Palladium ソースの著作権・出自コメント、および `src/effect/README` 相当の説明（任意）。

## 11. 検証と受け入れ条件

### ビルド

- `ModelTest.sln` の Debug/Release × Win32/x64 の全 4 構成が 0 エラーでビルドでき、`bin/<Platform>/<Configuration>/EwhM_Effect.dll` と `.lib` が生成され、`ModelTest.exe` 隣へコピーされる。
- `ScenarioSample` が EwhM_Effect をリンクせず従来どおりビルド・動作する。
- 既存の EwhM_Core / Scenario / Export のビルドと挙動に変化がない。

### 機能確認（ModelTest 実行）

1. 起動直後（未選択）は従来と同一のモデル表示・影・床影・4面図。
2. Effect タブにカテゴリとエフェクト名（日本語表示）が `effect_renew.txt` どおりに出る。
3. エフェクト選択（例: ケアル）で、キャラクターと同じワールド・同じカメラでエフェクトが再生される。カメラのオービット／ズーム／パン／リサイズに追従する。
4. モデルの前後関係が正しい（モデルの手前のエフェクトは前に、背後はモデルに隠れる）。床影と不自然に干渉しない。
5. スケジュール切替で同じエフェクトの別スケジュールが再生される。エフェクト切替・停止・Reset で前の GPU リソースが解放され、連続切替でもクラッシュ・リークしない。Reset で同じエフェクトが先頭から再生される。カメラをオービットした状態でも半透明パーティクルの前後関係が破綻しない。x64 ビルドでリング要素を使うエフェクト（list2 `0x3A` を含むもの）がクラッシュしない。
6. エフェクト描画後もモデルのトゥーン／輪郭線／両面、シャドウ、床影が従来と同一に見える（状態復元の確認）。
7. エフェクト選択中に 4面図を保存すると、4面図にエフェクトが含まれない。
8. `effect_renew.txt` がない／DAT が読めない場合でも、エラー表示のみでアプリが継続する。
9. 音声: 音声を持つエフェクト（例: ケアル等）で再生音が鳴り、エフェクト切替・Stop・Reset で旧音声が止まる。音声ファイルが無い環境や XAudio2 初期化失敗時は無音で継続しクラッシュしない。エフェクト再生中にアプリを終了してもクリーンに終了する（デコードスレッドの停止・解放を確認）。
10. 音声初期化後にファイル保存／4面図保存のフォルダ選択ダイアログが従来どおり動作する（COM アパートメントの影響確認）。

### 性能（開発機、既測値を基準）

- 既測: ModelTest 単体 GPU 3D 約 38%（1280×720 MSAA 4x、60fps）、Palladium 単体約 3.1〜3.8%（800×600 1x）。
- エフェクト表示中も vsync 60fps を維持し、GPU 3D 使用率の増加が通常エフェクトで数%〜十数%に収まること（画面全体を覆うエフェクトは +10〜20% 程度まで許容）。計測方法は既存の GPU Engine カウンタ。

### 比較確認

- Palladium 単体版と ModelTest 統合版で同じエフェクト（例: ケアル、ケアルガV、ホーリー）を表示し、色・加算合成・パーティクル形状・順序が同等であること（カメラ画角の違いは除く）。

## 12. 実装上の注意（ビルダー向け）

- EwhM_Effect の公開ヘッダに Palladium の内部ヘッダ・グローバルを混ぜない。
- エンジンのグローバル状態は単一 `EffectSystem` インスタンスの `Initialize`/`Shutdown` で完結させる。`Shutdown` 後の再 `Initialize` を許すこと。
- `LoadEffect` は HWND・タイトル・パネルを一切触らない（UI は ModelTest 側）。
- AppRenderer は EwhM_Effect に依存しない（コールバックのみ）。
- 既存のアプリメッセージループの `IsDialogMessage` / タブ処理に Effect コントロールを組み込む。Effect タブ選択時にモデルの可視状態を変えないこと。
- `effect_renew.txt` の名前は Palladium と同じ変換（`Utf8ToAnsi`）で扱い、ModelTest の ANSI コントロールに表示する。
- パフォーマンステストは実測で確認し、結果を報告に含めること。
