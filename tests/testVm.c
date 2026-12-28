#include <stdlib.h>
#include <string.h>
#include "corpus.h"
#include "formats/script/scn.h"
#include "scenario/scnGame.h"
#include "scenario/scnVm.h"
#include "test.h"

// The emulation of the bytecode of the 136 SCN files: the arguments that the emulation knows are those of the analysis
// of the bytecode when it knows them too (the constants and the addresses of the data and of the code pushed before
// the calls), and the program of act01_mk99.scn runs its two threads with the expected calls

// act01_mk99.scn: the entry point starts a thread of the function 0x43 with 'AKIR', which calls three functions with it
static void CheckMk99(const BC_Program* program, const VM_Result* result) {
    CHECK_EQ(result->threads, 2, "act01_mk99: threads");
    CHECK_EQ(result->callCount, 4, "act01_mk99: calls");
    if (result->callCount != 4)
        return;
    const uint32_t akir = 0x52494B41;
    CHECK(result->calls[0].id == 0x002 && result->calls[0].count == 3 && result->calls[0].known == 7 &&
        result->calls[0].values[0] == VM_PROGRAM_BASE + 0x43 && result->calls[0].values[1] == 1 &&
        result->calls[0].values[2] == akir, "act01_mk99: StartThread(0x43, 1, 'AKIR')");
    CHECK(result->calls[1].id == 0x01F && result->calls[1].known == 3 && result->calls[1].values[0] == akir &&
        result->calls[1].values[1] == 1, "act01_mk99: game_01F('AKIR', 1)");
    CHECK(result->calls[2].id == 0x005 && result->calls[2].values[0] == akir, "act01_mk99: game_005('AKIR')");
    CHECK(result->calls[3].id == 0x02D && result->calls[3].values[0] == 1, "act01_mk99: game_02D(1)");
    (void)program;
}

// Writes the code of a function that calls the function 0x02D of the game with a mark and waits a frame, in a loop. It
// first starts the thread of another function if not 0. Returns the end of its code
static uint32_t WriteThread(uint8_t* data, uint32_t at, uint8_t mark, uint32_t starts) {
    if (starts != 0) {
        const uint8_t start[] = { 0x50, 0, 0x73, (uint8_t)starts, (uint8_t)(starts >> 8), (uint8_t)(starts >> 16), 0, 0x1B, 0x02, 0x13, 8 };
        memcpy(data + at, start, sizeof(start));
        at += sizeof(start);
    }
    // push mark, game 0x2D, sp += 4, push 1, args 1, service 0, sp += 4, bra to the first push
    const uint8_t loop[] = { 0x50, mark, 0x1B, 0x2D, 0x13, 4, 0x50, 1, 0x17, 1, 0x1C, 0, 0x13, 4, 0x25, 0xEF, 0xFF };
    memcpy(data + at, loop, sizeof(loop));
    return at + sizeof(loop);
}

static bool CaptureCutscene(void* context, const VM_Call* call, const uint8_t* path) {
    (void)context;
    (void)path;
    return call->id == SCNGAME_CUTSCENE;
}

typedef struct {
    uint32_t    marks[3];       // Of each frame, a digit per call, in their order
} ThreadOrder;

static void OnOrderCall(void* context, uint32_t frame, uint32_t thread, const VM_Call* call, VM_Memory* memory, VM_Answer* answer) {
    ThreadOrder* order = context;
    (void)thread;
    (void)memory;
    (void)answer;
    if (call->id == 0x02D && frame < 3)
        order->marks[frame] = order->marks[frame] * 10 + call->values[0];
}

