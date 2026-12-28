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
- 1 回再生終了後は凍結（自動ループなし）、Reset で先頭から再開、の従来方針を維持。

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
- **Effect タブでの `0x3C` 後のタイムライン継続（仕様変更）**: 呪文系エフェクト DAT は `0x3C` の後に本体のグループ生成や `0x03` サブスケジュールを置く（例: ファイアII `ROM\11\18.DAT` は `0x3C shbk` の後に `0x02 g006` 等の炎グループ、ケアル `ROM\10\9.DAT` は `0x3C shwh` の後に `0x03 tgt0`）。Effect タブのインスタンス（`targetScheduleOwnFile = false`）では `0x3C` のターゲットスケジュール生成に成功した後も**親タイムラインを終了せず**残りの命令を実行する。これにより PC 側ではターゲットスケジュール（`shwh` / `shbk`）が PC 行列で再生され、本体パーティクルはカテゴリに応じた対象モデル（例: 黒魔法は NPC）に描画される。モデルスケジュールスロット（`targetScheduleOwnFile = true`）では従来どおり `0x3C` で親タイムラインを終端（done）とする。

### 5.2 モデル追従（② NPC）

- `EwhM_Core` 追加 API:
  - `bool ModelInstance::GetBoneWorldMatrix(int boneIndex, D3DXMATRIX* out) const;`
    - ボーンのワールド行列（ボーンのモデル空間行列 × `GetWorldMatrix()`）を返す。範囲外は false。
    - ボーン名はデータ上空のため、UI では番号で扱う。
- `EffectSystem` 追加 API: `void SetTargetTransforms(const D3DXMATRIX& pcWorld, const D3DXMATRIX& npcWorld);`
  - ホストは PC・NPC 両方のターゲット行列を毎フレーム渡す。各インスタンスはカテゴリに応じて PC 側または NPC 側の行列を選んで描画ルート行列として適用する（サブスケジュールも同じ）。既定は両方単位行列。
  - `ActiveEffectInfo` に `bool targetIsPc = false;` を追加する（カテゴリ判定結果）。判定は ANSI カテゴリ名を `MultiByteToWideChar(CP_ACP)` で UTF-16 化し、`L"アビリティー"` / `L"アイテム"` と比較する。
- 描画:
  - `DrawEffectFrame` / `DrawEffectGroup` / `BuildRenderList` にルート行列を通し、パーティクルの center / axisR / axisU（またはパーティクル行列）に乗算してから描画する（EffectTest の `--bone` 方式と同様）。
  - 深度ソートは現在のカメラ前方を使う既存方式のまま。
- ModelTest 統合:
  - 毎フレーム `scene.Update` 後、SetViewProj/Update の前に PC・NPC それぞれのターゲット行列を計算する。`effectBoneIndex >= 0` なら各モデルの `GetBoneWorldMatrix(index, ...)` が成功した側だけボーン行列、失敗（範囲外・インスタンス無し）ならそのモデルの `GetWorldMatrix()`、インスタンス無しなら単位行列。
    ```cpp
    D3DXMATRIX pcTarget, npcTarget;
    D3DXMatrixIdentity(&pcTarget); D3DXMatrixIdentity(&npcTarget);
    if (app.pcInst) {
        if (app.effectBoneIndex < 0 || !app.pcInst->GetBoneWorldMatrix(app.effectBoneIndex, &pcTarget))
            pcTarget = app.pcInst->GetWorldMatrix();
    }
    if (app.npcInst) {
        if (app.effectBoneIndex < 0 || !app.npcInst->GetBoneWorldMatrix(app.effectBoneIndex, &npcTarget))
            npcTarget = app.npcInst->GetWorldMatrix();
    }
    app.effects->SetTargetTransforms(pcTarget, npcTarget);
    ```
  - 同時表示の Z オフセットは各インスタンスの `transform` に反映されるため、自動的に追従する。
  - Effect タブに `Bone` コンボを追加: 先頭 "Root (Transform)"（値 -1）＋「Bone 0」〜「Bone N-1」。N は PC/NPC アセットの `GetBoneCount()` の最大値（該当インスタンスが無いモデルは 0）。PC/NPC いずれのカテゴリのエフェクトにも同じボーン番号を適用し、対象モデルのボーン数未満でなければ Root にフォールバックする。両インスタンスが無い場合は無効化。再読込時はコンボ再構築し、選択番号が範囲外なら Root に戻す。Bone 変更は即時反映（エフェクト再読込なし）。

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
  - `IDC_LIST_EFFECT` に `LBS_EXTENDEDSEL` を追加。選択行の集合＝再生中インスタンス集合として同期する。
  - `LBN_SELCHANGE`: 選択行→effect index を求め、`GetActiveEffects` と突き合わせて、追加は `AddEffect`（既定スケジュール）、解除は `RemoveEffect`。失敗時はステータスにエラー表示し該当行を選択解除。フォーカス行（`LB_GETCURSEL`）のインスタンスで Schedule コンボを更新。
  - Schedule コンボ変更: フォーカス行のハンドルに `SetEffectSchedule`。失敗時はエラー表示＋該当行解除。
  - Reset: `RestartAllEffects`。失敗があればエラー表示して選択状態を再同期。
  - 停止: `RemoveAllEffects`、全選択解除、Schedule コンボクリア、ステータス「未選択」。
  - ステータス: 0 件なら「未選択」、1 件以上なら名前をカンマ区切り表示（例: `ケアル, プロテス`）。エラー時はエラーメッセージ。
  - 9 件以上選択された場合は一覧順で先頭 8 件のみ再生し、超過分は選択解除してステータスに上限メッセージを出す。
  - カテゴリ変更: 選択解除＋`RemoveAllEffects`（v1 は再生中を維持したが、複数選択では選択集合＝再生集合とするため挙動変更）。
  - Effect タブに Bone ラベル／コンボを追加し、リストの高さを詰めて配置する。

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
| PC/NPC アセット無し | そのモデル向けターゲット行列は単位行列。両方無ければ Bone コンボ無効 |
| Bone 番号範囲外 | そのモデルの `GetBoneWorldMatrix` が false → そのモデルの Root Transform 扱い |
| PC レース変更 | `ReloadPcAsset` 後に `SetTargetScheduleDat` を再実行。パスが変わる場合は 0x3C サブが旧 DAT を参照しないよう、再生中エフェクトを全解除してから切り替える |

