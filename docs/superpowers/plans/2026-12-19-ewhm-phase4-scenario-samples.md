# EwhM ライブラリ化 フェーズ4（Scenario・検証サンプル）実装計画

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `EwhM_Scenario` 静的ライブラリ（最小 JSON 入出力 + `Scenario` / `ScenarioRunner`）を実装し、`src/app/render/` の `AppRenderer` を取り込んだ検証用最小ホスト `samples/ScenarioSample` を追加して、複数モデルの同時表示とシナリオ再生（JSON 編集 → `Reload` → `Seek`）を検証する。

**Architecture:** `src/scenario/` に `EwhM_Scenario.vcxproj`（静的 lib、依存は `EwhM_Core` と標準ライブラリのみ）を新設する。公開宣言（`ActorKind` / `ActorDef` / `Cue` / `Scenario` / `ScenarioRunner`）は設計書どおり `include/ewhm/ewhm.h` に置き、`include/ewhm/Scenario.h` は `ewhm.h` を読み込む薄いラッパーとして用意する。内部は `Json.h/.cpp`（外部依存なしの最小 JSON パーサ／ライタ）、`ScenarioIO.cpp`（`Scenario::LoadFile/SaveFile` と検証）、`ScenarioRunner.cpp`（Pimpl、actor 状態・補間・イージング・モーション再生・イベント・決定論的 `Seek`）で構成する。`ScenarioRunner` は公開 API だけを使い、自身が生成した `ModelInstance` のみを管理する。`samples/ScenarioSample` は `AppRenderer.cpp` をソースとして取り込み、Win32 ウィンドウ + キー操作（Reload / Seek / Pause）でシナリオを再生する最小ホストとする。

**Tech Stack:** C++17 / MSVC v143 / MSBuild、EwhM_Core / EwhM_Scenario（静的 lib）、AppRenderer（src/app/render）、DirectX 11（サンプルのみ）、外部 JSON ライブラリなし。

## Global Constraints

- ビルド検証は必ず msbuild を使用する（ユーザー指示）。msbuild は PATH に無いためフルパスを使う:
  `& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" ModelTest.sln -p:Configuration=Release -p:Platform=x64 -m`
  （Debug x64 も各タスクで確認。最終検証は Win32 も含む4構成）
- テストフレームワークは導入しない。各タスクの自動検証はビルド成功、機能検証は一時的な検証プログラム（リポジトリ外または削除前提）・アプリ起動による確認。未確認項目は正直に報告する。
- アプリ/サンプルはリポジトリルートを作業ディレクトリにして起動する（シェーダー・`toon_ramp.bmp`・`List`・`.ini` を相対パスで参照）。
- 対象は x64（Debug/Release）。Win32 構成もビルド設定を揃える。
- 各タスク終了時点で `ModelTest.sln` 全体がビルドでき、既存 `ModelTest.exe` の起動・機能に退行がないこと。
- `EwhM_Core` は Windows SDK と DirectXMath のみに依存（現状維持）。`EwhM_Scenario` は `EwhM_Core` と標準ライブラリのみに依存し、FBX SDK / DirectXTex / d3d11 / UI / アプリグローバルに依存しない。外部 JSON ライブラリを追加しない。
- 公開ヘッダ `include/ewhm/ewhm.h` は内部クラス・d3d11 型・FBX/DirectXTex 型を露出しない。`Scenario` / `ScenarioRunner` の宣言は設計書のシグネチャに従う（`ScenarioRunner` は Pimpl のためデストラクタ宣言と非コピーを追加する）。
- シナリオ仕様は設計書「Scenario 設計」（343〜393 行）と API（219〜270 行）に従う。Dno 表記は `ParseDno` / `FormatDno`（`"0-0-0"` は未装備）。`set` は `default` / `battle` / `emote` / `ws`。
- コメント・コミットメッセージは日本語。コミット末尾に `Co-Authored-By: Claude Code <noreply@anthropic.com>`。
- 行番号は計画作成時点（HEAD f088ad0）のもの。編集でずれた場合は関数名・文字列を目印にする。
- 未コミットの docs ファイル（設計書・使用ガイド・フェーズ1〜4計画書）には触れず、コミットに含めない。

---

### Task 1: Scenario 公開 API 宣言、`EwhM_Scenario` プロジェクト新設、JSON 入出力と `Scenario::LoadFile/SaveFile`

**Files:**
- Modify: `include/ewhm/ewhm.h`（Scenario / ScenarioRunner 宣言を追加）
- Create: `include/ewhm/Scenario.h`（`#pragma once` + `#include "ewhm.h"` の薄いラッパー）
- Create: `src/scenario/EwhM_Scenario.vcxproj`
- Create: `src/scenario/Json.h`, `src/scenario/Json.cpp`
- Create: `src/scenario/ScenarioIO.cpp`
- Create: `src/scenario/ScenarioInternal.h`（内部共通宣言: JSON 値や Dno/Transform 変換の補助）
- Modify: `ModelTest.sln`（EwhM_Scenario プロジェクト追加）
- Modify: `.gitignore`（`src/scenario/obj/` を追加）

