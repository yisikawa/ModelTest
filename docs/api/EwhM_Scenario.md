# EwhM_Scenario API リファレンス

`EwhM_Scenario.dll` の公開 API 仕様です。シナリオデータ(actor と cue)の JSON 入出力と、`Scene` 上でのタイムライン再生を提供します。

- **DLL / import lib**: `EwhM_Scenario.dll` / `bin\<Platform>\<Configuration>\EwhM_Scenario.lib`
- **公開ヘッダ**: `include/ewhm/ewhm.h`(または `include/ewhm/Scenario.h`、`ewhm.h` を取り込むだけ)・`include/ewhm/Export.h`
- **依存**: `EwhM_Core.dll`
- **エクスポートマクロ**: `EWHM_SCENARIO_API`
- 実行時は `EwhM_Scenario.dll` と `EwhM_Core.dll` を両方 exe と同じフォルダに置く。

利用条件(同一 MSVC v143 / C++17 / `/MD`、単一スレッド、内部ヘッダを include しない等)は [EwhM_Core.md](EwhM_Core.md) と同じです。

---

## 型

### `enum class ActorKind { PC, NPC }`

### `struct ActorDef`

actor(モデル定義と初期配置)。

| フィールド | 型 | 既定値 | 内容 |
|---|---|---|---|
| `id` | `std::string` | — | actor 識別子。空・重複不可。 |
| `kind` | `ActorKind` | `PC` | `PC` または `NPC`。 |
| `pc` | `PcLoadout` | — | `kind == PC` のとき使用。`type` 0-7、各部位・武器は `Dno`。未指定フィールドは 0。 |
| `npc` | `NpcDef` | — | `kind == NPC` のとき使用。`body` が必須。 |
| `transform` | `Transform` | pos(0,0,0), rotY 0, scale 1 | 初期位置・向き・スケール。JSON の `transform` は省略可。 |

### `struct Cue`

時刻付きアクション。JSON の cue 1 件に対応する。

| フィールド | 型 | 既定値 | 内容 |
|---|---|---|---|
| `time` | `double` | `0.0` | 時刻(秒)。0 以上・有限。 |
| `actor` | `std::string` | 空 | 対象 actor の `id`。`event` のみ省略可(省略時は空文字列)、それ以外は必須。 |
| `action` | `std::string` | 空 | `"play"` / `"stop"` / `"moveTo"` / `"rotateTo"` / `"setTransform"` / `"face"` / `"visible"` / `"event"`。 |
| `motion` | `std::string` | 空 | `play` で使用するモーション名(先頭 3 文字で照合)。 |
| `target` | `std::string` | 空 | `face` の対象 actor `id`。 |
| `eventName` | `std::string` | 空 | `event` のイベント名。JSON では `name`。 |
| `motionSet` | `MotionSet` | `Default` | `play` で使用するモーション種類。JSON では `set`。 |
| `easing` | `std::string` | `"linear"` | `"linear"` または `"smooth"`。 |
| `loop` | `bool` | `false` | `play` のループ設定。 |
| `visible` | `bool` | `true` | `visible` の表示設定。 |
| `speed` | `float` | `1.0f` | `play` のモーション速度。 |
| `duration` | `double` | `0.0` | `moveTo` / `rotateTo` の補間時間(秒)。0 なら即時反映。 |
| `pos` | `std::optional<D3DXVECTOR3>` | なし | `moveTo` の移動先(`to`)、`setTransform` の位置。 |
| `rotY` | `std::optional<float>` | なし | `rotateTo` の目標角度(度)、`setTransform` の角度。 |
| `scale` | `std::optional<float>` | なし | `setTransform` のスケール。 |

---

## `class Scenario`

シナリオデータ本体。`actors` / `cues` はパブリックメンバとして直接編集できる。

```cpp
class Scenario {
public:
    std::vector<ActorDef> actors;
    std::vector<Cue>      cues;
    static Result LoadFile( const char* path, Scenario* out );
    Result SaveFile( const char* path ) const;
};
```

### `LoadFile( const char* path, Scenario* out )`