// The order of the threads in a frame: the game adds a new one just after the thread that starts it. In a program written
// over that of act02_arar.scn, the entry point starts A (mark 2) and calls the function that starts B (mark 3), plays a
// cutscene and loops (mark 1), and B starts C (mark 4): they run in the order 1, B, C, A, from the call of the cutscene
// and from the start of its function
static void CheckThreadOrder(uint8_t* data, uint32_t size) {
    SCN_Program scn;
    BC_Program program;
    if (!SCN_Read(data, size, &scn))
        return;
    uint32_t entry = scn.header.entry, function = entry + 32, a = entry + 96, b = entry + 128, c = entry + 160;
    if (c + 32 > scn.header.dataStart)
        entry = scn.header.codeStart, function = entry + 32, a = entry + 96, b = entry + 128, c = entry + 160;
    memset(data + entry, 0, 192);
    const uint8_t main[] = { 0x50, 0, 0x73, (uint8_t)a, (uint8_t)(a >> 8), (uint8_t)(a >> 16), 0, 0x1B, 0x02, 0x13, 8,
        0x31, (uint8_t)function, (uint8_t)(function >> 8), (uint8_t)(function >> 16), 0, 0x00 };
    memcpy(data + entry, main, sizeof(main));
    const uint8_t play[] = { 0x50, 0, 0x73, (uint8_t)b, (uint8_t)(b >> 8), (uint8_t)(b >> 16), 0, 0x1B, 0x02, 0x13, 8,
        0x50, 0, 0x1B, 0x50, 0x13, 4 };
    memcpy(data + function, play, sizeof(play));
    WriteThread(data, function + sizeof(play), 1, 0);
    WriteThread(data, a, 2, 0);
    WriteThread(data, b, 3, c);
    WriteThread(data, c, 4, 0);
    scn.header.entry = entry;
    if (!BC_AnalyzeProgram(&program, &scn)) {
        CHECK(false, "order of the threads: program not analyzed");
        return;
    }
    VM_Environment environment;
    memset(&environment, 0, sizeof(environment));
    environment.capture = CaptureCutscene;
    VM_Snapshot* snapshot = VM_Capture(&program, &environment);
    CHECK(snapshot != NULL, "order of the threads: the call that plays the cutscene");
    for (int rewind = 0; rewind < 2 && snapshot != NULL; rewind++) {
        ThreadOrder order = { { 0, 0, 0 } };
        VM_TimedEnvironment timed = { &order, OnOrderCall, NULL, NULL };
        VM_TimedResult result;
        bool ok = VM_RunTimed(&program, snapshot, rewind != 0, 3, &timed, &result);
        CHECK(ok && result.started && result.threads == 4 && order.marks[0] == 1342 && order.marks[1] == 1342 && order.marks[2] == 1342,
            "order of the threads (rewind %d): %u threads, %u %u %u, not 1342", rewind, result.threads, order.marks[0], order.marks[1],
            order.marks[2]);
    }
    if (snapshot != NULL)
        VM_FreeSnapshot(snapshot);
    BC_FreeProgram(&program);
}

void Test_Vm(const TestContext* context) {
    CorpusList list = Corpus_ScnFiles(context->content);
    uint64_t threads = 0, steps = 0, calls = 0, compared = 0, different = 0, errors = 0, programs = 0;
    for (uint32_t i = 0; i < list.count; i++) {
        uint32_t size;
        uint8_t* data = Corpus_Load(&list.files[i], &size);
        SCN_Program scn;
        BC_Program program;
        VM_Result result;
        if (data == NULL || !SCN_Read(data, size, &scn) || !BC_AnalyzeProgram(&program, &scn)) {
            free(data);
            continue;
        }
        if (VM_Run(&program, &result)) {
            programs++;
            threads += result.threads;
            steps += result.steps;
            calls += result.callCount;
            errors += result.errors;
            if (strcmp(list.files[i].name, "scenario/act01_mk99.scn") == 0)
                CheckMk99(&program, &result);
            for (uint32_t c = 0; c < result.callCount; c++) {
                const VM_Call* run = &result.calls[c];
                const SH4_Call* call = BC_CallAt(&program, run->address);
                CHECK(call != NULL && call->id == run->id, "%s: 0x%X: call not found", list.files[i].name, run->address);
                for (uint32_t a = 0; call != NULL && a < run->count && a < call->argumentCount; a++) {
                    const SH4_Value* value = &call->arguments[a];
                    if (!(run->known & (1u << a)) || (value->kind != SH4_VALUE_CONSTANT && value->kind != SH4_VALUE_DATA))
                        continue;
                    uint32_t expected = value->kind == SH4_VALUE_CONSTANT ? value->value :
                        VM_PROGRAM_BASE + scn.header.dataStart + value->value;
                    compared++;
                    // The analysis gives the addresses of the code (functions) as their offset
                    bool code = value->kind == SH4_VALUE_CONSTANT && expected >= scn.header.codeStart &&
                        expected < program.codeEnd && run->values[a] == VM_PROGRAM_BASE + expected;
                    if (run->values[a] != expected && !code) {
                        if (different < 5)
                            CHECK(false, "%s: 0x%X: argument %u is 0x%X, 0x%X in the bytecode", list.files[i].name,
                                run->address, a, run->values[a], expected);
                        different++;
                    }
                }
            }
            VM_Free(&result);
        }
        BC_FreeProgram(&program);
        if (strcmp(list.files[i].name, "scenario/act02_arar.scn") == 0)
            CheckThreadOrder(data, size);   // Writes over the program
        free(data);
    }
    Corpus_Free(&list);
    CHECK_EQ(programs, 136, "programs emulated");
    CHECK_EQ(errors, 0, "paths stopped by an invalid instruction or stack");
    CHECK_EQ(different, 0, "arguments different from those of the bytecode");
    Test_Info("%llu threads, %llu instructions run, %llu different calls; %llu arguments compared with the bytecode",
        (unsigned long long)threads, (unsigned long long)steps, (unsigned long long)calls, (unsigned long long)compared);
}