**Interfaces:**
- Consumes: `include/ewhm/ewhm.h` の既存型（`EngineConfig` / `Result` / `Dno` / `ParseDno` / `FormatDno` / `Transform` / `PcLoadout` / `NpcDef` / `MotionSet` / `ModelAsset` / `Scene` / `ModelInstance` / `AnimationPlayer`）、`EwhM_Core`
- Produces（公開 API、設計書どおり）:
  ```cpp
  // ---- Scenario ----
  enum class ActorKind { PC, NPC };

  struct ActorDef {
      std::string id;
      ActorKind   kind = ActorKind::PC;
      PcLoadout   pc;
      NpcDef      npc;
      Transform   transform;
  };

  struct Cue {
      double      time = 0.0;   // 秒
      std::string actor;
      std::string action;
      // action ごとに使用するフィールドが異なる（Scenario 設計の表を参照）。
      // JSON との対応: moveTo.to → pos、event.name → eventName、play.set → motionSet
      std::string motion, target, eventName;
      MotionSet   motionSet = MotionSet::Default;
      std::string easing = "linear";
      bool        loop = false, visible = true;
      float       speed = 1.0f;
      double      duration = 0.0;
      std::optional<D3DXVECTOR3> pos;     // 省略されたフィールドは変更しない
      std::optional<float>       rotY;
      std::optional<float>       scale;
  };

  class Scenario {
  public:
      std::vector<ActorDef> actors;
      std::vector<Cue>      cues;
      static Result LoadFile( const char* path, Scenario* out );
      Result SaveFile( const char* path ) const;
  };

  class ScenarioRunner {
  public:
      using AssetResolver = std::function<std::shared_ptr<ModelAsset>( const ActorDef&, const EngineConfig&, Result* )>;
      ScenarioRunner( Scene&, const EngineConfig&, AssetResolver = nullptr );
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
      void   SetEventCallback( std::function<void( const char* actor, const char* name )> );
      Scenario& GetScenario();
  private:
      struct Impl;
      std::unique_ptr<Impl> m_impl;
  };
  ```
  （`ScenarioRunner` の宣言は Task 2 の実装までリンクされなくてよいが、ヘッダに置く。Task 1 では未定義シンボルを参照しないこと。）
- Produces（内部 JSON）:
  ```cpp
  namespace ewhm { namespace json {
  struct Value; // null / bool / number(double) / string / array / object(挿入順を保持)
  bool Parse( std::string_view text, Value* out, std::string* error );
  std::string Stringify( const Value& v, bool pretty );
  }}
  ```

- [ ] **Step 1: 公開ヘッダを更新**
  - `include/ewhm/ewhm.h` の `Scene` クラスの後、Export 宣言（`// ---- Export ----`）の前に上記 Scenario 宣言一式を追加する。コメントに「`Seek` はイベントを発火しない」「`LoadFile`/`Reload`/`Reset` は再生停止・時刻 0 に戻す」「`Update` はシナリオ時刻前進・cue 適用・`Scene::Update` まで行う」「`Event` の actor は空文字列になり得る」等、実装仕様の要約を簡潔に添える。既存のシンボル・friend 宣言は変更しない。
  - `include/ewhm/Scenario.h` を作成（`#pragma once` と `#include "ewhm.h"` のみ）。

