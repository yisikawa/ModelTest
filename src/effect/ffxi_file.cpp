// Imported from D:\projects\Palladium (branch DX11 @ 9184bdd)
#include "palladium.h"

char g_ffxiDir[512];
FFXIFile g_effectFile;
FFXIFile g_sharedFile;           // ROM\0\0.DAT (shared common effect chunks)
bool     g_sharedReady = false;
FFXIFile g_targetScheduleFile;   // PC base model DAT (target schedule source)
bool     g_targetScheduleReady = false;

// Type-7 chunk list of g_targetScheduleFile, exposed as a FileContext for
// sub-schedules spawned by timeline op 0x3C (target schedule execution).
static std::vector<BYTE*> g_targetScheduleChunks;
static ChunkList          g_targetScheduleChunkList = { NULL, 0 };
static FileContext        g_targetScheduleContext = { &g_targetScheduleChunkList };

// -----------------------------------------------------------------------------
// FFXI install folder (old_src/ffxi.cpp). DAT files are opened by relative
// path from effect_renew.txt via FFXIFile::LoadDirect. g_ffxiDir is set by
// the host (EffectSystem::Initialize) from EngineConfig::ffxiDir.
// -----------------------------------------------------------------------------

// Shared common effect chunks (ROM\0\0.DAT): fallback for mdam / hit* / etc.
void InitSharedFile(void)
{
    g_sharedReady = g_sharedFile.LoadDirect("ROM\\0\\0.DAT");
}

// Target schedule DAT (PC base model DAT): source of type-7 schedules for
// timeline op 0x3C. LoadTargetScheduleFile owns the file and the chunk list.
void ClearTargetScheduleFile(void)
{
    g_targetScheduleFile.Release();
    g_targetScheduleReady = false;
    g_targetScheduleChunks.clear();
    g_targetScheduleChunkList.chunks = NULL;
    g_targetScheduleChunkList.count = 0;
    g_targetScheduleContext.chunkList = &g_targetScheduleChunkList;
}

// Collect the type-7 schedule chunks of g_targetScheduleFile into the owned
// static list and expose them through the target FileContext.
BOOL BuildTargetScheduleContext(void)
{
    g_targetScheduleChunks.clear();
    g_targetScheduleChunkList.chunks = NULL;
    g_targetScheduleChunkList.count = 0;
    g_targetScheduleContext.chunkList = &g_targetScheduleChunkList;

    BYTE* pdat = g_targetScheduleFile.pdat;
    DWORD dwSize = g_targetScheduleFile.dwSize;
    if (!pdat || dwSize < 16) return FALSE;

    size_t off = 0;
    while (off + 16 <= (size_t)dwSize) {
        BYTE* p = pdat + off;
        DWORD flags = 0;
        memcpy(&flags, p + 4, sizeof(flags));
        if ((flags & 0x7f) == 7) g_targetScheduleChunks.push_back(p);
        DWORD nxt = (flags >> 7) & 0x7ffff;
        if (nxt == 0) break;
        size_t step = (size_t)nxt * 16u;
        if (step > (size_t)dwSize - off) break;
        off += step;
    }
    if (!g_targetScheduleChunks.empty()) {
        g_targetScheduleChunkList.chunks = &g_targetScheduleChunks[0];
        g_targetScheduleChunkList.count = (int)g_targetScheduleChunks.size();
    }
    return TRUE;
}

FileContext* GetTargetScheduleContext(void)
{
    if (!g_targetScheduleReady) return NULL;
    return &g_targetScheduleContext;
}

// Load the target schedule DAT (path relative to g_ffxiDir), build its
// context, then register its type-0x20 image chunks in the texture cache.
BOOL LoadTargetScheduleFile(const char* relDatPath)
{
    ClearTargetScheduleFile();
    if (!relDatPath || !relDatPath[0]) return FALSE;
    if (!g_targetScheduleFile.LoadDirect(relDatPath)) return FALSE;
    if (!BuildTargetScheduleContext()) {
        ClearTargetScheduleFile();
        return FALSE;
    }
    g_targetScheduleReady = true;

    BYTE* pdat = g_targetScheduleFile.pdat;
    DWORD dwSize = g_targetScheduleFile.dwSize;
    size_t off = 0;
    while (off + 16 <= (size_t)dwSize) {
        ChunkView view = GetChunkView(pdat + off, &g_targetScheduleFile);
        if (!view.IsValid()) break;
        if (ChunkIsType(view, 0x20) && view.size > 0x10)
            RegisterTextureChunk((BYTE*)(view.data + 0x10), view.size - 0x10);
        off += view.size;
    }
    return TRUE;
}

