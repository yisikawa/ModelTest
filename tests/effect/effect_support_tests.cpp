// Unit tests for EffectSupport (effect list parser, path helpers,
// fixed-step scheduler, camera forward).
// Built and run by tests/effect/build_tests.bat.

#include "../../src/effect/EffectSupport.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

// Defined in src/effect/palladium_util.cpp (linked into this test exe).
bool Utf8ToAnsi(const char* src, char* dst, int cbDst);

using ewhm_effect_internal::EffectCategoryRec;
using ewhm_effect_internal::EffectEntryRec;
using ewhm_effect_internal::ScheduleEffectEntryRec;
using ewhm_effect_internal::StepScheduler;

static int g_failures = 0;

static bool Approx(float a, float b, float eps = 1e-5f)
{
    return fabsf(a - b) < eps;
}

static bool TestParseEffectListBasic()
{
    // BOM, categories, ignored comment-out line, entry outside a category,
    // broken (comma-less) line.
    const std::string text =
        "\xEF\xBB\xBF*EFFECT INFO\r\n"
        "ROM\\1\\1.DAT,Pre\r\n"
        "//G1\r\n"
        "ROM\\10\\9.DAT,Cure\r\n"
        "//2910,br_s\r\n"
        "//G2\r\n"
        "ROM\\10\\10.DAT,Cure II\r\n"
        "broken line\r\n";

    std::vector<EffectCategoryRec> cats;
    std::vector<EffectEntryRec> entries;
    if (!ewhm_effect_internal::ParseEffectListText(text, cats, entries)) return false;

    if (cats.size() != 2) return false;
    if (cats[0].name != "G1" || cats[0].first != 1 || cats[0].count != 1) return false;
    if (cats[1].name != "G2" || cats[1].first != 2 || cats[1].count != 1) return false;

    if (entries.size() != 3) return false;
    if (entries[0].category != -1 || entries[0].path != "ROM\\1\\1.DAT" ||
        entries[0].name != "Pre") return false;
    if (entries[1].category != 0 || entries[1].path != "ROM\\10\\9.DAT" ||
        entries[1].name != "Cure") return false;
    if (entries[2].category != 1 || entries[2].path != "ROM\\10\\10.DAT" ||
        entries[2].name != "Cure II") return false;
    return true;
}

static bool TestParseEffectListEmpty()
{
    std::vector<EffectCategoryRec> cats;
    std::vector<EffectEntryRec> entries;
    // Pre-populate to verify outputs are cleared on failure.
    cats.push_back(EffectCategoryRec());
    entries.push_back(EffectEntryRec());

    if (ewhm_effect_internal::ParseEffectListText("", cats, entries)) return false;
    if (!cats.empty() || !entries.empty()) return false;

    if (ewhm_effect_internal::ParseEffectListText("\xEF\xBB\xBF", cats, entries)) return false;
    if (!cats.empty() || !entries.empty()) return false;
    return true;
}

static bool TestParseEffectListRules()
{
    std::vector<EffectCategoryRec> cats;
    std::vector<EffectEntryRec> entries;

    // Lines before *EFFECT INFO are ignored (including "//" and "path,name").
    // A different "*" header turns the section off.
    const std::string text =
        "//Outside\r\n"
        "ROM\\1\\1.DAT,Pre\r\n"
        "*SOMETHING ELSE\r\n"
        "ROM\\1\\2.DAT,Ignored\r\n"
        "*EFFECT INFO\r\n"
        "//Cat A\r\n"
        "ROM\\1\\3.DAT,One\r\n"
        "no comma here\r\n"
        "rom\\1\\4.dat,Lower\r\n"
        "ROM/1/5.DAT,Slash\r\n"
        "//comment,with,commas\r\n"
        "//\r\n"
        "/single slash line\r\n"
        "ROM\\1\\6.DAT,Two,Extra\r\n"
        "*END\r\n"
        "ROM\\1\\7.DAT,AfterSection\r\n"
        "//LateCat\r\n";

    if (!ewhm_effect_internal::ParseEffectListText(text, cats, entries)) return false;
    if (cats.size() != 1) return false;
    if (cats[0].name != "Cat A" || cats[0].first != 0 || cats[0].count != 4) return false;
    if (entries.size() != 4) return false;
    if (entries[0].category != 0 || entries[0].path != "ROM\\1\\3.DAT" ||
        entries[0].name != "One") return false;
    // Paths keep the original case and separators.
    if (entries[1].category != 0 || entries[1].path != "rom\\1\\4.dat" ||
        entries[1].name != "Lower") return false;
    if (entries[2].category != 0 || entries[2].path != "ROM/1/5.DAT" ||
        entries[2].name != "Slash") return false;
    // Only the first comma splits path and name.
    if (entries[3].category != 0 || entries[3].path != "ROM\\1\\6.DAT" ||
        entries[3].name != "Two,Extra") return false;

    // LF line endings, no trailing newline, CR/LF inside name terminate it,
    // and a category's first is the current entry count.
    const std::string text2 =
        "*EFFECT INFO\n"
        "ROM\\2\\1.DAT,Alpha\r\n"
        "//Cat\r\n"
        "ROM\\2\\2.DAT,Beta";
    cats.clear();
    entries.clear();
    if (!ewhm_effect_internal::ParseEffectListText(text2, cats, entries)) return false;
    if (cats.size() != 1) return false;
    if (cats[0].name != "Cat" || cats[0].first != 1 || cats[0].count != 1) return false;
    if (entries.size() != 2) return false;
    if (entries[0].category != -1 || entries[0].name != "Alpha") return false;
    if (entries[1].category != 0 || entries[1].name != "Beta") return false;

    const std::string text3 =
        "*EFFECT INFO\r\n"
        "ROM\\2\\3.DAT,Gam\rma\r\n";
    cats.clear();
    entries.clear();
    if (!ewhm_effect_internal::ParseEffectListText(text3, cats, entries)) return false;
    if (entries.size() != 1) return false;
    if (entries[0].path != "ROM\\2\\3.DAT" || entries[0].name != "Gam") return false;
    return true;
}

