#pragma once

// Host-side support helpers for the Palladium effect engine:
// effect list parsing, DAT path helpers, fixed-step scheduling and
// camera forward extraction from an RH view matrix.

#include <string>
#include <vector>
#include "ewhm/DxMath.h"

namespace ewhm_effect_internal {

struct EffectCategoryRec
{
    std::string name;
    int first = 0;
    int count = 0;
};

struct EffectEntryRec
{
    int category = -1;
    std::string path;
    std::string name;
};

// Parses effect_renew.txt text using the Palladium *EFFECT INFO rules.
// Clears categories and entries first. Returns false when the text is
// empty (or contains only a UTF-8 BOM).
bool ParseEffectListText( const std::string& utf8Text,
                          std::vector<EffectCategoryRec>& categories,
                          std::vector<EffectEntryRec>& entries );

struct ScheduleEffectEntryRec
{
    std::string baseDat;
    std::string schedule;
    std::string subChunks;
    std::string sourceDat;  // empty: load baseDat; otherwise schedule chunk DAT
    std::string displayName;
    bool effectPlayable = false;
    int durationMs = 0;
    int frames = 0;
    int textureCount = 0;
};

// Parses a schedule effect catalog (UTF-8 TSV, 9 columns):
// baseDat, schedule, effectPlayable(0|1), durationMs, frames, textureCount,
// subChunks, sourceDat, displayName. The legacy 8-column format (no
// sourceDat column) is also accepted. Clears entries first. Blank lines and
// lines starting with '#' are skipped; malformed lines are ignored. Returns
// false when the text is empty (or contains only a UTF-8 BOM).
bool ParseScheduleEffectListText( const std::string& utf8Text,
                                  std::vector<ScheduleEffectEntryRec>& entries );

// Appends a trailing backslash if dir is non-empty and lacks one.
std::string NormalizeDirWithBackslash( const std::string& dir );

// NormalizeDirWithBackslash(ffxiDir) + relPath.
std::string ResolveEffectDatPath( const std::string& ffxiDir,
                                  const std::string& relPath );

// Computes the camera forward vector from an RH view matrix.
// Falls back to the engine default direction if the inverse fails.
void ComputeCameraForwardFromView( const D3DXMATRIX& view, float out[3] );

// Fixed 1/60 s step accumulator, at most 4 steps per call; excess is dropped.
struct StepScheduler
{
    float accumulator = 0.f;
    int Advance( float dtSeconds );
};

} // namespace ewhm_effect_internal
