// EwhM_Effect public API implementation (ewhm::EffectSystem).
// Host-side effect list state, handle-based multi-instance lifecycle and
// per-frame stepping for the imported Palladium effect engine.
#include "ewhm/Effect.h"
#include "palladium.h"
#include "effect_renderer.h"
#include "EffectSupport.h"

#include <cstring>
#include <cwchar>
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

namespace {

const char kWarnSoundInit[] = "XAudio2 initialization failed; continuing without sound";

// Schedule effect catalog. Independent of the effect list: not touched by
// ClearListState/Shutdown, only updated by the two load functions.
std::vector<ewhm_effect_internal::ScheduleEffectEntryRec> g_scheduleEffects;

// Normalizes '/' to '\' so catalog paths compare against model paths.
std::string NormalizeDatKey(const char* path)
{
    std::string out(path ? path : "");
    for (size_t i = 0; i < out.size(); i++) {
        if (out[i] == '/') out[i] = '\\';
    }
    return out;
}

void ClearListState()
{
    ZeroMemory(g_categories, sizeof(g_categories));
    g_categoryCount = 0;
    ZeroMemory(g_effectNames, sizeof(g_effectNames));
    g_effectNameCount = 0;
}

// One active effect instance. Owned via std::unique_ptr so that effectFile
// stays at a stable address: Effect / EffectGroup store raw pointers into
// effectFile's DAT buffer and to effectFile itself.
struct EffectInstance
{
    EffectHandle handle = 0;
    int effectIndex = -1;
    std::string name;
    FFXIFile effectFile;
    EffectPtr effect;
    std::vector<std::string> schedules;
    std::string selectedSchedule;
    ewhm_effect_internal::StepScheduler scheduler;
    bool targetIsPc = false;
};

// Model schedule effect slot (PC or NPC). Owned independently of instances;
// effectFile is kept at a stable address because Effect stores pointers into
// its DAT buffer.
struct ScheduleSlot
{
    FFXIFile effectFile;
    EffectPtr effect;
    ewhm_effect_internal::StepScheduler scheduler;
    std::string schedule;
};

// Category names "アビリティー" (Abilities) and "アイテム" (Items) target the
// PC model; all other categories target the NPC model. Names come from
// effect_renew.txt converted to ANSI (CP932 / CP_ACP), so compare after
// decoding with CP_ACP against wide literals.
bool IsPcTargetCategory(const char* ansiName)
{
    if (!ansiName || ansiName[0] == '\0') return false;
    wchar_t wide[64];
    const int n = MultiByteToWideChar(CP_ACP, 0, ansiName, -1, wide,
                                      (int)(sizeof(wide) / sizeof(wide[0])));
    if (n <= 0) return false;
    return std::wcscmp(wide, L"アビリティー") == 0 ||
           std::wcscmp(wide, L"アイテム") == 0;
}

bool IsPcTargetEffect(int effectIndex)
{
    if (effectIndex < 0 || effectIndex >= g_effectNameCount) return false;
    const int cat = g_effectNames[effectIndex].category;
    if (cat < 0 || cat >= g_categoryCount) return false;
    return IsPcTargetCategory(g_categories[cat].name);
}

// Loads effectIndex into inst (DAT, schedules, texture chunks, main chunk).
// On failure inst may hold a partially loaded file/effect; the caller owns
// and destroys inst in that case. selectedSchedule is kept on success.
Result LoadInstance(EffectInstance& inst, int effectIndex, std::string_view requestedSchedule)
{
    if (effectIndex < 0 || effectIndex >= g_effectNameCount)
        return Result{false, "Effect index is out of range"};

    const bool targetIsPc = IsPcTargetEffect(effectIndex);
    const EffectNameEntry entry = g_effectNames[effectIndex];
    if (!inst.effectFile.LoadDirect(entry.path))
        return Result{false, std::string("Failed to load effect DAT: ") + entry.path};

    // EnumerateSchedules / ChooseDefaultSchedule write into the shared
    // global arrays; copy the result immediately into this instance.
    EnumerateSchedules(&inst.effectFile);
    inst.schedules.clear();
    for (int i = 0; i < g_scheduleCount; i++)
        inst.schedules.push_back(std::string(g_schedules[i]));

    const std::string requested(requestedSchedule);
    if (requested.empty()) {
        g_selectedSchedule[0] = '\0';
        ChooseDefaultSchedule();
        inst.selectedSchedule = g_selectedSchedule;
    } else {
        bool found = false;
        if (requested.size() == 4) {
            for (size_t i = 0; i < inst.schedules.size(); i++) {
                if (inst.schedules[i].size() == 4 &&
                    memcmp(inst.schedules[i].data(), requested.data(), 4) == 0) {
                    found = true;
                    break;
                }
            }
        }
        if (!found)
            return Result{false, std::string("Schedule not found: ") + requested};
        inst.selectedSchedule = requested;
    }

    bool ok = false;
    FFXIFile& file = inst.effectFile;
    if (file.pdat && file.dwSize >= 16) {
        BYTE* pdat = file.pdat;
        DWORD rootFlags = 0;
        memcpy(&rootFlags, pdat + 4, sizeof(rootFlags));
        DWORD rootNext = (rootFlags >> 7) & 0x7ffff;
        if (rootNext != 0 && (size_t)rootNext * 16u <= (size_t)file.dwSize &&
            (rootFlags & 0x7f) == 1) {
            // register all type 0x20 image chunks (bounds-checked chain walk)
            size_t chunkOff = 0;
            while (chunkOff + 16 <= (size_t)file.dwSize) {
                ChunkView view = GetChunkView(pdat + chunkOff, &file);
                if (!view.IsValid()) break;
                if (ChunkIsType(view, 0x20) && view.size > 0x10) {
                    RegisterTextureChunk((BYTE*)(view.data + 0x10), view.size - 0x10);
                }
                chunkOff += view.size;
            }

            Effect* e = new Effect();
            DWORD scheduleId = MAKEFOURCC('m', 'a', 'i', 'n');
            if (inst.selectedSchedule.size() == 4)
                memcpy(&scheduleId, inst.selectedSchedule.data(), 4);
            if (FindMainChunk(e, &file, scheduleId)) {
                // Effect-tab instances hold the timeline after op 0x3C until
                // the host resolves the PC target schedule duration.
                e->targetScheduleHoldEnabled = true;
                // Per-target model transform context (PC abilities/items,
                // NPC everything else); falls back to the built-in default
                // until the host supplies the model DAT and bone matrices.
                e->transformRoot = GetTargetAltanaTransformRoot(targetIsPc);
                inst.effect.reset(e);
                ok = true;
            } else {
                delete e;
            }
        }
    }
    if (!ok)
        return Result{false, std::string("Failed to load effect: ") + entry.path};

    inst.effectIndex = effectIndex;
    inst.name = entry.name;
    inst.scheduler = ewhm_effect_internal::StepScheduler();
    inst.targetIsPc = targetIsPc;
    return Result{true, {}};
}

} // namespace

