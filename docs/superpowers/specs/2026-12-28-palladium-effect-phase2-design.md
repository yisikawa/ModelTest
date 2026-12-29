# Palladium統合 第2段階 設計書（モデル追従・複数同時再生・ターゲットスケジュール）

日付: 2026-12-28
前提: `docs/superpowers/specs/2026-12-28-palladium-effect-integration-design.md`（第1段階）

## 1. 目的

第1段階の「単一エフェクトをワールド原点で再生」から、以下を追加する。

1. **ターゲットスケジュール（AltanaView の "Play target's schedules" 相当）**: `targetScheduleEnabled` を常に `true` とし、op `0x3C` がターゲットモデルのベース DAT から type-7 スケジュール（例: `shwh`）を解決して再生する。第1段階ではフラグが常に false で、PC ベースモデル DAT にしか存在しない `shwh` 等が再生されなかった。
2. **モデルへの追従**: エフェクト本体を対象モデルに追従させる（対象モデルの Instance `Transform`、または選択したボーン位置）。対象はカテゴリ「アビリティー」「アイテム」が PC、それ以外は NPC。
3. **複数エフェクトの同時再生**: 複数のエフェクトを独立に同時再生できるようにする。

## 2. ターゲットの分離（確定）

従来「ターゲット」は2つの意味を持っていたため、以下の2役割に固定する。

| 役割 | 対象 | 内容 |
|---|---|---|
| ① ターゲットスケジュール実行元 | **PC 固定** | op `0x3C` は PC ベースモデル DAT（現在の PC レースのベース DAT。例: ヒューム♀ `ROM\32\58.DAT`）から type-7 スケジュールを解決する |
| ② エフェクト実行ターゲット | **カテゴリ依存** | カテゴリ「アビリティー」「アイテム」のエフェクトは **PC**、それ以外のカテゴリは **NPC** の Transform（または選択したボーン行列）に追従する |

② の対象判定は `effect_renew.txt` のカテゴリ名（ANSI/CP932）で行う。対象カテゴリ名は `アビリティー` と `アイテム` の 2 つ（`effect_renew.txt` の現行カテゴリ一覧で確認済み）。

ModelTest は PC/NPC の両インスタンスを常に Scene に持ち、同時表示は可視状態と Z オフセットだけを変える。①②を固定すれば同時表示の有無で処理を分岐する必要はない（NPC 非表示の単一表示時も NPC は原点に存在するため、エフェクトは PC と同じ位置に見える）。

確認済み事実:
- Cure (`ROM\10\9.DAT`) の `main` には op `0x3C` + `shwh` がある。
- `shwh` は Cure DAT・共有 `ROM\0\0.DAT` には無く、PC ベースモデル DAT（`ROM\27\82.DAT` 等）に type-7 として存在する。
- 27/82 の `shwh` は `stwh`, `eis4`, `sswh`, `wash` を参照し、これらは共有 `ROM\0\0.DAT` に存在する。
- エンジンの `0x3C` 実装（`effect_runtime.cpp`）は既に AltanaView 相当の分岐を持つが、`targetScheduleEnabled` が常に false のため未実行だった。

## 3. ゴール / 非ゴール

ゴール:
- `targetScheduleEnabled = true` 固定で op `0x3C` が PC ベース DAT → 共有 DAT の順で解決・再生される。
- 再生中エフェクトが対象モデル（アビリティー/アイテムは PC、それ以外は NPC）の Transform または指定ボーンに追従する。
- 最大 8 件の同時再生を EffectSystem API と ModelTest UI で扱える。
- EwhM_Core に追従用の追加 API を足す（既存 API の挙動は不変）。

非ゴール:
- AltanaView の Target ラジオ／"Play target's schedules" チェックボックスの UI 移植（①②固定・常に true のため設けない）。
- PC ボーンへのアタッチ、パーティクル単位のボーン割当（エフェクト DAT に骨指定が無く、名前も空のため対象外）。
- ScenarioSample への EwhM_Effect 依存、Scenario/Export API の変更。
- エフェクト DAT 自体の解析変更。

## 4. 制約

