# タブ切り替え UI 設計(PC / NPC / 表示)

日付: 2026-12-23
対象: `src/app/WinMain.cpp`, `src/app/resource.rc`, `src/app/resource.h`, `include/ewhm/ewhm.h`, `src/core/Model.cpp`, `src/core/Model.h`, `src/core/EwhMCoreApi.cpp`

## 目的と理由

現在の「種族・装備等」ダイアログ(`IDD_DIALOG2`)は、PC/NPC のラジオ切り替え、種族・装備のコンボ、モーション選択、再生コントロール、表示設定(toon/toon2/両面/同時)を 1 画面に同居させている。AltanaView のように「PC」「NPC」をタブで分け、表示に関する共通設定を「表示」タブにまとめることで、画面の役割を分かりやすくする。

## ゴール

- ダイアログを `PC` / `NPC` / `表示` の 3 タブ構成にする。
- 各タブの配置を AltanaView に寄せる:
  - PC タブ: 種族・顔・装備・武器の選択と Action(モーション選択 + Play/Pause)
  - NPC タブ: NPC 選択と Action(モーション選択 + Play/Pause)
  - 表示タブ: 「同時」チェック、toon / toon2 / 両面チェック、共通の再生コントロール(一時停止・スライダー)
- 既存のコントロール ID と処理ロジック(`WM_COMMAND` のハンドラ、アセット再読み込み処理)を最大限維持する。
- スケジュール `[07]` の読み込みを EwhM コアに追加し、Schedule 行から再生できるようにする(AltanaView と同じ命令列フォーマット)。

## 非ゴール

- AltanaView の Effect / Field / Music / File / Image タブの追加
- PC 装備の「種類 + アイテム」2段コンボ化(現状のスロット別 1 コンボを維持)
- 武器の Load / Save ボタンの新規追加
- NPC 選択コンボのリストボックス化(現状のコンボを維持)
- 描画側(レンダラー/シェーダー)の変更。EwhM の変更はスケジュール読み込み・再生 API の追加に限定する

## 検討した案

1. **再生コントロールもすべて「表示」タブへ集約** — モーション選択は PC/NPC タブ、再生は表示タブに分断されるため却下。
2. **AltanaView 型: Action は各タブ、共通表示設定は「表示」タブ**(採用) — モーション選択と再生が同じタブに揃い、AltanaView の操作感にも近い。
3. **PC/NPC の 2 タブのみで、再生・表示設定は共通ヘッダに残す** — 変更は小さいが、画面の詰め込みが解消されないため却下。

## 画面構成

```
[ PC ] [ NPC ] [ 表示 ]
┌ 選択中タブの内容 ───────────────────────────────┐
│                                                  │
└──────────────────────────────────────────────────┘
```

### PC タブ

```
┌ 種族・装備 ──────────────────────┐
│ 種族 [Tarutaru        ▼]         │
│ 顔   [Female F1A      ▼]         │
│ 頭   [Leather Bandana ▼]         │
│ 胴   [Leather Vest    ▼]         │
│ 両手 [Leather Gloves  ▼]         │
│ 両脚 [Leather Trousers▼]         │
│ 両足 [Leather Highboots▼]        │
├ 武器 ────────────────────────────┤
│ 右手 [Bronze Axe      ▼]         │
│ 左手 [Shield          ▼]         │
│ 遠隔 [None            ▼]         │
├ Action ──────────────────────────┤
│ [(Basic) ▼] [(Basic)        ▼]  │
│ ◉ Schedule: [cabk ▼] / 67 [Play] │
│ ○ Motion:   [idl  ▼] / 70 [Play] │
│             [Stop] [Reset]       │
└──────────────────────────────────┘
```

- 使用コントロール: `IDC_COMBO1`〜`IDC_COMBO7`, `IDC_COMBO10`〜`IDC_COMBO12`, `IDC_COMBO_SCHEDULESET`(新規・Action 種別の単一コンボ), `IDC_COMBO8`(Sched/Motion それぞれに別コンボを用意: モーション一覧は既存 `IDC_COMBO8`、スケジュール一覧は新規)、`IDC_RADIO_SCHEDULE` / `IDC_RADIO_MOTION`(新規)、行ごとの件数ラベル(`/ 67`)と Play ボタン(新規)、Action グループ下部の Stop / Reset ボタン(`IDC_BTN_STOP_PC` / `IDC_BTN_RESET_PC`、新規)。Play は AltanaView と同様に Schedule 行・Motion 行それぞれに置く。
- 上部の Action 種別コンボは 1 つに統合し、Schedule と Motion の両方へ同じ種別を適用する。項目は `(Basic)` / `(Battle)` / `(Emote)` / `(WS)` とし、それぞれ `MotionSet::Default` / `Battle` / `Emote` / `WeaponSkill` に対応付ける。
- 種別コンボの選択変更時は現状のラジオ変更時と同じく `EnsureMotionSet` → 該当一覧コンボの再構築 → 先頭項目の再生を行う。
- ラジオ `Schedule` / `Motion` はどちらの一覧を再生対象にするかの切り替え。選択中の行の Play がその一覧の項目を再生する。
- Schedule / Motion ラジオはリソース上で隣接配置して同一ラジオグループにする。`WM_COMMAND` では `IsDlgButtonChecked` ではなく通知元のコントロール ID(`LOWORD(wParam)`)で再生する行を判定する(クリック時に他方のチェックが外れる順序に依存しないため)。
- **スケジュールのデータについて**: `[07]`(スケジュール)は AltanaView のモデル側スケジュールと同じ命令列フォーマットなので、それを読み込んで再生する(詳細は「スケジュール読み込み」を参照)。スケジュール一覧が取得できた場合は Schedule 行を有効化し、一覧が 0 件のモデルでは Schedule 行(ラジオ・コンボ・Play)を無効化する。

