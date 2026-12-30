# EwhM (ModelTest) - FFXI Model Viewer & Converter

`EwhM` は、FFXI (Final Fantasy XI) がインストールされた環境において、ゲーム内のキャラクターモデルやデータを閲覧・変換するためのツールです。通常は見ることのできない詳細なモデル構造やアニメーションを確認することができます。

## 概要

- **目的**: FFXI のモデルデータを DirectX 11 を使用してレンダリングし、視覚的に確認・解析すること。
- **特徴**: FFXI 独自のデータ形式（DAT）や内部データ（DAT2）の読み込みに加え、標準的な 3D 形式（FBX, MQO, X-file）への出力をサポートします。

## スクリーンショット

### キャラクター表示例

![メインキャラHM♀](docs/images/char_main_hm_f.png) ![NPCザイドⅡ](docs/images/char_npc_zeid_2.png)
![NPCリリゼット](docs/images/char_npc_lilisette.png) ![Ark Angel HM](docs/images/char_aa_hm.png)

> [!NOTE]
> 上記画像はキャラクターの表示例です。

### DX11レンダリング（Phong反射 + シャドウマップ）

![DX11 Phong反射・シャドウマップ対応](docs/images/steel.png)

### 4面図保存例（正面・背面・左側面・右側面）

バインドポーズ・正射影・シャドウなしで4方向を 1024×1024 PNG として出力します。

### 操作パネル

コントロールパネルは AltanaView 風の `PC` / `NPC` / `表示` / `Effect` の 4 タブ構成です。

![操作パネル](docs/images/ui_panel.png)

| タブ / セクション | 内容 |
|---|---|
| PC タブ: 装備等 | 種族・顔・頭・胴・両手・両脚・両足の装備をコンボボックスで選択 |
| PC タブ: 武器等 | 右手・左手・遠隔の武器をコンボボックスで選択 |
| PC タブ: Action | Action 種別コンボ（(Basic)/(Battle)/(Emote)/(WS)、Schedule／Motion 共通）、Schedule 行（入れ子スケジュールを含む `[07]` スケジュールの再生。カタログにエフェクトがあればモーションと一緒に再生。カタログ対象はスケジュール種別 (Basic) と (Battle) の Schedule（(Battle) 専用は共通 ROM\10\0.DAT を使用）で、(Emote)/(WS) で追加表示される Schedule はモーションのみ）、Motion 行（`[2B]` モーションの再生）、各行のコンボ・件数表示・Play ボタン、Stop（一時停止）・Reset（先頭へ戻す） |
| NPC タブ | NPC モデルの選択コンボと、Schedule / Motion の各行（Schedule 再生時はモーションに加えてエフェクトも再生）+ Stop / Reset |
| 表示タブ: 表示設定 | 同時表示（PC と NPC を Z 方向に並べて同時表示し、PC を画面左・NPC を画面右に配置。X 位置は揃える）、toon2（輪郭線）/ toon（トゥーンシェーディング）/ 両面（裏面も表示。初期状態でチェック済み）のチェックボックス |
| 表示タブ: 再生 | 一時停止 / 再開ボタン、シークスライダー、現在フレーム / 総フレーム数、対象表示（PC / NPC / PC + NPC）。同時表示時はスライダー・一時停止が両方に反映される |
| Effect タブ | カテゴリ / エフェクト一覧（複数選択）/ Play / ステータス。カテゴリを選ぶとそのカテゴリのエフェクト一覧に切り替わり（再生中のエフェクトは全解除）、行を選ぶと即座に再生、複数行を選ぶと同時に再生（最大 8 件）、選択を解除すると停止、Play で選択中の全エフェクトを先頭から再生し直し |

