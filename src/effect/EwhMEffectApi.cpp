// EwhM_Effect public API implementation (ewhm::EffectSystem).
// Host-side effect list state, lifecycle and per-frame stepping for the
// imported Palladium effect engine.
#include "ewhm/Effect.h"
#include "palladium.h"
#include "effect_renderer.h"
#include "EffectSupport.h"

#include <fstream>
#include <iterator>
#include <string>
#include <vector>

// -----------------------------------------------------------------------------
// Host-side list globals (formerly defined in palladium_main.cpp)
// -----------------------------------------------------------------------------
int g_effectIndex = 0;
EffectCategory g_categories[MAX_EFFECT_CATEGORIES];
int g_categoryCount = 0;
EffectNameEntry g_effectNames[4096];
int g_effectNameCount = 0;
char g_effectTitleName[68];

// Process-wide single instance guard (the engine uses global state).
static bool s_active = false;

namespace ewhm {

struct EffectSystem::Impl
{
    EngineConfig config;
    bool initialized = false;
    bool ownsComInit = false;   // this instance initialized STA COM on the caller thread
    int loadedIndex = -1;
    std::string loadedName;
    std::string selectedSchedule;
    ewhm_effect_internal::StepScheduler scheduler;
};

namespace {

const char kWarnSoundInit[] = "XAudio2 initialization failed; continuing without sound";

void ClearListState()
{
    ZeroMemory(g_categories, sizeof(g_categories));
    g_categoryCount = 0;
    ZeroMemory(g_effectNames, sizeof(g_effectNames));
    g_effectNameCount = 0;
}

} // namespace

EffectSystem::EffectSystem()
    : m_impl(new Impl())
{
}

EffectSystem::~EffectSystem()
{
    Shutdown();
}

Result EffectSystem::Initialize(const EngineConfig& cfg, ID3D11Device* device, ID3D11DeviceContext* context)
{
    if (s_active)
        return Result{false, "EffectSystem is already initialized"};
    if (!device || !context)
        return Result{false, "device/context must not be null"};
    if (cfg.ffxiDir.empty())
        return Result{false, "EngineConfig::ffxiDir is empty"};

    const std::string dir = ewhm_effect_internal::NormalizeDirWithBackslash(cfg.ffxiDir);
    if (dir.size() + 1 > sizeof(g_ffxiDir))
        return Result{false, "EngineConfig::ffxiDir is too long"};

    m_impl->config = cfg;
    memcpy(g_ffxiDir, dir.c_str(), dir.size() + 1);
    InitSharedFile();

    g_pEffectRenderer = new EffectRenderer();
    if (!g_pEffectRenderer->Initialize(device, context)) {
        delete g_pEffectRenderer;
        g_pEffectRenderer = NULL;
        g_sharedReady = false;
        g_sharedFile.Release();
        g_ffxiDir[0] = '\0';
        return Result{false, "EffectRenderer initialization failed"};
    }

    // Keep the calling (UI) thread in a single-threaded apartment: Shell
    // dialogs such as SHBrowseForFolder create an invisible dialog and block
    // on MTA threads. InitSoundDS's own CoInitializeEx(MTA) then fails with
    // RPC_E_CHANGED_MODE and it does not own COM; XAudio2 initializes under
    // this STA. Only an apartment we initialized ourselves is released in
    // Shutdown (RPC_E_CHANGED_MODE means the caller owns a different mode).
    const HRESULT hrCom = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(hrCom))
        m_impl->ownsComInit = true;

    if (!InitSoundDS(NULL)) {
        if (m_impl->config.onLog)
            m_impl->config.onLog(LogLevel::Warning, kWarnSoundInit);
    }

    m_impl->initialized = true;
    s_active = true;
    return Result{true, {}};
}

void EffectSystem::Shutdown()
{
    if (!m_impl || !m_impl->initialized) return;

    UnloadEffect();
    g_textureCache.Clear();
    CleanUpDS();
    if (m_impl->ownsComInit) {
        CoUninitialize();
        m_impl->ownsComInit = false;
    }
    if (g_pEffectRenderer) {
        g_pEffectRenderer->Shutdown();
        delete g_pEffectRenderer;
        g_pEffectRenderer = NULL;
    }
    g_sharedReady = false;
    g_sharedFile.Release();
    ClearListState();
    g_effectIndex = 0;
    g_effectTitleName[0] = '\0';
    g_ffxiDir[0] = '\0';

    m_impl->initialized = false;
    s_active = false;
}

