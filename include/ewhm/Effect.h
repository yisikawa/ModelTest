#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include "ewhm.h"

struct ID3D11Device;
struct ID3D11DeviceContext;

namespace ewhm {

struct EffectCategoryInfo {
    std::string name;       // カテゴリ名（表示用 ANSI 文字列）
    int first = 0;          // GetEffect / 一覧内の先頭インデックス
    int count = 0;          // 件数
};

struct EffectEntryInfo {
    int category = -1;      // 所属カテゴリ（-1: カテゴリ外）
    std::string path;       // effect_renew.txt の相対 DAT パス
    std::string name;       // 表示名
};

// One entry of the pre-generated schedule effect catalog
// (model base DAT + 4-char schedule name).
struct ScheduleEffectEntryInfo {
    std::string baseDat;            // ffxiDir 相対のモデルベース DAT パス
    std::string schedule;           // 4 文字の Schedule 名
    bool effectPlayable = false;    // 可視エフェクト内容があるか
    int durationMs = 0;
    int frames = 0;
    int textureCount = 0;
    std::string subChunks;          // "NAME@REL_DAT" のカンマ区切り
    std::string sourceDat;          // 空なら baseDat。スケジュールチャンクを読む DAT（例: ROM\10\0.DAT）
    std::string displayName;        // 表示名（UTF-8）
};

// Handle identifying an active effect instance. Always > 0; 0 is invalid.
using EffectHandle = int;

// Snapshot of one active effect instance (see GetActiveEffects).
struct ActiveEffectInfo {
    EffectHandle handle = 0;
    int effectIndex = -1;
    std::string name;
    std::string schedule;       // currently selected schedule (4 chars)
    bool targetIsPc = false;    // true for categories "アビリティー" / "アイテム"
};

class EWHM_EFFECT_API EffectSystem {
public:
    // Maximum number of simultaneously active effects.
    static constexpr int kMaxActiveEffects = 8;

    EffectSystem();
    ~EffectSystem();
    EffectSystem(const EffectSystem&) = delete;
    EffectSystem& operator=(const EffectSystem&) = delete;

    // device/context は呼び出し側が所有し、Shutdown まで有効であること
    Result Initialize(const EngineConfig& cfg, ID3D11Device* device, ID3D11DeviceContext* context);
    void Shutdown();

    Result LoadEffectList(const char* listPath);   // effect_renew.txt (UTF-8)
    int GetCategoryCount() const;
    EffectCategoryInfo GetCategory(int index) const;
    int GetEffectCount() const;
    EffectEntryInfo GetEffect(int index) const;

    // ---- Schedule effect catalog (independent of the effect list) ----
    // Catalog files are UTF-8 TSV generated offline (see EffectScheduleGen).
    // LoadScheduleEffectList replaces the catalog (empty on failure).
    // AppendScheduleEffectList appends to it; fails without changing the
    // existing catalog if the file cannot be read or has no valid entries.
    Result LoadScheduleEffectList(const char* listPath);
    Result AppendScheduleEffectList(const char* listPath);
    int GetScheduleEffectCount() const;
    ScheduleEffectEntryInfo GetScheduleEffect(int index) const;
    // Compares baseDat with '/' treated as '\' and case-insensitive; schedule
    // must match all 4 characters exactly. Returns -1 when not found.
    int FindScheduleEffect(const char* baseDatRelPath, const char* schedule4) const;

    // ---- Model schedule effect playback (PC / NPC slots) ----
    // Plays the schedule effect of a model base DAT in the PC or NPC slot
    // (one slot each). Independent of the effect-tab instances: not listed by
    // GetActiveEffects / GetSchedules, and not stopped by RemoveAllEffects or
    // SetTargetScheduleDat. Starting replaces the previous effect in the same
    // slot. targetIsPc selects which slot receives the effect.
    // Fails without touching the slot when the catalog has no playable entry.
    Result StartScheduleEffect(const char* baseDatRelPath, const char* schedule4, bool targetIsPc);
    // Stops the PC or NPC slot (effect destruction stops its sounds). Safe to
    // call when not initialized or when nothing is playing.
    void StopScheduleEffect(bool targetIsPc);

    // Context DATs for model-schedule op 0x57 (e.g. PC part/weapon DATs).
    // Replaces the previous list; stops the PC slot before replacing because
    // active sub-schedules may reference the old DAT buffers. PC model
    // schedules search their own DAT -> these DATs -> shared ROM\0\0.DAT.
    Result SetScheduleContextDats(const char* const* relDatPaths, int count);

