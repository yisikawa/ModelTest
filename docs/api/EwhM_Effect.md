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

第3段階（モデル別・Schedule 別エフェクト事前生成）で以下に対応しました。

- **モデルスケジュールエフェクト**: PC／NPC モデルのベース DAT の type-7 Schedule を再生する専用スロット（PC 用／NPC 用の 2 スロット）と、その事前生成カタログ（`ScheduleEffectEntryInfo`）を追加しました。Effect タブの一覧・インスタンスとは独立して動作します。
- **対象モデル別変換コンテキスト**: 対象モデルのベース DAT の type-0x29 ボーンチャンクから Altana 変換テーブルと外部値を読み込み、ホストが毎フレーム渡す現在ポーズのモデル空間ボーン行列をスロットとして使います（`SetTargetModelDat` / `SetTargetBoneMatrices`）。黒魔法ファイア等の魔法本体が対象モデルの胴ボーン基準の位置から発生します。未設定時は従来の組み込み既定 `'tar '` コンテキストへフォールバックします。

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

### `struct ScheduleEffectEntryInfo`

モデルスケジュールエフェクト用カタログの 1 エントリ（モデルのベース DAT + 4 文字 Schedule 名）。

| フィールド | 型 | 既定値 | 内容 |
|---|---|---|---|
| `baseDat` | `std::string` | — | `ffxiDir` 相対のモデルベース DAT パス（例: `ROM\27\82.DAT`） |
| `schedule` | `std::string` | — | 4 文字の Schedule 名（例: `shwh`） |
| `effectPlayable` | `bool` | `false` | 可視エフェクト内容があるか（カタログ上は `0` / `1`） |
| `durationMs` | `int` | `0` | エフェクトの尺（ミリ秒。`frames * 1000 / 60`） |
| `frames` | `int` | `0` | 尺のフレーム数（60 fps 換算、上限 600） |
| `textureCount` | `int` | `0` | スケジュールを読む DAT（`sourceDat`、空なら `baseDat`）内の type `0x20` テクスチャチャンク数 |
| `subChunks` | `std::string` | — | 解決した `0x03` / `0x3B` / `0x3C` / `0x57` 参照の `NAME@REL_DAT` を出現順（重複除去）にカンマ連結した文字列（`0x57` はモデル Schedule の own-file 解決） |
| `sourceDat` | `std::string` | — | スケジュールチャンクを読む DAT（`ffxiDir` 相対）。空なら `baseDat` を読む。PC `(Battle)` 専用 Schedule は `ROM\10\0.DAT` |
| `displayName` | `std::string` | — | 表示名（モデル名 + Schedule 名、UTF-8） |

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

エフェクトの読み込み・スケジュール選択・毎フレームの更新・描画・音声再生を担当します。Effect タブ向けのインスタンスとして最大 `kMaxActiveEffects` 個のエフェクトを独立に同時再生できます（これとは別にモデルスケジュールエフェクト用の PC／NPC スロットを 2 つ保持します）。コピー不可です。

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
- `Shutdown`: 再生中の全エフェクト（Effect タブのインスタンスと PC／NPC スケジュールスロット）を破棄（音声のデコードスレッド停止を含む）→ ターゲットスケジュール DAT と対象モデル変換コンテキスト DAT の解放 → ターゲット行列を単位行列へ戻す → テクスチャキャッシュ・XAudio2 解放 → 本インスタンスが初期化を所有していれば COM 解放（`CoUninitialize`）→ エフェクトレンダラ解放 → 一覧・内部状態クリアを行います。**device / context を解放する前に呼んでください。** エフェクト未再生・未初期化でも安全です。`Shutdown` 後に再度 `Initialize` できます。`Shutdown` では Effect タブの一覧（`effect_renew.txt`）はクリアされますが、スケジュールエフェクトカタログ（`LoadScheduleEffectList` / `AppendScheduleEffectList` で読み込んだ内容）はクリアされず、`Shutdown` → `Initialize` をやり直しても保持されます（変更する場合は明示的に再読み込みしてください）。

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
- `RestartEffect`: 指定ハンドルのインスタンスを現在の `effectIndex`・選択中スケジュールで先頭から再生し直します。ハンドル不正時は `"Effect handle not found"`。再読込に失敗した場合はそのインスタンスを除去して失敗を返します。
- `RestartAllEffects`: 再生中の全インスタンスを生成順に再構築します（スケジュールは維持）。再構築に失敗したインスタンスは除去し、1 件でも失敗があれば最初のエラーを `Result{ false, message }` で返します（成功分は再構築済み）。再生中が 0 件なら成功（`ok = true`）を返します。
- `RemoveEffect`: 指定ハンドルのインスタンスを破棄します。存在しないハンドルなら何もしません。破棄に伴いそのエフェクトの音声も停止します。再生中が 0 件になった時点でテクスチャキャッシュ（および x64 版の内部ポインタテーブル）をクリアしますが、他のインスタンスのハンドルは無効化しません。
- `RemoveAllEffects`: 再生中の全インスタンスを破棄し、テクスチャキャッシュ・内部ポインタテーブル・共有デバッグログをクリアします（PC／NPC スケジュールスロットは停止せず、スロットが再生中ならテクスチャキャッシュ等も保持します）。ターゲットスケジュール DAT とターゲット行列は保持します。何度呼んでも安全です。
- `GetActiveEffects`: 再生中のインスタンスを生成順に列挙したコピーを返します。0 件なら空です。
- `GetSchedules( handle )` / `GetSelectedSchedule( handle )`: 指定インスタンスの 4 文字スケジュール名一覧（DAT 内の出現順）と現在の選択スケジュールを返します。存在しないハンドルなら空文字列・空配列を返します。
- 各エフェクトは独立したタイムラインを持ち、1 回再生のタイムラインが終端に達すると新しいタイムライン命令の処理は止まり、残っているパーティクルを描画したまま表示されます（自動ループ・自動除去はしません）。最初から見直す場合は `RestartEffect` / `RestartAllEffects` を呼びます。
  - タイムライン終端（done）後も、既に生成されたグループ・サブエフェクト（op `0x3C` / `0x3B` で生成したサブスケジュールを含む）は毎フレーム更新を継続します。