Result EffectSystem::LoadEffectList(const char* listPath)
{
    ClearListState();
    g_effectIndex = 0;
    g_effectTitleName[0] = '\0';

    if (!listPath || listPath[0] == '\0')
        return Result{false, "Effect list path is empty"};

    std::ifstream in(listPath, std::ios::binary);
    if (!in)
        return Result{false, std::string("Failed to open effect list: ") + listPath};
    std::string text((std::istreambuf_iterator<char>(in)),
                     std::istreambuf_iterator<char>());
    if (in.bad())
        return Result{false, std::string("Failed to read effect list: ") + listPath};

    std::vector<ewhm_effect_internal::EffectCategoryRec> categories;
    std::vector<ewhm_effect_internal::EffectEntryRec> entries;
    if (!ewhm_effect_internal::ParseEffectListText(text, categories, entries))
        return Result{false, std::string("Effect list is empty: ") + listPath};

    // Copy with Palladium's fixed-buffer limits (category/name 63 chars,
    // path 255 chars).
    const size_t catCount = (categories.size() < (size_t)MAX_EFFECT_CATEGORIES)
        ? categories.size() : (size_t)MAX_EFFECT_CATEGORIES;
    for (size_t i = 0; i < catCount; i++) {
        lstrcpynA(g_categories[i].name, categories[i].name.c_str(),
                  (int)sizeof(g_categories[i].name));
        g_categories[i].first = categories[i].first;
        g_categories[i].count = categories[i].count;
    }
    g_categoryCount = (int)catCount;

    const size_t entryCap = (size_t)(sizeof(g_effectNames) / sizeof(g_effectNames[0]));
    const size_t entryCount = (entries.size() < entryCap) ? entries.size() : entryCap;
    for (size_t i = 0; i < entryCount; i++) {
        lstrcpynA(g_effectNames[i].path, entries[i].path.c_str(),
                  (int)sizeof(g_effectNames[i].path));
        lstrcpynA(g_effectNames[i].name, entries[i].name.c_str(),
                  (int)sizeof(g_effectNames[i].name));
        g_effectNames[i].category = entries[i].category;
    }
    g_effectNameCount = (int)entryCount;
    return Result{true, {}};
}

int EffectSystem::GetCategoryCount() const
{
    return g_categoryCount;
}

EffectCategoryInfo EffectSystem::GetCategory(int index) const
{
    EffectCategoryInfo info;
    if (index < 0 || index >= g_categoryCount) return info;
    info.name = g_categories[index].name;
    info.first = g_categories[index].first;
    info.count = g_categories[index].count;
    return info;
}

int EffectSystem::GetEffectCount() const
{
    return g_effectNameCount;
}

EffectEntryInfo EffectSystem::GetEffect(int index) const
{
    EffectEntryInfo info;
    if (index < 0 || index >= g_effectNameCount) return info;
    info.category = g_effectNames[index].category;
    info.path = g_effectNames[index].path;
    info.name = g_effectNames[index].name;
    return info;
}