### NPC タブ

```
┌ NPC ─────────────────────────────┐
│ 本体 [Aldo            ▼]         │
├ Action ──────────────────────────┤
│ ◉ Schedule: [cabk ▼] / 9  [Play] │
│ ○ Motion:   [wlk  ▼] / 12 [Play] │
│             [Stop] [Reset]       │
└──────────────────────────────────┘
```

- 使用コントロール: `IDC_COMBO31`, `IDC_COMBO9`(モーション一覧)、NPC 用スケジュール一覧コンボ(新規) + 行ごとの件数ラベルと Play ボタン、Stop / Reset ボタン(`IDC_BTN_STOP_NPC` / `IDC_BTN_RESET_NPC`)。NPC は `MotionSet::Default` 固定なので、PC タブのような種別コンボは置かない(AltanaView でも NPC タブには上部の種別コンボが無い)。
- スケジュール一覧が 0 件の場合は PC タブと同様に Schedule 行を無効化する。

## スケジュール読み込み(EwhM コア)

`[07]` チャンクは AltanaView のモデル側スケジュールと同等の命令列フォーマット。チャンク先頭 4 文字がスケジュール名(4 文字)、命令列はチャンクオフセット `+0x50` から始まる。

- 命令 1 つ: `op = p[0]`, `lenWords = p[1] & 0x1F`(命令長 = `lenWords * 4` バイト), `delay = u16 @ +4`(60fps フレーム), `param = u16 @ +6`, `name = 4 文字 @ +8`。`op == 0` または `lenWords == 0` で終端。
- 命令は順に実行され、モーション名(`0x2b`)、入れ子スケジュール(`0x07`, op 0x57 または op 0x03 の参照先が `0x07` の場合)、エフェクト/サウンド等を参照する。ModelTest はモーションと入れ子スケジュールのみ再生し、それ以外は読み飛ばす(遅延は加算する)。
- 参照名は、読み込み済みのモーション一覧(同じ `MotionSet`)またはスケジュール一覧に対して 4 文字名で解決する。モーションは既存の 3 文字プレフィックス一致も許容する。
- `CModel` にモーション種別ごとのスケジュール定義リスト(スケジュール名 + 命令列)と読み込み済みフラグを追加する(PC は `MotionSet` ごと、NPC は `Default` のみ)。
- `CModel::LoadMotionFromFileTo` のチャンク走査で、`type == 0x2b` は従来どおりモーション用リストへ、`type == 0x07` はスケジュール定義リストへ命令列を格納する。読み込み対象のファイルは既存のモーション読み込みと同じ解決経路を使う。同名スケジュールは置き換える。
- EwhM API に以下を追加する:
  - `ModelAsset::GetScheduleNames( MotionSet = MotionSet::Default )` — スケジュール名の一覧(4 文字名、重複除去、チャンク順)。
  - `PlayOptions` に `bool schedule = false` を追加。`AnimationPlayer::Play( name, options )` で指定時はスケジュール定義を展開し、`delay/60` 秒で進むタイムラインに沿ってモーションを切り替えて再生する。モーション参照が 1 つも解決できないスケジュールは `Play` が false を返す。
  - スケジュール再生中も `Advance` / `Seek` / `GetDuration` が機能する(入れ子スケジュールは再帰展開、深さガード付き)。
- `EnsureMotionSet` に相当するスケジュールの読み込み保証は `GetScheduleNames` / `Play` 内で行い、モーション読み込み済みなら読み込み済みフラグでキャッシュする。

### 表示タブ

```
┌ 表示 ────────────────────────────┐
│ □ 同時表示 (PC と NPC を並べる)  │
│ □ toon   □ toon2   ☑ 両面        │
├ 再生 ────────────────────────────┤
│ 対象: PC / NPC / PC+NPC          │
│ [一時停止 / 再開]                │
│ [====●──────────]  0 / 0         │
└──────────────────────────────────┘
```

