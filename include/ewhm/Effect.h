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

    // 前回の呼び出し以降に op 0x3C が開始したターゲットスケジュール名（4 文字。
    // 例: "shwh"）を開始順に返し、キューをクリアする。Update 後にメインスレッド
    // から呼ぶこと（スレッドセーフではない）。
    std::vector<std::string> TakeTargetScheduleEvents();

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
