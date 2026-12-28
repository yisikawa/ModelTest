# EwhM_Effect API リファレンス

`EwhM_Effect.dll` の公開 API 仕様です。FFXI のエフェクト（パーティクル）データを読み込み、ホストから渡された Direct3D 11 デバイス・レンダーターゲット・深度バッファへ重ねて描画します。Palladium エフェクトエンジン（DX11 版）を DLL 化したものです。

- **DLL / import lib**: `EwhM_Effect.dll` / `bin\<Platform>\<Configuration>\EwhM_Effect.lib`
- **公開ヘッダ**: `include/ewhm/Effect.h`、`include/ewhm/Export.h`
- **依存**: Windows SDK のみ（D3D11・XAudio2 を使用。リンクは `d3d11.lib` / `d3dcompiler.lib` / `xaudio2.lib` / `ole32.lib` / `winmm.lib`）。`EwhM_Core.dll` など他の EwhM DLL には依存しない（`Effect.h` は `EngineConfig` / `Result` の型を使うため `ewhm.h` を取り込むが、`ewhm.h` は `Effect.h` を取り込まない）。
- **エクスポートマクロ**: `EWHM_EFFECT_API`
- 実行時は `EwhM_Effect.dll` を exe と同じフォルダに置く。

利用条件（同一 MSVC v143 / C++17 / `/MD`、単一スレッド等）は [EwhM_Core.md](EwhM_Core.md) と同じです。ただし `EwhM_Effect` はホストの D3D11 デバイス上に描画するため、device / context をホストから渡す点が Core と異なります。

第2段階で以下に対応しました。

- **複数同時再生**: ハンドルベースの複数インスタンス API（最大 `kMaxActiveEffects` = 8 件）。
- **モデルへの追従**: カテゴリ別に PC / NPC の描画ルート行列へ追従（`SetTargetTransforms`）。
- **ターゲットスケジュール**: op `0x3C`（例: Cure の `shwh`）を PC ベースモデル DAT から解決して常時再生（`SetTargetScheduleDat`）。

---

## 型

### `struct EffectCategoryInfo`

エフェクト一覧のカテゴリ情報。

| フィールド | 型 | 内容 |
|---|---|---|
| `name` | `std::string` | カテゴリ名（表示用 ANSI 文字列・CP932） |
| `first` | `int` | このカテゴリの先頭エントリのインデックス（`GetEffect` / `AddEffect` の番号） |
| `count` | `int` | このカテゴリの件数 |

### `struct EffectEntryInfo`

エフェクト一覧の 1 エントリ。

| フィールド | 型 | 既定値 | 内容 |
|---|---|---|---|
| `category` | `int` | `-1` | 所属カテゴリのインデックス（`-1` はカテゴリ外） |
| `path` | `std::string` | — | `effect_renew.txt` に書かれた相対 DAT パス（例: `ROM\10\9.DAT`） |
| `name` | `std::string` | — | 表示名（ANSI・CP932） |

### `using EffectHandle = int`

再生中のエフェクトインスタンスを識別するハンドル。常に `0` より大きい値で、`0` は無効なハンドルを表します。`AddEffect` 成功時に割り当てられ、`RemoveEffect` / `RemoveAllEffects` または再読込失敗による除去で無効になります。

### `struct ActiveEffectInfo`

再生中のエフェクトインスタンス 1 件のスナップショット（`GetActiveEffects` が返す値）。

| フィールド | 型 | 既定値 | 内容 |
|---|---|---|---|
| `handle` | `EffectHandle` | `0` | インスタンスのハンドル |
| `effectIndex` | `int` | `-1` | `GetEffect` / `AddEffect` のエントリ番号 |
| `name` | `std::string` | — | 表示名（ANSI・CP932） |
| `schedule` | `std::string` | — | 現在選択中のスケジュール（4 文字名） |
| `targetIsPc` | `bool` | `false` | 追従先が PC なら `true`。カテゴリ名が `アビリティー` / `アイテム` のとき `true`、それ以外は `false`（NPC） |

---

## `class EffectSystem`