void FFXIFile::Release()
{
    m_ownedData.reset();
    pdat = NULL;
    dwSize = 0;
}

FFXIFile::FFXIFile(FFXIFile&& other) noexcept
    : pdat(NULL), dwSize(0)
{
    memcpy(filename, other.filename, sizeof(filename));
    filetime = other.filetime;
    bool owned = other.pdat != NULL && other.pdat == other.m_ownedData.get();
    BYTE* otherRaw = other.pdat;
    m_ownedData = std::move(other.m_ownedData);
    pdat = owned ? m_ownedData.get() : otherRaw;
    dwSize = other.dwSize;
    other.pdat = NULL;
    other.dwSize = 0;
}

FFXIFile& FFXIFile::operator=(FFXIFile&& other) noexcept
{
    if (this != &other) {
        Release();
        memcpy(filename, other.filename, sizeof(filename));
        filetime = other.filetime;
        bool owned = other.pdat != NULL && other.pdat == other.m_ownedData.get();
        BYTE* otherRaw = other.pdat;
        m_ownedData = std::move(other.m_ownedData);
        pdat = owned ? m_ownedData.get() : otherRaw;
        dwSize = other.dwSize;
        other.pdat = NULL;
        other.dwSize = 0;
    }
    return *this;
}

bool FFXIFile::LoadFile()
{
    Release();

    HANDLE hFile = CreateFileA(filename, GENERIC_READ, FILE_SHARE_READ, NULL,
                               OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER fileSize;
    if (!GetFileSizeEx(hFile, &fileSize) || fileSize.QuadPart <= 0 ||
        fileSize.QuadPart > 0x7fffffffLL) {
        CloseHandle(hFile);
        return false;
    }

    const DWORD size = (DWORD)fileSize.QuadPart;
    std::unique_ptr<BYTE[]> data(new (std::nothrow) BYTE[size]);
    if (!data) {
        CloseHandle(hFile);
        return false;
    }

    DWORD read = 0;
    BOOL readOk = ReadFile(hFile, data.get(), size, &read, NULL);
    FILETIME ftLocal, ftLocal2;
    GetFileTime(hFile, NULL, NULL, &ftLocal);
    FileTimeToLocalFileTime(&ftLocal, &ftLocal2);
    FileTimeToSystemTime(&ftLocal2, &filetime);
    CloseHandle(hFile);
    if (!readOk || read != size) return false;

    m_ownedData = std::move(data);
    pdat = m_ownedData.get();
    dwSize = size;
    return true;
}

// Load a DAT specified as a path relative to the FFXI folder (e.g. ROM\10\9.DAT)
bool FFXIFile::LoadDirect(const char* relPath)
{
    Release();
    if (!relPath) return false;
    lstrcpynA(filename, g_ffxiDir, sizeof(filename));
    if (lstrlenA(filename) + lstrlenA(relPath) >= (int)sizeof(filename)) return false;
    lstrcatA(filename, relPath);
    return LoadFile();
}

// walk FFXI DAT chunk chain (DATHEAD: id, type:7, next:19, ...)
DATHEAD* FFXIFile::FindChunk(DWORD id, int type)
{
    if (!pdat || dwSize < 16) return NULL;
    size_t off = 0;
    while (off + 16 <= (size_t)dwSize) {
        const BYTE* p = pdat + off;
        DWORD chunkId = 0;
        DWORD flags = 0;
        memcpy(&chunkId, p, sizeof(chunkId));
        memcpy(&flags, p + 4, sizeof(flags));
        if (chunkId == id && (type < 0 || (int)(flags & 0x7f) == type))
            return (DATHEAD*)p;
        DWORD next = (flags >> 7) & 0x7ffff;
        if (next == 0) return NULL;
        size_t step = (size_t)next * 16u;
        if (step > (size_t)dwSize - off) return NULL;
        off += step;
    }
    return NULL;
}

// Build a bounded view of the chunk starting at its header. When owner is
// provided, the chunk and its declared size must lie inside owner->pdat. A
// chunk header with next == 0 has no defined extent and is rejected.
ChunkView GetChunkView(const BYTE* chunk, const FFXIFile* owner)
{
    ChunkView invalid = { NULL, 0 };
    if (!chunk) return invalid;

    const BYTE* fileEnd = NULL;
    if (owner) {
        if (!owner->pdat || owner->dwSize < 16) return invalid;
        const BYTE* fileStart = owner->pdat;
        fileEnd = fileStart + owner->dwSize;
        if (chunk < fileStart || chunk > fileEnd ||
            (size_t)(fileEnd - chunk) < 16) return invalid;
    }

    DWORD flags = 0;
    memcpy(&flags, chunk + 4, sizeof(flags));
    DWORD next = (flags >> 7) & 0x7ffff;
    if (next == 0) return invalid;
    size_t chunkSize = (size_t)next * 16u;
    if (chunkSize < 16) return invalid;
    if (fileEnd && chunkSize > (size_t)(fileEnd - chunk)) return invalid;

    ChunkView view = { chunk, chunkSize };
    return view;
}

// Search primary DAT first, then the shared ROM\0\0.DAT for missing chunks
// (e.g. 2801 ケアル's mdam sub-effect).
DATHEAD* FindChunkFallback(FFXIFile* primary, DWORD id, int type, FFXIFile** usedFile)
{
    if (usedFile) *usedFile = primary;
    if (primary) {
        DATHEAD* h = primary->FindChunk(id, type);
        if (h) return h;
    }
    if (g_sharedReady && primary != &g_sharedFile) {
        DATHEAD* h = g_sharedFile.FindChunk(id, type);
        if (h) {
            if (usedFile) *usedFile = &g_sharedFile;
            return h;
        }
    }
    return NULL;
}

static BYTE AsciiLowerByte(BYTE c)
{
    return (c >= 'A' && c <= 'Z') ? (BYTE)(c + ('a' - 'A')) : c;
}

// AltanaView FUN_004059a0 lowercases the 16-byte texture ID before lookup.
bool EqualId16NoCase(const void* a, const void* b)
{
    if (!a || !b) return false;
    const BYTE* pa = (const BYTE*)a;
    const BYTE* pb = (const BYTE*)b;
    for (int i = 0; i < 16; i++) {
        if (AsciiLowerByte(pa[i]) != AsciiLowerByte(pb[i])) return false;
    }
    return true;
}

// Find a type 0x20 image chunk by its 16-byte texture ID (chunk+0x11).
// Returns the chunk payload (chunk+0x10) or NULL. Matches AltanaView
// FUN_004059a0, which resolves ElementA/B/C textures by name from the DAT
// context the element chunk came from (including the shared ROM\0\0.DAT).
BYTE* FindTextureChunkById16(FFXIFile* file, const void* id16,
                             size_t* outPayloadBytes)
{
    if (outPayloadBytes) *outPayloadBytes = 0;
    if (!file || !file->pdat || !id16 || file->dwSize < 16) return NULL;
    const BYTE* want = (const BYTE*)id16;
    bool allZero = true;
    for (int i = 0; i < 16; i++) {
        if (want[i] != 0) { allZero = false; break; }
    }
    if (allZero) return NULL;

    size_t off = 0;
    while (off + 16 <= (size_t)file->dwSize) {
        const BYTE* p = file->pdat + off;
        DWORD flags = 0;
        memcpy(&flags, p + 4, sizeof(flags));
        DWORD next = (flags >> 7) & 0x7ffff;
        if (next == 0) break;
        size_t chunkSize = (size_t)next * 16u;
        if (chunkSize < 16 || chunkSize > (size_t)file->dwSize - off) break;
        if ((flags & 0x7f) == 0x20 && chunkSize >= 0x21 &&
            EqualId16NoCase(p + 0x11, id16)) {
            if (outPayloadBytes) *outPayloadBytes = chunkSize - 0x10;
            return (BYTE*)(p + 0x10);
        }
        off += chunkSize;
    }
    return NULL;
}