- EffectSystem はプロセス内 1 インスタンス、メインスレッドのみ。device/context は呼び出し側所有。
- エフェクト DAT は `EngineConfig::ffxiDir` 基準。ターゲットスケジュール DAT も `ffxiDir` 基準の相対パス。
- 共有 `ROM\0\0.DAT` は従来どおり `Initialize` で読み込む。
- 1 回再生終了後は凍結（自動ループなし）、Play（`RestartAllEffects`）で先頭から再開、の従来方針を維持。

## 5. 設計

### 5.1 ターゲットスケジュール（op 0x3C）

- `SetupMainChunk` で `targetScheduleEnabled = true` を常に設定する（`EffectSystem` に公開トグルは設けない）。サブスケジュールも同様。
- PC ベースモデル DAT の相対パス取得:
  - `EwhM_Core` 追加 API: `std::string ModelAsset::GetBaseDatPath() const;`
    - PC: ロード時に `ResolveDno(GetRace())` で解決したベース DAT の `ffxiDir` 相対パス（例: `ROM\32\58.DAT`）。
    - NPC: NPC 本体 DAT の相対パス（将来用。第2段階では使わない）。
  - ModelTest `WinMain`: `LoadPC` 成功時および PC 再読込 (`ReloadPcAsset`) 成功時に `effects->SetTargetScheduleDat(path)` を呼ぶ。
- `EffectSystem` 追加 API: `Result SetTargetScheduleDat(const char* relDatPath);`
  - 空/NULL で解除。`FFXIFile::LoadDirect(relDatPath)` で読み込み、type-7 チャンク一覧からターゲット用 `FileContext` を構築する。
  - 読み込んだ DAT の type-0x20 テクスチャチャンクも既存のテクスチャキャッシュへ登録する。
  - 失敗時は警告ログ (`cfg.onLog`, Warning) を出し、ターゲットスケジュール無効（`0x3C` は no-op）として続行。
- エンジン:
  - `FFXIFile g_targetScheduleFile; bool g_targetScheduleReady;` とターゲット用 `FileContext` を追加（`ffxi_file.cpp` / `effect_data.cpp`）。
  - `ResolveSubChunk(e, id, 0x3C)`: ターゲットの `FileContext` の type-7 から検索 → 見つからなければ `g_sharedFile` の type-7 → なければ NULL。
  - 見つかったチャンクで `CreateSubSchedule` する際、`sub->file` は見つかった側の `FFXIFile*`（ターゲット DAT または共有）、`sub->fileContext` はターゲットの `FileContext`、`parentTimeline = e` とする。
  - サブ内の op `0x03` は既存 `FindChunkFallback(e->file, id, 7)` によりターゲット DAT → 共有 DAT の順で解決される（`sub->file` 設定により成立）。
  - `ResolveElementTexture` のグローバル `g_effectFile` フォールバックは複数インスタンスと整合しないため、要素の `sourceFile` → ターゲット DAT → 共有 DAT の順に変更する（各インスタンスのテクスチャはロード時に登録済み）。
- **done 状態の更新バグ修正**: 現行 `UpdateEffectWithDt` は `e->done` で即 return するため、`0x3C`/`0x3B` で生成したサブスケジュールや既存グループが次フレーム以降更新されない。`done` でもタイムライン処理だけをスキップし、既存グループ・サブエフェクト・サウンドの更新は継続するよう修正する（既存テストの期待値と整合を確認し、サブが複数フレーム進むテストを追加）。
- **Effect タブでの `0x3C` 後のタイムライン保留（仕様変更）**: 呪文系エフェクト DAT は `0x3C` の後に本体のグループ生成や `0x03` サブスケジュールを置く（例: ファイア `ROM\11\17.DAT` は `0x3C shbk` の後に `0x02 g000` 等の炎グループ、ケアル `ROM\10\9.DAT` は `0x3C shwh` の後に `0x03 tgt0`）。Effect タブのインスタンス（`targetScheduleOwnFile = false`、`LoadInstance` で `targetScheduleHoldEnabled = true`）では `0x3C` のターゲットスケジュール生成に成功した時点で親タイムラインを保留し（`targetScheduleHoldPending = true`）、残りの命令は実行しない。ホストは `Update()` の後、`TakeTargetScheduleEvents()` の直後に `EffectSystem::ResolveTargetScheduleHolds(float delaySeconds)` を呼んで保留を解除し、`delaySeconds` 秒後に続きの命令を実行させる。ModelTest は開始した PC ターゲットスケジュールのモーション尺（`AnimationPlayer::GetDuration()`、例: `shbk` は 3.016667 秒 / 181 フレーム）を渡すため、PC 側の詠唱モーション（`shwh` / `shbk`）が終わってから本体パーティクルが対象モデル（例: 黒魔法は NPC）に現れる。保留は 1/60 固定ステップで進み、保留中も既存のグループ・サブスケジュール（`0x3C` のターゲットスケジュール含む）は更新を続ける。`delaySeconds <= 0` なら次フレームからそのまま続行する。サブスケジュールにも `targetScheduleHoldEnabled` を継承し、`ResolveTargetScheduleHolds` は全インスタンスのサブスケジュールツリーを再帰的に解決する。モデルスケジュールスロット（`targetScheduleOwnFile = true`）では従来どおり `0x3C` で親タイムラインを終端（done）とする。`ResolveTargetScheduleHolds` はモデルスケジュールスロットには影響しない。