- エフェクトの削除・再読込（`RemoveEffect` / `RemoveAllEffects` / `RestartEffect` / `RestartAllEffects` / `SetEffectSchedule`）では旧エフェクトが破棄されるため、そのエフェクトの音声も停止します。

### モデルスケジュールエフェクト（PC／NPC スロット）

モデルのベース DAT の type-7 Schedule（PC／NPC タブの Schedule コンボに表示されるもの）を、モーションと一緒に再生するための API です。カタログの対象は PC では (Basic)（`MotionSet::Default`）の表示 Schedule のみで、PC タブで他のスケジュール種別（(Battle) / (Emote) / (WS)）に切り替えると追加表示される Schedule はカタログ対象外（再生してもモーションのみ）です。NPC は `MotionSet::Default` のみです。Effect タブの一覧（`effect_renew.txt`）・ハンドル・インスタンスとは独立した、事前生成カタログと PC／NPC 2 スロットで構成されます。

```cpp
// カタログ（effect_renew.txt の一覧とは別管理）
Result LoadScheduleEffectList( const char* listPath );
Result AppendScheduleEffectList( const char* listPath );
int    GetScheduleEffectCount() const;
ScheduleEffectEntryInfo GetScheduleEffect( int index ) const;
int    FindScheduleEffect( const char* baseDatRelPath, const char* schedule4 ) const;

// 再生（PC 用／NPC 用の 2 スロット）
Result StartScheduleEffect( const char* baseDatRelPath, const char* schedule4, bool targetIsPc );
void   StopScheduleEffect( bool targetIsPc );
```

