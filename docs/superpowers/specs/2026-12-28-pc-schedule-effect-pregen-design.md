# モデル別・Schedule 別エフェクト事前生成 設計案（案 A）(Phase 3-①)

日付: 2026-12-28 / 状態: 案 A 確定

## 1. 背景と目的

- AltanaView の PC タブ／NPC タブでは、モデルごとの Schedule 一覧（Hume Male で 66 件、`shwh` 等）から
  任意の Schedule を再生すると、モデルのモーション（`shwh` では腕を上げる）に加えて
  エフェクト（水柱・リング・星など）が同じ位置に重なって再生される。
- 現在の ModelTest の PC／NPC タブの Schedule 再生は `EwhM_Core` の `AnimationPlayer` による
  モーション再生のみで、エフェクトは再生されない。
- Effect タブは `effect_renew.txt` に列挙された魔法・アビリティ等の効果 DAT を対象にしており、
  PC／NPC ベースモデル DAT の type-7 Schedule は一覧に含まれない。
  Phase 2 で Effect タブの `0x3C` ターゲットスケジュール（Cure → `shwh`）は再生できるように
  なったが、PC／NPC タブの Schedule 再生とは独立している。
- Schedule の内容はモデルごとに異なり、参照先サブチャンクもモデルベース DAT・共有 `ROM\0\0.DAT`・
  モデル文脈に依存する。また `effect_renew.txt` の形式では任意 DAT の任意 Schedule を指定できない。

**目的:** 対象モデルの Schedule コンボに表示される各 Schedule について、`EwhM_Effect.dll` の
パース規則を正としてエフェクト定義を事前生成（カタログ化）し、ModelTest の PC／NPC タブ
Schedule 再生でモーション＋エフェクトを AltanaView と同等に再生できるようにする。

**非目的:** モデルモーション（`EwhM_Core`）の変更、Effect タブの一覧・再生仕様の変更、
新しいエフェクト表現方式の追加、ゲームデータの複製。

## 2. 対象モデルと Schedule

- **PC**: `WinMain.cpp` の `ListRace` のうち「なし（1-0-0）」を除く 8 種族。
  - ヒューム♂ `1-27-82` (`ROM\27\82.DAT`)
  - ヒューム♀ `1-32-58` (`ROM\32\58.DAT`)
  - エルヴァーン♂ `1-37-31` (`ROM\37\31.DAT`)
  - エルヴァーン♀ `1-42-4` (`ROM\42\4.DAT`)
  - タルタル♂ / タルタル♀ `1-46-93` (`ROM\46\93.DAT`、両性共通)
  - ミスラ `1-51-89` (`ROM\51\89.DAT`)
  - ガルカ `1-56-59` (`ROM\56\59.DAT`)
- **NPC**: NPC タブのモデルコンボに読み込まれるモデル（`List/NPC_ROM*.lst` 由来の NPC ボディ）。
- **対象 Schedule**: 各モデルの画面上の Schedule コンボに表示されるもの。
  - PC は (Basic)（`ModelAsset::GetScheduleNames(MotionSet::Default)`）と (Battle)（`MotionSet::Battle`）を対象とする。
    (Basic) に無い (Battle) 専用 Schedule（例: `ati0` / `atf0`）はモデルのベース DAT に type-7 や音声チャンク
    （`skaz` 等）が無いため、共通スケジュール DAT `ROM\10\0.DAT` の type-7 チャンクを解析し、
    カタログ行は `baseDat = モデルのベース DAT`、`sourceDat = ROM\10\0.DAT` として記録する。
  - PC の (Emote) / (WS) で追加表示される Schedule と、NPC の `MotionSet::Default` 以外はカタログ対象外
    （再生してもモーションのみ）。コンボに表示されない Schedule は対象外。
  - 表示名に対応する type-7 チャンクがモデルベース DAT（必要なら共有 `ROM\0\0.DAT`）、または
    Battle 専用の場合は `ROM\10\0.DAT` に無い、またはエフェクト内容が空の場合は「エフェクトなし」として記録する
    （モーションのみ再生）。

## 3. 現状（実測）

