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
- **対象 Schedule**: 各モデルの画面上の Schedule コンボに表示されるもの
  （`ModelAsset::GetScheduleNames(MotionSet::Default)` の結果）。PC は (Basic)（`MotionSet::Default`）の
  表示 Schedule のみを対象とし、PC タブで他のスケジュール種別（(Battle) / (Emote) / (WS)）に切り替えると
  追加表示される Schedule（`LoadPCMotionTo` / `UpsertSchedule` でセットに追加されるもの）はカタログ対象外
  （再生してもモーションのみ）。NPC は `MotionSet::Default` のみ。コンボに表示されない Schedule は対象外。
  - 表示名に対応する type-7 チャンクがモデルベース DAT（必要なら共有 `ROM\0\0.DAT`）に無い、
    またはエフェクト内容が空の場合は「エフェクトなし」として記録する（モーションのみ再生）。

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
- 各エントリの項目:
  - `baseDat`（ffxiDir 相対パス）, `schedule`（4 文字名）
  - `effectPlayable`（エフェクトとして可視内容があるか）
  - `subChunks`（`0x03`/`0x3B`/`0x3C` で解決した参照名と解決先 DAT）
  - `durationMs` / `frames`、`textureCount`、`displayName`（実装確定。`durationMs = frames * 1000 / 60`）
- 出力先: `List/Effect/ScheduleEffects/`（例: PC 用 `pc_schedules.txt`、NPC 用
  `npc_schedules.txt` を ROM リスト単位で分割）。
- 生成結果はコミット対象。FFXI データが無い環境では生成せず既存生成物を使用する。

### 4.3 生成ツールの処理

- `EwhM_Effect.dll` の解決処理（`ResolveSubChunk` / `CreateSubSchedule` 相当）と
  `BuildTargetScheduleContext` を内部ライブラリとして共有する。
- モデルごとに Schedule コンボ相当の列挙（`GetScheduleNames` と同じ名前集合）を行い、
  type-7 チャンクを `EwhM_Effect` のターゲットスケジュール解決と同じ規則
  （モデルベース DAT → 共有 `ROM\0\0.DAT`）で解決して、可視エフェクトの有無・尺を判定する。
- Schedule 本体だけでなく、`0x3C` で生成されるサブツリー（ターゲットスケジュール）も
  同じ解決規則で辿る。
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
  - `Result StartScheduleEffect(const char* baseDatRelPath, const char* schedule4, bool targetIsPc)`:
    カタログ検索 → `effectPlayable` 判定 → 同スロット停止 → ベース DAT を直接読み込んで
    `schedule4` の type-7 チャンクを構築。エラーは
    `"EffectSystem is not initialized"` / `"Schedule effect not found: <baseDat> <schedule>"` /
    `"Schedule effect has no visible effect: <schedule>"` / `"Failed to load schedule effect: <baseDat> <schedule>"`。
    再生する `Effect` は `targetScheduleOwnFile = true` とし、op `0x3C` はまず自モデルのベース DAT →
    共有 `ROM\0\0.DAT` の順で解決し、どちらにも無い場合のみ `SetTargetScheduleDat` で設定された
    ターゲットスケジュール DAT（未設定なら共有のみ）を参照し、それでも無ければ no-op とする。
  - `void StopScheduleEffect(bool targetIsPc)`: 指定スロットを停止（未初期化・再生なしでも安全）。
  - スロットは `GetActiveEffects` に現れず、同時再生数（`kMaxActiveEffects` = 8 件）に数えない。
    `RemoveAllEffects` / `SetTargetScheduleDat` / カテゴリ切替では停止せず、`Shutdown` で停止する。
- ターゲット行列は再生対象モデル（PC なら PC、NPC なら NPC）の Transform／Bone 行列を使用
  （Phase 2 の ① と同じ規則）。スロット内の `0x3C` サブスケジュールも同じスロットの行列を使う。

### 4.5 ModelTest 統合

- PC タブ／NPC タブで Schedule を選んで Play したとき:
  1. 既存どおり `PlayPcMotion` / `PlayNpcMotion`（`schedule=true`）でモーション再生。
  2. 生成カタログに該当 Schedule があれば `EwhM_Effect` でエフェクトを開始し、
     そのモデル（PC または NPC）の Transform／Bone 行列に追従させる。
  3. Stop／Reset／別 Schedule 切替／PC レース変更／NPC 本体変更時は対応するエフェクトを停止・差し替え。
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
- 対象 PC 8 種族と NPC リスト全件で生成が完了し、クラッシュ・無限ループがない。
- ModelTest PC タブで `shwh` 再生時にモーション＋エフェクトが同時に出て、
  AltanaView の PC タブ `shwh` と見た目が一致する。
- ModelTest NPC タブでも Schedule 再生でモーション＋エフェクトが出る。
- Stop／Schedule 切替／PC レース変更／NPC 変更／再読込でエフェクトが残らない。
- 同時表示 ON/OFF、Bone 切替でエフェクトが対象モデルに追従する。
- 既存の Effect タブ（Cure の `0x3C` 等）と回帰がない。