struct EffectSystem::Impl
{
    EngineConfig config;
    bool initialized = false;
    bool ownsComInit = false;   // this instance initialized STA COM on the caller thread
    int nextHandle = 1;
    std::vector<std::unique_ptr<EffectInstance>> instances;
    ScheduleSlot pcSchedule;
    ScheduleSlot npcSchedule;
    std::string targetSchedulePath;
    D3DXMATRIX pcTarget;
    D3DXMATRIX npcTarget;
    std::vector<std::string> pendingTargetSchedules;
    std::vector<std::string> pendingMotions;

    Impl()
    {
        D3DXMatrixIdentity(&pcTarget);
        D3DXMatrixIdentity(&npcTarget);
    }

    static void OnTargetSchedule(const char* scheduleName4, void* userData)
    {
        if (!scheduleName4 || !userData) return;
        Impl* self = static_cast<Impl*>(userData);
        self->pendingTargetSchedules.push_back(std::string(scheduleName4, 4));
    }

    static void OnTargetMotion(const char* motionName4, void* userData)
    {
        if (!motionName4 || !userData) return;
        Impl* self = static_cast<Impl*>(userData);
        self->pendingMotions.push_back(std::string(motionName4, 4));
    }

    void CleanupIfEmpty()
    {
        if (!instances.empty()) return;
        if (pcSchedule.effect || npcSchedule.effect) return;
        // No effect instance or schedule slot can reference cached textures or
        // x64 pointer handles anymore. Live owners keep them alive.
        g_textureCache.Clear();
#if defined(_WIN64)
        ChanPtrTable::Get().Clear();
#endif
    }