- PC ベース DAT `ROM\27\82.DAT` の Schedule コンボは 66 件。
- `shwh` のタイムライン（type-7 チャンク）:
  `0x01` → `0x03 hwmg` → `0x03 stwh` → `0x03 eis4` → `0x3B sswh` → `0x3B wash` → `0x00`。
  `EwhM_Effect` のターゲットスケジュール解決（PC ベース DAT → 共有 DAT）で再生すると、
  AltanaView PC タブの `shwh` と同じ水柱・リングが出ることを Task 8/9 で確認済み。
- `EwhM_Core` の Schedule 再生 (`Play(name, {schedule=true})`) は `shwh` のモーションを再生し、
  PC の腕上げは Task 9 で確認済み。
- AltanaView PC タブ `shwh` 再生は「モーション＋エフェクト」の同時再生。
- `EwhM_Effect` の公開 API は `effect_renew.txt` のエントリ（DAT パス＋表示名）単位の
  `AddEffect(index)` のみで、任意 DAT の任意 Schedule を直接指定する経路がない。

## 4. 採用方式（案 A: 事前生成カタログ方式）

### 4.1 基本構成

1. **オフライン生成ツール**（例: `tools/EffectScheduleGen`）が `EwhM_Effect.dll` のパーサ／解決ロジックを
   共有し、対象モデルのベース DAT と表示 Schedule を走査して、Schedule ごとのメタデータを生成する。
2. **生成カタログ**（`List/Effect/ScheduleEffects/` 配下のテキスト）をリポジトリに含める。
3. **実行時**は生成カタログを引き、`EwhM_Effect` が元のモデルベース DAT を直接読み込んで再生する
   （ゲームデータは複製しない）。
4. **ModelTest** の PC／NPC タブ Schedule 再生で、既存のモーション再生にエフェクト再生を追加する。

### 4.2 生成対象と出力（カタログ）

- 生成対象: 「2. 対象モデルと Schedule」の全モデル × 表示 Schedule。
  - PC: 8 種族（ベース DAT が同一のタルタル♂♀は 1 エントリにまとめる）。
  - NPC: NPC コンボに列挙される全モデル（`GetBaseDatPath()` のベース DAT 相対パスで重複排除）。
- 各エントリの項目（UTF-8・LF・9 列 TSV。旧 8 列形式も読み込み互換）:
  1. `baseDat`（ffxiDir 相対パス）
  2. `schedule`（4 文字名）
  3. `effectPlayable`（エフェクトとして可視内容があるか `0`/`1`）
  4. `durationMs` / 5. `frames`（`durationMs = frames * 1000 / 60`、上限 600 フレーム）
  6. `textureCount`（スケジュールを読む DAT 内の type `0x20` 数）
  7. `subChunks`（`0x03`/`0x3B`/`0x3C`/`0x57` で解決した参照名と解決先 DAT）
  8. `sourceDat`（スケジュールチャンクを読む DAT。空なら `baseDat`。PC (Battle) 専用は `ROM\10\0.DAT`）
  9. `displayName`（モデル名 + Schedule 名、UTF-8）
- 出力先: `List/Effect/ScheduleEffects/`（例: PC 用 `pc_schedules.txt`、NPC 用
  `npc_schedules.txt` を ROM リスト単位で分割）。
- 生成結果はコミット対象。FFXI データが無い環境では生成せず既存生成物を使用する。

### 4.3 生成ツールの処理

- `EwhM_Effect.dll` の解決処理（`ResolveSubChunk` / `CreateSubSchedule` 相当）と
  `BuildTargetScheduleContext` を内部ライブラリとして共有する。
- モデルごとに Schedule コンボ相当の列挙（`GetScheduleNames` と同じ名前集合）を行い、
  type-7 チャンクを `EwhM_Effect` のターゲットスケジュール解決と同じ規則
  （モデルベース DAT → 共有 `ROM\0\0.DAT`）で解決して、可視エフェクトの有無・尺を判定する。