JSON ファイルを読み込んで `actors` / `cues` を構築する。失敗時は `Result{ ok=false, message }` を返し、`*out` を変更しない。

入力規則(違反時はファイル名とフィールドパス付きのメッセージを返す):

- ルートは JSON オブジェクト。`actors` / `cues` はそれぞれ省略可(省略時は空)、指定する場合は配列。
- actor:
  - `id`: 必須・空不可・重複不可。
  - `kind`: 必須、`"pc"` または `"npc"`。
  - PC: `type` は省略可(0-7 の整数、既定 0)。`race` / `face` / `head` / `body` / `hands` / `legs` / `feet` / `weaponR` / `weaponL` / `weaponRanged` は省略可で、`"ROM-dir-file"` 形式の文字列(`ParseDno` と同形式、`"0-0-0"` は未装備)。
  - NPC: `body` が必須(`"ROM-dir-file"` 形式)。
  - `transform`: 省略可。オブジェクトで `pos` (`[x, y, z]`)、`rotY`、`scale`(いずれも省略可)。
- cue:
  - `time`: 必須、有限の数値、0 以上。
  - `action`: 必須、上記 8 アクションのいずれか。
  - `actor`: 必須(`event` のみ省略可。指定する場合は存在する actor `id`)。
  - `play`: `motion` 必須。`set` は省略可で `"default"` / `"battle"` / `"emote"` / `"ws"`(省略時 `default`)。`loop` は省略可(真偽値、既定 false)。`speed` は省略可(数値、既定 1.0)。
  - `stop`: 追加フィールドなし。
  - `moveTo`: `to` (`[x, y, z]`)必須。`duration` 省略可(0 以上、既定 0)。`easing` 省略可(`"linear"` / `"smooth"`、既定 `"linear"`)。
  - `rotateTo`: `rotY` 必須。`duration` / `easing` は `moveTo` と同じ。
  - `setTransform`: `pos` / `rotY` / `scale` いずれも省略可(省略した項目は変更しない)。
  - `face`: `target` 必須(存在する actor `id`)。
  - `visible`: `visible` 必須(真偽値)。
  - `event`: `name` 必須。

### `SaveFile( const char* path ) const`

`actors` / `cues` を JSON として書き出す。cue の配列順はそのまま保持する。読み戻し可能な値のみ書き出すよう `LoadFile` と同じ規則で検証し、違反や非有限数値がある場合は書き出さずに `Result{ ok=false, message }` を返す。

- 常に `actors` と `cues` の両配列を出力する(空でも出力)。
- actor の `transform` は `pos` / `rotY` / `scale` を常に出力する。
- PC の Dno フィールドは `FormatDno` 形式で全項目出力する。NPC は `body` のみ。
- cue はアクションに応じたフィールドを出力する(`play` は `motion` / `set` / `loop` / `speed` を常に出力、`event` は `actor` が空なら省略、`setTransform` は設定された項目のみ出力)。
- パスが空・ファイルを開けない・書き込み失敗時は `ok = false` とメッセージを返す。

---

## `class ScenarioRunner`

複数 actor のシナリオを `Scene` 上で再生する。

```cpp
using AssetResolver = std::function<std::shared_ptr<ModelAsset>( const ActorDef&, const EngineConfig&, Result* )>;

ScenarioRunner( Scene& scene, const EngineConfig& config, AssetResolver resolver = nullptr );
~ScenarioRunner();
ScenarioRunner( const ScenarioRunner& ) = delete;
ScenarioRunner& operator=( const ScenarioRunner& ) = delete;

Result LoadFile( const char* path );
Result Reload();
void   Reset();
void   Seek( double seconds );
void   Play();
void   Pause();
void   SetSpeed( double speed );
void   Update( double dt );
void   SetEventCallback( std::function<void( const char* actor, const char* name )> cb );
Scenario& GetScenario();
```

### 生成とライフタイム