    // Destroys the slot's effect (freeing groups/sounds, which stops voices)
    // before releasing the DAT it points into.
    void StopSlot(ScheduleSlot& slot)
    {
        slot.effect.reset();
        slot.effectFile.Release();
        slot.scheduler = ewhm_effect_internal::StepScheduler();
        slot.schedule.clear();
        CleanupIfEmpty();
    }

    void ClearAll()
    {
        // Effect-tab instances only: the schedule slots stay alive and keep
        // the texture cache / pointer table when they are non-empty.
        instances.clear();
        CleanupIfEmpty();
        g_debugLog[0] = '\0';
        pendingTargetSchedules.clear();
        pendingMotions.clear();
    }

    // Reloads inst in place (same handle). The new instance is built first;
    // on success it replaces the old one, on failure the old one is removed.
    Result Reload(EffectHandle handle, std::string_view schedule)
    {
        for (size_t i = 0; i < instances.size(); i++) {
            if (instances[i]->handle != handle) continue;
            const int effectIndex = instances[i]->effectIndex;
            std::unique_ptr<EffectInstance> fresh(new EffectInstance());
            Result r = LoadInstance(*fresh, effectIndex, schedule);
            if (!r.ok) {
                instances.erase(instances.begin() + (std::ptrdiff_t)i);
                CleanupIfEmpty();
                return r;
            }
            fresh->handle = handle;
            instances[i] = std::move(fresh);
            return Result{true, {}};
        }
        return Result{false, "Effect handle not found"};
    }
};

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

    D3DXMatrixIdentity(&m_impl->pcTarget);
    D3DXMatrixIdentity(&m_impl->npcTarget);
    SetEffectTargetMatrix(NULL);
    SetEffectPcTargetMatrix(NULL);

    m_impl->pendingTargetSchedules.clear();
    m_impl->pendingMotions.clear();
    SetTargetScheduleCallback(&Impl::OnTargetSchedule, m_impl.get());
    SetTargetMotionCallback(&Impl::OnTargetMotion, m_impl.get());
    m_impl->initialized = true;
    s_active = true;
    return Result{true, {}};
}

