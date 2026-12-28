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

class EWHM_EFFECT_API EffectSystem {
public:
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

    // schedule が空なら既定選択（main -> tgt*/trg*/trs*/tar* -> 先頭）
    Result LoadEffect(int effectIndex, std::string_view schedule = {});
    Result Restart();                              // 現在の index / schedule で先頭から再生し直す
    void UnloadEffect();
    int GetLoadedEffectIndex() const;              // 未ロードは -1
    std::string GetLoadedEffectName() const;
    std::vector<std::string> GetSchedules() const; // 4 文字名、DAT 内の出現順
    std::string GetSelectedSchedule() const;
    Result SetSchedule(std::string_view schedule);  // 現在エフェクトを同じ index で再ロード

    // 毎フレーム: 更新前に呼ぶ。RH の view/proj（ModelTest と同一）を渡す
    void SetViewProj(const D3DXMATRIX& view, const D3DXMATRIX& proj);
    void Update(float dtSeconds);                  // 内部で 1/60 固定ステップ
    void Render();                                 // 現在バインド中の RTV/DSV へ描画

    bool IsLoaded() const;
    const char* GetDebugLog() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

}