- **カタログの読み込み**: カタログの形式は後述の「スケジュールエフェクトカタログ」を参照。カタログは Effect タブの一覧（`LoadEffectList`）とは独立しており、`LoadEffectList` や `Shutdown` ではクリアされません。
  - `LoadScheduleEffectList`: 既存のカタログをクリアしてから `listPath`（カレントディレクトリ基準のパス）を読み込みます。空パス（`"Schedule effect list path is empty"`）、ファイルが開けない（`"Failed to open schedule effect list: <path>"`）、読み込み失敗（`"Failed to read schedule effect list: <path>"`）、空ファイル・BOM のみ（`"Schedule effect list is empty: <path>"`）の場合は `Result{ false, message }` を返し、カタログは空になります。
  - `AppendScheduleEffectList`: 既存のカタログを保持したまま追記します。空パス（`"Schedule effect list path is empty"`）、ファイルが開けない（`"Failed to open schedule effect list: <path>"`）、読み込み失敗（`"Failed to read schedule effect list: <path>"`）、有効なエントリが 0 件（`"Schedule effect list has no entries: <path>"`）の場合は `Result{ false, message }` を返し、既存のカタログは変更しません。ModelTest は起動時に `pc_schedules.txt` → `npc_schedules.txt` の順で追記します。
  - `GetScheduleEffectCount` / `GetScheduleEffect`: カタログの件数と `index` 番目のエントリ（読み込んだファイル順）を返します。範囲外のインデックスは既定初期化値（空文字列、`effectPlayable = false`、数値は `0`）を返します。
  - `FindScheduleEffect`: `baseDatRelPath` と 4 文字の `schedule4` に一致する最初のエントリ番号を返します。`baseDatRelPath` は `/` を `\` と同一視して大文字小文字を区別せず比較し、`schedule4` は 4 文字完全一致です。見つからない場合・`schedule4` が NULL または 4 文字でない場合は `-1` を返します。
- **再生（`StartScheduleEffect`）**: `targetIsPc = true` なら PC スロット、`false` なら NPC スロットに再生を開始します。検証を通過した場合は、同じスロットで再生中のエフェクトを停止して新しいエフェクトに置き換えます。別スロットと Effect タブのインスタンスには影響しません。検証失敗時はスロットを変更しません（カタログ非掲載・エフェクトなしへ切り替えるときに旧エフェクトを残さないため、呼び出し側で先に `StopScheduleEffect` を呼んでください。ModelTest は切替時に Stop してから Start します）。
  - 検証順とエラー（この段階の失敗ではスロットを変更しません）:
    1. 未初期化 → `"EffectSystem is not initialized"`
    2. カタログに該当なし → `"Schedule effect not found: <baseDat> <schedule>"`
    3. `effectPlayable == false` → `"Schedule effect has no visible effect: <schedule>"`
  - 上記を通過すると、対象スロットを停止してから `ffxiDir + (sourceDat が空なら baseDat、それ以外は sourceDat)` を直接読み込み（ゲームデータを複製せずに参照）、`schedule4`（4CC）の type-7 チャンクを構築します。`sourceDat` は PC `(Battle)` 専用 Schedule（例: `ati0` の音声 `skaz`）で共通 `ROM\10\0.DAT` を参照するための列です。DAT 内の type `0x20` テクスチャチャンクは Effect タブと同じ規則でテクスチャキャッシュへ登録されます。DAT 読込失敗・チャンク構築失敗時は対象スロットを停止したまま `"Failed to load schedule effect: <DAT> <schedule>"` を返します（読込失敗時は `<DAT>` が `sourceDat`、チャンク構築失敗時は `baseDat`）。
  - 成功時は先頭から再生します。スロットの `Effect` は `targetScheduleOwnFile = true` で構築され、タイムラインの op `0x3C`（例: モデル Schedule 内の入れ子ターゲットスケジュール）は**まず自モデルのベース DAT の type-7 → 共有 `ROM\0\0.DAT` の type-7 の順で解決し、どちらにも無い場合のみ `SetTargetScheduleDat` で設定されたターゲットスケジュール DAT を参照し、それでも無ければ no-op** です（ターゲットスケジュール DAT が未設定なら共有のみ。通常は自モデル DAT か共有 DAT で解決されるため Effect タブの設定には影響されません）。`CreateSubSchedule` で生成した子（`0x03` / `0x3B` / `0x3C`）にも同じ解決モードと参照元ファイルコンテキストが継承されます。解決できない場合は no-op です（デバッグログに初回のみ not found）。
    また op `0x57` も `targetScheduleOwnFile = true` では `0x03` と同様にタイムラインを継続したままサブスケジュールを生成します。探索順は `e->file`（モデルのベース DAT または `sourceDat`）の type-7 → PC モデル Schedule（`targetIsPc = true`）のときは `SetScheduleContextDats` で設定したコンテキスト DAT（PC のロード済みパーツ／武器 DAT）の type-7 → 共有 `ROM\0\0.DAT` です（例: NPC `ati0` の `0x57 skaz` → モデル DAT 内の type-7 `skaz` → `0x0A skaz` → type-`0x3D` チャンクの soundNo で発音。PC `gur1` の `0x57 sdam` はロード済み胴 DAT 等から解決）。Effect タブ（`targetScheduleOwnFile = false`）の `0x57` は従来どおり `worldContext` のみを参照します。
  - スロットのエフェクトも Effect タブと同じく 1 回再生のタイムライン終端で新しい命令の処理を止め、自動ループ・自動除去はしません（残ったパーティクルとサブスケジュールは更新を継続します）。
- **停止（`StopScheduleEffect`）**: 指定スロットのエフェクトを破棄します（`targetIsPc` の意味は `StartScheduleEffect` と同じ）。破棄に伴いその音声も停止します。未初期化・再生中 0 件でも安全です（何もしません）。
- **Effect タブとの独立性**: スロットは Effect タブのインスタンスとは別管理です。
  - `GetActiveEffects` / `GetSchedules` / `GetSelectedSchedule` には現れず、`kMaxActiveEffects`（8 件）の同時再生数にも数えません。
  - `RemoveEffect` / `RemoveAllEffects` / `RestartEffect` / `RestartAllEffects` / `SetEffectSchedule` や、カテゴリ変更（ModelTest の `RemoveAllEffects()`）では停止しません。
  - `SetTargetScheduleDat`（パス変更・解除）でも停止しません。
  - `Shutdown` ですべて停止・破棄されます。
  - `Update( dtSeconds )` は Effect タブのインスタンスと同じ 1/60 秒固定ステップで PC／NPC スロットも進めます。`Render()` は Effect タブのインスタンスを生成順に描画した後、PC スロット → NPC スロットの順に描画します。
- **追従行列**: PC スロット（`targetIsPc = true`）は `SetTargetTransforms` の `pcWorld`、NPC スロット（`false`）は `npcWorld` を描画ルート行列に使います。スロット内の `0x3C` サブスケジュールツリー（`targetUsesPc`）も含め、常にスロットの行列を使います（NPC モデル Schedule 内の `0x3C` サブツリーも NPC の行列）。API にカテゴリ判定はありません。ホストはスロットに対応するモデルの行列を渡します（任意の行列を渡せます。ボーン追従させたい場合は `ModelInstance::GetBoneWorldMatrix` の結果を渡し、範囲外なら Root にフォールバックしてください）。ModelTest は Effect タブの Bone コンボを廃止し、PC／NPC それぞれのモデルのルート Transform（`ModelInstance::GetWorldMatrix()`）を `SetTargetTransforms` に渡します。Effect タブのエフェクトだけでなく PC／NPC スロットのモデル Schedule エフェクトも同じ行列に追従します。
- **変換コンテキスト**: スロットのエフェクトも、PC スロットは PC の、NPC スロットは NPC の対象モデル別変換コンテキスト（`SetTargetModelDat` / `SetTargetBoneMatrices`）を使います。スロット内の `0x3C` サブスケジュールツリーもスロット側のコンテキストを維持します（Effect タブの 0x3C サブが PC コンテキストへ切り替わるのとは異なります）。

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

### 対象モデル別変換コンテキスト（胴ボーン発生位置）

```cpp
Result SetTargetModelDat( bool targetIsPc, const char* relDatPath );
void   SetTargetBoneMatrices( bool targetIsPc, const D3DXMATRIX* boneModelMatrices, int boneCount );
```

FFXI エフェクトのグループ変換（グループ発生位置の基準行列）は、AltanaView の変換コンテキスト（128 エントリの変換テーブル + 外部値 + モデル空間ボーン行列スロット）で決まります。このコンテキストを PC / NPC の対象モデルごとに設定する API です。黒魔法ファイア等の魔法本体グループが、従来の固定 Taru オフセット／足元ではなく対象モデルの胴ボーン基準の位置から発生します。

- **`SetTargetModelDat( targetIsPc, relDatPath )`**: 対象モデル（`targetIsPc = true` なら PC、`false` なら NPC）の変換用モデルベース DAT を `ffxiDir` 基準の相対パスで設定します。DAT 内の最初の type-0x29 ボーンチャンク（`chunk+0x12` の u16 ボーン数、`chunk+0x18 + count*0x1e` の 128 × 0x1a バイト変換テーブル、`table+0xD00` の float 外部値）からテーブルと外部値を取得します。
  - `NULL` / 空文字列: その側の設定を解除し、成功（`ok = true`）を返します。
  - 同じパスがすでに読み込み済み: 何もせず成功を返します。
  - 読み込み失敗（ファイルが開けない、type-0x29 チャンクが無い・サイズ不足等）: その側の設定を解除し、`cfg.onLog( Warning, "Failed to load target model DAT for transform context: ..." )` を通知して `Result{ false, message }` を返します。エフェクト本体は通常どおり再生できます。
  - 未初期化時は `Result{ false, "EffectSystem is not initialized" }` を返します。
  - 読み込み時にスロットは変更しません（スロットは `SetTargetBoneMatrices` で設定します）。`Shutdown` で両側とも解除されます。
- **`SetTargetBoneMatrices( targetIsPc, boneModelMatrices, boneCount )`**: 対象モデルの現在ポーズのモデル空間ボーン行列（`ModelInstance::GetBoneModelMatrices` の結果。インスタンスのワールド変換は含まない）をボーン番号順に設定します。`boneCount` は 0〜128 にクランプされ、`boneModelMatrices` が `NULL` または `boneCount <= 0` ならスロットを 0 にします。`Update()` の前に毎フレーム呼んでください。未初期化時は何もしません。
- **フォールバック**: その側のモデル DAT が未読込、またはスロットが 0（ボーン行列未設定）の間、グループ変換は既存の組み込み既定 `'tar '` コンテキスト（Taru 93 ボーン、外部値 -1.04）へフォールバックします。準備済みでスロット番号が範囲外の場合は既定へは戻さず、単位変換になります。
- **参照する対象側**:
  - Effect タブのインスタンス: カテゴリ「アビリティー」「アイテム」（`targetIsPc = true`）は PC コンテキスト、それ以外は NPC コンテキストを使います。
  - Effect タブの op `0x3C` で生成したターゲットスケジュールのサブスケジュールツリー: 描画行列と同じく PC 対象の行動として **PC コンテキスト** を使います（その子孫の `0x03` / `0x57` / `0x3B` も継承します）。
  - モデルスケジュールエフェクトの PC／NPC スロット（`StartScheduleEffect`）: 各スロットの側（PC スロット → PC、NPC スロット → NPC）のコンテキストを使い、スロット内の `0x3C` サブスケジュールツリーも同じ側のコンテキストを維持します。
- ModelTest は起動時・PC／NPC アセット再読込時に `SetTargetModelDat` を設定し、毎フレーム `ModelInstance::GetBoneModelMatrices` の結果を `SetTargetBoneMatrices` へ渡します。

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
  - 見つかった場合はそのファイルを参照元としてサブスケジュールを生成します。Effect タブのエフェクト（`targetScheduleOwnFile = false`）では親タイムラインを保留し（`targetScheduleHoldPending`）、続く命令（本体パーティクルのグループ生成やサブスケジュール）はホストが `ResolveTargetScheduleHolds( delaySeconds )` を呼ぶまで実行しません（例: ファイアは `0x3C shbk` の後に炎グループを生成し、ケアルは `0x3C shwh` の後に `tgt0` サブスケジュールを生成します。保留中も `0x3C` のターゲットスケジュール等の既存グループ・サブスケジュールは更新を続けます）。Effect タブの `0x3C` サブスケジュールツリーは PC 対象の行動として **PC の対象モデル別変換コンテキスト** を使います（後述の「対象モデル別変換コンテキスト」参照）。モデルスケジュールスロット（`targetScheduleOwnFile = true`）では従来どおり `0x3C` で親タイムラインを終端（done）とし、以降はサブスケジュールが進行します（親 done 後もサブは毎フレーム更新されます）。サブスケジュール内の op `0x03` も、サブの参照元ファイル（ターゲット DAT または共有 DAT）→ 共有 DAT の順で解決されます。
  - ターゲット DAT の type `0x20` テクスチャチャンクはテクスチャキャッシュへ登録されます。要素のテクスチャは、その要素の参照元ファイル → ターゲット DAT → 共有 DAT の順で解決されます。
- **`relDatPath`**: `EngineConfig::ffxiDir` 基準の相対 DAT パス（例: `ROM\32\58.DAT`）。通常は PC モデルのベース DAT を `ModelAsset::GetBaseDatPath()` で取得して渡します（PC はレースのベースモデル DAT、NPC は本体 DAT）。
- `NULL` / 空文字列: ターゲットスケジュール DAT を解除します。**先に再生中の全エフェクト（Effect タブのインスタンス）を解除します**（サブスケジュールが旧 DAT のポインタを保持するため）。解除後は Effect タブのエフェクトの `0x3C` は共有 DAT のみ参照します。解除・載せ替えは成功（`ok = true`）を返します。モデルスケジュールエフェクトの PC／NPC スロットは停止しません。スロットの `0x3C` はまず自モデルのベース DAT → 共有 `ROM\0\0.DAT` の順で解決し、どちらにも無い場合のみこのターゲットスケジュール DAT（設定されていれば。解除後は未設定なので共有のみ）を参照し、それでも無ければ no-op です（後述の「モデルスケジュールエフェクト」参照）。
- 同じパスがすでに読み込み済みの場合: 何もせず成功を返します（再生中のエフェクトは維持されます）。
- 異なるパスへ変更する場合: 旧 DAT を参照するサブスケジュールが残らないよう、**先に再生中の全エフェクト（Effect タブのインスタンス）を解除してから**新しい DAT を読み込みます（PC／NPC スロットは停止しません）。読み込み後はパスを保持します。
- 読み込み失敗時（ファイルが開けない・type-7 チャンクが無い等）: ターゲット DAT を解放し、`cfg.onLog( Warning, "Failed to load target schedule DAT: ..." )` を通知して `Result{ false, message }` を返します。`0x3C` は共有 DAT のみ参照する状態（共有にも無ければ no-op）となり、エフェクト本体は通常どおり再生できます。
- 未初期化時は `Result{ false, "EffectSystem is not initialized" }` を返します。
- ホストは PC モデルの読み込み成功時・PC モデル再読込成功後に `SetTargetScheduleDat( pcAsset->GetBaseDatPath().c_str() )` を呼んでください。
- **ターゲットスケジュール開始イベント**: op `0x3C` でサブスケジュールの生成に成功したとき、エンジンは 4 文字のスケジュール名（例: `"shwh"`）を内部コールバックで記録します。ホストは `Update()` の後に `TakeTargetScheduleEvents()` を呼び、前回の呼び出し以降に開始された名前の一覧（開始順）を取得・クリアできます。解決に失敗した場合や `targetScheduleEnabled` が無効な場合は記録されません。ModelTest はこのイベントを受けて PC モデルの同名スケジュールを非ループで 1 回再生します（AltanaView と同じく最終ポーズを保持）。
- **Effect タブの保留解除**: Effect タブのインスタンス（`AddEffect` / `LoadInstance` で生成）は、op `0x3C` でターゲットスケジュールを生成するとタイムラインを保留します。`Update()` の後、`TakeTargetScheduleEvents()` の直後に `ResolveTargetScheduleHolds( delaySeconds )` を呼ぶと、保留中の Effect（サブスケジュール含む）が `delaySeconds` 秒後に後続命令（魔法本体のパーティクル等）を再開します。保留は内部の 1/60 固定ステップで進みます。`delaySeconds <= 0` なら次フレームからそのまま続行します。保留中も既存のグループ・サブスケジュール（`0x3C` のターゲットスケジュール含む）は更新を続けます。モデルスケジュールスロット（`StartScheduleEffect`）には影響しません。ModelTest は開始した PC ターゲットスケジュールのモーション尺（`AnimationPlayer::GetDuration()`、例: `shbk` = 3.016667 秒）を渡し、詠唱モーション終了後に魔法本体を再生します。
- **ターゲットモーション参照イベント**: op `0x05`（40 バイトのレコード。+8 に 4 文字のモーション名、末尾 `?` は 3 文字プレフィックスのワイルドカード。例: バーサク `ROM\15\89.DAT` の `"cm0?"` / `"cm1?"`）は、Effect タブのインスタンス（およびその `0x03` / `0x57` サブスケジュール）で実行されると 4 文字名を内部コールバックで記録します。ホストは `Update()` の後に `TakeTargetMotionEvents()` で取得・クリアできます。モデルスケジュールスロット（`StartScheduleEffect`）と `0x3C` ターゲットスケジュール配下のサブツリーは、モデル側スケジュールプレイヤーがモーションを再生するため記録されません。ModelTest はこのイベントを受けて対象モデル（NPC 単体表示では NPC、それ以外は PC）に同名モーションを非ループで 1 回再生します。

### 更新・描画

```cpp
void SetViewProj( const D3DXMATRIX& view, const D3DXMATRIX& proj );
void Update( float dtSeconds );
void Render();
std::vector<std::string> TakeTargetScheduleEvents();
std::vector<std::string> TakeTargetMotionEvents();
void ResolveTargetScheduleHolds( float delaySeconds );
const char* GetDebugLog() const;
```

- `SetViewProj`: ホストの右手系 view / proj 行列（ModelTest と同一のもの）を設定します。ビルボードやカメラ前方ベクトルの計算に使われるため、**毎フレーム `Update` より前に呼んでください。**
- `Update( dtSeconds )`: 再生中の各インスタンスを独立に進めます。インスタンスごとに内部で 1/60 秒固定ステップを積算し、最大 4 ステップまで更新します（4 ステップに達した場合は余り時間を破棄してスパイラルを防止）。未初期化・再生中 0 件のときは何もしません。
- `Render()`: 現在バインドされている RTV / DSV / ビューポートへ、再生中のエフェクトを生成順に描画します。各インスタンスの描画前に、`targetIsPc` に応じて `pcWorld` / `npcWorld` を描画ルート行列として設定し、ループ後に単位行列へ戻します。クリアやビューポート変更は行いません。グループ描画の前後でパイプライン状態を保存・復元するため、前後のモデル描画や次フレームに影響しません。未初期化・再生中 0 件のときは何もしません。
  - 深度テストはホストの深度バッファを共有するため、モデルとの前後関係が正しく描画されます。
  - モデル・床影の後に呼んでください（`AppRenderer` ではエフェクトパスのコールバックとして呼ばれます）。
- `TakeTargetScheduleEvents()`: 前回の呼び出し以降に op `0x3C` が開始したターゲットスケジュール名（4 文字、例: `"shwh"`）を開始順に返し、キューをクリアします。`Update()` の後にメインスレッドから呼んでください（スレッドセーフではありません）。モデルスケジュールエフェクト（PC／NPC スロット）の `0x3C` で開始されたものも同じキューに記録されます。返却対象は `Update()` で処理されたイベントのみで、`Shutdown()` / `RemoveAllEffects()` でもキューはクリアされます。
- `TakeTargetMotionEvents()`: 前回の呼び出し以降に op `0x05` が参照したターゲットモデルのモーション名（4 文字、例: `"cm1?"`）を発生順に返し、キューをクリアします。`TakeTargetScheduleEvents()` と同様に `Update()` の後にメインスレッドから呼んでください。Effect タブのインスタンス（およびその `0x03` / `0x57` サブスケジュール）のみが対象で、モデルスケジュールスロットと `0x3C` ターゲットスケジュール配下は記録されません。`Shutdown()` / `RemoveAllEffects()` でもキューはクリアされます。
- `ResolveTargetScheduleHolds( delaySeconds )`: Effect タブのインスタンスが op `0x3C` で保留したタイムラインを、`delaySeconds` 秒後に再開するよう解決します。`Update()` の後、`TakeTargetScheduleEvents()` の直後に呼んでください。同じ Update で複数インスタンスが `0x3C` を実行した場合はすべてに同じ値が適用されます。`delaySeconds <= 0` なら次フレームからそのまま続行します。未初期化・保留なしのときは何もしません。モデルスケジュールスロット（PC／NPC スロット）には影響しません。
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

## スケジュールエフェクトカタログ (`pc_schedules.txt` / `npc_schedules.txt`)

モデルスケジュールエフェクト用の事前生成カタログです。リポジトリの `List/Effect/ScheduleEffects/` に `pc_schedules.txt`（PC 8 種族）と `npc_schedules.txt`（NPC 全モデル）が同梱されています。

```text
# generated by EffectScheduleGen
ROM\27\82.DAT	shwh	1	2350	141	0	hwmg@ROM\0\0.DAT,stwh@ROM\0\0.DAT,eis4@ROM\0\0.DAT,sswh@ROM\27\82.DAT,wash@ROM\0\0.DAT		ヒューム♂ shwh
ROM\27\82.DAT	ati0	1	1033	62	3	aloc@ROM\0\0.DAT,dada@ROM\0\0.DAT,atpr@ROM\0\0.DAT,crtl@ROM\0\0.DAT,dam0@ROM\0\0.DAT	ROM\10\0.DAT	ヒューム♂ ati0
```

- UTF-8（BOM あり・なし両対応）の 9 列 TSV、改行は LF です。カンマは列区切りではなく、`subChunks`・`displayName` に含まれます。旧 8 列形式（`sourceDat` 列なし）も受け付け、その場合は `sourceDat` を空として扱います。
- 空行と `#` で始まる行はコメントとして無視します。タブ区切りが 9 列に満たない行（旧 8 列形式を除く）、`schedule` が 4 文字でない行は読み飛ばします。
- 列:

| 列 | 名前（`ScheduleEffectEntryInfo`） | 内容 |
|---|---|---|
| 1 | `baseDat` | `ffxiDir` 相対のモデルベース DAT パス（例: `ROM\27\82.DAT`） |
| 2 | `schedule` | 4 文字の Schedule 名 |
| 3 | `effectPlayable` | 可視エフェクト内容があるか（`1` / `0`） |
| 4 | `durationMs` | エフェクトの尺（ミリ秒。`frames * 1000 / 60`） |
| 5 | `frames` | 尺のフレーム数（60 fps 換算、上限 600） |
| 6 | `textureCount` | スケジュールを読む DAT（`sourceDat`、空なら `baseDat`）内の type `0x20` テクスチャチャンク数 |
| 7 | `subChunks` | 解決した `0x03` / `0x3B` / `0x3C` / `0x57` の参照名と解決先 DAT（`NAME@REL_DAT`）を出現順（重複除去）にカンマ連結（`0x57` はモデル Schedule の own-file 解決） |
| 8 | `sourceDat` | スケジュールチャンクを読む DAT（`ffxiDir` 相対）。空なら `baseDat`。PC `(Battle)` 専用 Schedule は `ROM\10\0.DAT` |
| 9 | `displayName` | 表示名（モデル名 + Schedule 名、UTF-8） |