- 使用コントロール: `IDC_CHECK4`(同時), `IDC_CHECK1`(toon2), `IDC_CHECK2`(toon), `IDC_CHECK3`(両面), `IDC_BTN_PAUSE_ALL`(新規), `IDC_SLIDER_ANIM`, `IDC_STATIC_ANIM_TIME`, `IDC_STATIC_ANIM_TARGET`(新規ラベル)。
- 初期状態では「両面」(`IDC_CHECK3`)をチェック済みにする(`dispBackFace = true`)。toon / toon2 / 同時は未チェック。

## 挙動の仕様

### タブと pcActive

- `IDC_RADIO8`(PC) / `IDC_RADIO9`(NPC) と、モーション種別ラジオ `IDC_RADIO1`〜`IDC_RADIO4` は廃止する。タブ選択で `app.pcActive` を決める。
  - PC タブ選択 → `pcActive = true`
  - NPC タブ選択 → `pcActive = false`
  - 表示タブ選択 → `pcActive` は直前の値を維持する。
- タブ切り替えはモデルの再読み込みを伴わない。現在の表示状態(`dispBoth` / `pcActive`)をそのまま反映する(`ApplyInstanceVisibility` を呼ぶ)。
- 「同時」チェックは `表示` タブにのみ存在し、オンの間はタブに関係なく PC と NPC の両方を表示する(現状の `dispBoth` の挙動を維持)。
- 同時表示時の配置は PC を X=+1.125、NPC を X=-1.125、両者とも Z=0 とする(Z 位置を揃え、X 間隔 2.25)。

### 再生(各タブの Action と 表示 タブの共通操作)

- 再生状態は現状どおりアプリ全体で 1 つ(`app.animPaused`)。
- PC/NPC タブの各行の Play ボタンは、その行のコンボで選択中の項目を再生する(Schedule 行はスケジュール、Motion 行はモーション)。再生時は `app.animPaused = false` にして再生を再開する。一時停止状態は共通なので、同時表示中は両方に効く(現状の `ApplyPauseSpeedToPlayers` と同じ)。
- コンボの選択変更時は、これまでどおり選択した項目を再生する(ラジオ Schedule/Motion のどちらの行かで再生する一覧を切り替える)。
- PC/NPC タブの Stop ボタンは `app.animPaused = true` にして再生を一時停止する。Reset ボタンは対象キャラのアニメーションを `Seek(0.0)` で先頭に戻す(一時停止状態は変更しない)。
- 表示タブの「一時停止/再開」ボタンは `app.animPaused` をトグルし、一時停止中は「再開」、再生中は「一時停止」と表示する。
- 表示タブのスライダーの対象:
  - 同時表示がオフ: アクティブなキャラ(直前の PC/NPC タブ選択)のみ。
  - 同時表示がオン: PC と NPC の両方。範囲と時刻表示はアクティブなキャラの尺を基準にし、シーク時は同じ秒数を各キャラの尺でクランプして `Seek` する。
  - 対象は `IDC_STATIC_ANIM_TARGET` に「PC」「NPC」「PC + NPC」と表示する。
- 同時表示のチェックは、PC と NPC の両方のインスタンスが存在する場合のみ有効。存在しない場合はチェックボックスを無効化する。

### リソースと実装方針

- `IDD_DIALOG2` に `SysTabControl32`(`IDC_TAB_MAIN`)を追加し、ダイアログサイズをタブ分の高さに合わせて広げる。
- 各ページのコントロールは 1 つのダイアログ上に配置したまま、タブ選択に応じて `ShowWindow` で表示/非表示を切り替える(`ShowTabPage(app, page)` ヘルパー。表示状態を配列で管理し、グループ化して隠す)。ページごとの子ダイアログ分割は行わない。
- `WM_NOTIFY` の `TCN_SELCHANGE` で `pcActive` 更新とページ表示切り替えを行う。
- 既存 `WM_COMMAND` ハンドラのコントロール ID 参照は維持し、Action ボタンのようにタブごとに重複するコントロールのみ新規 ID を割り当てて共通ハンドラから呼び分ける。
- `UpdateAnimControlState` は表示タブのスライダー/ラベルと、両タブの Play/Pause ボタン表示を更新するように拡張する。

## 実装者に委ねる点

- タブ追加後のダイアログの具体的なサイズ・座標調整(既存のコントロール間隔を踏襲)。
- 新規コントロール ID の採番(`resource.h` の `_APS_NEXT_CONTROL_VALUE` 以降)。
- タブ表示切り替え用の表示コントロールリストの持ち方。
- 各 Action ボタンのラベル表記(日本語/英語は既存 UI に合わせる)。
- スケジュールチャンク(`0x07`)が実際にどの DAT ファイルに含まれるかは実データで確認し、既存のモーション読み込み経路(`LoadDefaultMotionTo` / `LoadPCMotionTo` / `LoadNPCMotionTo`)で拾えない場合は、モーションと同じ Dno 解決方法でスケジュール用ファイルを追加読み込みする。
