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

コントロールパネルは AltanaView 風の `PC` / `NPC` / `表示` の 3 タブ構成です。

![操作パネル](docs/images/ui_panel.png)

| タブ / セクション | 内容 |
|---|---|
| PC タブ: 装備等 | 種族・顔・頭・胴・両手・両脚・両足の装備をコンボボックスで選択 |
| PC タブ: 武器等 | 右手・左手・遠隔の武器をコンボボックスで選択 |
| PC タブ: Action | スケジュール種別・モーション種別コンボ（(Basic)/(Battle)/(Emote)/(WS)）、Schedule 行（入れ子スケジュールを含む `[07]` スケジュールの再生）、Motion 行（`[2B]` モーションの再生）、各行のコンボ・件数表示・Play ボタン、Stop（一時停止）・Reset（先頭へ戻す） |
| NPC タブ | NPC モデルの選択コンボと、Schedule / Motion の各行 + Stop / Reset |
| 表示タブ: 表示設定 | 同時表示（PC と NPC を Z 方向に並べて同時表示し、PC を画面左・NPC を画面右に配置。X 位置は揃える）、toon2（輪郭線）/ toon（トゥーンシェーディング）/ 両面（裏面も表示。初期状態でチェック済み）のチェックボックス |
| 表示タブ: 再生 | 一時停止 / 再開ボタン、シークスライダー、現在フレーム / 総フレーム数、対象表示（PC / NPC / PC + NPC）。同時表示時はスライダー・一時停止が両方に反映される |

- Schedule / Motion 行のラジオで再生する行を切り替えられ、Play ボタンはその行のコンボで選択中の項目を再生します。件数が 0 の Schedule 行は無効化されます。
- スケジュール `[07]` は AltanaView のモデル側スケジュールと同じ命令列フォーマットで、モーション名・入れ子スケジュールを順に再生します（エフェクト・サウンド参照は読み飛ばし）。

## 主な機能

- **モデル閲覧**: キャラクター (PC/NPC) の種族、顔、装備などを自由に組み合わせて表示。PC と NPC を同時に並べて表示する「同時」モードにも対応。
- **DX11 レンダリング**: Phong 反射モデル＋5×5 PCF シャドウマップ＋法線スムージング＋4x MSAA による高品質描画。トゥーンシェーディング、輪郭線、両面表示の切り替えに対応。
- **アニメーション再生**: モーション（待機、攻撃、WS 等）とスケジュール（`[07]` の命令列による入れ子スケジュール・モーション再生）に対応。PC/NPC それぞれの独立再生、Play / Stop / Reset、再生・一時停止、シークスライダーによる任意フレームへのジャンプをサポート。`ModelAsset::GetBoneParent` でボーン親番号を取得できます。
- **エクスポート**:
  - FBX SDK を使用した FBX 形式への出力（アニメーション付き / なし切り替え、ASCII / バイナリ選択可）。
  - Metasequoia (MQO) 形式への書き出し。
  - DirectX X-file 形式のサポート（アニメーションセット付き）。
  - テクスチャ PNG は CPU 側のテクスチャデータから出力します（描画環境不要）。
  - **4面図保存**: バインドポーズ・正射影投影で正面・背面・左側面・右側面を 1024×1024 PNG として保存。
- **シナリオ再生**: JSON で記述したシナリオに沿って複数モデルを動作させられます（`EwhM_Scenario`、検証用ホスト `samples/ScenarioSample`）。詳細は [docs/ewhm-library-usage.md](docs/ewhm-library-usage.md) を参照してください。
- **ライブラリ構成**: モデルデータ・シナリオ・エクスポートを DLL（`EwhM_Core` / `EwhM_Scenario` / `EwhM_Export`）に分離し、公開 API を `include/ewhm/` に提供しています。
- **API リファレンス**: モジュールごとの API 仕様は [docs/api/README.md](docs/api/README.md)（[EwhM_Core](docs/api/EwhM_Core.md) / [EwhM_Scenario](docs/api/EwhM_Scenario.md) / [EwhM_Export](docs/api/EwhM_Export.md)）を参照してください。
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
- **ソリューション構成**: `EwhM_Core` / `EwhM_Scenario` / `EwhM_Export`（DLL）、`ModelTest`（アプリ）、`ScenarioSample`（検証用ホスト）。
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
- ライブラリ（`EwhM_Core` / `EwhM_Scenario` / `EwhM_Export`）は DLL としてビルドされます。DLL と import lib は `bin\<Platform>\<Configuration>\` に出力され、`ModelTest` / `ScenarioSample` のビルド時に exe と同じフォルダへコピーされます。
- 別の C++ ホストから使う場合は `include/ewhm/` と `bin\<Platform>\<Configuration>\` の import lib（`.lib`）を参照し、DLL（`.dll`）を exe と同じフォルダに置きます。ホストは同一の MSVC v143・C++17・`/MD`（Debug は `/MDd`）・同じ構成（Debug/Release、Win32/x64）でビルドしてください。`src/core/` の内部ヘッダ（`Model.h` / `InternalAccess.h`）は include しないでください。

## 設定ファイル (.ini)

リポジトリルート（カレントディレクトリ）に `.ini` という名前のファイルを配置することで、DAT パスの置換先を設定できます。

### 設定項目

- **MESH_PATH**: メッシュ DAT パスの `ROM` 以前を差し替える置換先ディレクトリ。空の場合は置換しません。
- **TEX_PATH**: テクスチャ DAT パスの `ROM` 以前を差し替える置換先ディレクトリ。空の場合は置換しません。

### 設定例

```ini
[Other Path]
MESH_PATH = Z:\DataFBX\FFXI\
TEX_PATH = Z:\DataFBX\FFXI\
```

## プロジェクト構造

```
include/ewhm/            公開ヘッダ（ewhm.h、Scenario.h、DxMath.h、Export.h）
bin/                     DLL と import lib の出力先（bin\<Platform>\<Configuration>\）
src/core/                モデルデータ・ローダ・パス解決・アニメーション評価・公開 API 実装（EwhM_Core）
src/scenario/            シナリオデータ・JSON 入出力・ScenarioRunner（EwhM_Scenario）
src/export/              FBX / MQO / X エクスポート・テクスチャ PNG（EwhM_Export）
src/app/                 ModelTest の UI（WinMain.cpp、resource.h / resource.rc、app.manifest、icon1.ico）
src/app/render/          DX11 レンダラ（参照実装）・4面図保存（AppRenderer.h / .cpp）
src/app/shaders/         HLSL シェーダーと toon_ramp.bmp
samples/ScenarioSample/  検証用の最小ホストアプリ（AppRenderer を取り込む）
samples/scenario.json    サンプルシナリオ
List/                    各種族・NPC の装備／モーションリスト（.lst）
docs/ewhm-library-usage.md  ライブラリの使用方法
docs/api/                DLL ごとの API リファレンス（EwhM_Core.md、EwhM_Scenario.md、EwhM_Export.md）
```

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