- Schedule 本体だけでなく、`0x3C` で生成されるサブツリー（ターゲットスケジュール）と
  `0x57` で生成されるワールドアクションサブスケジュール（例: NPC `ati0` → `skaz`、PC `gur1` → `sdam` 等）も
  同じ own-file 解決規則（モデル自身の DAT → PC は既定ロードアウトのパーツ／武器 DAT → 共有 `ROM\0\0.DAT`）で辿る。
  PC の解析では既定ロードアウトから構築したコンテキスト DAT を `SetModelScheduleContextDats` で設定する。
- PC の既定ロードアウトは UI と同じく各パーツリスト（`List\<種族>顔/頭/胴/両手/両脚/両足/武器R/武器L/遠隔.lst`）の
  先頭エントリを使う。(Battle) モーション／スケジュールを読み込む際の装備・武器情報を UI と一致させるため。
- PC は (Default) と (Battle) の名前集合の和集合を走査し、Default に無い Battle 専用 Schedule のうち
  `ROM\10\0.DAT` に type-7 が存在するものだけ `sourceDat = ROM\10\0.DAT` として解析する。
  Default / Battle の両方にある Schedule は既存どおり `baseDat` を読む（Default 優先）。
- `--verify` は各非コメント行が 9 列（旧 8 列も許容）で 1 エントリとして解釈できることを確認する。
- NPC はモデル数が多いため、ROM リストごとに分割出力し、生成時間・サイズを計測する。
  必要なら「エフェクトあり」のエントリのみ出力する。

### 4.4 実行時 API（`EwhM_Effect`・実装確定）

- 生成カタログを読み込む API（Effect タブの `effect_renew.txt` / `LoadEffectList` とは独立）:
  - `Result LoadScheduleEffectList(const char* listPath)`（既存カタログを置き換え。失敗時は空）
  - `Result AppendScheduleEffectList(const char* listPath)`（既存カタログへ追記。失敗時は変更しない）
