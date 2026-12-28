// Host-side support helpers for the Palladium effect engine.
#include "EffectSupport.h"
#include "palladium.h"

#include <cmath>
#include <cstdlib>

namespace ewhm_effect_internal {

namespace {

const int kMaxCategories = 16;
const int kMaxEntries = 4096;

// Mirrors palladium_main.cpp: convert UTF-8 with Utf8ToAnsi; on failure
// keep the raw text unchanged.
std::string ConvertWithFallback(const std::string& utf8)
{
    char converted[256];
    if (Utf8ToAnsi(utf8.c_str(), converted, (int)sizeof(converted)))
        return std::string(converted);
    return utf8;
}

// Removes CR/LF: everything from the first CR or LF is dropped.
std::string StripCrLf(const std::string& s)
{
    size_t pos = s.find_first_of("\r\n");
    return pos == std::string::npos ? s : s.substr(0, pos);
}

// strtol-based integer field; returns 0 when no number parses.
int ParseIntField(const std::string& s)
{
    if (s.empty()) return 0;
    char* end = NULL;
    long v = strtol(s.c_str(), &end, 10);
    if (end == s.c_str()) return 0;
    return (int)v;
}

} // namespace

bool ParseEffectListText(const std::string& utf8Text,
                         std::vector<EffectCategoryRec>& categories,
                         std::vector<EffectEntryRec>& entries)
{
    categories.clear();
    entries.clear();
    if (utf8Text.empty()) return false;

    size_t pos = 0;
    if (utf8Text.size() >= 3 &&
        (unsigned char)utf8Text[0] == 0xEF &&
        (unsigned char)utf8Text[1] == 0xBB &&
        (unsigned char)utf8Text[2] == 0xBF)
        pos = 3; // UTF-8 BOM
    if (pos >= utf8Text.size()) return false;

    bool inEffectInfo = false;
    int currentCategory = -1;

    while (pos < utf8Text.size()) {
        size_t nl = utf8Text.find('\n', pos);
        size_t end = (nl == std::string::npos) ? utf8Text.size() : nl;
        std::string line = utf8Text.substr(pos, end - pos);
        pos = (nl == std::string::npos) ? utf8Text.size() : nl + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();

        if (!line.empty() && line[0] == '/') {
            // Inside *EFFECT INFO, "//name" without a comma is a category
            // heading. Other comment lines (e.g. "//2910,br_s") are ignored.
            if (inEffectInfo && line.size() >= 2 && line[1] == '/') {
                std::string rest = StripCrLf(line.substr(2));
                if (!rest.empty() && rest.find(',') == std::string::npos &&
                    (int)categories.size() < kMaxCategories) {
                    EffectCategoryRec cat;
                    cat.name = ConvertWithFallback(rest);
                    cat.first = (int)entries.size();
                    cat.count = 0;
                    categories.push_back(cat);
                    currentCategory = (int)categories.size() - 1;
                }
            }
            continue;
        }

        if (!line.empty() && line[0] == '*') {
            inEffectInfo = line.size() >= 12 &&
                           line.compare(1, 11, "EFFECT INFO") == 0;
            continue;
        }

        if (inEffectInfo) {
            size_t comma = line.find(',');
            if (comma == std::string::npos) continue;
            std::string path = line.substr(0, comma);
            std::string name = StripCrLf(line.substr(comma + 1));
            if ((int)entries.size() < kMaxEntries) {
                EffectEntryRec entry;
                entry.category = currentCategory;
                entry.path = path;
                entry.name = ConvertWithFallback(name);
                entries.push_back(entry);
                if (currentCategory >= 0 && currentCategory < (int)categories.size())
                    categories[currentCategory].count++;
            }
        }
    }
    return true;
}

bool ParseScheduleEffectListText(const std::string& utf8Text,
                                 std::vector<ScheduleEffectEntryRec>& entries)
{
    entries.clear();
    if (utf8Text.empty()) return false;

    size_t pos = 0;
    if (utf8Text.size() >= 3 &&
        (unsigned char)utf8Text[0] == 0xEF &&
        (unsigned char)utf8Text[1] == 0xBB &&
        (unsigned char)utf8Text[2] == 0xBF)
        pos = 3; // UTF-8 BOM
    if (pos >= utf8Text.size()) return false;

    while (pos < utf8Text.size()) {
        size_t nl = utf8Text.find('\n', pos);
        size_t end = (nl == std::string::npos) ? utf8Text.size() : nl;
        std::string line = utf8Text.substr(pos, end - pos);
        pos = (nl == std::string::npos) ? utf8Text.size() : nl + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();

        if (line.empty() || line[0] == '#') continue;

        // 9 tab-separated columns (8-column legacy: no sourceDat column);
        // commas are not column delimiters.
        int tabs = 0;
        for (size_t i = 0; i < line.size(); i++) {
            if (line[i] == '\t') tabs++;
        }
        if (tabs < 7) continue;
        const int maxCols = (tabs >= 8) ? 9 : 8;
        std::string cols[9];
        size_t start = 0;
        int col = 0;
        while (col < maxCols - 1) {
            size_t tab = line.find('\t', start);
            if (tab == std::string::npos) break;
            cols[col++] = line.substr(start, tab - start);
            start = tab + 1;
        }
        if (col != maxCols - 1) continue;
        cols[col] = line.substr(start);

        if (cols[1].size() != 4) continue;

        ScheduleEffectEntryRec rec;
        rec.baseDat = cols[0];
        rec.schedule = cols[1];
        rec.effectPlayable = (cols[2] == "1");
        rec.durationMs = ParseIntField(cols[3]);
        rec.frames = ParseIntField(cols[4]);
        rec.textureCount = ParseIntField(cols[5]);
        rec.subChunks = cols[6];
        if (maxCols == 9) {
            rec.sourceDat = cols[7];
            rec.displayName = cols[8];
        } else {
            rec.displayName = cols[7];
        }
        entries.push_back(rec);
    }
    return true;
}

std::string NormalizeDirWithBackslash(const std::string& dir)
{
    if (dir.empty() || dir.back() == '\\') return dir;
    std::string out = dir;
    out.push_back('\\');
    return out;
}

std::string ResolveEffectDatPath(const std::string& ffxiDir,
                                 const std::string& relPath)
{
    return NormalizeDirWithBackslash(ffxiDir) + relPath;
}

void ComputeCameraForwardFromView(const D3DXMATRIX& view, float out[3])
{
    if (!out) return;
    D3DXMATRIX inv;
    D3DXMatrixInverse(&inv, NULL, &view);
    float fx = -inv._31;
    float fy = -inv._32;
    float fz = -inv._33;
    float len = sqrtf(fx * fx + fy * fy + fz * fz);
    if (!(len > 1e-6f) || !std::isfinite(len) ||
        !std::isfinite(fx) || !std::isfinite(fy) || !std::isfinite(fz)) {
        // Inverse failure: engine default camera direction.
        out[0] = -0.938802f;
        out[1] = 0.20173f;
        out[2] = -0.279194f;
        return;
    }
    out[0] = fx / len;
    out[1] = fy / len;
    out[2] = fz / len;
}

int StepScheduler::Advance(float dtSeconds)
{
    static const float kStep = 1.0f / 60.0f;
    static const int kMaxSteps = 4;
    if (dtSeconds <= 0.0f) return 0;
    accumulator += dtSeconds;
    int steps = 0;
    while (accumulator >= kStep && steps < kMaxSteps) {
        accumulator -= kStep;
        steps++;
    }
    if (steps >= kMaxSteps) accumulator = 0.0f; // drop excess time
    return steps;
}

} // namespace ewhm_effect_internal
