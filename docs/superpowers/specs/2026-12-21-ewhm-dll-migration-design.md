# EwhM ライブラリ DLL 化 設計

## 目的

EwhM の3つの静的ライブラリ（`EwhM_Core` / `EwhM_Export` / `EwhM_Scenario`）を DLL に変更する。

別フォルダで新規開発する「舞台装置付きのシナリオ動画を作成するアプリ」（C++、同ツールチェーン）から、モデル読込・シナリオ再生・エクスポート機能を DLL として利用できるようにすることが目的。今後、効果音・エフェクト等の DLL を同じ構成で追加していく予定のため、DLL の命名・エクスポート規約・配置場所を統一する。

## 背景（現状）

- `EwhM_Core` / `EwhM_Export` / `EwhM_Scenario` はすべて `ConfigurationType=StaticLibrary` で、`ProjectReference` により exe へ静的リンクされている。
- 公開ヘッダ `include/ewhm/ewhm.h` にエクスポートマクロはない。公開 API はほぼ Pimpl クラスで、`std::string` / `std::vector` / `std::shared_ptr` / `std::function` を境界越えで受け渡す。
- `EwhM_Export`（`ExportApi.cpp`）は `src/core/InternalAccess.h` の `InternalAccess` 経由で Core の内部 `CModel` / `EngineConfig` にアクセスする。
- 全プロジェクトが MSVC v143・C++17・`/MD`（Debug は `/MDd`）で、RuntimeLibrary は揃っている。
- `ModelTest`（exe）は Core と Export を、`ScenarioSample`（exe）は Core と Scenario を参照する。`ModelTest` は `src/core` の IncludePath を持つが公開ヘッダのみ使用している。
- FBX SDK は `libfbxsdk.lib` にリンクし、実行時は `libfbxsdk.dll` を必要とする（現状も exe と同じフォルダか PATH に置く運用）。

## ゴール / 非ゴール

ゴール:

- 3つのライブラリを `DynamicLibrary`（`.dll` + import lib）としてビルドする。
- 既存ホスト（`ModelTest` / `ScenarioSample`）が DLL 経由で従来どおり動作する。
- 別フォルダの新アプリが、同一ヘッダ・import lib・DLL を使ってリンク・実行できる配置にする。
- 将来の DLL（効果音・エフェクト等）を同じ規約で追加できるようにする。

非ゴール:

- C API の新設、他言語・他ツールチェーンからの利用。
- 公開 API のシグネチャ変更・機能追加。
- DX11 レンダラ（`src/app/render/`）のライブラリ化・DLL 化（従来どおりアプリ側ソースのまま）。
- 外部配布向けの ABI 安定化・バージョニング機構。

## 前提・制約

- 新アプリは別フォルダで C++（同 MSVC v143 / C++17）でビルドし、ビルド時は `include/ewhm/*.h` と import lib を参照、実行時は DLL を exe と同じフォルダに置く（または配置ルールに従う）。
- 公開 API が STL 型を境界越えで受け渡すため、ホストと DLL は同一コンパイラ・同一 CRT（`/MD`、Debug は `/MDd`）・同一構成（Debug/Release、Win32/x64）でビルドする必要がある。この制約は ReadMe に明記する。
- 4構成（Debug/Release × Win32/x64）すべてを維持する。

## 検討した案

### DLL の API 形式

- **A. C++ API のまま DLL 化（採用）**: 公開ヘッダに `EWHM_API` マクロ（`dllexport` / `dllimport`）を付ける。現行 API がそのまま使え変更が小さい。同一ツールチェーンの C++ ホストから使う前提に合う。
- B. C API の DLL: `extern "C"` の関数群を新設する。他言語・別ツールチェーンから呼べるが、API 設計と実装の追加が大きい。今回の用途（別フォルダの同系 C++ アプリ）には不要。

### DLL の出力先・配置