### 5.2 モデル追従（② NPC）

- `EwhM_Core` 追加 API:
  - `bool ModelInstance::GetBoneWorldMatrix(int boneIndex, D3DXMATRIX* out) const;`
    - ボーンのワールド行列（ボーンのモデル空間行列 × `GetWorldMatrix()`）を返す。範囲外は false。
    - ボーン名はデータ上空のため、ボーン指定は番号で扱う。
- `EffectSystem` 追加 API: `void SetTargetTransforms(const D3DXMATRIX& pcWorld, const D3DXMATRIX& npcWorld);`
  - ホストは PC・NPC 両方のターゲット行列を毎フレーム渡す。各インスタンスはカテゴリに応じて PC 側または NPC 側の行列を選んで描画ルート行列として適用する（サブスケジュールも同じ）。既定は両方単位行列。
  - `ActiveEffectInfo` に `bool targetIsPc = false;` を追加する（カテゴリ判定結果）。判定は ANSI カテゴリ名を `MultiByteToWideChar(CP_ACP)` で UTF-16 化し、`L"アビリティー"` / `L"アイテム"` と比較する。
- 描画:
  - `DrawEffectFrame` / `DrawEffectGroup` / `BuildRenderList` にルート行列を通し、パーティクルの center / axisR / axisU（またはパーティクル行列）に乗算してから描画する（EffectTest の `--bone` 方式と同様）。
  - 深度ソートは現在のカメラ前方を使う既存方式のまま。
- ModelTest 統合:
  - 毎フレーム `scene.Update` 後、SetViewProj/Update の前に PC・NPC それぞれのターゲット行列を計算する。インスタンスがあればそのモデルのルート Transform（`GetWorldMatrix()`）、無ければ単位行列。ホストがボーン行列を渡したい場合は `GetBoneWorldMatrix(index, ...)` の結果を渡すこともできる（API は任意の行列を受け付ける）。
    ```cpp
    D3DXMATRIX pcTarget, npcTarget;
    D3DXMatrixIdentity(&pcTarget); D3DXMatrixIdentity(&npcTarget);
    if (app.pcInst)  pcTarget  = app.pcInst->GetWorldMatrix();
    if (app.npcInst) npcTarget = app.npcInst->GetWorldMatrix();
    app.effects->SetTargetTransforms(pcTarget, npcTarget);
    ```
  - 同時表示の Z オフセットは各インスタンスの `transform` に反映されるため、自動的に追従する。
  - Effect タブの Bone コンボ / `AppState::effectBoneIndex` は廃止した（UI 整理）。魔法本体などの胴ボーン発生位置は 5.2.1 の対象モデル別変換コンテキスト（`SetTargetModelDat` / `SetTargetBoneMatrices`）が対象モデルごとに自動処理するため、ターゲット行列は常に各モデルのルート Transform でよい。

### 5.2.1 対象モデル別 Altana 変換コンテキスト（② 胴ボーン発生位置）