- [ ] **Step 2: `src/scenario/EwhM_Scenario.vcxproj` を作成**
  `src/core/EwhM_Core.vcxproj` を雛形に StaticLibrary / v143 / C++17（`stdcpp17`）/ 4 構成 / `/utf-8 /FS` / CharacterSet MultiByte / RuntimeLibrary（Debug `MultiThreadedDebugDLL`、Release `MultiThreadedDLL`）/ OutDir・IntDir `$(ProjectDir)obj\$(Platform)\$(Configuration)\` / TargetName `EwhM_Scenario` とする。
  - GUID は新規固定値（例 `{B7C4D2E1-5A6F-4E3D-8B9C-2D1E0F3A4B5C}`）。
  - IncludePath: `$(ProjectDir)..\..\include;$(ProjectDir);$(IncludePath)`
  - ProjectReference: `..\core\EwhM_Core.vcxproj`（`<Project>{C49963AE-9DF8-4516-A75C-96CE89115B4C}</Project>`）
  - ItemGroup: `<ClInclude Include="Json.h" />` `<ClInclude Include="ScenarioInternal.h" />` `<ClCompile Include="Json.cpp" />` `<ClCompile Include="ScenarioIO.cpp" />`（`ScenarioRunner.cpp` は Task 2 で追加）
  - `ModelTest.sln` に `EwhM_Scenario` プロジェクトと 4 構成の ActiveCfg/Build.0 を追加。`.gitignore` に `src/scenario/obj/` を追加。

- [ ] **Step 3: 最小 JSON パーサ／ライタを実装（`src/scenario/Json.h/.cpp`）**
  - `namespace ewhm { namespace json { ... } }` に `Kind`（Null/Bool/Number/String/Array/Object）、`Value`（`double number`、`std::string string`、`std::vector<Value> array`、`std::vector<std::pair<std::string, Value>> object` で挿入順保持）、アクセサ（`IsObject()`、`Find(key)` 等）を定義。
  - `Parse`: 空白スキップ、object/array/string/number/bool/null、UTF-8 文字列、エスケープ（`\" \\ \/ \b \f \n \r \t` と `\uXXXX` は BMP を UTF-8 にエンコード）、数値は `strtod`（有限値のみ、NaN/Inf 拒否）、末尾の余分なトークン拒否、エラーは行・列つきの日本語メッセージを `*error` に返す。入れ子の深さ上限（例 128）を設ける。
  - `Stringify`: オブジェクトのキー順を保持、文字列は制御文字・`"`・`\` をエスケープ、数値は `%.17g` 相当で往復精度を保ち、`pretty=true` では 2 スペースインデントの読みやすい出力、末尾に改行。`NaN`/`Inf` は書かない。
  - 外部ライブラリを追加しない。

- [ ] **Step 4: `Scenario::LoadFile` / `Scenario::SaveFile` を実装（`src/scenario/ScenarioIO.cpp`）**
  - JSON ↔ `Scenario` の変換。トップレベルは object で `actors`（配列）と `cues`（配列）を持つ（どちらも省略時は空配列として扱う）。
  - actor の JSON:
    - `"id"`: 必須文字列、空不可、重複不可
    - `"kind"`: `"pc"` / `"npc"`（必須）
    - PC: `"type"`（整数 0〜7、既定 0）、`"race"` `"face"` `"head"` `"body"` `"hands"` `"legs"` `"feet"` `"weaponR"` `"weaponL"` `"weaponRanged"`（`"ROM-dir-file"` 形式、`ParseDno` で変換。省略時は未装備 0。`"0-0-0"` は 0）
    - NPC: `"body"`（`ParseDno`、必須）
    - `"transform"`: object（省略可）、`"pos": [x,y,z]`、`"rotY": 数値`（度）、`"scale": 数値`（省略時は各既定値 `Transform{0,0,0}, 0, 1`）
  - cue の JSON:
    - `"time"`: 必須数値、0 以上・有限
    - `"action"`: 必須文字列。`play` / `stop` / `moveTo` / `rotateTo` / `setTransform` / `face` / `visible` / `event` 以外はエラー
    - `"actor"`: `event` 以外は必須で actor id が存在すること。`event` は省略可（空文字列）、指定された場合は存在すること
    - `play`: `"motion"` 必須文字列、`"set"`（`default`/`battle`/`emote`/`ws`、省略時 default）、`"loop"`（bool、既定 false）、`"speed"`（数値、既定 1.0、有限）
    - `moveTo`: `"to"` 必須 `[x,y,z]`、`"duration"` 数値（0 以上、省略時 0）、`"easing"`（`linear`/`smooth`、既定 linear）
    - `rotateTo`: `"rotY"` 必須数値、`"duration"` 数値（0 以上、省略時 0）、`"easing"`
    - `setTransform`: `"pos"` / `"rotY"` / `"scale"` をいずれも省略可（省略した項目は変更しない意図を `std::optional` に保持）
    - `face`: `"target"` 必須で actor id が存在すること
    - `visible`: `"visible"` 必須 bool
    - `event`: `"name"` 必須文字列（`eventName` に格納）
  - 型違い・欠落・不正値は `Result{ok=false, message=...}` を返す。`path` が開けない場合も失敗。`out` が null なら失敗。
  - `SaveFile`: actors/cues を上記スキーマで書き出す。`Dno` は `FormatDno`。cue は action に応じて必要なフィールドのみを書く（`setTransform` は `pos`/`rotY`/`scale` のうち値があるもののみ、`moveTo` は `to`/`duration`/`easing`、`play` は `motion`/`set`/`loop`/`speed`、`event` は actor が空でなければ `actor` も書く、等）。`easing` は既定でも明示してよい（往復で同値なら可）。ファイル書き込み失敗は失敗 Result。
  - エラー通知に `MessageBox` 等は使わない。

- [ ] **Step 5: ビルド・動作確認**
  Release x64 / Debug x64 を msbuild でビルドし 0 エラー。一時的なテスト（リポジトリ外または削除前提）で `Scenario::LoadFile` → `SaveFile` → 再 `LoadFile` の往復（actors/cues の主要フィールド一致）、不正 JSON / 不正 action / 存在しない actor 参照で失敗 Result を確認する（可能な範囲で。難しければ報告に明記）。

- [ ] **Step 6: Commit**
  ```bash
  git add include/ewhm/ewhm.h include/ewhm/Scenario.h src/scenario/EwhM_Scenario.vcxproj src/scenario/Json.h src/scenario/Json.cpp src/scenario/ScenarioInternal.h src/scenario/ScenarioIO.cpp ModelTest.sln .gitignore
  git commit -m "Scenario 公開 API を宣言し、EwhM_Scenario 静的ライブラリと JSON 入出力・Scenario::LoadFile/SaveFile を実装