void EffectSystem::Shutdown()
{
    if (!m_impl || !m_impl->initialized) return;

    SetTargetScheduleCallback(NULL, NULL);
    SetTargetMotionCallback(NULL, NULL);
    m_impl->pendingTargetSchedules.clear();
    m_impl->pendingMotions.clear();
    RemoveAllEffects();
    m_impl->StopSlot(m_impl->pcSchedule);
    m_impl->StopSlot(m_impl->npcSchedule);
    ClearTargetScheduleFile();
    ClearModelScheduleContextDats();
    ClearAllTargetModelTransformDats();
    m_impl->targetSchedulePath.clear();
    D3DXMatrixIdentity(&m_impl->pcTarget);
    D3DXMatrixIdentity(&m_impl->npcTarget);
    SetEffectTargetMatrix(NULL);
    SetEffectPcTargetMatrix(NULL);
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

Result EffectSystem::LoadScheduleEffectList(const char* listPath)
{
    g_scheduleEffects.clear();
    if (!listPath || listPath[0] == '\0')
        return Result{false, "Schedule effect list path is empty"};

    std::ifstream in(listPath, std::ios::binary);
    if (!in)
        return Result{false, std::string("Failed to open schedule effect list: ") + listPath};
    std::string text((std::istreambuf_iterator<char>(in)),
                     std::istreambuf_iterator<char>());
    if (in.bad())
        return Result{false, std::string("Failed to read schedule effect list: ") + listPath};

    std::vector<ewhm_effect_internal::ScheduleEffectEntryRec> entries;
    if (!ewhm_effect_internal::ParseScheduleEffectListText(text, entries))
        return Result{false, std::string("Schedule effect list is empty: ") + listPath};
    g_scheduleEffects.swap(entries);
    return Result{true, {}};
}

Result EffectSystem::AppendScheduleEffectList(const char* listPath)
{
    if (!listPath || listPath[0] == '\0')
        return Result{false, "Schedule effect list path is empty"};

    std::ifstream in(listPath, std::ios::binary);
    if (!in)
        return Result{false, std::string("Failed to open schedule effect list: ") + listPath};
    std::string text((std::istreambuf_iterator<char>(in)),
                     std::istreambuf_iterator<char>());
    if (in.bad())
        return Result{false, std::string("Failed to read schedule effect list: ") + listPath};

    std::vector<ewhm_effect_internal::ScheduleEffectEntryRec> entries;
    if (!ewhm_effect_internal::ParseScheduleEffectListText(text, entries) || entries.empty())
        return Result{false, std::string("Schedule effect list has no entries: ") + listPath};
    g_scheduleEffects.insert(g_scheduleEffects.end(), entries.begin(), entries.end());
    return Result{true, {}};
}

int EffectSystem::GetScheduleEffectCount() const
{
    return (int)g_scheduleEffects.size();
}

ScheduleEffectEntryInfo EffectSystem::GetScheduleEffect(int index) const
{
    ScheduleEffectEntryInfo info;
    if (index < 0 || index >= (int)g_scheduleEffects.size()) return info;
    const ewhm_effect_internal::ScheduleEffectEntryRec& rec = g_scheduleEffects[index];
    info.baseDat = rec.baseDat;
    info.schedule = rec.schedule;
    info.effectPlayable = rec.effectPlayable;
    info.durationMs = rec.durationMs;
    info.frames = rec.frames;
    info.textureCount = rec.textureCount;
    info.subChunks = rec.subChunks;
    info.sourceDat = rec.sourceDat;
    info.displayName = rec.displayName;
    return info;
}

int EffectSystem::FindScheduleEffect(const char* baseDatRelPath, const char* schedule4) const
{
    if (!baseDatRelPath || !schedule4) return -1;
    if (strlen(schedule4) != 4) return -1;
    const std::string key = NormalizeDatKey(baseDatRelPath);
    for (size_t i = 0; i < g_scheduleEffects.size(); i++) {
        const ewhm_effect_internal::ScheduleEffectEntryRec& rec = g_scheduleEffects[i];
        if (rec.schedule.size() != 4 ||
            memcmp(rec.schedule.data(), schedule4, 4) != 0)
            continue;
        if (_stricmp(NormalizeDatKey(rec.baseDat.c_str()).c_str(), key.c_str()) == 0)
            return (int)i;
    }
    return -1;
}

Result EffectSystem::SetScheduleContextDats(const char* const* relDatPaths, int count)
{
    if (!m_impl || !m_impl->initialized)
        return Result{false, "EffectSystem is not initialized"};
    // Active PC schedule effects may reference the old context DAT buffers.
    m_impl->StopSlot(m_impl->pcSchedule);
    if (!SetModelScheduleContextDats(relDatPaths, count))
        return Result{false, "Failed to load schedule context DATs"};
    return Result{true, {}};
}

Result EffectSystem::StartScheduleEffect(const char* baseDatRelPath, const char* schedule4, bool targetIsPc)
{
    if (!m_impl || !m_impl->initialized)
        return Result{false, "EffectSystem is not initialized"};

    const std::string baseDat(baseDatRelPath ? baseDatRelPath : "");
    const std::string schedule(schedule4 ? schedule4 : "");
    const int idx = FindScheduleEffect(baseDatRelPath, schedule4);
    if (idx < 0)
        return Result{false, std::string("Schedule effect not found: ") + baseDat + " " + schedule};
    const ewhm_effect_internal::ScheduleEffectEntryRec& rec = g_scheduleEffects[idx];
    if (!rec.effectPlayable)
        return Result{false, std::string("Schedule effect has no visible effect: ") + schedule};

    // Battle-only PC schedules live in the common schedule DAT (sourceDat);
    // other entries read the model base DAT directly.
    const std::string& loadDat = rec.sourceDat.empty() ? baseDat : rec.sourceDat;

    ScheduleSlot& slot = targetIsPc ? m_impl->pcSchedule : m_impl->npcSchedule;
    m_impl->StopSlot(slot);

    FFXIFile& file = slot.effectFile;
    if (!file.LoadDirect(loadDat.c_str()))
        return Result{false, std::string("Failed to load schedule effect: ") + loadDat + " " + schedule};

    bool ok = false;
    EffectPtr effect(new Effect());
    if (file.pdat && file.dwSize >= 16) {
        BYTE* pdat = file.pdat;
        DWORD rootFlags = 0;
        memcpy(&rootFlags, pdat + 4, sizeof(rootFlags));
        DWORD rootNext = (rootFlags >> 7) & 0x7ffff;
        if (rootNext != 0 && (size_t)rootNext * 16u <= (size_t)file.dwSize &&
            (rootFlags & 0x7f) == 1) {
            // schedule4 is exactly 4 characters: FindScheduleEffect matched it.
            DWORD scheduleId = 0;
            memcpy(&scheduleId, schedule.data(), 4);
            if (FindMainChunk(effect.get(), &file, scheduleId)) {
                effect->transformRoot = GetTargetAltanaTransformRoot(targetIsPc);
                ok = true;
                // Register all type 0x20 image chunks (same scan as LoadInstance).
                size_t chunkOff = 0;
                while (chunkOff + 16 <= (size_t)file.dwSize) {
                    ChunkView view = GetChunkView(pdat + chunkOff, &file);
                    if (!view.IsValid()) break;
                    if (ChunkIsType(view, 0x20) && view.size > 0x10) {
                        RegisterTextureChunk((BYTE*)(view.data + 0x10), view.size - 0x10);
                    }
                    chunkOff += view.size;
                }
            }
        }
    }
    if (!ok) {
        effect.reset();
        slot.effectFile.Release();
        return Result{false, std::string("Failed to load schedule effect: ") + baseDat + " " + schedule};
    }
    // Model schedules resolve op 0x3C inside the model's own base DAT.
    effect->targetScheduleOwnFile = true;
    // PC model schedules also search the PC part/weapon context DATs for 0x57.
    effect->targetScheduleUseContext = targetIsPc;
    slot.effect = std::move(effect);
    slot.scheduler = ewhm_effect_internal::StepScheduler();
    slot.schedule = schedule;
    return Result{true, {}};
}

void EffectSystem::StopScheduleEffect(bool targetIsPc)
{
    if (!m_impl || !m_impl->initialized) return;
    m_impl->StopSlot(targetIsPc ? m_impl->pcSchedule : m_impl->npcSchedule);
}

Result EffectSystem::AddEffect(int effectIndex, EffectHandle* outHandle, std::string_view schedule)
{
    if (!m_impl || !m_impl->initialized)
        return Result{false, "EffectSystem is not initialized"};
    if (effectIndex < 0 || effectIndex >= g_effectNameCount)
        return Result{false, "Effect index is out of range"};
    if ((int)m_impl->instances.size() >= kMaxActiveEffects)
        return Result{false, "Maximum active effects reached"};

    std::unique_ptr<EffectInstance> inst(new EffectInstance());
    Result r = LoadInstance(*inst, effectIndex, schedule);
    if (!r.ok)
        return r;

    inst->handle = m_impl->nextHandle++;
    if (outHandle) *outHandle = inst->handle;
    m_impl->instances.push_back(std::move(inst));
    return Result{true, {}};
}

Result EffectSystem::RestartEffect(EffectHandle handle)
{
    if (!m_impl || !m_impl->initialized)
        return Result{false, "EffectSystem is not initialized"};
    EffectInstance* inst = NULL;
    for (size_t i = 0; i < m_impl->instances.size(); i++) {
        if (m_impl->instances[i]->handle == handle) {
            inst = m_impl->instances[i].get();
            break;
        }
    }
    if (!inst)
        return Result{false, "Effect handle not found"};
    const std::string schedule = inst->selectedSchedule;
    return m_impl->Reload(handle, schedule);
}

Result EffectSystem::RestartAllEffects()
{
    if (!m_impl || !m_impl->initialized)
        return Result{false, "EffectSystem is not initialized"};
    std::vector<EffectHandle> handles;
    handles.reserve(m_impl->instances.size());
    for (size_t i = 0; i < m_impl->instances.size(); i++)
        handles.push_back(m_impl->instances[i]->handle);

    bool anyFailed = false;
    std::string firstError;
    for (size_t i = 0; i < handles.size(); i++) {
        Result r = RestartEffect(handles[i]);
        if (!r.ok && !anyFailed) {
            anyFailed = true;
            firstError = r.message;
        }
    }
    if (anyFailed)
        return Result{false, firstError};
    return Result{true, {}};
}

Result EffectSystem::SetEffectSchedule(EffectHandle handle, std::string_view schedule)
{
    if (!m_impl || !m_impl->initialized)
        return Result{false, "EffectSystem is not initialized"};
    return m_impl->Reload(handle, schedule);
}

void EffectSystem::RemoveEffect(EffectHandle handle)
{
    if (!m_impl) return;
    std::vector<std::unique_ptr<EffectInstance>>& vec = m_impl->instances;
    for (size_t i = 0; i < vec.size(); i++) {
        if (vec[i]->handle == handle) {
            vec.erase(vec.begin() + (std::ptrdiff_t)i);
            m_impl->CleanupIfEmpty();
            return;
        }
    }
}

void EffectSystem::RemoveAllEffects()
{
    if (!m_impl) return;
    m_impl->ClearAll();
}

std::vector<ActiveEffectInfo> EffectSystem::GetActiveEffects() const
{
    std::vector<ActiveEffectInfo> out;
    if (!m_impl) return out;
    out.reserve(m_impl->instances.size());
    for (size_t i = 0; i < m_impl->instances.size(); i++) {
        const EffectInstance& inst = *m_impl->instances[i];
        ActiveEffectInfo info;
        info.handle = inst.handle;
        info.effectIndex = inst.effectIndex;
        info.name = inst.name;
        info.schedule = inst.selectedSchedule;
        info.targetIsPc = inst.targetIsPc;
        out.push_back(std::move(info));
    }
    return out;
}

std::vector<std::string> EffectSystem::GetSchedules(EffectHandle handle) const
{
    if (m_impl) {
        for (size_t i = 0; i < m_impl->instances.size(); i++) {
            if (m_impl->instances[i]->handle == handle)
                return m_impl->instances[i]->schedules;
        }
    }
    return std::vector<std::string>();
}

std::string EffectSystem::GetSelectedSchedule(EffectHandle handle) const
{
    if (m_impl) {
        for (size_t i = 0; i < m_impl->instances.size(); i++) {
            if (m_impl->instances[i]->handle == handle)
                return m_impl->instances[i]->selectedSchedule;
        }
    }
    return std::string();
}

void EffectSystem::SetTargetTransforms(const D3DXMATRIX& pcWorld, const D3DXMATRIX& npcWorld)
{
    if (!m_impl) return;
    m_impl->pcTarget = pcWorld;
    m_impl->npcTarget = npcWorld;
}

Result EffectSystem::SetTargetModelDat(bool targetIsPc, const char* relDatPath)
{
    if (!m_impl || !m_impl->initialized)
        return Result{false, "EffectSystem is not initialized"};
    if (!relDatPath || relDatPath[0] == '\0') {
        ClearTargetModelTransformDat(targetIsPc);
        return Result{true, {}};
    }
    if (LoadTargetModelTransformDat(targetIsPc, relDatPath))
        return Result{true, {}};
    const std::string msg =
        std::string("Failed to load target model DAT for transform context: ") + relDatPath;
    if (m_impl->config.onLog)
        m_impl->config.onLog(LogLevel::Warning, msg.c_str());
    return Result{false, msg};
}

void EffectSystem::SetTargetBoneMatrices(bool targetIsPc, const D3DXMATRIX* boneModelMatrices, int boneCount)
{
    if (!m_impl || !m_impl->initialized) return;
    SetTargetModelBoneMatrices(targetIsPc, boneModelMatrices, boneCount);
}

Result EffectSystem::SetTargetScheduleDat(const char* relDatPath)
{
    if (!m_impl || !m_impl->initialized)
        return Result{false, "EffectSystem is not initialized"};

    if (!relDatPath || relDatPath[0] == '\0') {
        RemoveAllEffects();
        ClearTargetScheduleFile();
        m_impl->targetSchedulePath.clear();
        return Result{true, {}};
    }

    if (m_impl->targetSchedulePath == relDatPath && g_targetScheduleReady)
        return Result{true, {}};

    // Sub-schedules created by timeline op 0x3C keep raw pointers into the
    // target DAT buffer. Release every active effect before the old buffer is
    // freed / replaced, otherwise their next update or draw would read freed
    // memory.
    RemoveAllEffects();
    if (!LoadTargetScheduleFile(relDatPath)) {
        m_impl->targetSchedulePath.clear();
        const std::string msg =
            std::string("Failed to load target schedule DAT: ") + relDatPath;
        if (m_impl->config.onLog)
            m_impl->config.onLog(LogLevel::Warning, msg.c_str());
        return Result{false, msg};
    }
    m_impl->targetSchedulePath = relDatPath;
    return Result{true, {}};
}

std::vector<std::string> EffectSystem::TakeTargetScheduleEvents()
{
    std::vector<std::string> events;
    if (!m_impl) return events;
    events.swap(m_impl->pendingTargetSchedules);
    return events;
}

std::vector<std::string> EffectSystem::TakeTargetMotionEvents()
{
    std::vector<std::string> events;
    if (!m_impl) return events;
    events.swap(m_impl->pendingMotions);
    return events;
}

namespace {

// Resolves a pending 0x3C hold on e and its sub-schedule tree.
void ResolveHoldRecursive(Effect* e, float delaySeconds)
{
    if (!e) return;
    if (e->targetScheduleHoldPending) {
        e->targetScheduleHoldPending = false;
        e->targetScheduleHoldRemaining = delaySeconds > 0.0f ? delaySeconds : 0.0f;
    }
    for (size_t i = 0; i < e->subEffects.size(); i++)
        ResolveHoldRecursive(e->subEffects[i], delaySeconds);
}

} // namespace

void EffectSystem::ResolveTargetScheduleHolds(float delaySeconds)
{
    if (!m_impl || !m_impl->initialized)
        return;
    for (size_t i = 0; i < m_impl->instances.size(); i++) {
        EffectInstance* inst = m_impl->instances[i].get();
        if (inst) ResolveHoldRecursive(inst->effect.get(), delaySeconds);
    }
}

void EffectSystem::SetViewProj(const D3DXMATRIX& view, const D3DXMATRIX& proj)
{
    GfxSetViewProj(&view, &proj);
}

namespace {

template <typename T>
void AdvanceSlot(T& slot, float dtSeconds)
{
    if (!slot.effect) return;
    const int steps = slot.scheduler.Advance(dtSeconds);
    for (int s = 0; s < steps; s++)
        UpdateEffectFrame(slot.effect.get());
}

} // namespace

void EffectSystem::Update(float dtSeconds)
{
    if (!m_impl || !m_impl->initialized)
        return;
    for (size_t i = 0; i < m_impl->instances.size(); i++)
        AdvanceSlot(*m_impl->instances[i], dtSeconds);
    AdvanceSlot(m_impl->pcSchedule, dtSeconds);
    AdvanceSlot(m_impl->npcSchedule, dtSeconds);
}

void EffectSystem::Render()
{
    if (!m_impl || !m_impl->initialized)
        return;
    Impl* impl = m_impl.get();
    SetEffectPcTargetMatrix(&impl->pcTarget);
    for (size_t i = 0; i < impl->instances.size(); i++) {
        EffectInstance& inst = *impl->instances[i];
        if (!inst.effect) continue;
        SetEffectTargetMatrix(inst.targetIsPc ? &impl->pcTarget : &impl->npcTarget);
        DrawEffectFrame(inst.effect.get());
    }
    // Model schedule slots always draw with their slot's target matrix, also
    // for any 0x3C target-schedule subtree (targetUsesPc selects the PC matrix).
    if (impl->pcSchedule.effect) {
        SetEffectTargetMatrix(&impl->pcTarget);
        SetEffectPcTargetMatrix(&impl->pcTarget);
        DrawEffectFrame(impl->pcSchedule.effect.get());
        SetEffectPcTargetMatrix(&impl->pcTarget);
    }
    if (impl->npcSchedule.effect) {
        SetEffectTargetMatrix(&impl->npcTarget);
        SetEffectPcTargetMatrix(&impl->npcTarget);
        DrawEffectFrame(impl->npcSchedule.effect.get());
        SetEffectPcTargetMatrix(&impl->pcTarget);
    }
    SetEffectTargetMatrix(NULL);
    SetEffectPcTargetMatrix(NULL);
}

const char* EffectSystem::GetDebugLog() const
{
    return g_debugLog;
}

} // namespace ewhm