エフェクトの読み込み・スケジュール選択・毎フレームの更新・描画・音声再生を担当します。最大 `kMaxActiveEffects` 個のエフェクトを独立に同時再生できます。コピー不可です。

```cpp
static constexpr int kMaxActiveEffects = 8;   // 最大同時再生数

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

- `Initialize`: `cfg.ffxiDir`（末尾 `\` は内部で補完）を保存し、共通 DAT（`ROM\0\0.DAT`）を読み込み、ホストの device / context でエフェクトレンダラを初期化します。続けて XAudio2 の音声初期化（`InitSoundDS`）を行います（詳細は[音声](#音声-xaudio2)）。`cfg.onLog` が設定されていれば警告・エラーを通知します。ターゲット行列（`SetTargetTransforms`）は単位行列にリセットされ、ターゲットスケジュール DAT は未設定の状態から始まります。
  - device / context が `nullptr`、`cfg.ffxiDir` が空・長すぎる、レンダラ初期化失敗、または同時に 2 個目の `EffectSystem` を初期化しようとした場合は `Result{ false, message }` を返します。
  - XAudio2 の初期化失敗は致命的ではありません。`cfg.onLog( Warning, "XAudio2 initialization failed; continuing without sound" )` を通知し、成功として無音で継続します。
  - 呼び出し元（通常は UI）スレッドを STA にするため、`Initialize` は音声初期化の前に `CoInitializeEx( NULL, COINIT_APARTMENTTHREADED )` を呼びます。これにより `InitSoundDS` 内の MTA 初期化は `RPC_E_CHANGED_MODE` で失敗し、XAudio2 はこの STA 上で動作します（MTA スレッド上ではシェルダイアログ等がブロックするため）。`Shutdown` では、`Initialize` がこのインスタンス自身で初期化を所有した場合（`CoInitializeEx` が成功した場合）にのみ `CoUninitialize` を呼びます（呼び出し元が既に別のモードで初期化済みの場合は呼びません）。
- `Shutdown`: 再生中の全エフェクトを破棄（音声のデコードスレッド停止を含む）→ ターゲットスケジュール DAT の解放 → ターゲット行列を単位行列へ戻す → テクスチャキャッシュ・XAudio2 解放 → 本インスタンスが初期化を所有していれば COM 解放（`CoUninitialize`）→ エフェクトレンダラ解放 → 一覧・内部状態クリアを行います。**device / context を解放する前に呼んでください。** エフェクト未再生・未初期化でも安全です。`Shutdown` 後に再度 `Initialize` できます。

### エフェクト一覧

```cpp
Result            LoadEffectList( const char* listPath );   // effect_renew.txt (UTF-8)
int               GetCategoryCount() const;
EffectCategoryInfo GetCategory( int index ) const;
int               GetEffectCount() const;
EffectEntryInfo   GetEffect( int index ) const;
```

- `LoadEffectList`: 既存の一覧をクリアしてから `listPath`（カレントディレクトリ基準のパス）を読み込みます。ファイル形式は[エフェクト一覧ファイル](#エフェクト一覧ファイル-effect_rewentxt)を参照。ファイルが開けない・空の場合は `Result{ false, message }` を返し、一覧は空になります。再生中のエフェクトはその場では解除されません（インスタンスは追加時の `effectIndex` を保持するため、一覧を差し替えた後に再読込すると別エフェクトになるか失敗します）。
- `GetCategory` / `GetEffect`: 範囲外のインデックスは既定初期化された値（`name` 等は空、`category = -1`、`first = count = 0`）を返します。
- 一覧の順序・カテゴリは `effect_renew.txt` の記述順をそのまま保持します。

### 複数インスタンス（再生・スケジュール）

```cpp
Result AddEffect( int effectIndex, EffectHandle* outHandle, std::string_view schedule = {} );
Result RestartEffect( EffectHandle handle );     // 同じ index / schedule で先頭から再生し直す
Result RestartAllEffects();                      // 全インスタンスを再構築（失敗分は除去）
Result SetEffectSchedule( EffectHandle handle, std::string_view schedule );
void   RemoveEffect( EffectHandle handle );
void   RemoveAllEffects();
std::vector<ActiveEffectInfo> GetActiveEffects() const;
std::vector<std::string> GetSchedules( EffectHandle handle ) const;  // 4 文字名、DAT 内の出現順
std::string GetSelectedSchedule( EffectHandle handle ) const;
```

- `AddEffect`: 指定エントリのエフェクトを新しいインスタンスとして追加します。
  - 未初期化（`"EffectSystem is not initialized"`）、`effectIndex` が範囲外（`"Effect index is out of range"`）、同時再生数が `kMaxActiveEffects` に達している（`"Maximum active effects reached"`）場合は `Result{ false, message }` を返し、何も追加しません。
  - `ffxiDir + entry.path` の DAT を読み込み、スケジュールを列挙して選択します。`schedule` が空なら既定スケジュールを選択します（`main` → `tgt*` / `trg*` / `trs*` / `tar*` のいずれか → 先頭）。`schedule` を指定する場合は 4 文字名で `GetSchedules( handle )` の結果と一致する必要があります。
  - DAT から読み込んだ type `0x20` のテクスチャチャンクはテクスチャキャッシュへ登録されます。
  - 失敗（DAT 読込失敗 `"Failed to load effect DAT: ..."`・スケジュール不一致 `"Schedule not found: ..."`・構築失敗 `"Failed to load effect: ..."`）時はインスタンスを追加せず `Result{ false, message }` を返します。他の再生中インスタンスには影響しません。
  - 成功時は `0` より大きいハンドルを割り当て、`outHandle` が `nullptr` でなければ書き出します（`outHandle` に `nullptr` を渡してもよい）。カテゴリ名から追従先 `targetIsPc` を決定します（「ターゲット行列」参照）。
- `SetEffectSchedule`: 指定ハンドルのインスタンスを同じ `effectIndex`・指定スケジュールで先頭から再ロードします（ハンドルは維持）。ハンドルが存在しない場合は `Result{ false, "Effect handle not found" }`。再読込に失敗した場合はそのインスタンスを除去し、`Result{ false, message }` を返します。
- `RestartEffect`: 指定ハンドルのインスタンスを現在の `effectIndex`・選択中スケジュールで先頭から再生し直します（UI の Reset に相当）。ハンドル不正時は `"Effect handle not found"`。再読込に失敗した場合はそのインスタンスを除去して失敗を返します。
- `RestartAllEffects`: 再生中の全インスタンスを生成順に再構築します（スケジュールは維持）。再構築に失敗したインスタンスは除去し、1 件でも失敗があれば最初のエラーを `Result{ false, message }` で返します（成功分は再構築済み）。再生中が 0 件なら成功（`ok = true`）を返します。
- `RemoveEffect`: 指定ハンドルのインスタンスを破棄します。存在しないハンドルなら何もしません。破棄に伴いそのエフェクトの音声も停止します。再生中が 0 件になった時点でテクスチャキャッシュ（および x64 版の内部ポインタテーブル）をクリアしますが、他のインスタンスのハンドルは無効化しません。
- `RemoveAllEffects`: 再生中の全インスタンスを破棄し、テクスチャキャッシュ・内部ポインタテーブル・共有デバッグログをクリアします。ターゲットスケジュール DAT とターゲット行列は保持します。何度呼んでも安全です。
- `GetActiveEffects`: 再生中のインスタンスを生成順に列挙したコピーを返します。0 件なら空です。
- `GetSchedules( handle )` / `GetSelectedSchedule( handle )`: 指定インスタンスの 4 文字スケジュール名一覧（DAT 内の出現順）と現在の選択スケジュールを返します。存在しないハンドルなら空文字列・空配列を返します。
- 各エフェクトは独立したタイムラインを持ち、1 回再生のタイムラインが終端に達すると新しいタイムライン命令の処理は止まり、残っているパーティクルを描画したまま表示されます（自動ループ・自動除去はしません）。最初から見直す場合は `RestartEffect` / `RestartAllEffects` を呼びます。
  - タイムライン終端（done）後も、既に生成されたグループ・サブエフェクト（op `0x3C` / `0x3B` で生成したサブスケジュールを含む）は毎フレーム更新を継続します。
- エフェクトの削除・再読込（`RemoveEffect` / `RemoveAllEffects` / `RestartEffect` / `RestartAllEffects` / `SetEffectSchedule`）では旧エフェクトが破棄されるため、そのエフェクトの音声も停止します。

### ターゲット行列（モデルへの追従）

```cpp
void SetTargetTransforms( const D3DXMATRIX& pcWorld, const D3DXMATRIX& npcWorld );
```

- `Render()` で各インスタンスに適用する描画ルート行列を設定します。既定（`Initialize` 直後）は両方単位行列です。
- 各インスタンスは `ActiveEffectInfo::targetIsPc` に応じて行列を選びます。
  - カテゴリ `アビリティー` / `アイテム` → `pcWorld`（PC モデルに追従）。
  - それ以外のカテゴリ（`-1` のカテゴリ外を含む）→ `npcWorld`（NPC モデルに追従）。
  - 判定は `effect_renew.txt` のカテゴリ名（ANSI / CP932）を UTF-16 に変換して `アビリティー` / `アイテム` と完全一致比較します。
- 行列は描画時に各パーティクルの行列へ乗算される描画ルート行列です。`0x3C` で生成したターゲットスケジュールのサブスケジュールツリー（その子孫を含む）には `pcWorld`、メインエフェクトと `0x03` / `0x3B` のサブスケジュールにはインスタンスのカテゴリ行列が適用されます。更新（シミュレーション）側の座標には影響しません。
- ホストは PC・NPC 両方の行列を毎フレーム渡します。モデルのルートに追従させる場合は `ModelInstance::GetWorldMatrix()`、ボーンに追従させる場合は `ModelInstance::GetBoneWorldMatrix( boneIndex, &m )` の結果を渡します。ボーン番号がそのモデルの範囲外なら Root（`GetWorldMatrix()`）にフォールバックしてください。対象モデルが無い側は単位行列を渡します。
- 同時表示の有無で処理は変わりません（NPC が原点にある単一表示でも NPC 向けエフェクトは NPC の Transform に追従し、PC 向けは PC に追従します）。

### ターゲットスケジュール DAT

```cpp
Result SetTargetScheduleDat( const char* relDatPath );
```

AltanaView の "Play target's schedules" 相当の機能です。タイムライン命令 op `0x3C`（例: Cure の `shwh`）は、対象モデルのベース DAT にある type-7 スケジュールを優先して参照します（見つからなければ共有 DAT）。この参照先在を設定します。

- **常時有効**: エフェクト（およびサブスケジュール）の `targetScheduleEnabled` は常に `true` で、公開トグルはありません。AltanaView の "Play target's schedules" チェック ON と同じ挙動です。
- **op `0x3C` の解決順**:
  1. ターゲットスケジュール DAT（`SetTargetScheduleDat` で設定した DAT）の type-7 チャンクから id を検索。
  2. 見つからなければ共有 DAT（`ROM\0\0.DAT`）の type-7 チャンクから検索。
  3. どちらにも無ければ no-op（デバッグログに初回のみ not found を記録）。
  - ターゲット DAT 未設定時は 2 のみを検索します。
  - 見つかった場合はそのファイルを参照元としてサブスケジュールを生成し、親タイムラインは終端（done）として残りの命令を実行せず、以降はサブスケジュールが進行します（親 done 後もサブは毎フレーム更新されます）。サブスケジュール内の op `0x03` も、サブの参照元ファイル（ターゲット DAT または共有 DAT）→ 共有 DAT の順で解決されます。
  - ターゲット DAT の type `0x20` テクスチャチャンクはテクスチャキャッシュへ登録されます。要素のテクスチャは、その要素の参照元ファイル → ターゲット DAT → 共有 DAT の順で解決されます。
- **`relDatPath`**: `EngineConfig::ffxiDir` 基準の相対 DAT パス（例: `ROM\32\58.DAT`）。通常は PC モデルのベース DAT を `ModelAsset::GetBaseDatPath()` で取得して渡します（PC はレースのベースモデル DAT、NPC は本体 DAT）。
- `NULL` / 空文字列: ターゲットスケジュール DAT を解除します。**先に再生中の全エフェクトを解除します**（サブスケジュールが旧 DAT のポインタを保持するため）。解除後は `0x3C` は共有 DAT のみ参照します。解除・載せ替えは成功（`ok = true`）を返します。
- 同じパスがすでに読み込み済みの場合: 何もせず成功を返します（再生中のエフェクトは維持されます）。
- 異なるパスへ変更する場合: 旧 DAT を参照するサブスケジュールが残らないよう、**先に再生中の全エフェクトを解除してから**新しい DAT を読み込みます。読み込み後はパスを保持します。
- 読み込み失敗時（ファイルが開けない・type-7 チャンクが無い等）: ターゲット DAT を解放し、`cfg.onLog( Warning, "Failed to load target schedule DAT: ..." )` を通知して `Result{ false, message }` を返します。`0x3C` は共有 DAT のみ参照する状態（共有にも無ければ no-op）となり、エフェクト本体は通常どおり再生できます。
- 未初期化時は `Result{ false, "EffectSystem is not initialized" }` を返します。
- ホストは PC モデルの読み込み成功時・PC モデル再読込成功後に `SetTargetScheduleDat( pcAsset->GetBaseDatPath().c_str() )` を呼んでください。
- **ターゲットスケジュール開始イベント**: op `0x3C` でサブスケジュールの生成に成功したとき、エンジンは 4 文字のスケジュール名（例: `"shwh"`）を内部コールバックで記録します。ホストは `Update()` の後に `TakeTargetScheduleEvents()` を呼び、前回の呼び出し以降に開始された名前の一覧（開始順）を取得・クリアできます。解決に失敗した場合や `targetScheduleEnabled` が無効な場合は記録されません。ModelTest はこのイベントを受けて PC モデルの同名スケジュールを非ループで 1 回再生します（AltanaView と同じく最終ポーズを保持）。

### 更新・描画

```cpp
void SetViewProj( const D3DXMATRIX& view, const D3DXMATRIX& proj );
void Update( float dtSeconds );
void Render();
std::vector<std::string> TakeTargetScheduleEvents();
const char* GetDebugLog() const;
```

- `SetViewProj`: ホストの右手系 view / proj 行列（ModelTest と同一のもの）を設定します。ビルボードやカメラ前方ベクトルの計算に使われるため、**毎フレーム `Update` より前に呼んでください。**
- `Update( dtSeconds )`: 再生中の各インスタンスを独立に進めます。インスタンスごとに内部で 1/60 秒固定ステップを積算し、最大 4 ステップまで更新します（4 ステップに達した場合は余り時間を破棄してスパイラルを防止）。未初期化・再生中 0 件のときは何もしません。
- `Render()`: 現在バインドされている RTV / DSV / ビューポートへ、再生中のエフェクトを生成順に描画します。各インスタンスの描画前に、`targetIsPc` に応じて `pcWorld` / `npcWorld` を描画ルート行列として設定し、ループ後に単位行列へ戻します。クリアやビューポート変更は行いません。グループ描画の前後でパイプライン状態を保存・復元するため、前後のモデル描画や次フレームに影響しません。未初期化・再生中 0 件のときは何もしません。
  - 深度テストはホストの深度バッファを共有するため、モデルとの前後関係が正しく描画されます。
  - モデル・床影の後に呼んでください（`AppRenderer` ではエフェクトパスのコールバックとして呼ばれます）。
- `TakeTargetScheduleEvents()`: 前回の呼び出し以降に op `0x3C` が開始したターゲットスケジュール名（4 文字、例: `"shwh"`）を開始順に返し、キューをクリアします。`Update()` の後にメインスレッドから呼んでください（スレッドセーフではありません）。返却対象は `Update()` で処理されたイベントのみで、`Shutdown()` / `RemoveAllEffects()` でもキューはクリアされます。
- `GetDebugLog()`: エンジン内部のデバッグログ（ASCII）へのポインタ。全インスタンスで共有され、`RemoveAllEffects()`（および `Shutdown()`）でクリアされます。`AddEffect` ごとにはクリアされません。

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
- 複数のエフェクトを同時再生している場合、各インスタンスの音声は XAudio2 の複数ボイスで同時に再生されます。
- XAudio2 の初期化に失敗した場合（音声デバイスなし等）は `cfg.onLog` に `Warning` を通知するだけで、`Initialize` は成功し無音のまま動作を継続します。
- 音声ファイルは `EngineConfig::ffxiDir` 配下から解決されます。該当ファイルが見つからない場合は無音です（エラーにしません）。
- `RemoveEffect` / `RemoveAllEffects` / `RestartEffect` / `RestartAllEffects` / `SetEffectSchedule` / `SetTargetScheduleDat`（パス変更・解除）では旧エフェクトが破棄されるため、その音声も停止します。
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
- カテゴリ名はエフェクトの追従先の判定にも使われます。`アビリティー` と `アイテム` のカテゴリ（完全一致）は PC、それ以外のカテゴリは NPC に追従します。

---

## 制約・注意点

- **単一インスタンス**: エンジンがプロセス全体のグローバル状態を使うため、同時に存在して `Initialize` できる `EffectSystem` はプロセス内で 1 個だけです（`Shutdown` 前の 2 個目の `Initialize` は失敗します）。`Shutdown` 後の再 `Initialize` は可能です。
- **メインスレッドのみ**: UI / D3D スレッド（単一スレッド）から呼び出してください。スレッドセーフではありません。
- **device / context の所有権**: device / context はホストが所有し、`Initialize` から `Shutdown` まで有効である必要があります。`Shutdown` は device / context の解放前・レンダラの `Shutdown` 前に呼んでください（ModelTest では `effects->Shutdown()` → `effects.reset()` → `renderer.Shutdown()` の順）。
- **描画先**: `Render()` は呼び出し時点でバインドされている RTV / DSV / ビューポートを使います。スワップチェーンやテクスチャは作成しません。MSAA 4x の RTV と深度バッファ（D24S8）を共有して描画できます。
- **同時再生数**: 1 つの `EffectSystem` で最大 `kMaxActiveEffects`（8）件を同時再生できます。上限を超える `AddEffect` は失敗します。
- **配置と追従**: 既定の描画ルート行列は単位行列（ワールド原点）です。ホストが `SetTargetTransforms` で PC / NPC の行列を渡すことで、カテゴリに応じて各モデルの Transform（またはボーン行列）へ追従します。エフェクト DAT 自体にボーン指定は無いため、ボーン追従はホストが選んだボーン行列を渡す方式です。
- **ターゲットスケジュール**: 常時有効です。PC ベースモデル DAT にのみ存在するスケジュール（`shwh` 等）を再生するには `SetTargetScheduleDat` で PC ベース DAT を設定する必要があります（未設定時は共有 DAT のみ参照）。
- **DAT 解決**: エフェクト DAT とターゲットスケジュール DAT は `EngineConfig::ffxiDir` 基準で解決します。`meshRedirectPath` / `texRedirectPath` はモデル用のため適用しません。`ffxiDir` は空にできません。
- **記述の文字列**: 一覧のカテゴリ名・表示名は ANSI（CP932）です。
- **4面図・影**: シャドウパスや 4面図（`SaveOrthographicViews`）にエフェクトは含まれません。
- **時間進行**: 更新は 1/60 秒固定ステップです（Palladium 単体版と同じ時間進行）。1 回再生の末尾で自動ループしません。
- **その他の非ゴール**: 音量・ミュート UI、エフェクト DAT 内でのパーティクル単位のボーン割当（DAT に骨指定・名前が無いため）は対象外です。

---

## ホスト統合例

`AppRenderer` を使う DX11 ホストでの最小構成です（ModelTest の `src/app/WinMain.cpp` と同じ流れ）。

```cpp
#include <memory>
#include <string>
#include <vector>
#include <ewhm/Effect.h>
#include "app/render/AppRenderer.h"