    // ---- Multiple effect instances (up to kMaxActiveEffects) ----
    // schedule が空なら既定選択（main -> tgt*/trg*/trs*/tar* -> 先頭）。
    // 失敗時は何も追加しない。outHandle は省略可。
    Result AddEffect(int effectIndex, EffectHandle* outHandle, std::string_view schedule = {});
    Result RestartEffect(EffectHandle handle);     // 同じ index / schedule で先頭から再生し直す
    Result RestartAllEffects();                    // 全インスタンスを再構築（失敗分は除去）
    Result SetEffectSchedule(EffectHandle handle, std::string_view schedule);
    void RemoveEffect(EffectHandle handle);
    void RemoveAllEffects();
    std::vector<ActiveEffectInfo> GetActiveEffects() const;
    std::vector<std::string> GetSchedules(EffectHandle handle) const;  // 4 文字名、DAT 内の出現順
    std::string GetSelectedSchedule(EffectHandle handle) const;

    // 描画ルート行列。Render 時にインスタンスごとへ適用する:
    // カテゴリ「アビリティー」「アイテム」は pcWorld、それ以外は npcWorld に追従。
    // 既定は両方単位行列。
    void SetTargetTransforms(const D3DXMATRIX& pcWorld, const D3DXMATRIX& npcWorld);

    // ターゲットスケジュール DAT（PC ベースモデル DAT。ffxiDir 相対パス）。
    // タイムライン op 0x3C（shwh 等）の解決元。NULL/空で解除。
    // パス変更・解除時は旧 DAT のポインタを保持するサブスケジュールがあるため、
    // 先に全アクティブエフェクトを解除する。
    Result SetTargetScheduleDat(const char* relDatPath);

    // 対象モデル（PC / NPC）の変換用モデルベース DAT（ffxiDir 相対パス）を設定する。
    // DAT 内の type 0x29 ボーンチャンクから Altana 変換テーブル（128 エントリ）と
    // 外部値を取得し、対象別のグループ変換（例: 黒魔法ファイアの胴ボーン基準の発生位置）
    // に使う。PC はカテゴリ「アビリティー」「アイテム」と Effect タブの 0x3C
    // ターゲットスケジュール、NPC はそれ以外のカテゴリーとモデルスケジュールの NPC
    // スロットが参照する。NULL/空で解除（組み込み既定 'tar ' コンテキストへフォールバック）。
    Result SetTargetModelDat(bool targetIsPc, const char* relDatPath);

    // 対象モデルの現在ポーズのモデル空間ボーン行列（ボーン番号順、最大 128）を設定する。
    // SetTargetModelDat で読み込んだ変換テーブルのスロット（ボーン番号）に対応し、
    // 胴ボーン等を基準とするグループ変換の発生位置に使う。Update() の前に毎フレーム呼ぶ。
    // NULL または boneCount <= 0 でスロットを解除する（既定コンテキストへフォールバック）。
    void SetTargetBoneMatrices(bool targetIsPc, const D3DXMATRIX* boneModelMatrices, int boneCount);

    // 前回の呼び出し以降に op 0x3C が開始したターゲットスケジュール名（4 文字。
    // 例: "shwh"）を開始順に返し、キューをクリアする。Update 後にメインスレッド
    // から呼ぶこと（スレッドセーフではない）。
    std::vector<std::string> TakeTargetScheduleEvents();

    // 前回の呼び出し以降に op 0x05 が参照したターゲットモデルのモーション名
    // （4 文字。例: "cm1?"、末尾 '?' は 3 文字プレフィックスのワイルドカード）を
    // 発生順に返し、キューをクリアする。Effect タブのインスタンス（およびその
    // 0x03/0x57 サブスケジュール）のみが対象。モデルスケジュールスロットと
    // 0x3C ターゲットスケジュール配下は対象外。Update 後にメインスレッドから
    // 呼ぶこと（スレッドセーフではない）。
    std::vector<std::string> TakeTargetMotionEvents();

    // Effect タブのインスタンスが op 0x3C でターゲットスケジュールを開始した後、
    // 後続のタイムライン命令（魔法本体のパーティクル等）を delaySeconds 秒間保留する。
    // Update() の後、TakeTargetScheduleEvents() で 0x3C イベントを受け取った直後に呼ぶ。
    // 同じ Update で複数インスタンスが 0x3C を実行した場合はすべてに同じ値が適用される。
    // delaySeconds <= 0 なら次フレームからそのまま続行する（保留しない）。
    // 保留中も既存のグループ・サブスケジュール（0x3C のターゲットスケジュール含む）は更新を続ける。
    // モデルスケジュールスロット（StartScheduleEffect）には影響しない。
    void ResolveTargetScheduleHolds(float delaySeconds);

    // 毎フレーム: 更新前に呼ぶ。RH の view/proj（ModelTest と同一）を渡す
    void SetViewProj(const D3DXMATRIX& view, const D3DXMATRIX& proj);
    void Update(float dtSeconds);                  // 内部で 1/60 固定ステップ
    void Render();                                 // 現在バインド中の RTV/DSV へ描画

    const char* GetDebugLog() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

}