Co-Authored-By: Claude Code <noreply@anthropic.com>"
  ```

---

### Task 2: `ScenarioRunner` の実装

**Files:**
- Create: `src/scenario/ScenarioRunner.cpp`
- Modify: `src/scenario/EwhM_Scenario.vcxproj`（`ScenarioRunner.cpp` 追加）
- Modify: `src/scenario/ScenarioInternal.h`（必要なら補助宣言追加）

**Interfaces:**
- Consumes: Task 1 の `Scenario` / `Cue` / `ActorDef`、公開 Core API（`Scene` / `ModelInstance` / `AnimationPlayer` / `ModelAsset` / `EngineConfig` / `Result` / `ParseDno` / `FormatDno`）
- Produces: `ewhm::ScenarioRunner` の全メソッド実装

**実装仕様（設計書「Scenario 設計」の詳細）:**

- **状態（Pimpl）**
  - `Scene& m_scene`、`EngineConfig m_config`、`AssetResolver m_resolver`、`std::string m_path`（最後に Load したファイル）、`Scenario m_scenario`、`std::vector<ActorRuntime> m_actors`、`std::vector<ModelInstance*> m_ownedInstances`、`double m_time`、`double m_speed = 1.0`、`bool m_playing = false`、`std::function<void(const char*, const char*)> m_eventCb`、次に適用する cue のインデックス（ソート済み cue 順）。
  - `ActorRuntime`: actor 定義、`std::shared_ptr<ModelAsset> asset`、`ModelInstance* instance`、`Transform base`（現在補間を開始する基準値）、`bool visible`、初期 `Transform`、位置補間（active/start/duration/from/to/easing）、回転補間（同様）、モーション状態（`active`、motion/set/loop/baseSpeed/startTime、`stopped` フラグと stopTime）。
  - 所有インスタンス管理: `LoadFile`/`Reload`/`Reset`/`Seek` で runner 自身が `m_scene.AddInstance` したインスタンスのみを `m_scene.RemoveInstance` して破棄・再生成する。ホストが独自に追加したインスタンスには触れない。`~ScenarioRunner()` でも所有インスタンスを削除する。
- **Asset 解決**
  - 既定 resolver: `ActorKind::PC` → `ModelAsset::LoadPC(cfg, actor.pc, &res)`、`NPC` → `ModelAsset::LoadNPC(cfg, actor.npc, &res)`。カスタム resolver が設定されていればそれを使う。失敗（null）時は `LoadFile`/`Reload` が失敗 Result を返す（`res.message` または "Failed to load actor ..."）。
  - `LoadFile` はまず新しい Scenario の全 actor の asset を解決・検証してから、旧インスタンスを破棄して新インスタンスを作る（途中失敗で旧状態を壊さない）。成功時 `m_time=0`, `m_playing=false`, cue 未適用（次 cue index=0）、全 actor を初期 transform・visible=true・バインドポーズで生成。`m_scenario` を差し替え、`m_path` を保存。
  - `Reload()`: `m_path` が空なら失敗 Result。`Scenario::LoadFile(m_path, &tmp)` が失敗なら旧状態を維持して失敗 Result。成功時は `LoadFile` と同様に再構築（時刻 0・停止状態・cue 未適用。イベントは発火しない）。
  - `Reset()`: 現在の `m_scenario`（`GetScenario()` で編集された可能性がある）で所有インスタンスを初期状態に再構築し、`m_time=0`、`m_playing=false`、cue 未適用、補間・モーション状態クリア。イベントは発火しない。
  - cue の評価順: `m_scenario.cues` のインデックスを `time` 昇順で stable sort したものを使用（同時刻は元の順序）。`Reset`/`LoadFile`/`Reload`/`Seek` 時に再構築する。
- **イージング**
  - `linear`: `t`、`smooth`: `t*t*(3-2*t)`。`t` は `duration<=0` なら 1、それ以外 `clamp((time-start)/duration, 0, 1)`。
- **cue 適用（共通処理、`time` 時点の actor 状態に適用）**
  - 各 cue 適用前に、対象 actor の進行中補間を cue 時刻で評価して `base` に確定し、その補間を終了する（`setTransform` は position/rotation 両補間を確定してから設定。`moveTo` は位置補間のみ、`rotateTo` は回転補間のみを確定・置換。他方の進行中補間は継続してよい）。
  - `moveTo`: `from = 確定後の base.pos`、`to = cue.pos`、`duration`、`easing`。`duration<=0` は即時 `base.pos = to`。開始時刻 `cue.time`。既存の位置補間は上記で確定してから置換。
  - `rotateTo`: 同様に `base.rotY` → `cue.rotY`。
  - `setTransform`: 進行中の位置・回転補間を `cue.time` で確定し両方終了。`cue.pos` があれば `base.pos`、`cue.rotY` があれば `base.rotY`、`cue.scale` があれば `base.scale` を設定。
  - `face`: 対象 actor の現在位置（`cue.time` 時点。対象 actor の進行中補間も `cue.time` で評価）と `target` の現在位置から `rotY = atan2(dx, dz) * 180 / π`（`dx = target.pos.x - actor.pos.x`, `dz = target.pos.z - actor.pos.z`。left-handed Y 回転で +Z が (sin,cos) に向く式。`GetWorldMatrix` の `D3DXMatrixRotationY` と整合）。進行中の回転補間があれば確定して終了。位置補間は触らない。`target` が同じ actor の場合は現状維持（dx=dz=0 なら rotY=0 とする）。
  - `visible`: `visible = cue.visible`。インスタンスの `SetVisible` に反映（`false` なら非表示）。
  - `play`: モーションの存在を事前確認（`EnsureMotionSet` + `GetMotionNames` の先頭 3 文字一致）してから、対象 actor のモーション状態を `{active=true, stopped=false, motion=cue.motion, set=cue.motionSet, loop=cue.loop, baseSpeed=cue.speed, startTime=cue.time}` に更新し、`AnimationPlayer::Play(motion, {set, loop, speed=cue.speed})` を呼ぶ（モーション速度は `cue.speed` のみ。`m_speed` は掛けない）。存在しない場合は状態を変更せず `onLog(Warning, ...)` を出す（Update と Seek で同じ扱い）。
  - `stop`: 実行中のモーション状態を `{stopped=true, stopTime=cue.time}` にし、`anim.Stop()` を呼ぶ（現在ポーズ・時刻を保持）。`play` が無い状態での `stop` は何もしない。
  - `event`: イベントコールバックがあれば `(actor.empty() ? "" : actor.c_str(), eventName.c_str())` を呼ぶ。Seek 中は呼ばない。
- **transform 更新**
  - `time` 時点での actor の transform: `base` に進行中補間を適用した値（位置 `lerp(from,to,ease)`、回転 `lerp(from,to,ease)`、scale は `base.scale`）。インスタンスの `transform` に反映する。
- **`Update(dt)`**
  - `m_playing == false` なら何もしない（シナリオ時刻・モーション時刻とも進めない）。
  - `dt < 0` は 0 扱い。`m_speed` は負にしない（`SetSpeed` で 0 未満は 0 にクランプ）。
  - `newTime = m_time + dt * m_speed`。`cur = m_time`。
  - ソート済み cue のうち未適用で `time <= newTime` のものを順に処理する: まず `m_scene.Update(cue.time - cur)` でモーションを `cue.time` まで進め（差分 0 以上）、cue を適用し、`cur = cue.time`。`event` cue はここで発火する。
  - cue 処理後、`m_scene.Update(newTime - cur)` を呼び（`cur = newTime`）、全 actor の transform を `newTime` 時点で更新し、`m_time = newTime`。`Scene::Update` にはシナリオ時刻の差分を渡し、モーション速度は `cue.speed` のみなので、`SetSpeed` の倍率はシナリオ時刻の前進（`dt * m_speed`）にのみ掛かり、モーションは `(t - startTime) * cue.speed` に一致する。
  - 複数 actor の `play`/`stop` は各自の `AnimationPlayer` を操作する。`Scene::Update` は非表示を含む全所有インスタンスを進めるが、停止中モーションは `playing=false` なので前進しない。
- **`Play()` / `Pause()` / `SetSpeed(s)`**
  - `Play`: `m_playing=true`（Seek 後の実行中モーションは `Play` 済みで時刻も設定済みのため、次 `Update` から継続前進する。ただし Seek で `Play` して `Seek` した場合、`AnimationPlayer::IsPlaying()` は true のまま、停止中モーションは `Stop()` 済み）。
  - `Pause`: `m_playing=false`。
  - `SetSpeed`: `m_speed = max(0.0, 有限値)`。倍率はシナリオ時刻の前進のみに適用され、アニメーション速度は `cue.speed` のまま（`Scene::Update` へ渡すシナリオ時刻差分に反映される）。`Seek` のモーション時刻公式は `(t - cue.time) * cue.speed` なので `m_speed` は掛けない。
- **`Seek(t)`（決定論的復元）**
  - `t < 0` は 0 にクランプ（有限でなければ無視または 0）。イベントは発火しない。
  - 手順:
    1. 所有インスタンスを破棄して初期状態で再生成（同じ `asset` shared_ptr を再利用、resolver は再呼び出ししない）。`base` を初期 transform、`visible=true`、補間・モーション状態クリア。
    2. ソート済み cue のうち `time <= t` のものを順番に、イベント発火なしで適用する（`event` は無視）。各 cue 適用時は上記共通処理で補間確定・開始を行う。
    3. 全 actor の transform/visible を `t` 時点で反映する（進行中補間は `t` で評価）。
    4. 各 actor のモーション状態:
       - 実行中（active かつ stopped でない）: `anim.Play(motion, {set, loop, speed=baseSpeed})` → 成功時 `evalTime = (t - startTime) * baseSpeed` として `anim.Seek(evalTime)`（Core 側で loop なら剰余・非 loop なら末尾クランプ）。
       - 停止済み（stopped）: `evalTime = (stopTime - startTime) * baseSpeed` で `anim.Play(...)` → `anim.Seek(evalTime)` → `anim.Stop()`（停止時点のポーズを保持。`IsPlaying()` は false）。
       - モーションなし: 新規インスタンスのバインドポーズのまま。
    5. `m_time = t`。`nextCue` は `time > t` の最初の cue を指す（`Seek` で適用済みの cue を再適用しない）。`m_playing` は変更しない。
  - 同じ `t` に対する `Seek` は常に同じ transform / visible / ポーズ / モーション時刻を再現すること（決定論性）。`Seek` 後に `Play` して `Update(dt)` すると `t + dt*m_speed` から連続して進む。
- **その他**
  - `GetScenario()` は `m_scenario` への参照を返す（プログラム編集後は `Reset` → `Seek` で再適用できる）。
  - `SetEventCallback` は保持し、`LoadFile`/`Reload`/`Reset`/`Seek` でクリアしない。
  - すべてのメソッドで例外を外へ投げない（内部で失敗は Result / 無視）。スレッド安全性は不要（単一スレッド前提）。

- [ ] **Step 1: `ScenarioRunner.cpp` を実装**（上記仕様）。`EwhM_Scenario.vcxproj` に `<ClCompile Include="ScenarioRunner.cpp" />` を追加。
- [ ] **Step 2: ビルド確認**（Release x64 / Debug x64 0 エラー）
- [ ] **Step 3: 一時的な検証プログラム（リポジトリ外または削除前提、コミットしない）で以下を検証し、結果を報告**:
  - 実データ（ModelTest と同じ FFXI パス設定）で PC + NPC の簡易シナリオを `LoadFile` → インスタンス数確認
  - `moveTo`/`rotateTo` の中間時刻・終了時刻の補間値、重なり時の引き継ぎ、`setTransform` の省略フィールド維持
  - `face` の向き（atan2 式）
  - `play` の時刻公式（loop 剰余・非 loop クランプ）、`stop` で停止時点時刻保持
  - `Update` のイベント発火（1 回のみ）、`Seek` では発火しないこと
  - `Pause` 中に `Update` しても時刻・ポーズが変わらないこと、`SetSpeed(2)` でシナリオ・モーションが 2 倍進むこと
  - `Reset`/`Seek` の決定論性（同 t で同結果）、`Reload` でファイル変更が反映されること、ホスト追加インスタンスが残ること
  - 実データ読み込みは重いので、テストは最小限の実モデル（PC 1 + NPC 1）でよい
- [ ] **Step 4: Commit**
  ```bash
  git add src/scenario/ScenarioRunner.cpp src/scenario/ScenarioInternal.h src/scenario/EwhM_Scenario.vcxproj
  git commit -m "ScenarioRunner を実装（cue 適用・補間イージング・モーション制御・決定論的 Seek・Reload/イベント）