- **対象範囲**: PC はヒューム♂・ヒューム♀・エルヴァーン♂・エルヴァーン♀・タルタル♂・タルタル♀・ミスラ・ガルカの 8 種族（`ListRace` の「なし」（`1-0-0`）は対象外。タルタル♂♀は共通のベース DAT `ROM\46\93.DAT` に集約）。NPC は `List/NPC_ROM1.lst`〜`List/NPC_ROM9.lst` の全モデル（ベース DAT で重複除去）。
- **対象 Schedule**: 各モデルの画面の Schedule コンボに表示されるもの。PC は (Basic)（`ModelAsset::GetScheduleNames(MotionSet::Default)`）と (Battle)（`MotionSet::Battle`）を対象とし、(Basic) に無い (Battle) 専用 Schedule（例: `ati0` / `atf0`）は共通 `ROM\10\0.DAT` の type-7 チャンクを解析して `sourceDat = ROM\10\0.DAT` として記録します（モデルのベース DAT には音声チャンク `skaz` 等が無いため）。PC の (Emote) / (WS) で追加表示される Schedule と NPC の (Default) 以外は対象外（再生してもモーションのみ）です。`effectPlayable = 0` の Schedule はエフェクトなしとして記録され、実行時は `StartScheduleEffect` が `"Schedule effect has no visible effect: ..."` で失敗します（モーションのみ再生）。
- **生成**: `tools/EffectScheduleGen`（`EffectScheduleGen.cpp` が正）で生成します。**手編集しないでください。** 生成物はコミット対象で、FFXI データが無い環境では再生成せず同梱の生成物を使用します。手順は [docs/ewhm-library-usage.md](../ewhm-library-usage.md) を参照してください。
- ランタイムはカタログの `sourceDat`（空なら `baseDat`）を `ffxiDir` 基準で直接読み込みます（ゲームデータは複製しません）。