FFXI エフェクトのグループ変換は AltanaView の変換コンテキストチェーン（`Effect::transformRoot` → `AltanaTransformRoot` → `AltanaTransformContext` → `AltanaTransformTableOwner`）に従う。`InitGroupTransform`（`effect_runtime.cpp`）は `g->headerFlags` から `index`（`&3 == 1` なら `(>>4)&0x3f`、それ以外は `(>>10)&0x3f`）を選び、`entries[index]` の `slotIndex` でスロット行列（0xA8 バイト stride、+0x28 に `D3DXMATRIX`）を引き、`T(entry translation) * slot` を構築して `headerFlags & 8` が無ければ線形行をクリアする。従来は全てのエフェクトが組み込み既定コンテキスト（Tarutaru の type-0x29 チャンクから採取した 93 スロット、`effect_altana_default_context.h`）を使っていたため、対象モデルの胴ではなく足元／固定 Taru 位置から魔法本体が発生していた。

- **type-0x29 チャンクのレイアウト**（モデルのベース DAT 内のスケルトンチャンク。`46/93.DAT` `'tar '` 93 ボーン、`32/58.DAT` `'huf_'` 97 ボーン、`27/82.DAT` `'hum_'` 94 ボーン、`3/2.DAT` `'ork '` 95 ボーンで検証）:
  - `chunk+0x12`: u16 ボーン数 `count`
  - `chunk+0x14`: `count × 0x1e` バイトのボーンエントリ
  - `chunk+0x18 + count*0x1e`: 128 × 0x1a バイトの変換テーブル（`GroupTransformEntry` レイアウト、既定コンテキストと同一）
  - `table+0xD00`: float 外部値（例: Taru -1.04、Hume♀ -2.0、Hume♂ -1.9、Orc -2.07）
  - チャンクサイズは `next*16`（DAT チェーンの `next` フィールド）。`tableOff + 0xD00 + 4 <= chunkSize` を満たす最初の type-0x29 チャンクを採用する。
- **スロット行列**: 既定スナップショットのスロット行列は対象モデルの現在ポーズのモデル空間ボーン行列（各ボーンの親・クォータニオン・並進から評価したワールド行列）そのもの。描画時に `particleMatrix * targetMatrix` が別途掛かるため、スロット行列はインスタンスのワールド変換を含めないモデル空間のまま渡す（既存の描画パイプラインは変更しない）。
- **対象モデルごとのマッピング**: テーブルは同じエフェクトグループ index をモデル固有のボーンへ対応付ける。例: `headerFlags` index 1（黒魔法 Fire / Firega グループ）は Taru スロット 72（腰、y=-0.3）、Hume♀ スロット 3、Hume♂ スロット 25、Orc `3/2.DAT` スロット 1（いずれも胴付近）に対応し、魔法本体が胴ボーン基準の位置から発生するようになる。
- **エンジン実装（`effect_data.cpp`）**:
  - `AltanaTargetModelContext` を PC / NPC の 2 系統静的に保持する。各コンテキストは `FFXIFile`（読み込んだモデルベース DAT）、変換テーブル・外部値ポインタを持つ `AltanaTransformTableOwner`、`AltanaTransformContext`、`AltanaTransformRoot`、128 × 0xA8 バイトのスロット配列（+0x28 に `D3DXMATRIX`）を持つ。
  - `ParseAltanaModelTransform(pdat, size, &entries, &externalValue, &boneCount)`: DAT のトップレベルチャンクチェーンを `FFXIFile::FindChunk` と同じ規則で走査し、type-0x29 チャンクからテーブル・外部値・ボーン数を取り出す。
  - `LoadTargetModelTransformDat(targetIsPc, relDatPath)`: 空/NULL で解除（`TRUE`）。同じパスが読み込み済みなら何もしない。`FFXIFile::LoadDirect` → `ParseAltanaModelTransform` に失敗したらコンテキストを解除して `FALSE`。読み込み時にスロットは変更しない（ホストが毎フレーム設定する）。
  - `ClearTargetModelTransformDat` / `ClearAllTargetModelTransformDats`: テーブルとスロット数を解除し、動的コンテキストを無効化する。
  - `SetTargetModelBoneMatrices(targetIsPc, matrices, boneCount)`: `boneCount` を 0〜128 にクランプし、各ボーン行列をスロットの +0x28 へコピー、`slotCount` を更新する。NULL または `boneCount <= 0` で `slotCount = 0`。
  - `GetTargetAltanaTransformRoot` / `GetDefaultAltanaTransformContext` / `IsTargetAltanaTransformContext` を追加。
  - **フォールバック**: `GetAltanaTransformEntry` / `GetAltanaSlotMatrix` / `GetAltanaExternalValue` は `EffectiveAltanaTransformContext` 経由で解決する。動的 PC/NPC コンテキストが未準備（モデル DAT 未読込、またはスロット 0）のときは 3 つとも組み込み既定 `'tar '` コンテキストへフォールバックし、旧挙動と既存テストを維持する。準備済みでスロット番号が範囲外の場合は既定へは戻さず `NULL`（`InitGroupTransform` は単位変換のまま）とする。