static bool TestParseEffectListLimits()
{
    std::vector<EffectCategoryRec> cats;
    std::vector<EffectEntryRec> entries;

    // 16 categories max. Categories past the cap are ignored; their entries
    // stay in the last accepted category (same as palladium_main.cpp).
    std::string text = "*EFFECT INFO\n";
    for (int i = 0; i < 18; i++) {
        text += "//Cat" + std::to_string(i) + "\n";
        text += "ROM\\1\\" + std::to_string(i) + ".DAT,E" + std::to_string(i) + "\n";
    }
    if (!ewhm_effect_internal::ParseEffectListText(text, cats, entries)) return false;
    if (cats.size() != 16) return false;
    if (entries.size() != 18) return false;
    for (int i = 0; i < 15; i++) {
        if (cats[i].name != "Cat" + std::to_string(i)) return false;
        if (cats[i].first != i || cats[i].count != 1) return false;
    }
    if (cats[15].name != "Cat15" || cats[15].first != 15 || cats[15].count != 3) return false;
    if (entries[16].category != 15 || entries[17].category != 15) return false;

    // 4096 entries max; excess entries are discarded and do not count.
    std::string many = "*EFFECT INFO\n//All\n";
    for (int i = 0; i < 4100; i++) {
        many += "ROM\\10\\" + std::to_string(i) + ".DAT,N" + std::to_string(i) + "\n";
    }
    many += "//After\n";
    many += "ROM\\10\\9999.DAT,Over\n";

    cats.clear();
    entries.clear();
    if (!ewhm_effect_internal::ParseEffectListText(many, cats, entries)) return false;
    if (entries.size() != 4096) return false;
    if (cats.size() != 2) return false;
    if (cats[0].name != "All" || cats[0].first != 0 || cats[0].count != 4096) return false;
    if (cats[1].name != "After" || cats[1].first != 4096 || cats[1].count != 0) return false;
    if (entries[0].path != "ROM\\10\\0.DAT" || entries[0].name != "N0") return false;
    if (entries[4095].path != "ROM\\10\\4095.DAT" || entries[4095].name != "N4095") return false;
    return true;
}

static bool TestParseEffectListUtf8()
{
    // Valid UTF-8 is converted with Utf8ToAnsi. Invalid UTF-8 fails the
    // conversion and keeps the raw bytes (palladium_main.cpp behavior).
    const char* jpName = "\xE3\x82\xB1\xE3\x82\xA2\xE3\x83\xAB"; // ケアル
    const char* jpCat  = "\xE3\x82\xAB\xE3\x83\x86\xE3\x82\xB4\xE3\x83\xAA"; // カテゴリ
    char expectedName[256];
    char expectedCat[256];
    if (!Utf8ToAnsi(jpName, expectedName, (int)sizeof(expectedName))) return false;
    if (!Utf8ToAnsi(jpCat, expectedCat, (int)sizeof(expectedCat))) return false;

    std::string text = "*EFFECT INFO\r\n//";
    text += jpCat;
    text += "\r\nROM\\10\\9.DAT,";
    text += jpName;
    text += "\r\nROM\\10\\10.DAT,Bad\xFF" "Name\r\n";

    std::vector<EffectCategoryRec> cats;
    std::vector<EffectEntryRec> entries;
    if (!ewhm_effect_internal::ParseEffectListText(text, cats, entries)) return false;
    if (cats.size() != 1) return false;
    if (cats[0].name != expectedCat) return false;
    if (entries.size() != 2) return false;
    if (entries[0].name != expectedName) return false;
    if (entries[1].name != std::string("Bad\xFF" "Name")) return false;
    return true;
}