---

## 制約・注意点

- **単一インスタンス**: エンジンがプロセス全体のグローバル状態を使うため、同時に存在して `Initialize` できる `EffectSystem` はプロセス内で 1 個だけです（`Shutdown` 前の 2 個目の `Initialize` は失敗します）。`Shutdown` 後の再 `Initialize` は可能です。
- **メインスレッドのみ**: UI / D3D スレッド（単一スレッド）から呼び出してください。スレッドセーフではありません。
- **device / context の所有権**: device / context はホストが所有し、`Initialize` から `Shutdown` まで有効である必要があります。`Shutdown` は device / context の解放前・レンダラの `Shutdown` 前に呼んでください（ModelTest では `effects->Shutdown()` → `effects.reset()` → `renderer.Shutdown()` の順）。
- **描画先**: `Render()` は呼び出し時点でバインドされている RTV / DSV / ビューポートを使います。スワップチェーンやテクスチャは作成しません。MSAA 4x の RTV と深度バッファ（D24S8）を共有して描画できます。
- **同時再生数**: Effect タブのインスタンスは 1 つの `EffectSystem` で最大 `kMaxActiveEffects`（8）件を同時再生できます（モデルスケジュールエフェクトの PC／NPC スロットは別枠）。上限を超える `AddEffect` は失敗します。
- **配置と追従**: 既定の描画ルート行列は単位行列（ワールド原点）です。ホストが `SetTargetTransforms` で PC / NPC の行列を渡すことで、カテゴリに応じて各モデルの Transform（またはボーン行列）へ追従します。エフェクト DAT 自体にボーン指定は無いため、ボーン追従はホストが選んだボーン行列を渡す方式です。
- **ターゲットスケジュール**: 常時有効です。PC ベースモデル DAT にのみ存在するスケジュール（`shwh` 等）を再生するには `SetTargetScheduleDat` で PC ベース DAT を設定する必要があります（未設定時は共有 DAT のみ参照）。
- **モデルスケジュールエフェクト**: PC／NPC 各 1 スロットで、Effect タブの同時再生数（8 件）には含まれません。再生にはカタログ（`LoadScheduleEffectList` / `AppendScheduleEffectList`）が必要で、カタログに無い・`effectPlayable = false` の Schedule は再生できません（モーションのみ）。開始時はカタログの `sourceDat`（空なら `baseDat`）の DAT を読み込みます。スロットの `0x3C` はまず自モデルのベース DAT → 共有 `ROM\0\0.DAT` の順で解決し、どちらにも無い場合のみ `SetTargetScheduleDat` で設定されたターゲットスケジュール DAT（未設定なら共有のみ）を参照し、それでも無ければ no-op です。スロットの `0x57` はまず自モデルのベース DAT（`sourceDat` を含む読み込み DAT）の type-7 → PC スロットの場合は `SetScheduleContextDats` で設定したコンテキスト DAT の type-7 → 共有 `ROM\0\0.DAT` の順で解決し、タイムラインを継続したままサブスケジュールを生成します。
- **`SetScheduleContextDats(const char* const* relDatPaths, int count)`**: モデルスケジュールの op `0x57` 用コンテキスト DAT（PC のロード済みパーツ／武器 DAT など、`ffxiDir` 相対パス）を差し替えます。**既存の PC スロットを停止してから**旧 DAT を解放して読み込み直します（サブスケジュールが旧 DAT バッファを参照するため）。`count <= 0` または NULL でクリア（成功）。指定した全パスが読み込めない場合は `Result{ false, "Failed to load schedule context DATs" }` を返します（コンテキストは空）。このコンテキストは PC スロット（`targetIsPc = true`）の `0x57` のみで参照され、NPC スロット・Effect タブには適用されません。`Shutdown` でクリアされます。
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
        // 対象モデル別変換コンテキスト用のモデルベース DAT（type-0x29 チャンク）
        host.effects->SetTargetModelDat(
            true, host.pcInst->GetAsset()->GetBaseDatPath().c_str() );
    }
    if ( host.npcInst && host.npcInst->GetAsset() ) {
        host.effects->SetTargetModelDat(
            false, host.npcInst->GetAsset()->GetBaseDatPath().c_str() );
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
    // Effect タブの再生中のエフェクトが全解除されるので、UI の選択状態も解除する
    // （PC／NPC スケジュールスロットは停止しない）
    host.effects->SetTargetScheduleDat(
        host.pcInst->GetAsset()->GetBaseDatPath().c_str() );
    // 対象モデル別変換コンテキストも新しいベース DAT に差し替える
    host.effects->SetTargetModelDat(
        true, host.pcInst->GetAsset()->GetBaseDatPath().c_str() );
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

// Play ボタン（Effect タブ）: 選択中（再生中）の全エフェクトを先頭から再生し直す
// （行の選択解除による停止は上記 SyncSelection の RemoveEffect で行う）
void PlaySelectedEffects( Host& host )
{
    if ( !host.effects ) return;
    ewhm::Result r = host.effects->RestartAllEffects();
    // 失敗時は r.message をステータス表示し、選択状態を再同期する
}

// 毎フレーム
void Frame( Host& host, ewhm::Scene& scene, double dt, const float clearColor[4] )
{
    scene.Update( dt );

    // 追従先の描画ルート行列を PC / NPC それぞれのモデルのルート Transform から計算する
    // （ボーン追従させたいホストは GetBoneWorldMatrix( boneIndex, &m ) の結果を渡してもよい）
    D3DXMATRIX pcTarget, npcTarget;
    D3DXMatrixIdentity( &pcTarget );
    D3DXMatrixIdentity( &npcTarget );
    if ( host.pcInst )  pcTarget  = host.pcInst->GetWorldMatrix();
    if ( host.npcInst ) npcTarget = host.npcInst->GetWorldMatrix();

    // 更新前にレンダラと同じ view / proj を渡す
    D3DXMATRIX view, proj;
    host.renderer.GetViewProj( &view, &proj );
    if ( host.effects ) {
        host.effects->SetTargetTransforms( pcTarget, npcTarget );
        // 対象モデルの現在ポーズのモデル空間ボーン行列（変換コンテキストのスロット）
        D3DXMATRIX pcBones[128], npcBones[128];
        const int pcBoneCount = host.pcInst ? host.pcInst->GetBoneModelMatrices( pcBones, 128 ) : 0;
        const int npcBoneCount = host.npcInst ? host.npcInst->GetBoneModelMatrices( npcBones, 128 ) : 0;
        host.effects->SetTargetBoneMatrices( true, pcBones, pcBoneCount );
        host.effects->SetTargetBoneMatrices( false, npcBones, npcBoneCount );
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

一覧から選択肢を作る場合は `GetCategoryCount()` / `GetCategory()` / `GetEffectCount()` / `GetEffect()` を使います。再生中の一覧は `GetActiveEffects()` で取得し、`AddEffect` / `RemoveEffect` で選択集合と同期します（行の選択で即時再生、選択解除で停止）。スケジュールは API としては `GetSchedules( handle )` で列挙し `SetEffectSchedule( handle, schedule )` で切り替えられますが、ModelTest の Effect タブは既定スケジュールのみを使います。Play ボタンでは `RestartAllEffects()` を呼んで選択中の全エフェクトを先頭から再生し直します。カテゴリの切り替え時は選択集合をリセットするため `RemoveAllEffects()` を呼びます（v1 の挙動変更）。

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
| `SetTargetScheduleDat` 読込失敗 | `cfg.onLog( Warning, ... )` と `Result{ false, message }`。ターゲットスケジュール無効（`0x3C` は共有 DAT のみ参照し、無ければ no-op）。エフェクト本体は通常再生。パス変更時は事前に Effect タブの全インスタンスを解除済み |
| `SetTargetScheduleDat` でパス変更・空/NULL | Effect タブの再生中の全エフェクトを解除してから切り替え（PC／NPC スケジュールスロットは停止しない。空/NULL は解除のみで成功） |
| `0x3C` の id がターゲット DAT・共有 DAT に無い | デバッグログに初回のみ not found を記録し no-op |
| `SetTargetModelDat` 未初期化 | `Result{ false, "EffectSystem is not initialized" }` |
| `SetTargetModelDat` 読込失敗（ファイルなし・type-0x29 チャンクなし等） | その側の設定を解除し、`cfg.onLog( Warning, "Failed to load target model DAT for transform context: ..." )` と `Result{ false, message }` を返す。変換コンテキストは組み込み既定 `'tar '` へフォールバックし、エフェクト本体は通常再生 |
| `SetTargetModelDat` に `NULL` / 空文字列 | その側の設定を解除し成功（`ok = true`）を返す |
| `SetTargetBoneMatrices` 未初期化 | 何もしない（安全） |
| `LoadScheduleEffectList` 失敗 | 空パス `"Schedule effect list path is empty"` / 開けない `"Failed to open schedule effect list: <path>"` / 読込失敗 `"Failed to read schedule effect list: <path>"` / 空ファイル・BOM のみ `"Schedule effect list is empty: <path>"`。`Result{ false, message }` を返し、カタログは空になる |
| `AppendScheduleEffectList` 失敗 | 空パス `"Schedule effect list path is empty"` / 開けない `"Failed to open schedule effect list: <path>"` / 読込失敗 `"Failed to read schedule effect list: <path>"` / 有効エントリ 0 件 `"Schedule effect list has no entries: <path>"`。`Result{ false, message }` を返し、既存カタログは変更しない |
| `StartScheduleEffect` 未初期化 | `Result{ false, "EffectSystem is not initialized" }`（スロットは変更しない） |
| `StartScheduleEffect` カタログに該当なし | `Result{ false, "Schedule effect not found: <baseDat> <schedule>" }`（スロットは変更しない） |
| `StartScheduleEffect` エフェクトなし（`effectPlayable == false`） | `Result{ false, "Schedule effect has no visible effect: <schedule>" }`（スロットは変更しない） |
| `StartScheduleEffect` DAT 読込・構築失敗 | 対象スロットを停止したまま `Result{ false, "Failed to load schedule effect: <DAT> <schedule>" }`（`<DAT>` は読込失敗時 `sourceDat`、構築失敗時 `baseDat`） |
| `StopScheduleEffect` 未初期化・再生なし | 何もしない（安全） |
| `FindScheduleEffect` 該当なし・`schedule4` が NULL / 4 文字でない | `-1` を返す |
| 範囲外の `GetScheduleEffect` | 既定値（空文字列、`effectPlayable = false`、数値 0）を返す |
| 範囲外の `GetCategory` / `GetEffect` | 既定値（空文字列・`category = -1` 等）を返す |
| 存在しないハンドルの `GetSchedules` / `GetSelectedSchedule` | 空配列 / 空文字列を返す |
| 未初期化時の `Update` / `Render` | 何もしない |
| 音声ファイルなし | 無音で継続（エラーにしない） |