- **対象側の割り当て**:
  - Effect タブのインスタンス（`LoadInstance`）は、`IsPcTargetEffect(effectIndex)` の結果に応じて `e->transformRoot = GetTargetAltanaTransformRoot(targetIsPc)` を設定する（カテゴリ「アビリティー」「アイテム」は PC、それ以外は NPC）。
  - Effect タブの `0x3C` ターゲットスケジュールのサブツリー（`targetScheduleOwnFile == false`）は PC 対象の行動であり、描画行列も `h.pc` を使うため、`sub->transformRoot = GetTargetAltanaTransformRoot(true)` に切り替える。`CreateSubSchedule` は親の `transformRoot` を継承するため、`0x03` / `0x57` / `0x3B` のサブは親を継承する。
  - モデルスケジュールスロット（`StartScheduleEffect`、`targetScheduleOwnFile == true`）は、PC スロットなら PC、NPC スロットなら NPC のコンテキストを `transformRoot` に設定し、その `0x3C` サブツリーもスロット側のコンテキストを維持する（`DrawEffectFrame` がベース・PC とも同じスロットの行列を使うため）。
- **公開 API（`include/ewhm/Effect.h` / `EwhMEffectApi.cpp`）**:
  - `Result SetTargetModelDat(bool targetIsPc, const char* relDatPath);`: 対象モデルの変換用モデルベース DAT（`ffxiDir` 相対）。NULL/空で解除。失敗時は `cfg.onLog( Warning, "Failed to load target model DAT for transform context: ..." )` を通知し `Result{false, message}`。`Shutdown` で両側を解除する。
  - `void SetTargetBoneMatrices(bool targetIsPc, const D3DXMATRIX* boneModelMatrices, int boneCount);`: 現在ポーズのモデル空間ボーン行列を設定する。`Update()` の前に毎フレーム呼ぶ。
- **コア API（`include/ewhm/ewhm.h` / `src/core/EwhMCoreApi.cpp`）**:
  - `int ModelInstance::GetBoneModelMatrices(D3DXMATRIX* out, int maxCount) const;`: 現在ポーズの各ボーンのモデル空間行列（`m_impl->state.m_boneWorld`、`GetWorldMatrix()` を乗算する前）を書き出し、書き出した数（最大 `maxCount`、最大 128）を返す。
- **ModelTest 統合（`src/app/WinMain.cpp`）**:
  - 起動時（PC/NPC アセット読み込み後）と `ReloadPcAsset` / `ReloadNpcAsset` で `SetTargetModelDat(true/false, asset->GetBaseDatPath().c_str())` を設定する。
  - メインループで `scene.Update(dt)` の後、`SetTargetTransforms` / `Update` の前に、`pcInst` / `npcInst` の `GetBoneModelMatrices` を `SetTargetBoneMatrices` へ渡す（毎フレーム現在ポーズを反映）。

### 5.3 複数同時再生