- `scene` は `ScenarioRunner` より長く生存すること。デストラクタで所有インスタンスを `Scene` から除去する。
- `config` は値コピーされる(actor 解決とログ通知に使用)。
- `resolver` が `nullptr` のとき、actor は `ActorKind` に応じて `ModelAsset::LoadPC` / `LoadNPC` を `config` で呼んで解決する。独自のキャッシュ等を使いたい場合は差し替える。
- コピー不可。

### タイムライン制御

- `LoadFile(path)`: シナリオを読み込み、全 actor のアセットを先に解決・検証してから旧状態を破棄し、新しいインスタンスを初期配置で生成する(ホストが独自に追加したインスタンスには触れない)。失敗時は旧状態を変更せず `Result{ ok=false, message }` を返す。成功時は再生停止・時刻 0・cue 未適用の初期状態にする。`path` が空なら `"invalid scenario path"`。
- `Reload()`: 直前に `LoadFile` したファイルを再読込する。未読み込みなら `"no scenario file loaded"`。
- `Reset()`: 再生停止・時刻 0・cue 未適用に戻す。`GetScenario()` 経由で編集された `actors` を反映する(同じ `id` でモデル定義が同じ actor はアセットを再利用、異なる場合は再解決。再解決失敗時は同じ `id` の旧アセットを維持して警告ログ)。
- `Play()` / `Pause()`: 再生フラグを切り替える。`Pause` 中は `Update(dt)` を呼んでもシナリオ時刻・モーションとも進まない。`Play` で再開。
- `Seek(seconds)`: 先頭から cue を再適用して `t = seconds` 時点の状態を決定的に復元する。負値は 0 にクランプ、`NaN` / 非有限は無視。インスタンスを再生成し、`moveTo` / `rotateTo` は時刻から補間値を解析的に算出、`play` のモーション時刻は `(t - cue.time) × cue.speed`(loop 時は剰余、非 loop 時は末尾クランプ)、`stop` 後は停止時点の時刻を保持する。モーションの再生状態(再生/停止)も復元する。**イベントは発火しない**。再生中フラグは変更しない。
- `SetSpeed(speed)`: シナリオ時刻の進み方を `dt × speed` に変える。`NaN`・非有限・0 以下は 0 として扱う(時刻は進まない)。各 `play` cue の `speed` はモーション自体の基準速度であり、ここでは変更されない。シナリオ時刻に紐づくモーション再生は同じ倍率で進む。
- `Update(dt)`: `Pause` 中なら何もしない。`dt <= 0` または `NaN` は 0 として扱う。シナリオ時刻を `dt × speed` 進め、その間に期限の来た cue を時刻順(同時刻はファイル順)に適用する。cue 適用の合間と終端で `Scene::Update` を呼んでアニメーションを進め、全インスタンスの `transform`・表示状態を現在時刻に同期する。ホストは `runner.Update(dt)` を呼び、`Scene::Update` を直接呼ばない。
- `SetEventCallback(cb)`: `event` cue の適用時に `cb(actor, name)` を呼ぶ。`actor` は cue に actor が無い場合(省略可の event で省略した場合)は空文字列。引数の文字列ポインタはコールバック実行中のみ有効。コールバックから例外が投げられても捕捉され、再生は継続する。コールバック内で `cues` を編集しても安全なよう、適用のたびに並びを再確認する。
- `GetScenario()`: 編集可能な `Scenario&` を返す。`actors` / `cues` を編集した場合は、`Update` / `Play` / `Seek` の前に `Reset()`(または `Reload()`)を呼ぶこと。`actors` の変更は `Reset()` で反映され、`cues` の変更は `Reset()` / `Seek()` / `Update`(変更検出時)で並びが再構築される。

### cue の動作仕様