- **案1（採用）**: 3つの DLL を共通の `bin\<Platform>\<Configuration>\` に出力し、各ホスト（`ModelTest` / `ScenarioSample`）のビルド後イベントで exe と同じフォルダへコピーする。新アプリからは bin と `include/ewhm/` を参照し、将来の DLL も同じ bin に置くだけで済む。
- 案2: DLL の出力先を各ホストの exe フォルダに直接指定する。ホストが増えるたびに DLL 側プロジェクトを変更する必要があり、複数ホストを扱いにくい。
- 案3: 共通 bin にだけ出力し exe と同じフォルダには置かない。`.\x64\Release\ModelTest.exe` を現状のまま起動できなくなるため不採用。

## 設計

### エクスポートマクロ

`include/ewhm/Export.h` を新設し、モジュールごとのマクロを定義する。

```cpp
#pragma once
#if defined(EWHM_CORE_EXPORTS)
#define EWHM_CORE_API __declspec(dllexport)
#define EWHM_CORE_INTERNAL_API __declspec(dllexport)
#else
#define EWHM_CORE_API __declspec(dllimport)
#define EWHM_CORE_INTERNAL_API __declspec(dllimport)
#endif
#if defined(EWHM_EXPORT_EXPORTS)
#define EWHM_EXPORT_API __declspec(dllexport)
#else
#define EWHM_EXPORT_API __declspec(dllimport)
#endif
#if defined(EWHM_SCENARIO_EXPORTS)
#define EWHM_SCENARIO_API __declspec(dllexport)
#else
#define EWHM_SCENARIO_API __declspec(dllimport)
#endif
```

- `EWHM_CORE_INTERNAL_API` は Core の内部シンボル（公開ヘッダにない `src/core/` のヘッダ）を `EwhM_Export.dll` から使うためのマクロ。公開 API ではなく、ホストアプリ（ModelTest・新アプリ）は include しない規約とする。
- 各 DLL プロジェクトの `PreprocessorDefinitions` に `EWHM_CORE_EXPORTS` / `EWHM_EXPORT_EXPORTS` / `EWHM_SCENARIO_EXPORTS` を追加する（全4構成）。
- 将来の DLL（例: 効果音 `EwhM_Audio`、エフェクト `EwhM_Effect`）は、このヘッダに `EWHM_AUDIO_API` / `EWHM_EFFECT_API` を同じ形で追加し、各プロジェクトで `EWHM_AUDIO_EXPORTS` 等を定義する。
- `include/ewhm/ewhm.h` は `Export.h` を include する。
- `EWHM_CORE_API` 等はクラス/関数の宣言に付ける。エクスポートするのは out-of-line のメンバ関数・関数を持つものだけとし、データ構造体・列挙型には付けない。

### エクスポート対象

| モジュール | 宣言 | ヘッダ |
|---|---|---|
| Core | `bool ParseDno(...)`, `std::string FormatDno(...)` | `include/ewhm/ewhm.h` |
| Core | `class ModelAsset`, `class AnimationPlayer`, `class ModelInstance`, `class Scene` | `include/ewhm/ewhm.h` |
| Core（内部） | `struct InternalAccess`（Export DLL が使用。`EWHM_CORE_INTERNAL_API` を付ける） | `src/core/InternalAccess.h` |
| Core（内部） | `class CListBase`, `CList`, `CStream`, `CMaterial`, `CMesh`, `CMotionElement`, `CMotionFrame`, `CBone`, `CData`, `CModel`, `CPC`, `CNPC`（Export DLL が使用。`EWHM_CORE_INTERNAL_API` を付ける） | `src/core/Model.h` |
| Export | `Result ExportFbx(...)`, `Result ExportMqo(...)`, `Result ExportX(...)` | `include/ewhm/ewhm.h` |
| Scenario | `class Scenario`, `class ScenarioRunner` | `include/ewhm/ewhm.h` |

- `EngineConfig` / `Result` / `Transform` / `PcLoadout` / `NpcDef` / `SkinVertex` / `SubsetView` / `MeshView` / `TextureView` / `PlayOptions` / `ActorDef` / `Cue` / `FbxExportOptions` と各 enum は inline メンバのみのためマクロ不要（`Scenario` は out-of-line メソッドと暗黙生成の特殊メンバがあるためクラス全体に付ける）。

### Core 内部クラスのエクスポート（EwhM_Export との関係）

`EwhM_Export` は `ExportInternal.h` 経由で `src/core/Model.h` を include し、`InternalAccess::GetModel` で得た `CModel` の内部クラス（`CMesh` / `CMotionElement` / `CBone` 等）のメンバへ `friend` 宣言（`ModelExportContext` / `ModelFbxExporter`）で直接アクセスし、Core の out-of-line メンバ関数（例: `CList::Top`）を呼び出している。静的リンク時は問題ないが、DLL 化すると Core 側のシンボルが未解決になるため、Core 内部クラス階層を `EWHM_CORE_INTERNAL_API` でエクスポートする。

- 代替案と不採用理由:
  - `InternalAccess` を拡張して内部クラスへの直接アクセスをすべて公開関数に置き換える → `ExportModel.cpp` / `FbxExport.cpp` の大規模な書き換えになり、今回の目的（構成変更）に対して過大な変更となるため不採用。
  - エクスポーターを Core に移動する → Core に FBX SDK / DirectXTex 依存が入り、設計（Export に閉じ込める）に反するため不採用。
- `EWHM_CORE_INTERNAL_API` は `src/core/` 配下の内部ヘッダでのみ使用し、`include/ewhm/` の公開ヘッダには出さない。`Model.h` は Core プロジェクト自身と `EwhM_Export` だけが include する。
- `Model.h` のクラスは `typedef class X { ... } X;` 形式のため、クラス宣言に `EWHM_CORE_INTERNAL_API` を付ける（例: `typedef class EWHM_CORE_INTERNAL_API CModel : public CData`）。protected/public メンバへの直接アクセスとレイアウトは同一ヘッダからコンパイルされる前提であり、同一コンパイラ・同一 CRT の制約を `EwhM_Export.dll` と `EwhM_Core.dll` の間でも満たす必要がある。
- MSVC の C4251（`dllexport` クラスの STL メンバ）警告は、同一 CRT 前提のため DLL プロジェクトの `AdditionalOptions` に `/wd4251` を追加して抑制する。
- `EwhM_Export.dll` は `EwhM_Core.dll` に、`EwhM_Scenario.dll` は `EwhM_Core.dll` に依存する（`ProjectReference` はそのまま。ビルド順・import lib の解決は MSBuild が行う）。

### プロジェクト設定

3つの DLL プロジェクト（`src/core/EwhM_Core.vcxproj` / `src/export/EwhM_Export.vcxproj` / `src/scenario/EwhM_Scenario.vcxproj`）:

- `ConfigurationType` を `StaticLibrary` → `DynamicLibrary` に変更（全4構成）。
- `PreprocessorDefinitions` の `_LIB` を `_WINDLL` に置き換え、上記の `EWHM_<MODULE>_EXPORTS` を追加（全4構成）。
  - 例: `_DEBUG;_WINDLL;EWHM_CORE_EXPORTS;%(PreprocessorDefinitions)`
- `OutDir` を `$(ProjectDir)..\..\bin\$(Platform)\$(Configuration)\` に変更（DLL・import lib・pdb がこのフォルダに出る）。`IntDir` は従来どおり `obj\$(Platform)\$(Configuration)\`。
- `TargetName` は従来のまま（`EwhM_Core` / `EwhM_Export` / `EwhM_Scenario`）。
- `.vcxproj` 内の `IncludePath` 等は変更しない。

ホストプロジェクト:

- `ModelTest.vcxproj`: ビルド後イベントを追加し、`bin\$(Platform)\$(Configuration)\EwhM_*.dll`（存在する DLL すべて。Core / Export）を `$(OutDir)` へコピーする（例: `xcopy /Y /I /D "$(ProjectDir)bin\$(Platform)\$(Configuration)\EwhM_*.dll" "$(OutDir)"`）。
- `samples/ScenarioSample/ScenarioSample.vcxproj`: 同様に `bin\$(Platform)\$(Configuration)\EwhM_*.dll`（Core / Scenario）を `$(OutDir)` へコピーする。
- `ModelTest` は `EwhM_Scenario` を参照していないため、ModelTest の出力フォルダには Core と Export の DLL がコピーされる。`ScenarioSample` には Core と Scenario がコピーされる。
- ビルド後イベントは 4構成すべてに設定する。コピー先は各構成の既存 `OutDir`（`Debug\` / `Release\` / `x64\Debug\` / `x64\Release\`、サンプルは `samples\bin\<Platform>\<Configuration>\`）。

その他:

- `.gitignore` に `bin/` を追加する（DLL・import lib のビルド成果物を追跡しない）。
- `libfbxsdk.dll` は従来どおりホスト exe と同じフォルダか PATH に置く。`EwhM_Export.dll` を読み込むホストで必要になる点を ReadMe に明記する。

### 別フォルダの新アプリからの利用

- ヘッダ: `include/ewhm/`（`ewhm.h`, `Export.h`, `DxMath.h`, `Scenario.h`）を参照する。`src/core/` 配下の内部ヘッダ（`Model.h`, `InternalAccess.h`）は参照しない（公開 API ではない）。
- リンク: `bin\<Platform>\<Configuration>\EwhM_Core.lib` / `EwhM_Scenario.lib` / `EwhM_Export.lib` をリンクする。`EWHM_*_EXPORTS` は定義しない（既定で `dllimport` になる）。EwhM_Export を使う場合は FBX SDK のヘッダ・lib と `EwhM_Export.props` と同等の LibraryPath が必要。
- 実行時: `bin\<Platform>\<Configuration>\EwhM_*.dll` を新アプリの exe と同じフォルダへ配置する（EwhM_Export を使う場合は `libfbxsdk.dll` も）。
- ビルド構成: MSVC v143・C++17・`/MD`（Debug は `/MDd`）。ホストの exe と DLL の構成（Debug/Release、Win32/x64）を一致させる。
- 新アプリのビルド手順・参照方法は ReadMe（または新規ドキュメント `docs/ewhm-library-usage.md` の更新）に追記する。

### 将来の DLL 追加時の規約

- 配置: `src/<module>/EwhM_<Module>.vcxproj`、`DynamicLibrary`、OutDir は共通 bin、`EWHM_<MODULE>_EXPORTS` を定義。
- 公開ヘッダ: `include/ewhm/` 配下に置き、`Export.h` に `EWHM_<MODULE>_API` を追加する。
- 提供側 DLL は `EwhM_Core.lib` を import lib として参照する（`ProjectReference`）。
- 利用するホストのビルド後コピーは `EwhM_*.dll` をワイルドカードでコピーするため、ホスト側の変更は不要（その DLL がビルドされる場合のみ）。

## ドキュメント更新

- `ReadMe.md`: ソリューション構成の記述を「静的ライブラリ」→「DLL」に変更し、DLL の配置場所（`bin\<Platform>\<Configuration>\`、各ホスト出力フォルダへの自動コピー）、ビルド構成の一致（同ツールチェーン・`/MD`）、`libfbxsdk.dll` の配置要件を追記する。
- `docs/superpowers/specs/2026-12-18-ewhm-library-redesign-design.md` のスコープ外「DLL 化・C API」の記述は既存設計書のため変更しない（必要なら本設計書への参照を追記する）。

## 検証

- x64 Debug / Release でソリューション全体（`ModelTest` / `EwhM_Core` / `EwhM_Export` / `EwhM_Scenario` / `ScenarioSample`）が警告・エラーなくビルドできること。可能なら Win32 構成もビルド確認する。
- `bin\x64\<Configuration>\` に3つの DLL と import lib が生成され、`ModelTest` の出力フォルダ（`x64\<Configuration>\`）に Core / Export の DLL、`samples\bin\x64\<Configuration>\` に Core / Scenario の DLL がコピーされていること。
- `ModelTest.exe` を起動し、モデルの読込・表示・エクスポート（FBX/MQO/X のいずれか）が従来どおり動作すること。
- `ScenarioSample.exe` を起動し、シナリオ再生が従来どおり動作すること（`d3d11.dll` 等ではなく `EwhM_Core.dll` / `EwhM_Scenario.dll` が読み込まれていることを確認する）。
- 実行中のプロセスに読み込まれている DLL に `EwhM_Core.dll` / `EwhM_Export.dll` / `EwhM_Scenario.dll` があることを確認する。

## 未決定・実装者に委ねる点

- ビルド後イベントの具体的なコマンド（`xcopy` の引用符・終了コード処理）と、初回ビルド時にコピー先フォルダが無い場合の挙動。
- 4構成すべてのビルド確認範囲（x64 は必須、Win32 は環境が許せば確認）。
- `ReadMe.md` の追記文面。