- 最大同時再生数: `EffectSystem::kMaxActiveEffects = 8`。
- API（`include/ewhm/Effect.h`）: 単一インスタンス前提の `LoadEffect` / `Restart` / `UnloadEffect` / `GetLoadedEffect*` / `SetSchedule` / `GetSchedules` / `GetSelectedSchedule` を、ハンドルベースの複数インスタンス API に置き換える（EwhM_Effect は利用者が ModelTest のみのため作り直す）。
  ```cpp
  using EffectHandle = int; // > 0、0 は無効
  struct ActiveEffectInfo {
      EffectHandle handle;
      int          effectIndex;
      std::string  name;
      std::string  schedule;
      bool         targetIsPc = false; // アビリティー/アイテムなら true
  };

  Result AddEffect( int effectIndex, EffectHandle* outHandle, std::string_view schedule = {} );
  Result RestartEffect( EffectHandle handle );
  Result RestartAllEffects();
  Result SetEffectSchedule( EffectHandle handle, std::string_view schedule );
  void   RemoveEffect( EffectHandle handle );
  void   RemoveAllEffects();
  std::vector<ActiveEffectInfo> GetActiveEffects() const;
  std::vector<std::string> GetSchedules( EffectHandle handle ) const;
  std::string GetSelectedSchedule( EffectHandle handle ) const;

  void   SetTargetTransforms( const D3DXMATRIX& pcWorld, const D3DXMATRIX& npcWorld );
  Result SetTargetScheduleDat( const char* relDatPath );
  ```
  - `Initialize` / `Shutdown` / `LoadEffectList` / `GetCategory*` / `GetEffect*` / `SetViewProj` / `Update` / `Render` / `GetDebugLog` は維持。
- インスタンス状態（`EwhMEffectApi.cpp` 内）: `handle`, `FFXIFile effectFile`, `EffectPtr effect`, `effectIndex`, `name`, `std::vector<std::string> schedules`, `selectedSchedule`, `StepScheduler`。
- 挙動:
  - `AddEffect`: 初期化済み・index 範囲・上限 8 を検証。DAT 読込 → スケジュール列挙 → 指定/既定スケジュール選択 → type 0x20 登録 → `FindMainChunk`。失敗は他インスタンスに影響させず `Result{false, message}`。成功で `handle` を返す。
  - `RemoveEffect(handle)`: 該当インスタンス破棄。再生中が 0 件になったら `g_textureCache.Clear()` と x64 `ChanPtrTable::Get().Clear()` を実行（他インスタンスのハンドルを無効化しない）。`g_debugLog` は共有。
  - `RemoveAllEffects()`: 全破棄、テクスチャキャッシュ／ハンドルテーブル／`g_debugLog` をクリア。ターゲットスケジュール DAT は保持。
  - `RestartEffect` / `SetEffectSchedule`: 同じ `effectIndex` で再ロード。失敗時はそのインスタンスを削除して失敗を返す。
  - `RestartAllEffects`: 全インスタンスを再ロード。失敗したものは削除し、最初のエラーを返す。
  - `Update(dt)`: インスタンスごとに `scheduler.Advance(dt)` → 最大 4 ステップまで `UpdateEffectFrame(effect)`。`done` 後のグループ／サブ更新は 5.1 の修正による。
  - `Render()`: 作成順に、インスタンスの `targetIsPc` に応じて `SetEffectTargetMatrix(targetIsPc ? &pcTarget : &npcTarget)` を設定してから `DrawEffectFrame(effect)` を呼ぶ。ループ後は単位行列に戻す。
  - サウンド: 各インスタンスのサウンドは `DrawEffectFrame` で開始。XAudio2 の複数ボイスで同時再生。Remove/Stop/Restart で Effect 破棄に伴い旧音声停止。
- エンジン側の整理:
  - `EnumerateSchedules` / `ChooseDefaultSchedule` を出力配列を受け取る形に整理（または呼び出し直後にインスタンスへコピー）。テストは追随。
  - `ResolveElementTexture` の `g_effectFile` 依存を除去（5.1）。`TextureCache::Register` は同一 id16 を重複登録しない。
- ModelTest UI:
  - Effect タブのコントロールは カテゴリ / エフェクト一覧（複数選択）/ Play / ステータスのみ。Bone コンボ・Schedule コンボ・Reset ボタン・停止ボタンは置かない。
  - `IDC_LIST_EFFECT` に `LBS_EXTENDEDSEL` を追加。選択行の集合＝再生中インスタンス集合として同期する。
  - `LBN_SELCHANGE`: 選択行→effect index を求め、`GetActiveEffects` と突き合わせて、追加は `AddEffect`（既定スケジュール）、解除は `RemoveEffect`（行を選択解除すると即停止）。失敗時はステータスにエラー表示し該当行を選択解除。
  - Play ボタン（`IDC_BTN_EFFECT_PLAY`、旧 Reset の位置）: `RestartAllEffects` で選択中（再生中）の全エフェクトを先頭から再生し直す。失敗があればエラー表示して選択状態を再同期。
  - ステータス: 0 件なら「未選択」、1 件以上なら名前をカンマ区切り表示（例: `ケアル, プロテス`）。エラー時はエラーメッセージ。
  - 9 件以上選択された場合は一覧順で先頭 8 件のみ再生し、超過分は選択解除してステータスに上限メッセージを出す。
  - カテゴリ変更: 選択解除＋`RemoveAllEffects`（v1 は再生中を維持したが、複数選択では選択集合＝再生集合とするため挙動変更）。