| action | 動作 |
|---|---|
| `play` | モーション再生を開始する。まず `EnsureMotionSet(cue.motionSet)` し、先頭 3 文字でモーション名を照合する。存在しない・読込失敗時は警告ログを出し、既存のモーション状態を変更しない(再生中のアニメーションも維持)。`speed` はモーションの基準速度。 |
| `stop` | 再生中のモーションを停止し、現在ポーズと時刻を保持する。複数回適用しても最初の停止時点を保持する。 |
| `moveTo` | 進行中の位置補間があればその時点の値で確定し、現在位置から `to` へ `duration` 秒で補間する。`duration <= 0` は即時反映。`easing`: `linear` は線形、`smooth` は `t²(3-2t)`。 |
| `rotateTo` | 進行中の回転補間があれば確定し、現在 `rotY` から目標 `rotY`(度)へ補間する。`duration <= 0` は即時反映。`easing` は `moveTo` と同じ。 |
| `setTransform` | 進行中の補間をその時点で確定し、指定された項目(`pos` / `rotY` / `scale`)を即時設定する。省略項目は変更しない。 |
| `face` | 進行中の回転補間を確定し、対象 actor(`target`)の現在位置の方向へ即座に `rotY` を向ける(`atan2(dx, dz)` を度へ変換。同一位置なら 0 度)。 |
| `visible` | 表示/非表示を切り替える(インスタンスの `SetVisible` も即時反映)。 |
| `event` | ホストへイベント通知する(`Update` の前進時のみ。`Seek` では発火しない)。 |

- 同一 actor で `moveTo` / `rotateTo` が時間的に重なった場合、後から始まる cue が開始時刻で前の補間を打ち切り、その時点の補間値を始点として引き継ぐ。
- cue は `time` 昇順で評価する。同時刻の cue はファイル内の順序。非有限の `time` は末尾扱い。
- 既定の actor の初期配置は `ActorDef::transform`。`Reset()` / `Seek()` 後は全 actor の位置・回転・スケールが初期値に戻る(スケールは `setTransform` で変更された場合以外は初期値のまま)。

---

## JSON 例

```json
{
  "actors": [
    {
      "id": "pc1", "kind": "pc", "type": 0,
      "race": "1-27-82", "face": "1-27-87", "head": "1-27-103", "body": "1-28-7",
      "hands": "1-28-52", "legs": "1-28-84", "feet": "1-28-116",
      "weaponR": "1-29-20", "weaponL": "0-0-0", "weaponRanged": "0-0-0",
      "transform": { "pos": [0, 0, 0], "rotY": 0 }
    },
    {
      "id": "npc1", "kind": "npc", "body": "1-3-2",
      "transform": { "pos": [1.5, 0, -0.5], "rotY": 180 }
    }
  ],
  "cues": [
    { "time": 0.0, "actor": "pc1", "action": "play", "motion": "idl", "loop": true },
    { "time": 1.0, "actor": "pc1", "action": "moveTo", "to": [1, 0, 1], "duration": 1.0, "easing": "smooth" },
    { "time": 2.0, "actor": "npc1", "action": "face", "target": "pc1" },
    { "time": 3.0, "actor": "pc1", "action": "event", "name": "wave" },
    { "time": 3.5, "actor": "npc1", "action": "visible", "visible": false }
  ]
}
```

---

## 使用例

```cpp
#include <ewhm/Scenario.h>

ewhm::Scene scene;
ewhm::ScenarioRunner runner( scene, cfg );
runner.SetEventCallback( []( const char* actor, const char* name ) {
    // イベント処理
} );

ewhm::Result r = runner.LoadFile( "samples/scenario.json" );
if ( !r.ok ) {
    // r.message
    return;
}
runner.Play();

// フレームループ
runner.Update( dt );   // Scene::Update も内部で呼ばれる。Scene::Update を直接呼ばない
// 描画...
```

---

## 制約・注意点

- 単一スレッドから呼び出すこと。
- `ScenarioRunner` 使用中はホストが `Scene::Update` を直接呼ばない。
- `GetScenario()` で編集した後は `Reset()` / `Reload()` を挟む。`Seek` は内部でインスタンスを再生成するため、`ModelInstance*` やその参照を `Seek` をまたいで保持しないこと。
- `ScenarioRunner` の寿命は `Scene` より短くすること。`LoadFile` で生成したインスタンスは runner が破棄する。
- モーションブレンド/クロスフェードはない(ハード切替)。