struct Host {
    ewhm::EngineConfig cfg;          // ffxiDir 等を設定済みであること
    app::AppRenderer    renderer;
    std::unique_ptr<ewhm::EffectSystem> effects;
    ewhm::ModelInstance* pcInst = nullptr;    // 対象モデル（無ければ nullptr）
    ewhm::ModelInstance* npcInst = nullptr;
    int effectBoneIndex = -1;                 // -1: Root (Transform)、0 以上: ボーン番号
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

    // ターゲットスケジュール DAT は PC ベースモデル DAT を設定する
    // （失敗時は警告ログ済み。0x3C は共有 DAT のみ参照になる）
    if ( host.pcInst && host.pcInst->GetAsset() ) {
        host.effects->SetTargetScheduleDat(
            host.pcInst->GetAsset()->GetBaseDatPath().c_str() );
    }

    // モデル・床影の後に effects->Render() を呼んでもらう
    host.renderer.SetEffectPass(
        [&host]( ID3D11DeviceContext*, const D3DXMATRIX&, const D3DXMATRIX& ) {
            if ( host.effects ) host.effects->Render();
        } );
}

// PC モデルを再読込したとき（種族・装備変更）
void OnPcReloaded( Host& host )
{
    if ( !host.effects || !host.pcInst ) return;
    // ベース DAT のパスが変わる場合、SetTargetScheduleDat 内で
    // 再生中のエフェクトが全解除されるので、UI の選択状態も解除する
    host.effects->SetTargetScheduleDat(
        host.pcInst->GetAsset()->GetBaseDatPath().c_str() );
}