- Schedule / Motion 行のラジオで再生する行を切り替えられ、Play ボタンはその行のコンボで選択中の項目を再生します。件数が 0 の Schedule 行は無効化されます。AltanaView と同様、Schedule は 1 回のみ再生して最終ポーズを保持し、Motion はループ再生します。
- スケジュール `[07]` は AltanaView のモデル側スケジュールと同じ命令列フォーマットで、モーション名・入れ子スケジュールを順に再生します（`EwhM_Core` のモーション再生ではエフェクト・サウンド参照は読み飛ばし、ModelTest では `EwhM_Effect` がモデルベース DAT の `[07]` を直接解析してスケジュールエフェクトを再生します）。
- PC／NPC タブの Schedule 再生では、事前生成カタログ（`List/Effect/ScheduleEffects/`）に載っている Schedule について、モーションに加えてエフェクトを再生します（例: ヒューム♂の `shwh` の水柱・リング）。カタログに無い・エフェクトなし（`effectPlayable = 0`）の Schedule はモーションのみです。カタログの読み込みや再生に失敗してもモーション再生は継続します。エフェクトは Effect タブとは独立した PC／NPC スロットで再生されるため、Effect タブで別のエフェクトを再生したまま PC／NPC タブの Schedule を再生すると両方が描画されます（Effect タブの選択解除・カテゴリ切替ではモデル Schedule のエフェクトは止まりません。PC／NPC モデルの再読込時は次の項目のとおり別途スロットを停止して開始し直します）。
- PC／NPC タブの各操作とスケジュールエフェクトの連動:
  - Play ボタン（Schedule / Motion 行）と行のラジオ切替: Schedule 行なら一時停止状態を解除して、モーションと対応するスロットのエフェクトを先頭から再生します（一時停止中でも再開してエフェクトを開始します）。モーション再生に失敗した場合は一時停止状態・ラジオを変更せず、旧スケジュールのエフェクトが残らないようスロットを停止します。Motion 行はモーション再生に成功すると対応するスロットを停止します（失敗時は旧再生・スロットを維持）。
  - Schedule コンボの選択変更: モーション再生の成否に関係なく、スロットを選択中の Schedule に合わせます（旧スロットを停止してから開始を試みるため、カタログに無い・エフェクトなしの Schedule でも旧エフェクトは残りません）。一時停止中はエフェクトを開始せずスロットを停止します（モーションが進まないため）。モーションキューの無い Schedule ではモーション再生が失敗し旧アニメーションが残ることがあります。
  - Reset: モーションを先頭へ戻し、Schedule 行が選択中で一時停止中でない場合に限りスロットのエフェクトを先頭から再生し直します。一時停止中はエフェクトを再開始しません。
  - Stop: モーションを一時停止し、対応するスロットのエフェクトも停止します。
  - Motion コンボの選択変更: モーションの再生に成功すると対応するスロットを停止します。
  - PC の種族・装備変更、NPC 本体変更、モデル再読込: 旧ベース DAT のスロットを停止した後、ラジオで Schedule 行が選択中で一時停止中でなく、新しいモデルでも選択中の Schedule を再生できる場合に限り、新しいベース DAT でスロットを開始し直します（Schedule コンボを選んだだけでラジオが Motion 行のままの場合は再開されません）。
