#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app/filenameDB.h"
#include "core/log.h"
#include "formats/archive/tadMount.h"
#include "corpus.h"
#include "test.h"

// ShenmueTests <content folder> [test...]: runs the given tests, or all of them. The folder can also be the one of the TAD
// files of the installed game, whose files are then read without extracting them. Returns 0 if they pass, 1 if one
// failed, and TEST_SKIPPED (the SKIP_RETURN_CODE of CTest) if the tests need the files of the game and the content
// folder isn't there

#define TEST_SKIPPED 77

void Test_MapinfoChunks(const TestContext* context);
void Test_Scn3Chunks(const TestContext* context);
void Test_ScnFiles(const TestContext* context);
void Test_ScnPairs(const TestContext* context);
void Test_Sh4Encodings(const TestContext* context);
void Test_Sh4Code(const TestContext* context);
void Test_Sh4Program(const TestContext* context);
void Test_Sh4Listing(const TestContext* context);
void Test_GameFunctions(const TestContext* context);
void Test_BytecodeEncodings(const TestContext* context);
void Test_BytecodeFiles(const TestContext* context);
void Test_ScnPair(const TestContext* context);
void Test_Decompile(const TestContext* context);
void Test_ScnData(const TestContext* context);
void Test_Vm(const TestContext* context);
void Test_Display(const TestContext* context);
void Test_Cutscene(const TestContext* context);
void Test_Faces(const TestContext* context);
void Test_LipSync(const TestContext* context);
void Test_Hands(const TestContext* context);
void Test_MapState(const TestContext* context);
void Test_MapScene(const TestContext* context);
void Test_CutscenePlayer(const TestContext* context);
void Test_PlayerCharacters(const TestContext* context);
void Test_PlayerCloth(const TestContext* context);
void Test_PlayerEffects(const TestContext* context);
void Test_PlayerSound(const TestContext* context);
void Test_TextureCache(const TestContext* context);
void Test_TADMount(const TestContext* context);
void Test_GameInstall(const TestContext* context);
void Test_Settings(const TestContext* context);
void Test_Catalog(const TestContext* context);
void Test_CutsceneIndex(const TestContext* context);
void Test_Arrivals(const TestContext* context);
void Test_AuditCutscenes(const TestContext* context);

static const Test s_tests[] = {
    { "mapinfo_chunks", Test_MapinfoChunks, true },
    { "scn3_chunks",    Test_Scn3Chunks,    true },
    { "scn_files",      Test_ScnFiles,      true },
    { "scn_pairs",      Test_ScnPairs,      true },
    { "sh4_encodings",  Test_Sh4Encodings,  false },
    { "sh4_code",       Test_Sh4Code,       true },
    { "sh4_program",    Test_Sh4Program,    true },
    { "sh4_listing",    Test_Sh4Listing,    true },
    { "game_functions", Test_GameFunctions, true },
    { "bc_encodings",   Test_BytecodeEncodings, false },
    { "bc_files",       Test_BytecodeFiles, true },
    { "scn_pair",       Test_ScnPair,       true },
    { "decompile",      Test_Decompile,     true },
    { "scn_data",       Test_ScnData,       true },
    { "vm",             Test_Vm,            true },
    { "display",        Test_Display,       true },
    { "cutscene",       Test_Cutscene,      true },
    { "faces",          Test_Faces,         true },
    { "lip_sync",       Test_LipSync,       true },
    { "hands",          Test_Hands,         true },
    { "map_state",      Test_MapState,      true },
    { "map_scene",      Test_MapScene,      true },
    { "cutscene_player", Test_CutscenePlayer, true },
    { "player_characters", Test_PlayerCharacters, true },
    { "player_cloth",   Test_PlayerCloth,   true },
    { "player_effects", Test_PlayerEffects, true },
    { "player_sound",   Test_PlayerSound,   true },
    { "texture_cache",  Test_TextureCache,  true },
    { "tad_mount",      Test_TADMount,      true },
    { "game_install",   Test_GameInstall,   false },
    { "settings",       Test_Settings,      false },
    { "catalog",        Test_Catalog,       true },
    { "cutscene_index", Test_CutsceneIndex, true },
    { "arrivals",       Test_Arrivals,      true },
    { "audit",          Test_AuditCutscenes, true },
};

static int s_checks;
static int s_failures;
// Every check is printed with its values, not only the failed ones (SHENMUE_PRINT_CHECKS=1): the outputs of two builds can
// then be compared
static bool s_printChecks;

void Test_Check(bool condition, const char* file, int line, const char* format, ...) {
    va_list args;
    s_checks++;
    if (s_printChecks) {
        fputs(condition ? "  ok: " : "  failed: ", stdout);
        va_start(args, format);
        vprintf(format, args);
        va_end(args);
        fputc('\n', stdout);
    }
    if (condition)
        return;
    s_failures++;
    fprintf(stderr, "%s(%d): FAILED: ", file, line);
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
}

void Test_Info(const char* format, ...) {
    fputs("  ", stdout);
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    fputc('\n', stdout);
}

static bool RunTest(const Test* test, const TestContext* context) {
    int failures = s_failures, checks = s_checks;
    printf("[%s]\n", test->name);
    test->function(context);
    bool passed = s_failures == failures;
    printf("[%s] %s: %d checks, %d failed\n", test->name, passed ? "PASSED" : "FAILED", s_checks - checks,
        s_failures - failures);
    fflush(stdout);
    return passed;
}

int main(int argc, char** argv) {
    // The formats write only their errors and warnings: the output of the tests is theirs
    Log_SetLevel(LOGLEVEL_WARNING);
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <content folder> [test...]\nTests:", argv[0]);
        for (size_t i = 0; i < sizeof(s_tests) / sizeof(s_tests[0]); i++)
            fprintf(stderr, " %s", s_tests[i].name);
        fputc('\n', stderr);
        return 1;
    }
    s_printChecks = getenv("SHENMUE_PRINT_CHECKS") != NULL;
    TestContext context = { argv[1] };
    if (TADMount_HasArchives(context.content)) {
        HashTable filenameDB = FilenameDB_Load();
        TADMount_Mount(context.content, filenameDB);
        HT_Destroy(filenameDB);
    }
    bool content = Corpus_Exists(context.content);
    const size_t testCount = sizeof(s_tests) / sizeof(s_tests[0]);
    bool selected[sizeof(s_tests) / sizeof(s_tests[0])] = { false };
    for (int arg = 2; arg < argc; arg++) {
        size_t i = 0;
        while (i < testCount && strcmp(s_tests[i].name, argv[arg]) != 0)
            i++;
        if (i == testCount) {
            fprintf(stderr, "Unknown test %s\n", argv[arg]);
            return 1;
        }
        selected[i] = true;
    }
    bool passed = true;
    int run = 0;
    for (size_t i = 0; i < testCount; i++) {
        if (argc > 2 && !selected[i])
            continue;
        if (s_tests[i].content && !content) {
            printf("[%s] skipped: no game files in %s\n", s_tests[i].name, context.content);
            continue;
        }
        passed &= RunTest(&s_tests[i], &context);
        run++;
    }
    if (run == 0)
        return TEST_SKIPPED;
    return passed ? 0 : 1;
}