### 5.4 ライフサイクル

- `Shutdown`: `RemoveAllEffects()` → ターゲットスケジュール DAT 解放 → `CleanUpDS()` → 所有時 `CoUninitialize()` → `EffectRenderer` 解放 → 一覧クリア → `initialized=false; s_active=false;`。
- `Shutdown` 後の再 `Initialize` を許す（第1段階と同じ）。

## 6. エラー処理

| 条件 | 挙動 |
|---|---|
| PC ベース DAT 読込失敗 | 警告ログ、ターゲットスケジュール無効（`0x3C` no-op）、エフェクト本体は通常再生 |
| 0x3C の id がターゲット DAT／共有 DAT に無い | 既存どおり not found ログ（初回のみ）＋ no-op |
| 選択エフェクト DAT の読込失敗 | `AddEffect` のみ失敗を返す。他インスタンスは継続 |
| 同時再生 9 件以上 | 超過分は再生せず選択解除、上限メッセージ |
| PC/NPC アセット無し | そのモデル向けターゲット行列は単位行列 |
| ホストがボーン行列を渡した場合の Bone 番号範囲外 | そのモデルの `GetBoneWorldMatrix` が false → ホスト側でそのモデルの Root Transform にフォールバック（ModelTest はルート Transform のみ使用） |
| PC レース変更 | `ReloadPcAsset` 後に `SetTargetScheduleDat` を再実行。パスが変わる場合は 0x3C サブが旧 DAT を参照しないよう、再生中エフェクトを全解除してから切り替える |

## 7. 検証

- 単体テスト（`tests/effect/build_tests.bat`, x64/Win32）:
  - `0x3C` がターゲット DAT の type-7 を解決し、サブが複数フレーム進む。Effect タブ（`targetScheduleOwnFile = false`）では `0x3C` でタイムラインが保留され（`targetScheduleHoldPending = true`）、保留中もターゲットスケジュールのサブは更新を続け、`ResolveTargetScheduleHolds(delaySeconds)` で指定した秒数後に後続命令（`0x03` 等）が実行される。保留しない設定（`targetScheduleHoldEnabled = false`）では従来どおり同じフレームで後続命令が実行される。モデルスケジュールスロット（`targetScheduleOwnFile = true`）では `0x3C` で親が done になる。
  - ターゲット DAT に無い場合は共有 DAT へフォールバックする。
  - ターゲット DAT 未設定時は no-op。
  - `SetupMainChunk` で `targetScheduleEnabled` が true になる。
  - `ParseAltanaModelTransform` が合成 type-0x29 DAT からテーブル（entry の slotIndex / 並進）・外部値・ボーン数を読み出し、type-0x29 の無い DAT やボーン数過大なチャンクを拒否する。
  - 対象モデル別変換コンテキスト: PC/NPC ルートと既定コンテキストが別物であること、動的コンテキスト未準備（DAT 未読込／スロット未設定）で既定 `'tar '` コンテキストへフォールバックすること（entry 1 → slot 72、外部値 -1.04）、合成モデル DAT 読込＋`SetTargetModelBoneMatrices` 後に entry 1 が指定スロットのホストボーン行列（胴ボーン等）を使うこと、スロット範囲外では単位変換（既定へ戻らない）になること、DAT 解除で既定へ戻ること、Effect タブの 0x3C サブが PC ルートへ切り替わりモデルスケジュールスロットの 0x3C サブはスロット側ルートを維持することを検証する。
  - 既存 69 件＋EffectSupport 9 件が ALL PASS（新規テスト追加後も全件パス）。