- Effect タブの一覧は `effect_renew.txt` の「DAT パス（`.DAT` を除く）+ 空白 + 名前」（例: `ROM\10\9 ケアル`）で表示されます。
- エフェクトはキャラクターと同じカメラ・同じ深度バッファで単一画面に重ねて描画されます。1 回再生の末尾で自動ループせず表示が残るため、もう一度見る場合は Play を押すか、選択を解除して選び直します。タイムライン終端後も、再生されたパーティクルとサブスケジュール（`0x3C` / `0x3B`）は更新を継続します。
- Effect タブの一覧は複数選択（`LBS_EXTENDEDSEL`）で、選択中の行がそのまま再生中のエフェクトです。同時再生は最大 8 件（`EffectSystem::kMaxActiveEffects`）で、9 件以上選ぶと一覧順で先頭 8 件のみ再生し、超過分は選択解除してステータスに上限メッセージを表示します。DAT の読み込みに失敗した行は選択解除され、ステータスにエラーが表示されます。
- カテゴリを変更すると Effect タブの再生中のエフェクトはすべて解除されます（v1 からの挙動変更。PC／NPC タブの Schedule エフェクトは停止しません）。PC の種族・装備を変更して PC ベース DAT のパスが変わる場合も、ターゲットスケジュール DAT の載せ替えのため Effect タブの再生中のエフェクトはすべて解除されます（ラジオで Schedule 行が選択中で一時停止中でなく、新しいモデルでも選択中の Schedule を再生できる場合に限り、PC タブのスケジュールエフェクトは新しいベース DAT で開始し直します）。
- エフェクトの追従先はカテゴリで決まります。カテゴリ「アビリティー」「アイテム」は **PC**、それ以外のカテゴリは **NPC** のモデルに追従します（同時表示の ON/OFF で処理は変わりません）。ModelTest は各対象モデルのルート Transform（`ModelInstance::GetWorldMatrix()`）を `SetTargetTransforms` 経由で PC／NPC 両方に渡します（Effect タブに Bone コンボはありません）。魔法本体などの胴ボーン発生位置は、対象モデルの Transform と現在ポーズのボーン行列（`SetTargetModelDat` / `SetTargetBoneMatrices`）を使って自動的に処理されます。
- ターゲットスケジュール（AltanaView の "Play target's schedules" 相当）は常時有効です。エフェクトのタイムライン op `0x3C`（例: ケアルの `shwh`）は、PC ベースモデル DAT（`ModelAsset::GetBaseDatPath()` で取得し、起動時・PC 再読込時に `EffectSystem::SetTargetScheduleDat` へ設定）の type-7 スケジュール → 共有 `ROM\0\0.DAT` の type-7 スケジュールの順で解決・再生されます。PC ベース DAT にしか無い `shwh` 等も再生されます。Effect タブの `0x3C` ターゲットスケジュールのサブツリーは PC モデルの胴ボーン等を基準とする対象モデル別変換コンテキスト（`SetTargetModelDat` / `SetTargetBoneMatrices`）を使い、モデルスケジュールスロットの `0x3C` サブツリーは各スロット側（PC スロットは PC、NPC スロットは NPC）のコンテキストを使います。ターゲット DAT の読み込みに失敗した場合は警告ログのみで、`0x3C` は共有 DAT のみ参照（共有にも無ければ無視）となり、エフェクト本体は通常どおり再生されます。`0x3C` のターゲットスケジュール開始時には `EffectSystem::TakeTargetScheduleEvents()` でイベントを受け取り、PC モデルの同名スケジュール（例: ケアルの `shwh`）を非ループで 1 回再生して最終ポーズを保持します。Effect タブのエフェクトは `0x3C` の後いったん本体タイムラインを保留し、`EffectSystem::ResolveTargetScheduleHolds()` に渡した PC ターゲットスケジュールの再生尺が経過してから魔法本体（パーティクル等）を再生します（例: ファイアは `shbk` の詠唱モーションが終わってから炎本体が現れます）。エフェクトのタイムライン op `0x05`（ターゲットモデルのモーション参照。例: バーサクの `cm0?` / `cm1?`、末尾 `?` は 3 文字プレフィックスのワイルドカード）は、`EffectSystem::TakeTargetMotionEvents()` で受け取り、対象モデル（NPC 単体表示では NPC、それ以外は PC）の同名モーションを非ループで 1 回再生します。
- エフェクト音声は XAudio2 で再生されます。複数エフェクトの同時再生時は複数の音声が同時に鳴り、個別解除（停止）・Play（先頭から再生し直し）では旧エフェクトの音声も停止します。v1 は音声 ON 固定（ミュート UI なし）で、XAudio2 の初期化に失敗した場合は警告ログのみで無音のまま動作を継続します。
- エフェクト一覧を読み込めない場合（`effect_renew.txt` が無い・空など）は、Effect タブの操作コントロールを無効化し、ステータスに「一覧を読み込めません」と詳細を表示します。

## 主な機能