Co-Authored-By: Claude Code <noreply@anthropic.com>"
  ```

---

### Task 3: 検証用最小ホスト `samples/ScenarioSample` とサンプルシナリオ

**Files:**
- Create: `samples/scenario.json`（実データで読めるサンプルシナリオ）
- Create: `samples/ScenarioSample/ScenarioSample.vcxproj`
- Create: `samples/ScenarioSample/main.cpp`
- Modify: `ModelTest.sln`（ScenarioSample プロジェクト追加）
- Modify: `.gitignore`（`samples/bin/`、`samples/ScenarioSample/obj/`）

**Interfaces:**
- Consumes: `include/ewhm/ewhm.h` / `ewhm/Scenario.h`、`EwhM_Scenario`、`src/app/render/AppRenderer.h/.cpp`、shaders / `toon_ramp.bmp`（リポジトリルート、実行時 cwd）
- Produces: `samples/bin/<Platform>/<Configuration>/ScenarioSample.exe`（リポジトリルートから起動）

- [ ] **Step 1: サンプルシナリオ `samples/scenario.json` を作成**
  - PC 1 + NPC 1（または複数）の actor。Dno は `List/*.lst` の先頭列から有効な組み合わせを選ぶ（ModelTest の `WinMain.cpp` のコンボ初期化・初期ロードが成功する値と同じものを参考にする。`"0-0-0"` は未装備。NPC は `List/NPC_ROM*.lst` のエントリから `ParseDno` で解釈できる `body` を選ぶ。ModelTest の NPC コンボ初期化の実装を確認すること）。
  - 例: PC は `type: 0`（ヒューム♂）、race/face/head/body/hands/legs/feet に有効な Dno、NPC は `body` 有効値。`transform` で 2 体が並んで見える位置（例 PC `pos:[0,0,0]`, NPC `pos:[1.5,0,-0.5], rotY: 180`）。
  - cues: `time 0` で PC/NPC の `play`（例 `idl` loop true。実在するモーション名を使う）、`1.0` で PC `moveTo` `[1,0,1]` duration 1.0、`2.0` で NPC `face` PC、`3.0` で `event` name `"wave"`、`3.5` で `visible` false/true など、Reload/Seek で変化が分かる内容にする。
  - 実行して `LoadFile` が成功することを確認する（失敗したら Dno を見直す）。

- [ ] **Step 2: `samples/ScenarioSample/main.cpp` を作成**
  - WinMain（`int WINAPI WinMain` または `__stdcall`）: コマンドライン引数（既定 `samples/scenario.json`。`--ffxi <dir>`、`--list <dir>`、`--scenario <path>` を受け付ける。単純な argv 解析でよい）。
  - `EngineConfig` 構築: `ffxiDir` は `--ffxi` → それ以外は ModelTest と同じレジストリ `HKLM\SOFTWARE\PlayOnline\InstallFolder` の `"0001"`（`KEY_READ|KEY_WOW64_32KEY`）。末尾 `\` を付与。`listDir` は `--list` → 既定 `カレント\List`。`meshRedirectPath` / `texRedirectPath` は `.ini` の `MESH_PATH` / `TEX_PATH` を読む（`.ini` が無ければ空）。
  - 1280×720 の通常ウィンドウを作成（`RegisterClass`/`CreateWindowEx`、リサイズ可）。`WM_SIZE` で `AppRenderer::Resize`、`WM_CLOSE`/`WM_DESTROY` で終了。
  - `AppRenderer renderer; renderer.Initialize(hwnd, width, height)`。失敗時は MessageBox で終了。カメラは 2 actor が収まる固定初期値（例 `at={0,1.0,0}`, `eye={0,1.6,4.5}`, `up={0,1,0}`, fovY=PAI/4）、ライトは既定値、`options` は toon/outline/shadows/floorShadow 有効。必要なら左ドラッグ回転・ホイールズームを最小実装してよい（任意）。
  - `ewhm::Scene scene; ewhm::ScenarioRunner runner(scene, cfg);` `SetEventCallback` でイベント名を保持し `OutputDebugStringA` とウィンドウタイトルに表示。
  - `runner.LoadFile(scenarioPath)` に失敗したら `MessageBox` でエラー表示して終了。成功時 `runner.Play()`。
  - メインループ: `PeekMessage` でメッセージ処理、`steady_clock`/`QueryPerformanceCounter` で `dt` を計算（上限例 0.1s）。
    - キー（`WM_KEYDOWN`）:
      - `R`: `runner.Reload()` を呼び、成功なら `runner.Seek(localTime)`、失敗ならタイトルにエラー表示。その後、サンプル側の一時停止状態に合わせて `runner.Play()` / `runner.Pause()` を再適用。`F5` でも可。
      - `Space`: 一時停止/再開のトグル（サンプル側フラグと `runner.Pause()`/`runner.Play()` を同期）。
      - `Left` / `Right`: `localTime = max(0, localTime ∓ 0.5)` として `runner.Seek(localTime)`。
      - `Home`: `localTime = 0; runner.Seek(0)`。
      - `Esc`: 終了。
    - サンプルは `localTime` を保持し、再生中（一時停止でない）は `localTime += dt` する。
    - 毎フレーム `runner.Update(dt)` → `renderer.Clear(clearColor)` → `renderer.Render(scene)` → `renderer.Present()`。ウィンドウタイトルに `ScenarioSample t=%.2f [play/pause] event=<name>` を表示（`SetWindowTextA`）。
  - 終了時: `renderer.Shutdown()`、`runner` のデストラクタで所有インスタンスが `scene` から外れる（runner を renderer より先に破棄するスコープ順序に注意）。

- [ ] **Step 3: `samples/ScenarioSample/ScenarioSample.vcxproj` を作成**
  - Application / Win32 サブシステム（`<SubSystem>Windows</SubSystem>`）/ v143 / C++17 / `/utf-8 /FS` / CharacterSet MultiByte / 4 構成 / OutDir `$(ProjectDir)..\bin\$(Platform)\$(Configuration)\` / IntDir `$(ProjectDir)obj\$(Platform)\$(Configuration)\` / TargetName `ScenarioSample`。
  - IncludePath: `$(ProjectDir)..\..\include;$(ProjectDir)..\..\src\app\render;$(ProjectDir);$(IncludePath)`
  - ClCompile: `main.cpp`、`..\..\src\app\render\AppRenderer.cpp`（`AppRenderer.h` を ClInclude に追加）
  - ProjectReference: `..\..\src\scenario\EwhM_Scenario.vcxproj`（EwhM_Core は推移的に参照されるが明示追加してもよい）
  - DirectXTex: `..\..\packages\directxtex_desktop_win10.2026.4.1.1\build\native\directxtex_desktop_win10.targets` を import（`ModelTest.vcxproj` と同様の Ensure ターゲットも置く。相対パスは `..\..\packages\...`）。`AppRenderer.cpp` の `#pragma comment(lib,"DirectXTex.lib")` と合わせてリンクされる。
  - AdditionalDependencies: `d3d11.lib;dxgi.lib;d3dcompiler.lib;%(AdditionalDependencies)`（`timeGetTime` を使うなら `winmm.lib` も）
  - `ModelTest.sln` に ScenarioSample を追加（4 構成マッピング）。`.gitignore` に `samples/bin/` と `samples/ScenarioSample/obj/` を追加。

- [ ] **Step 4: ビルドとスモーク実行**
  - Release x64 / Debug x64 をビルドし 0 エラー。
  - リポジトリルートから `.\samples\bin\x64\Release\ScenarioSample.exe samples\scenario.json` を起動し、数秒間プロセスが生存して描画ループが回ること（ウィンドウタイトル更新等で確認）を確認してから、起動した自プロセスだけを停止する。
  - 可能ならシナリオの `LoadFile` 成功、複数 actor のインスタンス生成、キー `R`/`Space`/`Left`/`Right`/`Home` の動作を自動/手動で確認。モーダルは使わないので自動化しやすい。

- [ ] **Step 5: Commit**
  ```bash
  git add samples/scenario.json samples/ScenarioSample/ScenarioSample.vcxproj samples/ScenarioSample/main.cpp ModelTest.sln .gitignore
  git commit -m "AppRenderer と ScenarioRunner を使う検証用最小ホスト ScenarioSample とサンプルシナリオを追加

Co-Authored-By: Claude Code <noreply@anthropic.com>"
  ```

---

### Task 4: フェーズ4 全体検証

**Files:** なし（検証と必要な最小修正）

- [ ] **Step 1: 4構成ビルド**
  Debug/Release × x64/Win32 を msbuild でビルドし 0 エラー。警告（既存のレガシー警告と新規警告の区別）を記録する。

- [ ] **Step 2: 依存・残存参照チェック**
  ```bash
  git grep -n "nlohmann\|rapidjson\|json.hpp\|picojson\|jansson" -- . ':!docs' || true
  git grep -n "D3D11_\|ID3D11\|d3d11\|fbxsdk\|DirectXTex\|DirectX::\|MessageBox" -- src/scenario include/ewhm || true
  git grep -n "pPC\|pNPC\|g_mPCFlag\|g_mPCMotion\|InternalAccess\|Model.h" -- src/scenario || true
  ```
  期待: 外部 JSON ライブラリなし。`src/scenario` に d3d11/FBX/DirectXTex/UI/アプリグローバル/内部ヘッダ参照なし。`include/ewhm/ewhm.h` は内部クラス・d3d11 型を露出しない。
  `EwhM_Scenario.vcxproj` の依存が EwhM_Core のみであること（ProjectReference / AdditionalDependencies / IncludePath を確認）。

- [ ] **Step 3: シナリオ機能の一時検証プログラム（リポジトリ外または削除前提、コミットしない）**
  `EwhM_Core.lib` + `EwhM_Scenario.lib` をリンクし、実データで:
  - `Scenario::LoadFile` → `SaveFile` → `LoadFile` 往復一致、不正入力の失敗 Result
  - `ScenarioRunner`: 複数 actor 生成、`Seek` 決定論性、補間・face・visible、play/stop 時刻公式、イベント発火（Update のみ、Seek は発火しない）、Pause/SetSpeed、Reload 反映、ホスト追加インスタンス保持
  - `samples/scenario.json` が `LoadFile` 成功すること

- [ ] **Step 4: 検証サンプルの動作確認**
  `.\samples\bin\x64\Release\ScenarioSample.exe samples\scenario.json` をリポジトリルートから起動し:
  - 複数モデルの同時表示と影
  - シナリオ JSON を一時的に編集（例: コピーした JSON の cue の時刻・位置を変更）→ サンプルで `Reload`（R）→ `Seek`（矢印キー/Home）で挙動が変わること
  - 可能な範囲で自動（プロセス生存・タイトル等）、目視項目は未確認として報告

- [ ] **Step 5: 問題があれば修正してコミット**
  見つかった不具合を最小修正し、ビルドとチェックを再実施。コミットメッセージは日本語＋`Co-Authored-By: Claude Code <noreply@anthropic.com>`。

---

## フェーズ4 完了条件

- [ ] `EwhM_Scenario` 静的 lib が存在し、ModelTest.sln に含まれ、`EwhM_Core` と標準ライブラリのみに依存する
- [ ] `include/ewhm/ewhm.h`（と `ewhm/Scenario.h`）の `Scenario` / `ScenarioRunner` が設計書どおり実装され、JSON 入出力・cue 適用・補間・イージング・モーション制御・決定論的 Seek・Reload・イベントが動作する
- [ ] 外部 JSON ライブラリを追加していない
- [ ] `samples/ScenarioSample` が `src/app/render/` の AppRenderer を取り込み、複数モデルの同時表示＋影＋シナリオ再生（Reload/Seek）を動作させる
- [ ] 4構成ビルド 0 エラー、既存 ModelTest の機能に退行がない（手動未確認項目は明記）