- 追加した主な API:
  - `int GetScheduleEffectCount() const` / `ScheduleEffectEntryInfo GetScheduleEffect(int index) const`
  - `int FindScheduleEffect(const char* baseDatRelPath, const char* schedule4) const`
    （`baseDatRelPath` は `/` を `\` と同一視した大文字小文字無視比較、`schedule4` は 4 文字完全一致。見つからなければ `-1`）
- 再生は 4.5 の分離要件を満たすため、Effect タブのインスタンス（`AddEffect` 等）とは独立した
  PC／NPC 2 スロットで行う。
  - `ScheduleEffectEntryInfo` に `sourceDat` を追加（空なら `baseDat`）。
  - `Result StartScheduleEffect(const char* baseDatRelPath, const char* schedule4, bool targetIsPc)`:
    カタログ検索 → `effectPlayable` 判定 → 同スロット停止 → `loadDat = sourceDat が空なら baseDat、それ以外は sourceDat`
    の DAT を直接読み込んで `schedule4` の type-7 チャンクを構築。PC (Battle) 専用 Schedule は
    `sourceDat = ROM\10\0.DAT` を読み込み、`ati0` の音声 `skaz` 等（type `0x3D`、soundNo=6036）を解決する。
    エラーは `"EffectSystem is not initialized"` / `"Schedule effect not found: <baseDat> <schedule>"` /
    `"Schedule effect has no visible effect: <schedule>"` / `"Failed to load schedule effect: <DAT> <schedule>"`
    （`<DAT>` は読込失敗時 `sourceDat`、構築失敗時 `baseDat`）。
    再生する `Effect` は `targetScheduleOwnFile = true` とし、op `0x3C` はまず自モデルのベース DAT →
    共有 `ROM\0\0.DAT` の順で解決し、どちらにも無い場合のみ `SetTargetScheduleDat` で設定された
    ターゲットスケジュール DAT（未設定なら共有のみ）を参照し、それでも無ければ no-op とする。
    また、モデルスケジュールの op `0x57` も `targetScheduleOwnFile` のときは `0x03` と同様に
    タイムラインを継続したままサブスケジュールを生成する。
    - 探索順: `e->file`（モデルのベース DAT または `sourceDat`）の type-7 →
      PC モデル Schedule（`targetScheduleUseContext = true`）のときはホストが設定した
      コンテキスト DAT（PC のロード済みパーツ／武器 DAT）の type-7 → 共有 `ROM\0\0.DAT`。
    - NPC `ati0` の `0x57 skaz` はモデル DAT 内の type-7 `skaz` → `0x0A skaz` →
      type-`0x3D` `skaz` の soundNo で発音する。
    - PC Basic の `0x57`（例: `gur1→sdam/vdam`、`lhit→eflg/selg`、`ls06→kalg/lgot/lgin`、
      `ls00→ksng`）は参照先がレースのベース DAT ではなく、ロード済みの顔 (`ROM\27\87` 等)・
      胴 (`ROM\28\7` 等)・遠隔 (`ROM\31\82` 等)・武器 DAT に含まれるため、コンテキスト DAT で解決する。
      未装備パーツにのみ存在する参照（例: `chlg` は投擲武器 `ROM\31\83`〜`87` のみ）は、
      そのパーツを装備してロードした場合だけ解決し、それ以外は no-op。
    - `EffectSystem::SetScheduleContextDats(const char* const* relDatPaths, int count)` で
      コンテキスト DAT を差し替える（PC スロットを停止してから読み込み直す）。
      ModelTest は `PcLoadout` の DNO（race/face/head/body/hands/legs/feet/weaponR/weaponL/weaponRanged）から
      相対 DAT パスを構築して設定し、起動時と `ReloadPcAsset` の停止後に更新する。
    - Effect タブ（`targetScheduleOwnFile = false`）の `0x57` は従来どおり `worldContext` のみを参照する。
  - `void StopScheduleEffect(bool targetIsPc)`: 指定スロットを停止（未初期化・再生なしでも安全）。
  - スロットは `GetActiveEffects` に現れず、同時再生数（`kMaxActiveEffects` = 8 件）に数えない。
    `RemoveAllEffects` / `SetTargetScheduleDat` / カテゴリ切替では停止せず、`Shutdown` で停止する。
- ターゲット行列は再生対象モデル（PC なら PC、NPC なら NPC）の Transform／Bone 行列を使用
  （Phase 2 の ① と同じ規則）。スロット内の `0x3C` サブスケジュールも同じスロットの行列を使う。

### 4.5 ModelTest 統合

- PC タブ／NPC タブで Schedule を選んで Play したとき:
  1. `PlayPcMotion` / `PlayNpcMotion`（`schedule=true`）でモーション再生。AltanaView と同様、
     **Schedule は 1 回のみ再生して最終ポーズを保持**し、Motion 行はループ再生する（`loop = !schedule`）。
  2. 生成カタログに該当 Schedule があれば `StopScheduleEffect` → `StartScheduleEffect` でエフェクトを
     開始し、そのモデル（PC または NPC）の Transform／Bone 行列に追従させる。
  3. Stop ボタン: 一時停止（`animPaused = true`）＋エフェクトスロット停止。
  4. Reset ボタン: 一時停止中で Schedule ラジオ選択中なら `Play*Motion` でモーションから再生し直し、
     `Play*ScheduleEffect` でエフェクトも再開する（Motion 行は `Seek(0)`）。
  5. 別 Schedule 切替: `Play*Motion` の成否に依らずスロットを選択中 Schedule に合わせ、一時停止中は停止。
  6. Schedule 行の Play ボタン（`Play*Item`）: モーション再生（`Play*Motion(..., true)`）が失敗しても
     エフェクト開始（`Play*ScheduleEffect`）に成功すれば再生成功として扱い、ラジオを Schedule に切り替えて
     一時停止を解除する（モーションキューを持たず音声・エフェクトのみの Schedule、例: NPC `vsng` 用）。
     モーション・エフェクトの両方が失敗した場合のみ再生失敗として状態を変更しない。
- **再生中フラグ**: `EwhM_Core` の `AnimationPlayer::Advance` は非ループ再生が終端に達したら
  `playing = false` にする（最終ポーズは保持）。Schedule 1 回再生の終了後は `IsPlaying() == false` になる。
- **装備・本体変更時の再読込**: `ReloadPcAsset` / `ReloadNpcAsset` は再読込前の再生状態
  `animWasPlaying` を保持し、旧エフェクトを停止する。Schedule 選択中かつ非一時停止では、
  Schedule の選択が変わったか `animWasPlaying == true` の場合のみ新しい baseDat でモーション＋エフェクトを
  先頭から再生し直す。すでに 1 回再生が終了して停止した Schedule（`animWasPlaying == false`）は
  最終ポーズを維持し、音声も再開しない（停止フラグを音声再生側が参照する）。
  一時停止中は選択変更または復元失敗（`animWasPlaying && !IsPlaying()`）の場合のみモーションを
  再設定し、エフェクトは開始しない。
- 画面の「同時表示」状態（PC のみ／NPC のみ／両方）に関係なく、再生対象モデルの行列にのみ追従する。
- Effect タブの `0x3C` ターゲットスケジュール再生と二重再生にならないよう、
  PC／NPC タブ由来のエフェクトは Effect タブの一覧・ハンドルとは分離して管理する。

### 4.6 エラー処理

- 生成カタログに該当なし → モーションのみ再生（エフェクトなし）。
- 生成時に未解決だった Schedule → 生成時に警告ログを残し、実行時は無視。
- PC レース変更／NPC 本体変更 → 旧モデルのエフェクトを停止し、新モデルのベース DAT に切り替える。
- 再生中にモデル再読込 → Phase 2 の `SetTargetScheduleDat` と同じ手順で停止してから差し替え。
- 生成カタログが存在しない／壊れている → エフェクトなしでモーションのみ継続。

## 5. 検証案

- 生成物のゴールデン: `ROM\27\82.DAT` の `shwh` が `effectPlayable=true`、参照
  `hwmg`/`stwh`/`eis4`/`sswh`/`wash`、尺・フレーム数が実測と一致。
- 生成物は PC 585 行（playable 261、`sourceDat=ROM\10\0.DAT` 30 行）、NPC 57175 行（playable 36210）で、
  `--verify` が両ファイル OK。PC (Battle) の `ati0` が 7 ベース DAT すべてで
  `effectPlayable=1`・`sourceDat=ROM\10\0.DAT` として収録される。
- 対象 PC 8 種族と NPC リスト全件で生成が完了し、クラッシュ・無限ループがない。
- ModelTest PC タブで `shwh` 再生時にモーション＋エフェクトが同時に出て、
  AltanaView の PC タブ `shwh` と見た目が一致する。
- ModelTest PC タブ Action `(Battle)` で `ati0` を再生すると、モーションとともに `ROM\10\0.DAT` の
  `skaz` 音声（soundNo=6036）が再生される（`StartScheduleEffect OK` / `SoundPlay` をログで確認）。
- ModelTest PC タブの Basic Schedule（例: `gur1`/`lhit`/`ls06`）で `0x57` 参照（`sdam`/`eflg`/`kalg` 等）が
  ロード済みパーツ／武器 DAT から解決される。`SetScheduleContextDats` と 0x57 コンテキスト検索の単体テストを追加する。
- ModelTest NPC タブでも Schedule 再生でモーション＋エフェクトが出る。
- NPC `1-309-021`（`ROM\309\21.DAT`）の `ati0` は `0x57 skaz` をモデル DAT から解決し、
  type-7 `skaz` 内の `0x0A skaz`（soundNo=6036）が再生される（`1-309-*` で `0x57` を使う 54 モデルが対象）。
  op `0x57` をモデル DAT から解決する単体テストを追加する。
- Schedule は 1 回再生後に最終ポーズを保持し、Motion はループする。
- Stop／Reset／Schedule 切替／PC レース変更／NPC 変更／再読込でエフェクトが残らない。
  1 回再生が終了した後に装備を変更しても音声だけが再開しない。再生中に装備を変更すると
  新しい baseDat でモーション＋音声が先頭から再生される。
- 同時表示 ON/OFF、Bone 切替でエフェクトが対象モデルに追従する。
- 既存の Effect タブ（Cure の `0x3C` 等）と回帰がない。Effect タブでは `0x3C` 後も本体タイムラインが
  継続し、黒魔法ファイアII は PC 側 `shbk` と NPC 側の炎本体が同時に再生される。