static bool TestParseScheduleEffectList()
{
    // BOM, '#' comment, CRLF/LF fields, empty subChunks, broken lines without
    // enough tabs, and a display name containing a comma.
    const std::string text =
        "\xEF\xBB\xBF# comment\r\n"
        "ROM\\27\\82.DAT\tshwh\t1\t1000\t60\t2\thwmg@ROM\\27\\82.DAT,stwh@ROM\\0\\0.DAT\tヒューム♂ shwh\r\n"
        "ROM\\27\\82.DAT\tswht\t0\t0\t0\t0\t\tヒューム♂ swht\r\n"
        "\r\n"
        "broken line without tabs\r\n"
        "ROM\\31\\6.DAT\tatk0\t1\t500\t30\t1\tvswy@ROM\\31\\6.DAT\tNPC atk0, extra\r\n"
        "ROM\\27\\82.DAT\tati0\t1\t700\t42\t0\tskaz@ROM\\10\\0.DAT\tROM\\10\\0.DAT\tヒューム♂ ati0\r\n";

    std::vector<ScheduleEffectEntryRec> entries;
    if (!ewhm_effect_internal::ParseScheduleEffectListText(text, entries)) return false;
    if (entries.size() != 4) return false;

    if (entries[0].baseDat != "ROM\\27\\82.DAT" || entries[0].schedule != "shwh" ||
        entries[0].effectPlayable != true || entries[0].durationMs != 1000 ||
        entries[0].frames != 60 || entries[0].textureCount != 2 ||
        entries[0].subChunks != "hwmg@ROM\\27\\82.DAT,stwh@ROM\\0\\0.DAT" ||
        entries[0].displayName != "ヒューム♂ shwh") return false;

    if (entries[1].baseDat != "ROM\\27\\82.DAT" || entries[1].schedule != "swht" ||
        entries[1].effectPlayable != false || entries[1].durationMs != 0 ||
        entries[1].frames != 0 || entries[1].textureCount != 0 ||
        entries[1].subChunks != "" || entries[1].displayName != "ヒューム♂ swht") return false;

    if (entries[2].baseDat != "ROM\\31\\6.DAT" || entries[2].schedule != "atk0" ||
        entries[2].effectPlayable != true || entries[2].durationMs != 500 ||
        entries[2].frames != 30 || entries[2].textureCount != 1 ||
        entries[2].subChunks != "vswy@ROM\\31\\6.DAT" ||
        entries[2].sourceDat != "" ||
        entries[2].displayName != "NPC atk0, extra") return false;

    // 9-column format: sourceDat precedes displayName.
    if (entries[3].baseDat != "ROM\\27\\82.DAT" || entries[3].schedule != "ati0" ||
        entries[3].effectPlayable != true || entries[3].durationMs != 700 ||
        entries[3].frames != 42 || entries[3].textureCount != 0 ||
        entries[3].subChunks != "skaz@ROM\\10\\0.DAT" ||
        entries[3].sourceDat != "ROM\\10\\0.DAT" ||
        entries[3].displayName != "ヒューム♂ ati0") return false;
    return true;
}

static bool TestStepScheduler()
{
    StepScheduler s;
    if (s.Advance(1.0f / 60.0f) != 1) return false;
    if (s.Advance(1.0f / 30.0f) != 2) return false;
    if (s.Advance(0.0f) != 0 || s.Advance(-1.0f) != 0) return false;

    s = StepScheduler();
    if (s.Advance(2.0f) != 4) return false;   // cap 4, excess discarded
    if (s.Advance(0.0f) != 0) return false;
    s = StepScheduler();
    if (s.Advance(0.01f) != 0 || s.Advance(0.01f) != 1) return false;
    return true;
}

static bool TestStepSchedulerDetails()
{
    // Excess time is discarded: accumulator is zero after hitting the cap.
    StepScheduler s;
    if (s.Advance(2.0f) != 4) return false;
    if (s.accumulator != 0.0f) return false;
    if (s.Advance(0.0f) != 0) return false;
    if (s.Advance(1.0f / 60.0f) != 1) return false;

    // Fractional dt accumulates across calls.
    s = StepScheduler();
    if (s.Advance(0.01f) != 0) return false;
    if (s.Advance(0.01f) != 1) return false;

    // Non-positive dt is a no-op and leaves the accumulator untouched.
    s = StepScheduler();
    s.accumulator = 0.01f;
    if (s.Advance(0.0f) != 0) return false;
    if (s.Advance(-0.5f) != 0) return false;
    if (!Approx(s.accumulator, 0.01f)) return false;

    // Three steps in one call, then one more.
    s = StepScheduler();
    if (s.Advance(0.0501f) != 3) return false;
    if (s.Advance(1.0f / 60.0f) != 1) return false;

    // One big step followed by a normal one does not replay discarded time.
    s = StepScheduler();
    if (s.Advance(1.0f) != 4) return false;
    if (s.Advance(1.0f / 60.0f) != 1) return false;
    return true;
}