- **モデル閲覧**: キャラクター (PC/NPC) の種族、顔、装備などを自由に組み合わせて表示。PC と NPC を同時に並べて表示する「同時」モードにも対応。
- **DX11 レンダリング**: Phong 反射モデル＋5×5 PCF シャドウマップ＋法線スムージング＋4x MSAA による高品質描画。トゥーンシェーディング、輪郭線、両面表示の切り替えに対応。
- **アニメーション再生**: モーション（待機、攻撃、WS 等）とスケジュール（`[07]` の命令列による入れ子スケジュール・モーション再生）に対応。PC/NPC それぞれの独立再生、Play / Stop / Reset、再生・一時停止、シークスライダーによる任意フレームへのジャンプをサポート。PC／NPC タブの Schedule 再生では、事前生成カタログに基づくスケジュールエフェクトもモーションと同時に再生します。`ModelAsset::GetBoneParent` でボーン親番号、`ModelAsset::GetBaseDatPath` でモデル本体 DAT の相対パス、`ModelInstance::GetBoneWorldMatrix` でボーンのワールド行列、`ModelInstance::GetBoneModelMatrices` で現在ポーズの各ボーンのモデル空間行列を取得できます。
- **エフェクト表示・音声再生**: Effect タブから FFXI のエフェクト（`effect_renew.txt` のカテゴリ・一覧・スケジュール）を選択し、モデルと同じカメラ・深度で重ねて再生できます（`EwhM_Effect`、Palladium エフェクトエンジン由来）。最大 8 件の同時再生、カテゴリ別のモデル追従（`SetTargetTransforms`。アビリティー・アイテムは PC、それ以外は NPC、Bone でボーン追従も選択可）、対象モデル別のグループ変換（対象モデルのベース DAT の type-0x29 ボーンチャンクから変換テーブル・外部値を読み込み、`ModelInstance::GetBoneModelMatrices` のモデル空間ボーン行列をスロットとして `SetTargetModelDat` / `SetTargetBoneMatrices` で設定。黒魔法ファイア等の魔法本体が対象モデルの胴ボーン基準の位置から発生。未設定時は既定 `'tar '` へフォールバック）、ターゲットスケジュール（PC ベース DAT の `shwh` 等）に対応します。Effect タブは複数インスタンス API（`AddEffect` / `RemoveEffect` / `RestartAllEffects` / `SetEffectSchedule`、`targetIsPc` による追従先判定）を利用しています。また、PC／NPC タブの Schedule 再生では、モデルベース DAT と Schedule 名の事前生成カタログからモデル別スケジュールエフェクトを再生します（`LoadScheduleEffectList` / `AppendScheduleEffectList` / `StartScheduleEffect` / `StopScheduleEffect`、Effect タブとは独立した PC／NPC スロット）。エフェクト音声は XAudio2 で再生します。
- **エクスポート**:
  - FBX SDK を使用した FBX 形式への出力（アニメーション付き / なし切り替え、ASCII / バイナリ選択可）。
  - Metasequoia (MQO) 形式への書き出し。
  - DirectX X-file 形式のサポート（アニメーションセット付き）。
  - テクスチャ PNG は CPU 側のテクスチャデータから出力します（描画環境不要）。
  - **4面図保存**: バインドポーズ・正射影投影で正面・背面・左側面・右側面を 1024×1024 PNG として保存。
- **シナリオ再生**: JSON で記述したシナリオに沿って複数モデルを動作させられます（`EwhM_Scenario`、検証用ホスト `samples/ScenarioSample`）。詳細は [docs/ewhm-library-usage.md](docs/ewhm-library-usage.md) を参照してください。
- **ライブラリ構成**: モデルデータ・シナリオ・エクスポート・エフェクトを DLL（`EwhM_Core` / `EwhM_Scenario` / `EwhM_Export` / `EwhM_Effect`）に分離し、公開 API を `include/ewhm/` に提供しています。
- **API リファレンス**: モジュールごとの API 仕様は [docs/api/README.md](docs/api/README.md)（[EwhM_Core](docs/api/EwhM_Core.md) / [EwhM_Scenario](docs/api/EwhM_Scenario.md) / [EwhM_Export](docs/api/EwhM_Export.md) / [EwhM_Effect](docs/api/EwhM_Effect.md)）を参照してください。
- **頂点最適化**: エクスポート時の頂点ウェルディング・最適化。

## セーブメニュー

| メニュー項目 | 内容 |
|---|---|
| SAVEMQO | Metasequoia (MQO) 形式でモデルを保存 |
| SAVEX | DirectX X-file 形式でモデルを保存 |
| SAVEFBX | FBX 形式でモデルを保存（Shift キー押下でアニメーションなし） |
| 4面図を保存 | バインドポーズの正射影4方向ビューを PNG で保存 |
| 終了 | アプリケーションを終了 |

### 4面図保存について

- **ファイル名**: `front.png`（正面）/ `back.png`（背面）/ `left.png`（左側面）/ `right.png`（右側面）
- **解像度**: 1024 × 1024 px
- **投影**: 正射影（Orthographic）
- **ポーズ**: バインドポーズ（アニメーション未適用）
- **シャドウ**: なし（フラットライティング）
- 保存先フォルダはダイアログで選択します。