// Effect タブの複数選択: 選択行の集合 = 再生中のインスタンス集合
// selectedIndices は GetEffect の番号（一覧順）。最大 kMaxActiveEffects 件。
void SyncSelection( Host& host, const std::vector<int>& selectedIndices )
{
    if ( !host.effects ) return;

    // 選択解除された行のインスタンスを除去
    const std::vector<ewhm::ActiveEffectInfo> active = host.effects->GetActiveEffects();
    for ( const ewhm::ActiveEffectInfo& info : active ) {
        bool keep = false;
        for ( int index : selectedIndices ) {
            if ( index == info.effectIndex ) { keep = true; break; }
        }
        if ( !keep ) host.effects->RemoveEffect( info.handle );
    }

    // 新しく選択された行を追加（失敗時は r.message をステータス表示し、その行を選択解除）
    std::vector<ewhm::ActiveEffectInfo> current = host.effects->GetActiveEffects();
    for ( int index : selectedIndices ) {
        bool loaded = false;
        for ( const ewhm::ActiveEffectInfo& info : current ) {
            if ( info.effectIndex == index ) { loaded = true; break; }
        }
        if ( loaded ) continue;
        ewhm::EffectHandle handle = 0;
        ewhm::Result r = host.effects->AddEffect( index, &handle );   // 既定スケジュール
        if ( r.ok ) {
            ewhm::ActiveEffectInfo info;
            info.handle = handle;
            info.effectIndex = index;
            current.push_back( info );
        } else {
            // 上限超過 ("Maximum active effects reached")・読込失敗など。画面更新で選択解除
        }
    }
}