static bool TestPathHelpers()
{
    using ewhm_effect_internal::NormalizeDirWithBackslash;
    using ewhm_effect_internal::ResolveEffectDatPath;

    if (NormalizeDirWithBackslash("C:\\ffxi") != "C:\\ffxi\\") return false;
    if (NormalizeDirWithBackslash("C:\\ffxi\\") != "C:\\ffxi\\") return false;
    if (NormalizeDirWithBackslash("") != "") return false;
    if (NormalizeDirWithBackslash("C:/ffxi") != "C:/ffxi\\") return false;
    if (NormalizeDirWithBackslash("\\") != "\\") return false;

    if (ResolveEffectDatPath("C:\\ffxi\\", "ROM\\10\\9.DAT") != "C:\\ffxi\\ROM\\10\\9.DAT") return false;
    if (ResolveEffectDatPath("C:\\ffxi", "ROM\\10\\9.DAT") != "C:\\ffxi\\ROM\\10\\9.DAT") return false;
    if (ResolveEffectDatPath("", "ROM\\10\\9.DAT") != "ROM\\10\\9.DAT") return false;
    return true;
}

static bool TestCameraForward()
{
    using ewhm_effect_internal::ComputeCameraForwardFromView;

    // RH view: eye (+3,0,0) looking at origin -> forward (-1,0,0).
    D3DXVECTOR3 eye(3, 0, 0), at(0, 0, 0), up(0, -1, 0);
    D3DXMATRIX view;
    D3DXMatrixLookAtRH(&view, &eye, &at, &up);
    float f[3];
    ComputeCameraForwardFromView(view, f);
    if (!Approx(f[0], -1.0f) || !Approx(f[1], 0.0f) || !Approx(f[2], 0.0f)) return false;
    if (!Approx(f[0] * f[0] + f[1] * f[1] + f[2] * f[2], 1.0f)) return false;

    // RH view: eye on +Z looking at origin -> forward (0,0,-1).
    D3DXVECTOR3 eye2(0, 0, 5), at2(0, 0, 0), up2(0, -1, 0);
    D3DXMATRIX view2;
    D3DXMatrixLookAtRH(&view2, &eye2, &at2, &up2);
    ComputeCameraForwardFromView(view2, f);
    if (!Approx(f[0], 0.0f) || !Approx(f[1], 0.0f) || !Approx(f[2], -1.0f)) return false;

    // Non-axis-aligned eye position is normalized.
    D3DXVECTOR3 eye3(0, 6, 8), at3(0, 0, 0), up3(0, -1, 0);
    D3DXMATRIX view3;
    D3DXMatrixLookAtRH(&view3, &eye3, &at3, &up3);
    ComputeCameraForwardFromView(view3, f);
    if (!Approx(f[0], 0.0f) || !Approx(f[1], -0.6f) || !Approx(f[2], -0.8f)) return false;
    if (!Approx(f[0] * f[0] + f[1] * f[1] + f[2] * f[2], 1.0f)) return false;

    // Singular view matrix (inverse failure) falls back to the engine default.
    D3DXMATRIX singular;
    memset(&singular, 0, sizeof(singular));
    ComputeCameraForwardFromView(singular, f);
    if (!Approx(f[0], -0.938802f) || !Approx(f[1], 0.20173f) || !Approx(f[2], -0.279194f)) return false;
    return true;
}

static void RunTest(const char* name, bool (*fn)())
{
    bool ok = fn();
    printf("%s: %s\n", ok ? "PASS" : "FAIL", name);
    fflush(stdout);
    if (!ok) g_failures++;
}

int main()
{
    RunTest("test_parse_effect_list_basic", TestParseEffectListBasic);
    RunTest("test_parse_effect_list_empty", TestParseEffectListEmpty);
    RunTest("test_parse_effect_list_rules", TestParseEffectListRules);
    RunTest("test_parse_effect_list_limits", TestParseEffectListLimits);
    RunTest("test_parse_effect_list_utf8", TestParseEffectListUtf8);
    RunTest("test_parse_schedule_effect_list", TestParseScheduleEffectList);
    RunTest("test_step_scheduler", TestStepScheduler);
    RunTest("test_step_scheduler_details", TestStepSchedulerDetails);
    RunTest("test_path_helpers", TestPathHelpers);
    RunTest("test_camera_forward", TestCameraForward);
    if (g_failures > 0) {
        printf("%d test(s) FAILED\n", g_failures);
        return g_failures;
    }
    printf("ALL PASS\n");
    return 0;
}