## ウィンドウ操作

| 操作 | 内容 |
|---|---|
| ウィンドウ枠ドラッグ | マウスでウィンドウ端をドラッグしてサイズ変更。16:9 アスペクト比に自動固定（最小幅 320px） |
| F11 | ボーダーレス全画面 ↔ ウィンドウモードのトグル切り替え |
| 左ドラッグ | カメラの回転 |
| 中ドラッグ（上下） | カメラ注視点の上下移動 |
| 右ドラッグ | ライト方向の回転 |
| ホイール | カメラのズーム（Ctrl 押下で大きく移動） |

- **初期ウィンドウサイズ**: 1280 × 720（16:9）
- アスペクト比は 16:9 固定。リサイズ時にプロジェクション行列・ビューポートが自動更新されます。

## セットアップと要件

### 実行環境

- **Final Fantasy XI**: PC に FFXI がインストールされており、データフォルダが参照可能であること。
- **Windows 10 / 11 (x64)**: DirectX 11 対応 GPU が必要です。

### 開発環境

- **Visual Studio 2022**: プロジェクトは `ModelTest.sln` および `.vcxproj` 形式で管理されています（MSVC v143、C++17）。
- **ソリューション構成**: `EwhM_Core` / `EwhM_Scenario` / `EwhM_Export` / `EwhM_Effect`（DLL）、`ModelTest`（アプリ）、`ScenarioSample`（検証用ホスト）。
- **DirectX 11 SDK**: Windows SDK に含まれます（DirectX SDK (June 2010) には依存しません）。
- **DirectXTex**: テクスチャ処理・PNG 保存に使用（NuGet パッケージ）。
- **FBX SDK**: FBX 形式の入出力機能に必要です（FBX SDK 2020.2.1 を使用）。

## 実行方法と構成

リポジトリのルートフォルダをカレントディレクトリにして実行します。

```powershell
.\x64\Release\ModelTest.exe
```