## 7. 検証

- 単体テスト（`tests/effect/build_tests.bat`, x64/Win32）:
  - `0x3C` がターゲット DAT の type-7 を解決し、サブが複数フレーム進む。Effect タブ（`targetScheduleOwnFile = false`）では `0x3C` の後も親タイムラインが継続し、後続命令（`0x03` 等）が実行される。モデルスケジュールスロット（`targetScheduleOwnFile = true`）では `0x3C` で親が done になる。
  - ターゲット DAT に無い場合は共有 DAT へフォールバックする。
  - ターゲット DAT 未設定時は no-op。
  - `SetupMainChunk` で `targetScheduleEnabled` が true になる。
  - 既存 69 件＋EffectSupport 9 件が ALL PASS。
- 4 構成ビルド（Debug/Release × Win32/x64）0 エラー。
- x64 Release 実機:
  - Cure 選択で `shwh` 由来のターゲットスケジュール（PC DAT → 共有 DAT の stwh/eis4/sswh/wash）が PC 側に再生され、本体（`tgt0`）は NPC 側に再生される（同時表示で確認）。
  - ファイアII（黒魔法）選択で PC 側のターゲットスケジュール `shbk` と NPC 側の炎本体グループが同時に再生される。
  - 同時表示 ON/OFF、カメラ操作、モデルの Transform 変化でエフェクトが対象モデルに追従する（魔法は NPC、アビリティー/アイテムは PC）。Bone を Root／各番号に変えて位置が変わる。
  - 複数選択で 2〜3 エフェクトが同時再生、個別解除、Schedule がフォーカス行に適用、Reset 全件、停止全解除、9 件上限、カテゴリ変更、破損 DAT のエラー処理。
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

- `targetScheduleEnabled` 常時 true により、`0x3C` を持つエフェクト（Cure / ファイア 等）はターゲットスケジュール（`shwh` / `shbk` 等）を PC 行列で常に再生する。Effect タブでは `0x3C` 以後も本体タイムラインを継続するため、本体パーティクルはカテゴリに応じた対象モデル（魔法は NPC 等）にも再生される。モデルスケジュールスロットは `0x3C` で親タイムラインを終端する従来動作を維持する。
- `done` 後の更新継続は既存エフェクトの見た目に影響し得るため、既存テスト＋実機で回帰確認する。
- テクスチャキャッシュは id16 をグローバル一意と仮定する。衝突が実機で確認された場合のみインスタンス別キャッシュへ拡張する。
- カテゴリ変更時に再生中エフェクトを止める点は v1 からの挙動変更（複数選択 UI の整合を優先）。
- ボーン名がデータに無いため Bone コンボは番号表示とする。