- 4 構成ビルド（Debug/Release × Win32/x64）0 エラー。
- x64 Release 実機:
  - Cure 選択で `shwh` 由来のターゲットスケジュール（PC DAT → 共有 DAT の stwh/eis4/sswh/wash）が PC 側に再生され、本体（`tgt0`）は NPC 側に再生される（同時表示で確認）。
  - ファイアII（黒魔法）選択で PC 側のターゲットスケジュール `shbk` と NPC 側の炎本体グループが同時に再生される。
  - 同時表示 ON/OFF、カメラ操作、モデルの Transform 変化でエフェクトが対象モデルに追従する（魔法は NPC、アビリティー/アイテムは PC）。胴ボーン発生位置は対象モデルに応じて切り替わる。
  - 複数選択で 2〜3 エフェクトが同時再生、行の選択解除で個別停止、Play で選択中の全エフェクトを先頭から再生し直し、9 件上限、カテゴリ変更、破損 DAT のエラー処理。
  - 複数同時再生時の音声重複と停止、終了時クリーン終了。
  - PC レース変更後のターゲットスケジュール更新。
  - 性能（GPU/FPS）を複数同時再生で確認。

## 8. 変更対象ファイル（概略）

- `include/ewhm/Effect.h`, `src/effect/EwhMEffectApi.cpp`
- `src/effect/palladium.h`, `ffxi_file.cpp`, `effect_data.cpp`, `effect_runtime.cpp`, `effect_renderer.cpp`
- `include/ewhm/ewhm.h`, `src/core/EwhMCoreApi.cpp`（追加 API のみ）
- `src/app/WinMain.cpp`, `src/app/resource.h`, `src/app/resource.rc`
- `tests/effect/engine_tests.cpp`
- ドキュメント（`docs/api/EwhM_Effect.md`, `EwhM_Core.md`, `docs/ewhm-library-usage.md`, `ReadMe.md`）

## 9. リスク・判断

- `targetScheduleEnabled` 常時 true により、`0x3C` を持つエフェクト（Cure / ファイア 等）はターゲットスケジュール（`shwh` / `shbk` 等）を PC 行列で常に再生する。Effect タブでは `0x3C` で本体タイムラインを保留し、ホストが `ResolveTargetScheduleHolds` に渡した PC ターゲットスケジュールの再生尺（例: `shbk` の 3.016667 秒）の経過後に本体パーティクルがカテゴリに応じた対象モデル（魔法は NPC 等）に再生される。保留中もターゲットスケジュールは更新を続ける。ホストが `ResolveTargetScheduleHolds` を呼ばない場合、Effect タブのインスタンスは `0x3C` 以降で保留されたままになる。モデルスケジュールスロットは `0x3C` で親タイムラインを終端する従来動作を維持する。
- `done` 後の更新継続は既存エフェクトの見た目に影響し得るため、既存テスト＋実機で回帰確認する。
- テクスチャキャッシュは id16 をグローバル一意と仮定する。衝突が実機で確認された場合のみインスタンス別キャッシュへ拡張する。
- カテゴリ変更時に再生中エフェクトを止める点は v1 からの挙動変更（複数選択 UI の整合を優先）。
- ModelTest の Effect タブから Bone コンボは廃止した（ターゲット行列は各対象モデルのルート Transform を渡す。胴ボーン発生位置は ② の対象モデル別変換コンテキストが処理する）。
- 対象モデル別変換コンテキストは、モデルベース DAT の type-0x29 チャンクが想定レイアウト（`chunk+0x12` のボーン数、`0x18 + count*0x1e` の 128 エントリテーブル、`+0xD00` の外部値）を持つことを前提とする。type-0x29 チャンクが無い・サイズ不足の DAT では読み込みに失敗し、起動時／再読込時の警告ログ後に組み込み既定 `'tar '` コンテキストへフォールバックする（旧挙動を維持）。スロット行列はモデルの現在ポーズのボーン順と 1:1 に対応するため、ホストは毎フレーム `SetTargetBoneMatrices` を呼び、モデル再読込時は `SetTargetModelDat` も更新する必要がある。スロット番号が範囲外の場合は既定へは戻さず単位変換になる。外部値（地面補正 `list2 0x72` の `GetAltanaExternalValue` 参照）も対象モデルごとの値に切り替わるため、モデルにより地面からの浮き量が変わる場合がある。