- `.ini` と `List/` はリポジトリルートから読み込まれます（`List/` には各種族や NPC の装備・モーション情報の `.lst` が格納されています）。
- FFXI のインストール先はレジストリ `HKLM\SOFTWARE\PlayOnline\InstallFolder` から取得します。
- シェーダー（`src/app/shaders/*.hlsl`）と `toon_ramp.bmp` は、カレントディレクトリ、カレントディレクトリ配下の `src/app/shaders/`、実行ファイルディレクトリ、実行ファイルから 1〜4 階層上の `src/app/shaders/` の順で解決されます。
- `libfbxsdk.dll` は従来どおり実行ファイルから読み込める場所（実行ファイルと同じフォルダや PATH）に配置してください（`EwhM_Export.dll` が使用します）。
- 検証用の最小ホスト `ScenarioSample` もリポジトリルートから起動できます（例: `.\samples\bin\x64\Release\ScenarioSample.exe`）。`samples/scenario.json` を再生し、`R` / `F5` でリロード、`Space` で一時停止、`←` / `→` でシークできます。
- ライブラリ（`EwhM_Core` / `EwhM_Scenario` / `EwhM_Export` / `EwhM_Effect`）は DLL としてビルドされます。DLL と import lib は `bin\<Platform>\<Configuration>\` に出力され、`ModelTest` / `ScenarioSample` のビルド時に `EwhM_*.dll`（`EwhM_Effect.dll` を含む）が exe と同じフォルダへコピーされます。
- エフェクト一覧 `effect_renew.txt` はリポジトリルートに同梱されています（カレントディレクトリ基準で読み込み）。エフェクト DAT とターゲットスケジュール DAT（PC ベースモデル DAT）は FFXI のインストール先（`EngineConfig::ffxiDir`）から解決されます。
- 別の C++ ホストから使う場合は `include/ewhm/` と `bin\<Platform>\<Configuration>\` の import lib（`.lib`）を参照し、DLL（`.dll`）を exe と同じフォルダに置きます。ホストは同一の MSVC v143・C++17・`/MD`（Debug は `/MDd`）・同じ構成（Debug/Release、Win32/x64）でビルドしてください。`src/core/` の内部ヘッダ（`Model.h` / `InternalAccess.h`）は include しないでください。
- モデルスケジュール用のエフェクトカタログ `List/Effect/ScheduleEffects/pc_schedules.txt` / `npc_schedules.txt` はリポジトリに同梱され、カレントディレクトリ基準（`execDir\List\Effect\ScheduleEffects\`）で読み込まれます。存在しない・読み込めない・空の場合はモデル Schedule の再生はモーションのみになります（エラーにはしません）。

### モデルスケジュールエフェクトカタログの再生成

PC／NPC タブの Schedule 再生で使うエフェクトカタログは、モデルのベース DAT と Schedule コンボの表示内容を FFXI データから走査して事前生成したものです。

- **対象範囲**:
  - PC: ヒューム♂、ヒューム♀、エルヴァーン♂、エルヴァーン♀、タルタル♂、タルタル♀、ミスラ、ガルカの 8 種族（`ListRace` の「なし」（`1-0-0`）は対象外。タルタル♂♀は共通のベース DAT `ROM\46\93.DAT` に集約）。
  - NPC: NPC タブのモデルコンボに列挙される全モデル（`List/NPC_ROM1.lst`〜`List/NPC_ROM9.lst`、ベース DAT で重複排除）。
  - 対象 Schedule は各モデルの画面の Schedule コンボに表示されるもの。PC は (Basic)（`ModelAsset::GetScheduleNames(MotionSet::Default)`）と (Battle)（`MotionSet::Battle`）を対象とし、(Basic) に無い (Battle) 専用 Schedule（例: `ati0` / `atf0`）は共通 `ROM\10\0.DAT` の type-7 チャンクを解析して `sourceDat = ROM\10\0.DAT` として記録します。PC の (Emote) / (WS) で追加表示される Schedule はカタログ対象外（再生してもモーションのみ）。NPC は `MotionSet::Default` のみです。エフェクト内容が空の Schedule は `effectPlayable = 0`（モーションのみ）として記録されます。
- **生成物**: `List/Effect/ScheduleEffects/pc_schedules.txt`（PC）と `npc_schedules.txt`（NPC）。UTF-8・9 列 TSV・LF（旧 8 列形式も読み込み可能）。書式は [docs/api/EwhM_Effect.md](docs/api/EwhM_Effect.md) を参照してください。生成ツール `tools/EffectScheduleGen/EffectScheduleGen.cpp` が正であり、**手編集しないでください。** 生成物はコミット対象で、FFXI がインストールされていない環境では再生成せず同梱の生成物を使用します。
- **手順**:
  1. 前提として `EwhM_Core` を Release x64 でビルドし、`bin\x64\Release\EwhM_Core.lib` と `EwhM_Core.dll` を用意します（ツールは `ModelAsset::LoadPC` / `LoadNPC` / `GetBaseDatPath` / `GetScheduleNames` を使用します）。`build_gen.bat` は Visual Studio 2022 の `vcvars64.bat` を呼び出します（既定のパスは Community 版向け。Professional / Enterprise など別エディションでは `build_gen.bat` の `VCVARS_DIR` をインストール先に合わせて書き換えてください）。
  2. `tools\EffectScheduleGen\build_gen.bat` を実行し、`tools\EffectScheduleGen\bin\EffectScheduleGen.exe` をビルドします（`EwhM_Core.dll` も同フォルダへコピーされます。`tools/EffectScheduleGen/bin/` は `.gitignore` 対象です）。
  3. `tools\EffectScheduleGen\run_gen.bat [ffxiDir] [repoRoot]` を実行してカタログを再生成します。引数省略時は ffxiDir = `C:\Program Files (x86)\PlayOnline\SquareEnix\FINAL FANTASY XI`、repoRoot = リポジトリルートです。
  4. `tools\EffectScheduleGen\bin\EffectScheduleGen.exe --verify List\Effect\ScheduleEffects\pc_schedules.txt`（`npc_schedules.txt` も同様）で、生成ファイルの各非コメント行が 1 エントリとして解釈できることを確認します。
  5. 生成物の差分を確認してコミットします。

## 設定ファイル (.ini)

リポジトリルート（カレントディレクトリ）に `.ini` という名前のファイルを配置することで、DAT パスの置換先やエフェクト一覧のパスを設定できます。

### 設定項目

- **MESH_PATH**: メッシュ DAT パスの `ROM` 以前を差し替える置換先ディレクトリ。空の場合は置換しません。
- **TEX_PATH**: テクスチャ DAT パスの `ROM` 以前を差し替える置換先ディレクトリ。空の場合は置換しません。
- **EFFECT_PATH**（任意）: エフェクト一覧ファイルのパス（カレントディレクトリ基準）。未指定時は `effect_renew.txt` です。エフェクト DAT 自体は `MESH_PATH` / `TEX_PATH` ではなく FFXI のインストール先から解決されます。

### 設定例

```ini
[Other Path]
MESH_PATH = Z:\DataFBX\FFXI\
TEX_PATH = Z:\DataFBX\FFXI\
EFFECT_PATH = effect_renew.txt
```

## プロジェクト構造

```
include/ewhm/            公開ヘッダ（ewhm.h、Scenario.h、DxMath.h、Export.h、Effect.h）
bin/                     DLL と import lib の出力先（bin\<Platform>\<Configuration>\。EwhM_Effect.dll を含む）
src/core/                モデルデータ・ローダ・パス解決・アニメーション評価・公開 API 実装（EwhM_Core）
src/scenario/            シナリオデータ・JSON 入出力・ScenarioRunner（EwhM_Scenario）
src/export/              FBX / MQO / X エクスポート・テクスチャ PNG（EwhM_Export）
src/effect/              エフェクトエンジン（Palladium DX11 9184bdd 由来）・公開 API 実装・音声（EwhM_Effect）
effect_renew.txt         エフェクト一覧（UTF-8、Palladium 形式）
List/Effect/ScheduleEffects/  モデル別 Schedule エフェクトカタログ（pc_schedules.txt / npc_schedules.txt）
tools/EffectScheduleGen/      カタログ生成ツール（EffectScheduleGen.cpp、build_gen.bat、run_gen.bat）
src/app/                 ModelTest の UI（WinMain.cpp、resource.h / resource.rc、app.manifest、icon1.ico）
src/app/render/          DX11 レンダラ（参照実装）・4面図保存（AppRenderer.h / .cpp）
src/app/shaders/         HLSL シェーダーと toon_ramp.bmp
samples/ScenarioSample/  検証用の最小ホストアプリ（AppRenderer を取り込む）
samples/scenario.json    サンプルシナリオ
List/                    各種族・NPC の装備／モーションリスト（.lst）
docs/ewhm-library-usage.md  ライブラリの使用方法
docs/api/                DLL ごとの API リファレンス（EwhM_Core.md、EwhM_Scenario.md、EwhM_Export.md、EwhM_Effect.md）
```

- `src/effect/` のエンジンソースはリポジトリ外の Palladium（DX11 ブランチ 9184bdd）から取り込んだものです（設計書 [2026-12-28-palladium-effect-integration-design.md](docs/superpowers/specs/2026-12-28-palladium-effect-integration-design.md) 参照）。

- `src/app/shaders/skinning_vs.hlsl`: スキニング頂点シェーダー（リニアブレンドスキニング、輪郭線用マクロ含む）。
- `src/app/shaders/basic_ps.hlsl`: Phong 反射 + PCF シャドウマップ ピクセルシェーダー（トゥーン用マクロ含む）。
- `src/app/shaders/outline_ps.hlsl`: 輪郭線用ピクセルシェーダー。
- `src/app/shaders/shadow_vs.hlsl`: シャドウマップ生成用頂点シェーダー。
- `src/app/shaders/floor_vs.hlsl` / `floor_ps.hlsl`: 床シャドウキャッチャー用シェーダー。
- `src/app/shaders/toon_ramp.bmp`: トゥーンシェーディング用ランプテクスチャ（256×1、横軸=N・L）。
- `src/app/resource.rc`: アイコンやメニュー、ダイアログ（操作パネル）のリソース定義。

---
*本ツールは研究およびデータ解析を目的としています。使用にあたっては各規約を遵守してください。*

## 利用規約 (License)

本ソフトウェアは、商用利用および再配布を禁止しています。詳細は [LICENSE](LICENSE) ファイルをご確認ください。

© 2026 yisikawa