// Schedule コンボ変更: フォーカス行のハンドルに対して呼ぶ
void ChangeSchedule( Host& host, ewhm::EffectHandle handle, std::string_view schedule )
{
    if ( !host.effects || handle == 0 ) return;
    ewhm::Result r = host.effects->SetEffectSchedule( handle, schedule );
    // 失敗時はそのインスタンスが除去されるため、該当行を選択解除して r.message を表示
}

// Reset ボタン: 再生中の全エフェクトを先頭から再生し直す
void ResetEffects( Host& host )
{
    if ( host.effects ) host.effects->RestartAllEffects();
}

// 停止ボタン: 全エフェクトを解除する
void StopEffects( Host& host )
{
    if ( host.effects ) host.effects->RemoveAllEffects();
}

// 毎フレーム
void Frame( Host& host, ewhm::Scene& scene, double dt, const float clearColor[4] )
{
    scene.Update( dt );

    // 追従先の描画ルート行列を PC / NPC それぞれについて計算する
    // （ボーン番号が範囲外なら Root = インスタンス Transform にフォールバック）
    D3DXMATRIX pcTarget, npcTarget;
    D3DXMatrixIdentity( &pcTarget );
    D3DXMatrixIdentity( &npcTarget );
    if ( host.pcInst ) {
        if ( host.effectBoneIndex < 0 ||
             !host.pcInst->GetBoneWorldMatrix( host.effectBoneIndex, &pcTarget ) )
            pcTarget = host.pcInst->GetWorldMatrix();
    }
    if ( host.npcInst ) {
        if ( host.effectBoneIndex < 0 ||
             !host.npcInst->GetBoneWorldMatrix( host.effectBoneIndex, &npcTarget ) )
            npcTarget = host.npcInst->GetWorldMatrix();
    }

    // 更新前にレンダラと同じ view / proj を渡す
    D3DXMATRIX view, proj;
    host.renderer.GetViewProj( &view, &proj );
    if ( host.effects ) {
        host.effects->SetTargetTransforms( pcTarget, npcTarget );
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

一覧から選択肢を作る場合は `GetCategoryCount()` / `GetCategory()` / `GetEffectCount()` / `GetEffect()` を使います。再生中の一覧は `GetActiveEffects()` で取得し、`AddEffect` / `RemoveEffect` で選択集合と同期します。フォーカス行のスケジュールは `GetSchedules( handle )` で列挙し、`SetEffectSchedule( handle, schedule )` で切り替えます。Reset ボタンでは `RestartAllEffects()`、停止ボタンでは `RemoveAllEffects()` を呼びます。カテゴリの切り替え時は選択集合をリセットするため `RemoveAllEffects()` を呼びます（v1 の挙動変更）。

---

## エラー処理のまとめ

| 状況 | 挙動 |
|---|---|
| `Initialize` 失敗（2 重初期化・null device/context・`ffxiDir` 不正・レンダラ初期化失敗） | `Result{ false, message }` を返し、未初期化のまま |
| XAudio2 初期化失敗 | `cfg.onLog( Warning, ... )` のみ。`Initialize` は成功し無音で継続 |
| `LoadEffectList` 失敗（ファイルなし・空） | `Result{ false, message }`。一覧は空 |
| `AddEffect` 失敗（未初期化・範囲外・上限 8 件・DAT 読込失敗・スケジュール不一致・構築失敗） | 何も追加せず `Result{ false, message }` を返す。他の再生中インスタンスは継続 |
| `SetEffectSchedule` / `RestartEffect` のハンドル不正 | `Result{ false, "Effect handle not found" }` を返す（他インスタンスは継続） |
| `SetEffectSchedule` / `RestartEffect` の再読込失敗 | 対象インスタンスを除去して `Result{ false, message }` を返す |
| `RestartAllEffects` で一部失敗 | 失敗したインスタンスを除去し、最初のエラーを `Result{ false, message }` で返す（成功分は再構築済み） |
| `RemoveEffect` のハンドル不正 | 何もしない |
| `SetTargetScheduleDat` 未初期化 | `Result{ false, "EffectSystem is not initialized" }` |
| `SetTargetScheduleDat` 読込失敗 | `cfg.onLog( Warning, ... )` と `Result{ false, message }`。ターゲットスケジュール無効（`0x3C` は共有 DAT のみ参照し、無ければ no-op）。エフェクト本体は通常再生。パス変更時は事前に全アクティブ解除済み |
| `SetTargetScheduleDat` でパス変更・空/NULL | 再生中の全エフェクトを解除してから切り替え（空/NULL は解除のみで成功） |
| `0x3C` の id がターゲット DAT・共有 DAT に無い | デバッグログに初回のみ not found を記録し no-op |
| 範囲外の `GetCategory` / `GetEffect` | 既定値（空文字列・`category = -1` 等）を返す |
| 存在しないハンドルの `GetSchedules` / `GetSelectedSchedule` | 空配列 / 空文字列を返す |
| 未初期化時の `Update` / `Render` | 何もしない |
| 音声ファイルなし | 無音で継続（エラーにしない） |