Result EffectSystem::LoadEffect(int effectIndex, std::string_view schedule)
{
    g_pEffect.reset();
    g_textureCache.Clear();
    g_debugLog[0] = '\0';

    const std::string requested(schedule);

    auto markUnloaded = [this]() {
        g_scheduleCount = 0;
        g_selectedSchedule[0] = '\0';
        m_impl->loadedIndex = -1;
        m_impl->loadedName.clear();
        m_impl->selectedSchedule.clear();
        m_impl->scheduler = ewhm_effect_internal::StepScheduler();
    };

    if (effectIndex < 0 || effectIndex >= g_effectNameCount) {
        markUnloaded();
        return Result{false, "Effect index is out of range"};
    }

    const EffectNameEntry entry = g_effectNames[effectIndex];
    if (!g_effectFile.LoadDirect(entry.path)) {
        markUnloaded();
        return Result{false, std::string("Failed to load effect DAT: ") + entry.path};
    }

    EnumerateSchedules(&g_effectFile);
    if (!requested.empty()) {
        bool found = false;
        if (requested.size() == 4) {
            for (int i = 0; i < g_scheduleCount; i++) {
                if (memcmp(g_schedules[i], requested.data(), 4) == 0) {
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            markUnloaded();
            return Result{false, std::string("Schedule not found: ") + requested};
        }
        memcpy(g_selectedSchedule, requested.data(), 4);
        g_selectedSchedule[4] = '\0';
    } else {
        g_selectedSchedule[0] = '\0';
        ChooseDefaultSchedule();
    }

    // Construction portion of Palladium's palladium_main.cpp LoadEffect.
    bool ok = false;
    if (g_effectFile.pdat && g_effectFile.dwSize >= 16) {
        BYTE* pdat = g_effectFile.pdat;
        DWORD rootFlags = 0;
        memcpy(&rootFlags, pdat + 4, sizeof(rootFlags));
        DWORD rootNext = (rootFlags >> 7) & 0x7ffff;
        if (rootNext != 0 && (size_t)rootNext * 16u <= (size_t)g_effectFile.dwSize &&
            (rootFlags & 0x7f) == 1) {
            // register all type 0x20 image chunks (bounds-checked chain walk)
            size_t chunkOff = 0;
            while (chunkOff + 16 <= (size_t)g_effectFile.dwSize) {
                ChunkView view = GetChunkView(pdat + chunkOff, &g_effectFile);
                if (!view.IsValid()) break;
                if (ChunkIsType(view, 0x20) && view.size > 0x10) {
                    RegisterTextureChunk((BYTE*)(view.data + 0x10), view.size - 0x10);
                }
                chunkOff += view.size;
            }

            g_pEffect.reset(new Effect());
            DWORD scheduleId = MAKEFOURCC('m', 'a', 'i', 'n');
            if (g_selectedSchedule[0] != '\0')
                memcpy(&scheduleId, g_selectedSchedule, 4);
            if (FindMainChunk(g_pEffect.get(), &g_effectFile, scheduleId))
                ok = true;
            else
                g_pEffect.reset();
        }
    }
    if (!ok) {
        markUnloaded();
        return Result{false, std::string("Failed to load effect: ") + entry.path};
    }

    m_impl->loadedIndex = effectIndex;
    m_impl->loadedName = entry.name;
    m_impl->selectedSchedule = g_selectedSchedule;
    m_impl->scheduler = ewhm_effect_internal::StepScheduler();
    return Result{true, {}};
}

Result EffectSystem::Restart()
{
    if (m_impl->loadedIndex < 0)
        return Result{false, "No effect is loaded"};
    const int index = m_impl->loadedIndex;
    const std::string schedule = m_impl->selectedSchedule;
    return LoadEffect(index, schedule);
}

void EffectSystem::UnloadEffect()
{
    g_pEffect.reset();
#if defined(_WIN64)
    // The effect (and its particles) is gone; release the x64 pointer handles.
    ChanPtrTable::Get().Clear();
#endif
    g_textureCache.Clear();
    g_effectFile.Release();
    // g_sharedReady / g_sharedFile are kept across effect unloads.
    g_scheduleCount = 0;
    g_selectedSchedule[0] = '\0';
    if (m_impl) {
        m_impl->loadedIndex = -1;
        m_impl->loadedName.clear();
        m_impl->selectedSchedule.clear();
        m_impl->scheduler = ewhm_effect_internal::StepScheduler();
    }
}

int EffectSystem::GetLoadedEffectIndex() const
{
    return m_impl ? m_impl->loadedIndex : -1;
}

std::string EffectSystem::GetLoadedEffectName() const
{
    return m_impl ? m_impl->loadedName : std::string();
}

std::vector<std::string> EffectSystem::GetSchedules() const
{
    std::vector<std::string> out;
    for (int i = 0; i < g_scheduleCount; i++)
        out.push_back(std::string(g_schedules[i]));
    return out;
}

std::string EffectSystem::GetSelectedSchedule() const
{
    return std::string(g_selectedSchedule);
}

Result EffectSystem::SetSchedule(std::string_view schedule)
{
    if (m_impl->loadedIndex < 0)
        return Result{false, "No effect is loaded"};
    const int index = m_impl->loadedIndex;
    const std::string requested(schedule);
    return LoadEffect(index, requested);
}

void EffectSystem::SetViewProj(const D3DXMATRIX& view, const D3DXMATRIX& proj)
{
    GfxSetViewProj(&view, &proj);
}

void EffectSystem::Update(float dtSeconds)
{
    if (!m_impl || !m_impl->initialized || m_impl->loadedIndex < 0 || !g_pEffect)
        return;
    const int steps = m_impl->scheduler.Advance(dtSeconds);
    for (int i = 0; i < steps; i++)
        UpdateEffectFrame(g_pEffect.get());
}

void EffectSystem::Render()
{
    if (!m_impl || !m_impl->initialized || m_impl->loadedIndex < 0 || !g_pEffect)
        return;
    DrawEffectFrame(g_pEffect.get());
}

bool EffectSystem::IsLoaded() const
{
    return m_impl && m_impl->loadedIndex >= 0;
}

const char* EffectSystem::GetDebugLog() const
{
    return g_debugLog;
}

} // namespace ewhm
