#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "core/bytes.h"
#include "scenario/scnVm.h"

// For the few functions run at each instruction, which the compiler leaves out of line
#ifdef _MSC_VER
#define VM_INLINE   static __forceinline
#else
#define VM_INLINE   static inline __attribute__((always_inline))
#endif

typedef struct {
    uint32_t    value;
    bool        known;
} Value;

#define VM_STARTED_THREADS  8   // Kept by a path since its last wait
#define VM_LIVING_THREADS   16  // Kept by a path, the last ones (scene/03/nbik starts 12 in the same function)
// The answer of StartThread in a run without time: this bit with the address of the call. A run with time from the
// call starts again the threads that the path started (VM_RunTimed), and KillThread with that answer ends them: the
// thread of a cutscene that the program ends after it (e.g. the loop of the cutscene 3 of ARAR, which fades the screen
// to black at every turn after its frame 2100)
#define VM_THREAD_HANDLE    0x80000000u

// A thread started by a path: its function (offset in the program) and its arguments
typedef struct {
    uint32_t    function;
    uint32_t    count;
    Value       arguments[VM_MAX_ARGUMENTS];
    uint32_t    handle;     // Answered by StartThread (VM_THREAD_HANDLE)
    uint32_t    fp;         // Of the function that started it
    uint32_t    frames;     // Let pass since by the calls of the path (VM_Answer.frames) and by its waits
    bool        during;     // Started after a call that plays a cutscene, whose frames pass until the path sees it end
    bool        last;       // That was the last cutscene that the path has seen end
} Started;

static const Value g_unknown = { 0, false };

#define VM_PAGE_SIZE    0x100
#define VM_GAME_PAGES   ((VM_GAME_SIZE + VM_PAGE_SIZE - 1) / VM_PAGE_SIZE)

// A page of the variables of the program or of the memory of the game: shared by the states that have the same (copied by
// the first one that writes it, WritePage)
typedef struct {
    uint32_t    references;
    bool        hashed;     // hash is the one of its bytes
    uint64_t    hash;
    uint8_t     bytes[VM_PAGE_SIZE];
    uint8_t     known[VM_PAGE_SIZE];
} Page;

// The bytes of the program itself (its data) written, in the order of their first write. Shared as the pages (OwnOverlay)
typedef struct {
    uint32_t    references;
    uint32_t    count;
    uint32_t    capacity;
    bool        hashed;     // hash is the one of its addresses and bytes
    uint64_t    hash;
    uint32_t*   addresses;
    uint8_t*    bytes;      // Value, known
} Overlay;

// A path of a thread: the registers and the memory that the program can write
typedef struct {
    uint32_t    pc;         // Offset in the program
    uint32_t    sp;         // Addresses
    uint32_t    fp;
    Value       result;
    Page**      pages;      // Machine.pageCount: of the variables, then of the memory of the game. NULL: 0 and unknown
    bool        sharedPages;    // pages is the one of the timeline, for all its threads
    uint8_t*    stack;      // The bytes of the stack from the offset stackBase to VM_STACK_SIZE, then their known flags
    uint8_t*    stackKnown; // Those flags, in the same block
    uint32_t    stackBase;  // Grows down when the stack is written below it
    uint32_t    stackLow;   // Offset (>= stackBase) below which the bytes of the stack are 0 and unknown
    Overlay*    overlay;    // NULL if nothing was written to the program
    bool        yielded;        // The thread has yielded on this path
    uint8_t     path[VM_PATH_SIZE]; // Of the environment
    uint8_t     status;         // Of a thread run with time (ThreadStatus)
    uint32_t    wake;           // Frame at which a thread run with time goes on after a wait
    uint64_t    waitHash;       // Of the state at its last yield (VM_Environment.releaseWaits)
    uint32_t    readCount;      // Reads of the variables since its last yield (VM_WAIT_READS at most are kept)
    uint32_t    reads[VM_WAIT_READS]; // Address of the first byte in the low 24 bits, size in the high 8 bits
    uint32_t    waits;          // Yields on the path (VM_Environment.maxWaits)
    uint32_t    startedCount;   // Threads started by the path since its last yield (run without time)
    uint32_t    livingCount;    // Threads in living
    uint32_t    playFrames;     // Of the cutscene played by the path, until it sees its end
    // From here, not cleared when the state is reused (AllocState)
    Started     started[VM_STARTED_THREADS];
    // Threads started by the functions of the path that haven't returned yet, and not killed by it (run without time)
    Started     living[VM_LIVING_THREADS];
} State;

typedef enum {
    THREAD_RUNNING,
    THREAD_WAITING,
    THREAD_ENDED,
} ThreadStatus;

struct VM_Snapshot {
    State*      state;
    uint32_t    address;
    uint32_t    variablePages;
};

// The threads of a run with time
typedef struct {
    const VM_TimedEnvironment* environment;
    State**     threads;        // VM_TIMED_THREADS
    uint32_t    handles[VM_TIMED_THREADS];  // Of the threads started again from the snapshot (Started), else 0
    uint32_t    next[VM_TIMED_THREADS];     // Of each thread, the one that runs after it, 0 at the end (AddThread)
    uint32_t    count;
    uint32_t    current;
    uint32_t    frame;
    uint32_t    start;          // Address of the call of the snapshot
    bool        started;
    uint32_t    ahead;          // Frames before the frame 0 that a thread is run for (RunAhead), 0 after them
    Page**      pages;          // Shared by the threads
} Timeline;

// A thread to run: its function and arguments, and the variables and the memory of the game when it was started
typedef struct {
    uint32_t    function;
    uint32_t    count;
    Value       arguments[VM_MAX_ARGUMENTS];
    Page**      pages;
} Root;

// An instruction decoded, with the arguments given if it is a call: those dropped by the next instruction (sp += 4 * count)
typedef struct {
    BC_Instruction  ins;
    uint32_t        arguments;
} Decoded;

#define VM_SPARE_STATES 1024
#define VM_SPARE_PAGES  2048
#define VM_STACK_CHUNK  0x100   // Bytes of the stack allocated at first

typedef struct {
    const BC_Program*   program;
    uint32_t            programSize;    // Bytes of the program addressed: up to the end of the data
    uint32_t            variableSize;
    uint32_t            variablePages;
    uint32_t            pageCount;      // Of a state
    uint32_t*           decodedAt;      // Per offset of the code: index + 1 in decoded, 0 if not run yet
    Decoded*            decoded;
    uint32_t            decodedCount;
    uint32_t            decodedCapacity;
    VM_Result*          result;
    uint32_t            callCapacity;
    uint32_t*           callTable;      // Open addressing: index + 1 of the calls, 0 if empty
    uint32_t            callTableSize;
    uint32_t            rootCount;
    Root*               roots;
    uint64_t*           rootHashes;
    uint64_t*           seen;           // Hashes of the states at the branches of the current thread
    uint32_t            seenCount;
    uint32_t            seenSize;
    State**             work;
    uint32_t            workCount;
    uint64_t            steps;          // Of the current thread
    uint32_t            thread;         // Index of the current thread
    const VM_Environment* environment;  // NULL if none
    bool                ok;
    bool                stop;           // A call was captured
    State*              captured;
    Timeline*           timeline;       // Of a run with time, NULL otherwise
    uint64_t            maxSteps;       // Per thread
    State*              spares[VM_SPARE_STATES];    // Paths ended, whose memory is reused by the next ones
    uint32_t            spareCount;
    Page*               sparePages[VM_SPARE_PAGES];
    uint32_t            sparePageCount;
} Machine;

struct VM_Memory {
    Machine*            machine;
    State*              state;
};

// Pages of the memory

static Page* NewPage(Machine* machine) {
    Page* page = machine->sparePageCount > 0 ? machine->sparePages[--machine->sparePageCount] : malloc(sizeof(Page));
    if (page == NULL) {
        machine->ok = false;
        return NULL;
    }
    page->references = 1;
    page->hashed = false;
    return page;
}

// Of the machine, which keeps the memory for the next pages, or of none (NULL)
static void ReleasePage(Machine* machine, Page* page) {
    if (page == NULL || --page->references > 0)
        return;
    if (machine != NULL && machine->sparePageCount < VM_SPARE_PAGES)
        machine->sparePages[machine->sparePageCount++] = page;
    else
        free(page);
}

static void SharePages(Page** to, Page* const* from, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        to[i] = from[i];
        if (to[i] != NULL)
            to[i]->references++;
    }
}

static void ReleasePages(Machine* machine, Page** pages, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        ReleasePage(machine, pages[i]);
        pages[i] = NULL;
    }
}

// A page of a state to write it: its own one. NULL on memory error
static Page* WritePage(Machine* machine, State* state, uint32_t index) {
    Page* page = state->pages[index];
    if (page != NULL && page->references == 1) {
        page->hashed = false;
        return page;
    }
    Page* own = NewPage(machine);
    if (own == NULL)
        return NULL;
    if (page == NULL) {
        memset(own->bytes, 0, sizeof(own->bytes));
        memset(own->known, 0, sizeof(own->known));
    } else {
        memcpy(own->bytes, page->bytes, sizeof(own->bytes));
        memcpy(own->known, page->known, sizeof(own->known));
        page->references--;
    }
    return state->pages[index] = own;
}

// The page of size bytes at an address of the variables or of the memory of the game, and their offset in it. False if
// they aren't all in one
static inline bool FindPage(const Machine* machine, uint32_t address, uint32_t size, uint32_t* index, uint32_t* offset) {
    uint32_t at = address - VM_VARIABLES_BASE;
    if (at < machine->variableSize) {
        *index = at / VM_PAGE_SIZE;
        *offset = at % VM_PAGE_SIZE;
        return machine->variableSize - at >= size && *offset + size <= VM_PAGE_SIZE;
    }
    at = address - VM_GAME_BASE;
    *index = machine->variablePages + at / VM_PAGE_SIZE;
    *offset = at % VM_PAGE_SIZE;
    return at < VM_GAME_SIZE && VM_GAME_SIZE - at >= size && *offset + size <= VM_PAGE_SIZE;
}

// The writes to the program

static void ReleaseOverlay(Overlay* overlay) {
    if (overlay == NULL || --overlay->references > 0)
        return;
    free(overlay->addresses);
    free(overlay->bytes);
    free(overlay);
}

// A new one with the bytes of another one (NULL: none) and room for more. NULL on memory error
static Overlay* CopyOverlay(const Overlay* source) {
    Overlay* overlay = calloc(1, sizeof(Overlay));
    if (overlay == NULL)
        return NULL;
    overlay->references = 1;
    overlay->count = source != NULL ? source->count : 0;
    overlay->capacity = overlay->count + 64;
    overlay->addresses = malloc(overlay->capacity * sizeof(uint32_t));
    overlay->bytes = malloc((size_t)overlay->capacity * 2);
    if (overlay->addresses == NULL || overlay->bytes == NULL) {
        ReleaseOverlay(overlay);
        return NULL;
    }
    if (source != NULL) {
        memcpy(overlay->addresses, source->addresses, source->count * sizeof(uint32_t));
        memcpy(overlay->bytes, source->bytes, (size_t)source->count * 2);
    }
    return overlay;
}

// Writes a byte of the program. Returns false on memory error
static bool WriteOverlay(State* state, uint32_t address, uint8_t byte, bool known) {
    if (state->overlay == NULL || state->overlay->references > 1) {
        Overlay* own = CopyOverlay(state->overlay);
        if (own == NULL)
            return false;
        ReleaseOverlay(state->overlay);
        state->overlay = own;
    }
    Overlay* overlay = state->overlay;
    overlay->hashed = false;
    uint32_t i = 0;
    while (i < overlay->count && overlay->addresses[i] != address)
        i++;
    if (i == overlay->capacity) {
        uint32_t capacity = overlay->capacity * 2;
        uint32_t* addresses = realloc(overlay->addresses, capacity * sizeof(uint32_t));
        if (addresses != NULL)
            overlay->addresses = addresses;
        uint8_t* bytes = realloc(overlay->bytes, (size_t)capacity * 2);
        if (bytes != NULL)
            overlay->bytes = bytes;
        if (addresses == NULL || bytes == NULL)
            return false;
        overlay->capacity = capacity;
    }
    if (i == overlay->count)
        overlay->addresses[overlay->count++] = address;
    overlay->bytes[i * 2] = byte;
    overlay->bytes[i * 2 + 1] = known;
    return true;
}

// Memory of the states

// machine: NULL for the state of a snapshot, of pageCount pages
static void FreeStatePages(Machine* machine, State* state, uint32_t pageCount) {
    if (state == NULL)
        return;
    if (!state->sharedPages && state->pages != NULL) {
        ReleasePages(machine, state->pages, pageCount);
        free(state->pages);
    }
    ReleaseOverlay(state->overlay);
    free(state->stack);
    free(state);
}

static void FreeState(Machine* machine, State* state) {
    FreeStatePages(machine, state, machine->pageCount);
}

// A path ended: its memory is kept for the next ones (only those that own their memory, out of a run with time)
static void RecycleState(Machine* machine, State* state) {
    if (state == NULL || machine->timeline != NULL || machine->spareCount == VM_SPARE_STATES) {
        FreeState(machine, state);
        return;
    }
    ReleasePages(machine, state->pages, machine->pageCount);
    ReleaseOverlay(state->overlay);
    state->overlay = NULL;  // Freed again by FreeState if the state isn't reused
    machine->spares[machine->spareCount++] = state;
}

// The memory of a machine that its runs don't return
static void FreeMachine(Machine* machine) {
    while (machine->spareCount > 0)
        FreeState(machine, machine->spares[--machine->spareCount]);
    while (machine->sparePageCount > 0)
        free(machine->sparePages[--machine->sparePageCount]);
    free(machine->decodedAt);
    free(machine->decoded);
}

// The stack of a state from an offset: its bytes from stackLow are kept, those below are 0 and unknown. Returns false on
// memory error
static bool LowerStack(State* state, uint32_t offset) {
    if (offset >= state->stackLow)
        return true;
    if (offset < state->stackBase) {
        // Room down to the offset, at least twice as much as before
        uint32_t size = VM_STACK_SIZE - state->stackBase;
        uint32_t base = (offset / VM_STACK_CHUNK) * VM_STACK_CHUNK;
        if (size * 2 < VM_STACK_SIZE && VM_STACK_SIZE - size * 2 < base)
            base = VM_STACK_SIZE - size * 2;
        uint8_t* stack = malloc((VM_STACK_SIZE - base) * 2);
        if (stack == NULL)
            return false;
        uint8_t* known = stack + (VM_STACK_SIZE - base);
        uint32_t used = VM_STACK_SIZE - state->stackLow;
        memcpy(stack + (state->stackLow - base), state->stack + (state->stackLow - state->stackBase), used);
        memcpy(known + (state->stackLow - base), state->stackKnown + (state->stackLow - state->stackBase), used);
        free(state->stack);
        state->stack = stack;
        state->stackKnown = known;
        state->stackBase = base;
    }
    memset(state->stack + (offset - state->stackBase), 0, state->stackLow - offset);
    memset(state->stackKnown + (offset - state->stackBase), 0, state->stackLow - offset);
    state->stackLow = offset;
    return true;
}

// A state whose memory is all 0 and unknown
static State* NewState(Machine* machine) {
    if (machine->spareCount > 0) {
        State* state = machine->spares[--machine->spareCount];
        Page** pages = state->pages;
        uint8_t* stack = state->stack;
        uint8_t* stackKnown = state->stackKnown;
        uint32_t stackBase = state->stackBase;
        memset(state, 0, offsetof(State, started));
        state->pages = pages;   // Empty (RecycleState)
        state->stack = stack;
        state->stackKnown = stackKnown;
        state->stackBase = stackBase;
        state->stackLow = VM_STACK_SIZE;
        return state;
    }
    State* state = calloc(1, sizeof(State));
    if (state == NULL)
        return NULL;
    state->pages = calloc(machine->pageCount, sizeof(Page*));
    state->stack = malloc(VM_STACK_CHUNK * 2);
    state->stackBase = VM_STACK_SIZE - VM_STACK_CHUNK;
    state->stackLow = VM_STACK_SIZE;
    if (state->pages == NULL || state->stack == NULL) {
        FreeState(machine, state);
        return NULL;
    }
    state->stackKnown = state->stack + VM_STACK_CHUNK;
    return state;
}

// Forgets the living threads killed (by their handle) or started by a function that returns (its fp and the functions
// that it called)
static void DropLiving(State* state, uint32_t handle, uint32_t fp) {
    uint32_t kept = 0;
    for (uint32_t i = 0; i < state->livingCount; i++) {
        const Started* started = &state->living[i];
        if ((handle != 0 && started->handle == handle) || (fp != 0 && started->fp <= fp))
            continue;
        state->living[kept++] = *started;
    }
    state->livingCount = kept;
}

static State* CopyState(Machine* machine, const State* source) {
    State* state = NewState(machine);
    if (state == NULL)
        return NULL;
    state->pc = source->pc;
    state->sp = source->sp;
    state->fp = source->fp;
    state->result = source->result;
    state->yielded = source->yielded;
    memcpy(state->path, source->path, sizeof(state->path));
    state->waitHash = source->waitHash;
    state->readCount = source->readCount;
    memcpy(state->reads, source->reads, sizeof(state->reads));
    state->waits = source->waits;
    state->startedCount = source->startedCount;
    memcpy(state->started, source->started, source->startedCount * sizeof(Started));
    state->livingCount = source->livingCount;
    state->playFrames = source->playFrames;
    memcpy(state->living, source->living, source->livingCount * sizeof(Started));
    if (machine->timeline == NULL)
        SharePages(state->pages, source->pages, machine->pageCount);
    else {
        // The state of a snapshot, which other threads can read: its pages aren't touched
        for (uint32_t i = 0; i < machine->pageCount; i++) {
            if (source->pages[i] == NULL)
                continue;
            Page* page = NewPage(machine);
            if (page == NULL) {
                FreeState(machine, state);
                return NULL;
            }
            memcpy(page->bytes, source->pages[i]->bytes, sizeof(page->bytes));
            memcpy(page->known, source->pages[i]->known, sizeof(page->known));
            state->pages[i] = page;
        }
    }
    // The stack above sp: below it, the values are not used before they are written (they are left unknown)
    uint32_t used = source->sp >= VM_STACK_BASE && source->sp <= VM_STACK_BASE + VM_STACK_SIZE ? source->sp - VM_STACK_BASE : 0;
    uint32_t low = used > source->stackLow ? used : source->stackLow;
    if (!LowerStack(state, low)) {
        FreeState(machine, state);
        return NULL;
    }
    memcpy(state->stack + (low - state->stackBase), source->stack + (low - source->stackBase), VM_STACK_SIZE - low);
    memcpy(state->stackKnown + (low - state->stackBase), source->stackKnown + (low - source->stackBase), VM_STACK_SIZE - low);
    if (source->overlay != NULL && machine->timeline == NULL) {
        state->overlay = source->overlay;
        state->overlay->references++;
    } else if (source->overlay != NULL) {
        state->overlay = CopyOverlay(source->overlay);  // Of a snapshot, as its pages
        if (state->overlay == NULL) {
            FreeState(machine, state);
            return NULL;
        }
    }
    return state;
}

// A byte of the memory, false if the address isn't one of the program, of its variables or of the stack
static bool ReadByte(const Machine* machine, const State* state, uint32_t address, uint8_t* byte, bool* known) {
    if (address >= VM_STACK_BASE && address < VM_STACK_BASE + VM_STACK_SIZE) {
        uint32_t offset = address - VM_STACK_BASE;
        bool used = offset >= state->stackLow;
        *byte = used ? state->stack[offset - state->stackBase] : 0;
        *known = used && state->stackKnown[offset - state->stackBase] != 0;
        return true;
    }
    uint32_t index, offset;
    if (FindPage(machine, address, 1, &index, &offset)) {
        const Page* page = state->pages[index];
        *byte = page != NULL ? page->bytes[offset] : 0;
        *known = page != NULL && page->known[offset] != 0;
        return true;
    }
    if (address >= VM_PROGRAM_BASE && address < VM_PROGRAM_BASE + machine->programSize) {
        const Overlay* overlay = state->overlay;
        for (uint32_t i = 0; overlay != NULL && i < overlay->count; i++) {
            if (overlay->addresses[i] == address) {
                *byte = overlay->bytes[i * 2];
                *known = overlay->bytes[i * 2 + 1] != 0;
                return true;
            }
        }
        *byte = machine->program->scn->data[address - VM_PROGRAM_BASE];
        *known = true;
        return true;
    }
    return false;
}

static bool WriteByte(Machine* machine, State* state, uint32_t address, uint8_t byte, bool known) {
    if (address >= VM_STACK_BASE && address < VM_STACK_BASE + VM_STACK_SIZE) {
        uint32_t offset = address - VM_STACK_BASE;
        if (offset < state->stackLow && !LowerStack(state, offset))
            return false;
        state->stack[offset - state->stackBase] = byte;
        state->stackKnown[offset - state->stackBase] = known;
        return true;
    }
    uint32_t index, offset;
    if (FindPage(machine, address, 1, &index, &offset)) {
        Page* page = WritePage(machine, state, index);
        if (page == NULL)
            return false;
        page->bytes[offset] = byte;
        page->known[offset] = known;
        return true;
    }
    if (address >= VM_PROGRAM_BASE && address < VM_PROGRAM_BASE + machine->programSize)
        return WriteOverlay(state, address, byte, known);
    return false;
}

// The known flags (0 or 1) of the bytes of a value of 1, 2 or 4 bytes, all known
#define KNOWN_1 0x01u
#define KNOWN_2 0x0101u
#define KNOWN_4 0x01010101u

// A value from its bytes and their known flags
VM_INLINE Value GetValue(const uint8_t* bytes, const uint8_t* known, uint32_t size) {
    if (size == 4) {
        uint32_t value, flags;
        memcpy(&value, bytes, 4);
        memcpy(&flags, known, 4);
        return flags == KNOWN_4 ? (Value) { value, true } : g_unknown;
    }
    if (size == 2) {
        int16_t value;
        uint16_t flags;
        memcpy(&value, bytes, 2);
        memcpy(&flags, known, 2);
        return flags == KNOWN_2 ? (Value) { (uint32_t)(int32_t)value, true } : g_unknown;
    }
    return known[0] ? (Value) { (uint32_t)(int32_t)(int8_t)bytes[0], true } : g_unknown;
}

VM_INLINE void SetValue(uint8_t* bytes, uint8_t* known, uint32_t size, Value value) {
    if (size == 4) {
        uint32_t flags = value.known ? KNOWN_4 : 0;
        memcpy(bytes, &value.value, 4);
        memcpy(known, &flags, 4);
        return;
    }
    for (uint32_t i = 0; i < size; i++) {
        bytes[i] = (uint8_t)(value.value >> (i * 8));
        known[i] = value.known;
    }
}

// A value of 1, 2 or 4 bytes (little-endian; the bytes and halfwords are signed). Unknown if the address isn't valid
static Value Load(const Machine* machine, const State* state, Value address, uint32_t size) {
    if (!address.known)
        return g_unknown;
    uint32_t offset = address.value - VM_STACK_BASE, index;
    if (offset <= VM_STACK_SIZE - size && offset >= state->stackLow)
        return GetValue(state->stack + (offset - state->stackBase), state->stackKnown + (offset - state->stackBase), size);
    if (FindPage(machine, address.value, size, &index, &offset)) {
        const Page* page = state->pages[index];
        return page != NULL ? GetValue(page->bytes + offset, page->known + offset, size) : g_unknown;
    }
    uint8_t bytes[4] = { 0 }, known[4] = { 0 };
    for (uint32_t i = 0; i < size; i++) {
        bool byteKnown;
        if (!ReadByte(machine, state, address.value + i, &bytes[i], &byteKnown))
            return g_unknown;
        known[i] = byteKnown;
    }
    return GetValue(bytes, known, size);
}

// Notes a read of the variables since the last yield (VM_Environment.releaseWaits)
static void NoteRead(const Machine* machine, State* state, Value address, uint32_t size) {
    if (machine->timeline != NULL || machine->environment == NULL || !machine->environment->releaseWaits ||
        !address.known || address.value < VM_VARIABLES_BASE || address.value >= VM_VARIABLES_BASE + machine->variableSize)
        return;
    if (state->readCount < VM_WAIT_READS)
        state->reads[state->readCount] = (address.value - VM_VARIABLES_BASE) | size << 24;
    state->readCount++;
}

// Returns false if the address is known but not valid. A write to an unknown address is lost
static bool Store(Machine* machine, State* state, Value address, uint32_t size, Value value) {
    if (!address.known)
        return true;
    uint32_t offset = address.value - VM_STACK_BASE, index;
    if (offset <= VM_STACK_SIZE - size) {
        if (offset < state->stackLow && !LowerStack(state, offset))
            return false;
        SetValue(state->stack + (offset - state->stackBase), state->stackKnown + (offset - state->stackBase), size, value);
        return true;
    }
    if (FindPage(machine, address.value, size, &index, &offset)) {
        Page* page = WritePage(machine, state, index);
        if (page == NULL)
            return false;
        SetValue(page->bytes + offset, page->known + offset, size, value);
        return true;
    }
    for (uint32_t i = 0; i < size; i++) {
        if (!WriteByte(machine, state, address.value + i, (uint8_t)(value.value >> (i * 8)), value.known))
            return false;
    }
    return true;
}

// Out of the part of the stack used, or of the stack
static bool PushBelow(Machine* machine, State* state, Value value) {
    return state->sp >= VM_STACK_BASE && Store(machine, state, (Value) { state->sp, true }, 4, value);
}

VM_INLINE bool Push(Machine* machine, State* state, Value value) {
    state->sp -= 4;
    uint32_t offset = state->sp - VM_STACK_BASE;
    if (offset > VM_STACK_SIZE - 4 || offset < state->stackLow)
        return PushBelow(machine, state, value);
    offset -= state->stackBase;
    SetValue(state->stack + offset, state->stackKnown + offset, 4, value);
    return true;
}

VM_INLINE Value Pop(const Machine* machine, State* state) {
    uint32_t offset = state->sp - VM_STACK_BASE;
    Value value;
    if (offset > VM_STACK_SIZE - 4 || offset < state->stackLow)
        value = Load(machine, state, (Value) { state->sp, true }, 4);
    else
        value = GetValue(state->stack + (offset - state->stackBase), state->stackKnown + (offset - state->stackBase), 4);
    state->sp += 4;
    return value;
}

// Bytes of the memory of the game, all known. Returns false if one isn't
static bool ReadGame(Page* const* game, uint32_t address, uint32_t size, void* bytes) {
    if (address < VM_GAME_BASE || size > VM_GAME_SIZE || address - VM_GAME_BASE > VM_GAME_SIZE - size)
        return false;
    uint8_t* to = bytes;
    for (uint32_t at = address - VM_GAME_BASE; size > 0;) {
        const Page* page = game[at / VM_PAGE_SIZE];
        uint32_t offset = at % VM_PAGE_SIZE, count = VM_PAGE_SIZE - offset < size ? VM_PAGE_SIZE - offset : size;
        if (page == NULL || memchr(page->known + offset, 0, count) != NULL)
            return false;
        memcpy(to, page->bytes + offset, count);
        to += count;
        at += count;
        size -= count;
    }
    return true;
}

// Hashes: by words of 8 bytes, each one mixed as the finalizer of MurmurHash3, in 4 independent lanes if there are at least
// 32 bytes; FNV-1a over the bytes left

#define HASH_PRIME 0x100000001B3ULL

static uint64_t HashWord(uint64_t hash, uint64_t word) {
    hash ^= word;
    hash ^= hash >> 33;
    hash *= 0xFF51AFD7ED558CCDULL;
    hash ^= hash >> 33;
    hash *= 0xC4CEB9FE1A85EC53ULL;
    return hash ^ (hash >> 33);
}

static uint64_t Hash(uint64_t hash, const void* data, size_t size) {
    const uint8_t* bytes = data;
    size_t i = 0;
    if (size >= 32) {
        uint64_t lanes[4] = { hash, hash ^ 0x9E3779B97F4A7C15ULL, hash ^ 0xC2B2AE3D27D4EB4FULL, hash ^ 0x165667B19E3779F9ULL };
        for (; i + 32 <= size; i += 32) {
            uint64_t words[4];
            memcpy(words, bytes + i, sizeof(words));
            for (int l = 0; l < 4; l++)
                lanes[l] = HashWord(lanes[l], words[l]);
        }
        for (int l = 0; l < 4; l++)
            hash = HashWord(hash, lanes[l]);
    }
    for (; i + 8 <= size; i += 8) {
        uint64_t word;
        memcpy(&word, bytes + i, sizeof(word));
        hash = HashWord(hash, word);
    }
    for (; i < size; i++)
        hash = (hash ^ bytes[i]) * HASH_PRIME;
    return hash;
}

// The hash of a page, 0 if its bytes are all 0 and unknown, as those of no page
static uint64_t PageHash(Page* page) {
    if (page == NULL)
        return 0;
    if (!page->hashed) {
        uint64_t any = 0;
        for (uint32_t i = 0; i < VM_PAGE_SIZE; i += 8) {
            uint64_t words[2];
            memcpy(&words[0], page->bytes + i, 8);
            memcpy(&words[1], page->known + i, 8);
            any |= words[0] | words[1];
        }
        page->hash = any == 0 ? 0 : Hash(Hash(0xCBF29CE484222325ULL, page->bytes, sizeof(page->bytes)), page->known,
            sizeof(page->known));
        page->hashed = true;
    }
    return page->hash;
}

// A value by its fields: the padding of the structure is not set
static uint64_t HashValue(uint64_t hash, Value value) {
    hash = Hash(hash, &value.value, sizeof(value.value));
    return Hash(hash, &value.known, sizeof(value.known));
}

static uint64_t StateHash(Machine* machine, State* state) {
    uint64_t hash = 0xCBF29CE484222325ULL;
    hash = Hash(hash, &state->pc, sizeof(state->pc));
    hash = Hash(hash, &state->sp, sizeof(state->sp));
    hash = Hash(hash, &state->fp, sizeof(state->fp));
    hash = HashValue(hash, state->result);
    if (machine->environment != NULL) {
        hash = Hash(hash, &state->yielded, sizeof(state->yielded));
        hash = Hash(hash, state->path, sizeof(state->path));
    }
    uint64_t pages = 0;
    for (uint32_t i = 0; i < machine->pageCount; i++) {
        uint64_t page = PageHash(state->pages[i]);
        if (page != 0)
            pages += HashWord(page, i);
    }
    hash = HashWord(hash, pages);
    if (state->sp >= VM_STACK_BASE && state->sp < VM_STACK_BASE + VM_STACK_SIZE) {
        uint32_t used = state->sp - VM_STACK_BASE;
        if (!LowerStack(state, used))   // The same hash whatever stackLow
            machine->ok = false;
        else {
            hash = Hash(hash, state->stack + (used - state->stackBase), VM_STACK_SIZE - used);
            hash = Hash(hash, state->stackKnown + (used - state->stackBase), VM_STACK_SIZE - used);
        }
    }
    Overlay* overlay = state->overlay;
    if (overlay == NULL)
        return hash;
    if (!overlay->hashed) {
        overlay->hash = Hash(0xCBF29CE484222325ULL, overlay->addresses, overlay->count * sizeof(uint32_t));
        overlay->hash = Hash(overlay->hash, overlay->bytes, (size_t)overlay->count * 2);
        overlay->hashed = true;
    }
    return HashWord(hash, overlay->hash);
}

// Adds a hash to a set (open addressing, 0 is empty). Returns false if it was already there, or on memory error (ok)
static bool AddHash(Machine* machine, uint64_t** table, uint32_t* count, uint32_t* size, uint64_t hash) {
    hash |= 1;
    if ((*count + 1) * 2 > *size) {
        uint32_t newSize = *size == 0 ? 1024 : *size * 2;
        uint64_t* grown = calloc(newSize, sizeof(uint64_t));
        if (grown == NULL) {
            machine->ok = false;
            return false;
        }
        for (uint32_t i = 0; i < *size; i++) {
            if ((*table)[i] == 0)
                continue;
            uint32_t j = (uint32_t)((*table)[i] % newSize);
            while (grown[j] != 0)
                j = (j + 1) % newSize;
            grown[j] = (*table)[i];
        }
        free(*table);
        *table = grown;
        *size = newSize;
    }
    uint32_t i = (uint32_t)(hash % *size);
    while ((*table)[i] != 0) {
        if ((*table)[i] == hash)
            return false;
        i = (i + 1) % *size;
    }
    (*table)[i] = hash;
    (*count)++;
    return true;
}

// The calls

static uint64_t CallHash(const VM_Call* call) {
    uint64_t hash = 0xCBF29CE484222325ULL;
    hash = Hash(hash, &call->address, sizeof(call->address));
    hash = Hash(hash, &call->count, sizeof(call->count));
    hash = Hash(hash, &call->known, sizeof(call->known));
    return Hash(hash, call->values, sizeof(call->values));
}

static bool SameCall(const VM_Call* a, const VM_Call* b) {
    return a->address == b->address && a->id == b->id && a->count == b->count && a->known == b->known &&
        memcmp(a->values, b->values, sizeof(a->values)) == 0;
}

static void AddCall(Machine* machine, const VM_Call* call) {
    VM_Result* result = machine->result;
    if ((result->callCount + 1) * 2 > machine->callTableSize) {
        uint32_t size = machine->callTableSize == 0 ? 1024 : machine->callTableSize * 2;
        uint32_t* table = calloc(size, sizeof(uint32_t));
        if (table == NULL) {
            machine->ok = false;
            return;
        }
        for (uint32_t c = 0; c < result->callCount; c++) {
            uint32_t i = (uint32_t)(CallHash(&result->calls[c]) % size);
            while (table[i] != 0)
                i = (i + 1) % size;
            table[i] = c + 1;
        }
        free(machine->callTable);
        machine->callTable = table;
        machine->callTableSize = size;
    }
    uint32_t i = (uint32_t)(CallHash(call) % machine->callTableSize);
    while (machine->callTable[i] != 0) {
        if (SameCall(&result->calls[machine->callTable[i] - 1], call))
            return;
        i = (i + 1) % machine->callTableSize;
    }
    if (result->callCount == machine->callCapacity) {
        uint32_t capacity = machine->callCapacity == 0 ? 256 : machine->callCapacity * 2;
        VM_Call* calls = realloc(result->calls, capacity * sizeof(VM_Call));
        if (calls == NULL) {
            machine->ok = false;
            return;
        }
        result->calls = calls;
        machine->callCapacity = capacity;
    }
    result->calls[result->callCount] = *call;
    machine->callTable[i] = ++result->callCount;
}

// A thread started by the program, once per function and arguments (with the variables and the memory of the game of the
// first start: the memory of the game is shared by the threads of the game, e.g. the state of the map, which the thread
// of the QTE battle of scene/03/mend that plays seqdata1.bin of CHAIAUTH finds as the program left it), from a state.
// game false: without its memory of the game
static void AddRoot(Machine* machine, uint32_t function, uint32_t count, const Value* arguments, const State* state, bool game) {
    if (machine->rootCount == VM_MAX_THREADS)
        return;
    Root root = { function, count < VM_MAX_ARGUMENTS ? count : VM_MAX_ARGUMENTS, { { 0 } }, NULL };
    for (uint32_t i = 0; i < root.count; i++)
        root.arguments[i] = arguments[i].known ? arguments[i] : g_unknown;
    uint64_t hash = Hash(0xCBF29CE484222325ULL, &root.function, sizeof(root.function));
    hash = Hash(hash, &root.count, sizeof(root.count));
    for (uint32_t i = 0; i < VM_MAX_ARGUMENTS; i++)
        hash = HashValue(hash, root.arguments[i]);
    for (uint32_t r = 0; r < machine->rootCount; r++) {
        if (machine->rootHashes[r] == hash)
            return;
    }
    root.pages = calloc(machine->pageCount, sizeof(Page*));
    if (root.pages == NULL) {
        machine->ok = false;
        return;
    }
    SharePages(root.pages, state->pages, game ? machine->pageCount : machine->variablePages);
    machine->rootHashes[machine->rootCount] = hash;
    machine->roots[machine->rootCount++] = root;
}

// Execution

static Value Known(uint32_t value) {
    return (Value) { value, true };
}

static uint32_t FloatBits(float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

// The operators 0x88 to 0xA6 on known values. Returns false if the result isn't defined (a division by 0)
static bool Operate(uint8_t byte, uint32_t a, uint32_t b, uint32_t* result) {
    int32_t x = (int32_t)a, y = (int32_t)b;
    float f = Bytes_FloatFromBits(a), g = Bytes_FloatFromBits(b);
    switch (byte) {
    case 0x88: *result = x == y ? 0xFFFFFFFF : 0; return true;
    case 0x89: *result = x != y ? 0xFFFFFFFF : 0; return true;
    case 0x8A: *result = x < y ? 0xFFFFFFFF : 0; return true;
    case 0x8B: *result = x <= y ? 0xFFFFFFFF : 0; return true;
    case 0x8C: *result = x > y ? 0xFFFFFFFF : 0; return true;
    case 0x8D: *result = x >= y ? 0xFFFFFFFF : 0; return true;
    case 0x8F: *result = a & b; return true;
    case 0x90: *result = a | b; return true;
    case 0x91: *result = a ^ b; return true;
    case 0x92: *result = a + b; return true;
    case 0x93: *result = a - b; return true;
    case 0x94: *result = (uint32_t)((int64_t)x * y); return true;
    case 0x95: if (y == 0 || (x == INT32_MIN && y == -1)) return false; *result = (uint32_t)(x / y); return true;
    case 0x96: if (y == 0 || (x == INT32_MIN && y == -1)) return false; *result = (uint32_t)(x % y); return true;
    case 0x97: *result = (b & 31) == b ? a << b : 0; return true;
    case 0x98: *result = (uint32_t)(x >> (b < 31 ? b : 31)); return true;
    case 0x9F: *result = f < g ? 0xFFFFFFFF : 0; return true;
    case 0xA0: *result = f <= g ? 0xFFFFFFFF : 0; return true;
    case 0xA1: *result = f > g ? 0xFFFFFFFF : 0; return true;
    case 0xA2: *result = f >= g ? 0xFFFFFFFF : 0; return true;
    case 0xA3: *result = FloatBits(f + g); return true;
    case 0xA4: *result = FloatBits(f - g); return true;
    case 0xA5: *result = FloatBits(f * g); return true;
    case 0xA6: *result = FloatBits(f / g); return true;
    default: return false;
    }
}

static bool IsBinary(uint8_t byte) {
    return (byte >= 0x88 && byte <= 0x8D) || (byte >= 0x8F && byte <= 0x98) || (byte >= 0x9F && byte <= 0xA6);
}

// What the environment knows of a call: its result, and the memory written by the game
static Value Answer(Machine* machine, State* state, const VM_Call* call) {
    const VM_Environment* environment = machine->environment;
    if (environment == NULL || environment->call == NULL)
        return g_unknown;
    VM_Answer answer;
    memset(&answer, 0, sizeof(answer));
    VM_Memory memory = { machine, state };
    environment->call(environment->context, call, state->yielded, state->path, &memory, &answer);
    uint32_t size = answer.size < VM_ANSWER_BYTES ? answer.size : VM_ANSWER_BYTES;
    for (uint32_t i = 0; i < size; i++)
        WriteByte(machine, state, answer.address + i, answer.bytes[i], (answer.knownBytes >> i) & 1);
    for (uint32_t i = 0; i < state->livingCount; i++)
        state->living[i].frames += answer.frames;
    if (answer.frames > 0)
        state->playFrames = answer.frames;
    return answer.known ? Known(answer.value) : g_unknown;
}

// The path sees the end of the cutscene that it plays (Cutscene(-1), or it plays another one): the threads started for it
// have run during it, and aren't those of the next one (e.g. those of the lines of the song of scene/03/nbik, one after
// each call that plays a cutscene)
static void EndPlay(State* state) {
    if (state->playFrames == 0)
        return;
    for (uint32_t i = 0; i < state->livingCount; i++) {
        Started* started = &state->living[i];
        if (started->during)
            started->frames += state->playFrames;
        started->last = started->during;
        started->during = false;
    }
    state->startedCount = 0;
    state->playFrames = 0;
}

// The environment is told when a path settles: it yields for the first time, or ends its thread
static void Settle(Machine* machine, State* state) {
    const VM_Environment* environment = machine->environment;
    if (state->yielded)
        return;
    state->yielded = true;
    if (environment != NULL && environment->settled != NULL) {
        VM_Memory memory = { machine, state };
        environment->settled(environment->context, machine->thread, state->path, &memory);
    }
}

static State* NewThread(Machine* machine, uint32_t function, uint32_t count, const Value* arguments, Page* const* pages);

// Adds a thread to a run with time, just after another one in the list in which they run each frame, as the game does
// with the thread that starts it (0x0C0BAE46 of 1ST_READ.BIN): of those started by the same one, the last runs first
static uint32_t AddThread(Timeline* timeline, State* thread, uint32_t after) {
    uint32_t index = timeline->count++;
    timeline->threads[index] = thread;
    if (index > 0) {
        timeline->next[index] = timeline->next[after];
        timeline->next[after] = index;
    }
    return index;
}

// A call to the game in a run with time: the threads are started and ended, the environment answers the other calls
static Value TimedGameCall(Machine* machine, State* state, const VM_Call* call, const Value* arguments) {
    const BC_Program* program = machine->program;
    Timeline* timeline = machine->timeline;
    if (!timeline->started && timeline->current == 0 && call->address == timeline->start)
        timeline->started = true;
    if (call->id == SCNGAME_START_THREAD) {
        if (call->count < 2 || !arguments[0].known || !arguments[1].known || timeline->count == VM_TIMED_THREADS ||
            arguments[0].value < VM_PROGRAM_BASE + program->scn->header.codeStart ||
            arguments[0].value >= VM_PROGRAM_BASE + program->codeEnd)
            return g_unknown;
        uint32_t count = arguments[1].value < call->count - 2 ? arguments[1].value : call->count - 2;
        State* thread = NewThread(machine, arguments[0].value - VM_PROGRAM_BASE, count, arguments + 2, NULL);
        if (thread == NULL)
            return g_unknown;
        thread->wake = timeline->frame;
        return Known(AddThread(timeline, thread, timeline->current) + 1);
    }
    if (call->id == SCNGAME_KILL_THREAD) {
        if (call->count < 1 || !arguments[0].known)
            return g_unknown;
        // A thread started by the path of the snapshot before its call: those started again from it
        if (arguments[0].value & VM_THREAD_HANDLE) {
            bool running = false;
            for (uint32_t t = 0; t < timeline->count; t++) {
                if (timeline->handles[t] == arguments[0].value) {
                    running |= timeline->threads[t]->status != THREAD_ENDED;
                    timeline->threads[t]->status = THREAD_ENDED;
                }
            }
            return Known(running);
        }
        uint32_t index = arguments[0].value == 0 ? timeline->current : arguments[0].value - 1;
        if (index >= timeline->count)
            return Known(0);
        bool running = timeline->threads[index]->status != THREAD_ENDED;
        timeline->threads[index]->status = THREAD_ENDED;
        return Known(running);
    }
    const VM_TimedEnvironment* environment = timeline->environment;
    if (environment == NULL || environment->call == NULL || (timeline->ahead > 0 && environment->callBefore == NULL))
        return g_unknown;
    VM_Answer answer;
    memset(&answer, 0, sizeof(answer));
    VM_Memory memory = { machine, state };
    if (timeline->ahead > 0)
        environment->callBefore(environment->context, timeline->ahead - timeline->frame, call, &memory, &answer);
    else
        environment->call(environment->context, timeline->frame, timeline->current, call, &memory, &answer);
    uint32_t size = answer.size < VM_ANSWER_BYTES ? answer.size : VM_ANSWER_BYTES;
    for (uint32_t i = 0; i < size; i++)
        WriteByte(machine, state, answer.address + i, answer.bytes[i], (answer.knownBytes >> i) & 1);
    return answer.known ? Known(answer.value) : g_unknown;
}

// An instruction not run yet: decodes it. NULL if it isn't one, or on memory error (ok)
static const Decoded* DecodeNew(Machine* machine, uint32_t pc) {
    const BC_Program* program = machine->program;
    if (machine->decodedCount == machine->decodedCapacity) {
        uint32_t capacity = machine->decodedCapacity == 0 ? 1024 : machine->decodedCapacity * 2;
        Decoded* grown = realloc(machine->decoded, capacity * sizeof(Decoded));
        if (grown == NULL) {
            machine->ok = false;
            return NULL;
        }
        machine->decoded = grown;
        machine->decodedCapacity = capacity;
    }
    Decoded* decoded = &machine->decoded[machine->decodedCount];
    const uint8_t* data = program->scn->data;
    BC_Instruction next;
    if (pc < program->scn->header.codeStart || !BC_Decode(data, program->codeEnd, pc, &decoded->ins))
        return NULL;
    decoded->arguments = 0;
    if ((decoded->ins.kind == BC_GAME || decoded->ins.kind == BC_SERVICE30) &&
        BC_Decode(data, program->codeEnd, pc + decoded->ins.size, &next) && next.kind == BC_STACK && next.operand > 0 &&
        next.operand % 4 == 0)
        decoded->arguments = (uint32_t)next.operand / 4;
    machine->decodedAt[pc] = ++machine->decodedCount;
    return decoded;
}

// The instruction at an offset of the program, decoded once
VM_INLINE const Decoded* Decode(Machine* machine, uint32_t pc) {
    if (pc >= machine->program->codeEnd)
        return NULL;
    uint32_t index = machine->decodedAt[pc];
    return index != 0 ? &machine->decoded[index - 1] : DecodeNew(machine, pc);
}

// The call of an instruction: its arguments are the values on the stack
static VM_Call ReadCall(Machine* machine, State* state, const Decoded* decoded, Value arguments[VM_MAX_ARGUMENTS]) {
    uint32_t count = decoded->arguments;
    VM_Call call;
    memset(&call, 0, sizeof(call));
    call.address = state->pc;
    call.id = decoded->ins.operand;
    call.count = count < VM_MAX_ARGUMENTS ? count : VM_MAX_ARGUMENTS;
    for (uint32_t i = 0; i < call.count; i++) {
        arguments[i] = Load(machine, state, Known(state->sp + 4 * i), 4);
        if (arguments[i].known) {
            call.values[i] = arguments[i].value;
            call.known |= (uint16_t)(1u << i);
        }
    }
    return call;
}

// A call to a service of ctx[0x30]: only told to the environment
static void ServiceCall(Machine* machine, State* state, const Decoded* decoded) {
    const VM_Environment* environment = machine->timeline == NULL ? machine->environment : NULL;
    const VM_TimedEnvironment* timed = machine->timeline != NULL && !machine->timeline->ahead ? machine->timeline->environment : NULL;
    if ((environment == NULL || environment->service == NULL) && (timed == NULL || timed->service == NULL))
        return;
    Value arguments[VM_MAX_ARGUMENTS];
    VM_Call call = ReadCall(machine, state, decoded, arguments);
    VM_Memory memory = { machine, state };
    if (timed != NULL)
        timed->service(timed->context, &call, &memory);
    else
        environment->service(environment->context, &call, &memory);
}

// A call to the game. Returns its result
static Value GameCall(Machine* machine, State* state, const Decoded* decoded) {
    const BC_Program* program = machine->program;
    Value arguments[VM_MAX_ARGUMENTS];
    VM_Call call = ReadCall(machine, state, decoded, arguments);
    if (machine->timeline != NULL)
        return TimedGameCall(machine, state, &call, arguments);
    const VM_Environment* environment = machine->environment;
    if (environment != NULL && environment->capture != NULL && environment->capture(environment->context, &call, state->path)) {
        machine->captured = CopyState(machine, state);
        machine->ok = machine->captured != NULL;
        machine->stop = true;
        return g_unknown;
    }
    if (call.known != 0)
        AddCall(machine, &call);
    // The threads started for a cutscene are those after the call that plays the one before
    if (call.id == SCNGAME_CUTSCENE && call.count >= 1 && arguments[0].known && (int32_t)arguments[0].value >= -1) {
        EndPlay(state);
        if ((int32_t)arguments[0].value >= 0)
            state->startedCount = 0;
    }
    // A thread: the function (an address of the code) and its arguments
    if (call.id == SCNGAME_START_THREAD && call.count >= 2 && arguments[0].known && arguments[1].known &&
        arguments[0].value >= VM_PROGRAM_BASE + program->scn->header.codeStart &&
        arguments[0].value < VM_PROGRAM_BASE + program->codeEnd) {
        uint32_t threadArguments = arguments[1].value < call.count - 2 ? arguments[1].value : call.count - 2;
        AddRoot(machine, arguments[0].value - VM_PROGRAM_BASE, threadArguments, arguments + 2, state, true);
        uint32_t handle = VM_THREAD_HANDLE | call.address;
        Started started = { .function = arguments[0].value - VM_PROGRAM_BASE, .count = threadArguments, .handle = handle,
            .fp = state->fp, .during = state->playFrames > 0 };
        memcpy(started.arguments, arguments + 2, threadArguments * sizeof(Value));
        if (state->startedCount < VM_STARTED_THREADS)
            state->started[state->startedCount++] = started;
        if (state->livingCount == VM_LIVING_THREADS)
            memmove(state->living, state->living + 1, --state->livingCount * sizeof(Started));
        state->living[state->livingCount++] = started;
        Value answer = Answer(machine, state, &call);
        return answer.known ? answer : Known(handle);
    }
    if (call.id == SCNGAME_KILL_THREAD && call.count >= 1 && arguments[0].known)
        DropLiving(state, arguments[0].value, 0);
    return Answer(machine, state, &call);
}

// The path can't get to what the environment looks for from an offset of the code: nor after the returns of its stack
static bool Hopeless(const Machine* machine, const State* state, const uint32_t* distances, uint32_t pc) {
    uint32_t codeEnd = machine->program->codeEnd;
    if (pc >= codeEnd || distances[pc] < VM_DISTANCE_RETURN)
        return false;
    uint32_t fp = state->fp;
    for (uint32_t depth = 0; fp != 0 && depth < 256; depth++) {
        Value saved = Load(machine, state, Known(fp), 4);
        Value back = Load(machine, state, Known(fp + 4), 4);
        if (!saved.known || !back.known)
            return false;
        if (back.value == 0 && saved.value == 0)
            return true;    // The end of the thread
        if (back.value >= codeEnd || distances[back.value] < VM_DISTANCE_RETURN)
            return false;
        fp = saved.value;
    }
    return fp == 0;
}

// A binary operator (IsBinary) on the two values of the stack. Returns false on a stack error
static bool RunBinary(Machine* machine, State* state, uint8_t byte) {
    Value b = Pop(machine, state);
    Value a = Pop(machine, state);
    Value value = g_unknown;
    if (a.known && b.known && Operate(byte, a.value, b.value, &value.value))
        value.known = true;
    // Known whatever the other operand (VM_Environment.knownOperands)
    else if (machine->environment != NULL && machine->environment->knownOperands && (byte == 0x8F || byte == 0x94) &&
        ((a.known && a.value == 0) || (b.known && b.value == 0)))
        value = Known(0);
    else if (machine->environment != NULL && machine->environment->knownOperands && byte == 0x90 &&
        ((a.known && a.value == 0xFFFFFFFF) || (b.known && b.value == 0xFFFFFFFF)))
        value = Known(0xFFFFFFFF);
    return Push(machine, state, value);
}

// The operator of a byte (BC_OPERATOR): the result register, the reads and writes of the memory, the unary and the
// binary operators. Returns false on a stack error
static bool RunOperator(Machine* machine, State* state, uint8_t byte) {
    if (IsBinary(byte))
        return RunBinary(machine, state, byte);
    if (byte == 0x80) {
        state->result = Pop(machine, state);
        return true;
    }
    if (byte == 0x81)
        return Push(machine, state, state->result);
    if (byte >= 0x82 && byte <= 0x84) {
        Value address = Pop(machine, state);
        NoteRead(machine, state, address, byte == 0x82 ? 1 : byte == 0x83 ? 2 : 4);
        return Push(machine, state, Load(machine, state, address, byte == 0x82 ? 1 : byte == 0x83 ? 2 : 4));
    }
    if (byte >= 0x85 && byte <= 0x87) {
        Value value = Pop(machine, state);
        Value address = Pop(machine, state);
        uint32_t size = byte == 0x85 ? 1 : byte == 0x86 ? 2 : 4;
        bool ok = Store(machine, state, address, size, value);
        if (ok && size < 4 && value.known)
            value.value = size == 1 ? (uint32_t)(int32_t)(int8_t)value.value : (uint32_t)(int32_t)(int16_t)value.value;
        return ok && Push(machine, state, value);
    }
    if (byte == 0x8E || byte == 0x9D || byte == 0x9E) {
        Value value = Pop(machine, state);
        float f = Bytes_FloatFromBits(value.value);
        if (byte == 0x9E && value.known && (!isfinite(f) || f >= 2147483648.0f || f < -2147483648.0f))
            value = g_unknown;
        else if (value.known)
            value.value = byte == 0x8E ? ~value.value : byte == 0x9D ? FloatBits((float)(int32_t)value.value) :
                (uint32_t)(int32_t)f;
        return Push(machine, state, value);
    }
    return true;
}

// A branch if the result is 0 (BC_BRANCH_ZERO) to target, next being the following instruction: next is set to the way
// that the path follows. With an unknown result, as 0 in a run with time; else the path follows both ways, the other
// one in a copy of the state, unless one of them can't get to what the environment looks for. Returns false if the path
// stops
static bool RunBranchZero(Machine* machine, State* state, uint32_t target, uint32_t* next) {
    const BC_Program* program = machine->program;
    if (state->result.known) {
        if (state->result.value == 0)
            *next = target;
        return true;
    }
    if (machine->timeline != NULL) {
        *next = target;  // As 0
        return true;
    }
    // Both ways, if this state wasn't seen at a branch
    if (!AddHash(machine, &machine->seen, &machine->seenCount, &machine->seenSize, StateHash(machine, state)))
        return false;
    // The way followed first: the one closer to what the environment looks for
    const uint32_t* distances = machine->environment != NULL ? machine->environment->distances : NULL;
    bool zeroFirst = distances != NULL && target < program->codeEnd && *next < program->codeEnd &&
        distances[target] < distances[*next];
    bool zeroHopeless = distances != NULL && Hopeless(machine, state, distances, target);
    bool otherHopeless = distances != NULL && Hopeless(machine, state, distances, *next);
    if (zeroHopeless && otherHopeless)
        return false;
    if (zeroHopeless || otherHopeless) {
        // Only one way
        state->result = Known(zeroHopeless ? 1 : 0);
        if (!zeroHopeless)
            *next = target;
        return true;
    }
    if (machine->workCount < VM_MAX_STATES) {
        State* other = CopyState(machine, state);
        if (other == NULL) {
            machine->ok = false;
            return false;
        }
        other->pc = zeroFirst ? *next : target;
        other->result = Known(zeroFirst ? 1 : 0);
        machine->work[machine->workCount++] = other;
        machine->result->states++;
        if (zeroFirst) {
            state->result = Known(0);
            *next = target;
            return true;
        }
    }
    state->result = Known(1);
    return true;
}

// Makes size variables from an offset unknown
static void ForgetVariables(Machine* machine, State* state, uint32_t offset, uint32_t size) {
    uint32_t end = size < machine->variableSize - offset ? offset + size : machine->variableSize;
    while (offset < end) {
        uint32_t index = offset / VM_PAGE_SIZE, first = offset % VM_PAGE_SIZE;
        uint32_t count = VM_PAGE_SIZE - first < end - offset ? VM_PAGE_SIZE - first : end - offset;
        Page* page = state->pages[index] != NULL ? WritePage(machine, state, index) : NULL;
        if (page != NULL)
            memset(page->known + first, 0, count);
        offset += count;
    }
}

// Frames that a service that yields waits: the service 0 those of its argument, the first value of the stack
static uint32_t WaitFrames(Machine* machine, State* state, const BC_Instruction* ins) {
    if (ins->kind != BC_SERVICE2C || ins->operand != 0)
        return 1;
    Value wait = Load(machine, state, Known(state->sp), 4);
    return wait.known && wait.value >= 1 && wait.value <= 100000 ? wait.value : 1;
}

// The services that yield (BC_DATA_SERVICE, BC_SERVICE2C): the next frames. In a run with time the thread waits from
// next; else the path goes on, up to the waits of the environment. Returns false if the path stops
static bool RunWait(Machine* machine, State* state, const BC_Instruction* ins, uint32_t next) {
    Settle(machine, state);
    state->result = g_unknown;
    state->startedCount = 0;
    if (machine->timeline == NULL && machine->environment != NULL && machine->environment->maxWaits != 0 &&
        ++state->waits > machine->environment->maxWaits)
        return false;
    if (machine->timeline == NULL && machine->environment != NULL && machine->environment->releaseWaits) {
        // A wait that changes nothing: the other threads run meanwhile and change what it waits for, the
        // variables that it has read since its last wait (all of them if it has read too many)
        uint64_t hash = StateHash(machine, state);
        if (hash == state->waitHash && state->readCount > VM_WAIT_READS)
            ForgetVariables(machine, state, 0, machine->variableSize);
        else if (hash == state->waitHash) {
            for (uint32_t i = 0; i < state->readCount; i++)
                ForgetVariables(machine, state, state->reads[i] & 0xFFFFFF, state->reads[i] >> 24);
        }
        state->waitHash = hash;
        state->readCount = 0;
    }
    if (machine->timeline != NULL) {
        state->wake = machine->timeline->frame + WaitFrames(machine, state, ins);
        state->status = THREAD_WAITING;
        state->pc = next;
        return false;
    }
    // The threads that the path has started run meanwhile
    uint32_t frames = state->livingCount > 0 ? WaitFrames(machine, state, ins) : 0;
    for (uint32_t i = 0; i < state->livingCount; i++)
        state->living[i].frames += frames;
    return true;
}

// Makes the first size bytes of the stack 0 and unknown. Returns false if they aren't in the stack
static bool ForgetStack(Machine* machine, State* state, uint32_t size) {
    uint32_t offset = state->sp - VM_STACK_BASE;
    if (offset <= VM_STACK_SIZE && VM_STACK_SIZE - offset >= size) {
        if (!LowerStack(state, offset))
            return false;
        memset(state->stack + (offset - state->stackBase), 0, size);
        memset(state->stackKnown + (offset - state->stackBase), 0, size);
        return true;
    }
    for (uint32_t i = 0; i < size; i++) {
        if (!WriteByte(machine, state, state->sp + i, 0, false))
            return false;
    }
    return true;
}

// Runs a path until its thread ends, it stops or the limits are reached
static void RunPath(Machine* machine, State* state) {
    VM_Result* result = machine->result;
    uint64_t maxSteps = machine->timeline != NULL ? VM_TIMED_STEPS : machine->maxSteps;
    for (;;) {
        if (machine->steps >= maxSteps || !machine->ok || machine->stop)
            return;
        machine->steps++;
        result->steps++;
        const Decoded* decoded = Decode(machine, state->pc);
        if (decoded == NULL) {
            result->errors++;
            return;
        }
        const BC_Instruction* ins = &decoded->ins;
        uint32_t next = state->pc + ins->size;
        bool ok = true;
        switch (ins->kind) {
        case BC_PUSH: {
            Value value = g_unknown;
            if (ins->area == BC_AREA_CONSTANT)
                value = Known((uint32_t)ins->operand);
            else if (ins->area == BC_AREA_PROGRAM)
                value = Known(VM_PROGRAM_BASE + (uint32_t)ins->operand);
            else if (ins->area == BC_AREA_VARIABLE || ins->area == BC_AREA_LOCAL) {
                Value address = Known((ins->area == BC_AREA_VARIABLE ? VM_VARIABLES_BASE : state->fp) + (uint32_t)ins->operand);
                if (ins->width != 0)
                    NoteRead(machine, state, address, ins->width);
                value = ins->width == 0 ? address : Load(machine, state, address, ins->width);
            }
            ok = Push(machine, state, value);
            break;
        }
        case BC_OPERATOR:
            ok = RunOperator(machine, state, ins->byte);
            break;
        case BC_RET: {
            DropLiving(state, 0, state->fp);
            state->sp = state->fp;
            Value fp = Pop(machine, state);
            Value pc = Pop(machine, state);
            if (fp.known && fp.value == 0) {
                Settle(machine, state);
                state->status = THREAD_ENDED;
                return;     // The end of the thread
            }
            if (!fp.known || !pc.known) {
                result->errors++;
                return;
            }
            state->fp = fp.value;
            next = pc.value;
            break;
        }
        case BC_CALL:
        case BC_CALL_POP: {
            uint32_t target = ins->target;
            if (ins->kind == BC_CALL_POP) {
                Value address = Pop(machine, state);
                if (!address.known || address.value < VM_PROGRAM_BASE) {
                    result->errors++;
                    return;
                }
                target = address.value - VM_PROGRAM_BASE;
            }
            ok = Push(machine, state, Known(next)) && Push(machine, state, Known(state->fp));
            state->fp = state->sp;
            next = target;
            break;
        }
        case BC_STACK:
            state->sp += (uint32_t)ins->operand;
            // The room for the local variables: unknown values
            if (ins->operand < 0)
                ok = ForgetStack(machine, state, (uint32_t)-ins->operand);
            break;
        case BC_JUMP:
            next = ins->target;
            break;
        case BC_BRANCH:
            next = ins->target;
            break;
        case BC_BRANCH_ZERO:
            if (!RunBranchZero(machine, state, ins->target, &next))
                return;
            break;
        case BC_GAME:
            state->result = GameCall(machine, state, decoded);
            if (state->status == THREAD_ENDED)
                return;     // KillThread ended it
            break;
        case BC_DATA_SERVICE:
        case BC_SERVICE2C:
            if (!RunWait(machine, state, ins, next))
                return;
            break;
        case BC_SERVICE30:
            ServiceCall(machine, state, decoded);
            state->result = g_unknown;
            break;
        case BC_NATIVE:
        case BC_NATIVE4:
            state->result = g_unknown;
            break;
        default:
            break;
        }
        if (!ok || state->sp < VM_STACK_BASE || state->sp > VM_STACK_BASE + VM_STACK_SIZE) {
            result->errors++;
            return;
        }
        state->pc = next;
    }
}

// A thread: its function called with its arguments. Its pages are those given, or those of the timeline (NULL).
// Returns NULL on memory error (ok false) or if the arguments don't fit
static State* NewThread(Machine* machine, uint32_t function, uint32_t count, const Value* arguments, Page* const* pages) {
    State* state = NewState(machine);
    if (state == NULL) {
        machine->ok = false;
        return NULL;
    }
    if (pages != NULL)
        SharePages(state->pages, pages, machine->pageCount);
    else {
        free(state->pages);     // Empty
        state->pages = machine->timeline->pages;
        state->sharedPages = true;
    }
    state->sp = VM_STACK_BASE + VM_STACK_SIZE;
    state->fp = 0;
    bool ok = true;
    for (uint32_t i = count; i-- > 0 && ok;)
        ok = Push(machine, state, arguments[i]);
    // As a call: the return address and fp (0, which ends the thread at the return)
    ok = ok && Push(machine, state, Known(0)) && Push(machine, state, Known(0));
    state->fp = state->sp;
    state->pc = function;
    if (!ok) {
        FreeState(machine, state);
        return NULL;
    }
    return state;
}

// Runs a thread: its function called with its arguments, and every path of its branches
static void RunThread(Machine* machine, const Root* root) {
    State* state = NewThread(machine, root->function, root->count, root->arguments, root->pages);
    if (state == NULL)
        return;
    machine->steps = 0;
    machine->seenCount = 0;
    if (machine->seen != NULL)
        memset(machine->seen, 0, machine->seenSize * sizeof(uint64_t));
    uint32_t states = 0;
    machine->work[machine->workCount++] = state;
    while (machine->workCount > 0 && machine->ok) {
        State* path = machine->work[--machine->workCount];
        if (states++ < VM_MAX_STATES && machine->steps < machine->maxSteps) {
            RunPath(machine, path);
            if (machine->environment != NULL && machine->environment->ended != NULL) {
                VM_Memory memory = { machine, path };
                machine->environment->ended(machine->environment->context, machine->thread, path->path,
                    path->status == THREAD_ENDED, &memory);
            }
        }
        RecycleState(machine, path);
    }
    if (states > VM_MAX_STATES || machine->steps >= machine->maxSteps)
        machine->result->truncated++;
}

static int CompareCalls(const void* a, const void* b) {
    const VM_Call* x = a;
    const VM_Call* y = b;
    return x->address < y->address ? -1 : x->address > y->address;
}

bool VM_Run(const BC_Program* program, VM_Result* result) {
    return VM_RunEnvironment(program, NULL, result);
}

// A machine for a program. Returns false on memory error
static bool InitMachine(Machine* machine, const BC_Program* program, VM_Result* result) {
    memset(machine, 0, sizeof(*machine));
    const SCN_Header* header = &program->scn->header;
    machine->program = program;
    machine->programSize = header->end < header->size ? header->end : header->size;
    machine->variableSize = header->variableSize;
    machine->variablePages = (header->variableSize + VM_PAGE_SIZE - 1) / VM_PAGE_SIZE;
    machine->pageCount = machine->variablePages + VM_GAME_PAGES;
    machine->result = result;
    machine->decodedAt = calloc((size_t)program->codeEnd + 1, sizeof(uint32_t));
    machine->ok = machine->decodedAt != NULL;
    return machine->ok;
}

// Runs the program from a function (its entry point, or another one called without arguments). With captured, stops at
// the first call captured by the environment and returns the state of its path (NULL if none)
static bool Run(const BC_Program* program, uint32_t function, const VM_Environment* environment, VM_Result* result,
    State** captured) {
    memset(result, 0, sizeof(*result));
    Machine machine;
    InitMachine(&machine, program, result);
    machine.environment = environment;
    uint64_t maxTotal = environment != NULL && environment->maxSteps != 0 ? environment->maxSteps : VM_MAX_TOTAL_STEPS;
    machine.maxSteps = environment != NULL && environment->maxSteps != 0 && environment->maxSteps < VM_MAX_STEPS ?
        environment->maxSteps : VM_MAX_STEPS;
    machine.roots = calloc(VM_MAX_THREADS, sizeof(Root));
    machine.rootHashes = calloc(VM_MAX_THREADS, sizeof(uint64_t));
    machine.work = calloc(VM_MAX_STATES + 1, sizeof(State*));
    State* first = machine.ok ? NewState(&machine) : NULL;      // Its variables are unknown
    if (machine.roots == NULL || machine.rootHashes == NULL || machine.work == NULL || first == NULL)
        machine.ok = false;
    else {
        if (environment != NULL && environment->initialize != NULL) {
            VM_Memory memory = { &machine, first };
            environment->initialize(environment->context, &memory);
        }
        AddRoot(&machine, function, 0, NULL, first, false);
    }
    FreeState(&machine, first);
    for (uint32_t r = 0; r < machine.rootCount && machine.ok && !machine.stop && result->steps < maxTotal; r++) {
        machine.thread = r;
        RunThread(&machine, &machine.roots[r]);
        result->threads++;
    }
    result->skipped = machine.rootCount - result->threads;
    for (uint32_t r = 0; r < machine.rootCount; r++) {
        ReleasePages(&machine, machine.roots[r].pages, machine.pageCount);
        free(machine.roots[r].pages);
    }
    if (result->callCount > 0)
        qsort(result->calls, result->callCount, sizeof(VM_Call), CompareCalls);
    while (machine.workCount > 0)
        FreeState(&machine, machine.work[--machine.workCount]);
    if (captured != NULL)
        *captured = machine.captured;
    else
        FreeState(&machine, machine.captured);
    FreeMachine(&machine);
    free(machine.roots);
    free(machine.rootHashes);
    free(machine.work);
    free(machine.seen);
    free(machine.callTable);
    if (!machine.ok) {
        VM_Free(result);
        return false;
    }
    return true;
}

bool VM_RunEnvironment(const BC_Program* program, const VM_Environment* environment, VM_Result* result) {
    return Run(program, program->scn->header.entry, environment, result, NULL);
}

bool VM_RunFrom(const BC_Program* program, uint32_t function, const VM_Environment* environment, VM_Result* result) {
    return Run(program, function, environment, result, NULL);
}

VM_Snapshot* VM_Capture(const BC_Program* program, const VM_Environment* environment) {
    return VM_CaptureFrom(program, program->scn->header.entry, environment);
}

VM_Snapshot* VM_CaptureFrom(const BC_Program* program, uint32_t function, const VM_Environment* environment) {
    VM_Result result;
    State* captured = NULL;
    bool ok = Run(program, function, environment, &result, &captured);
    VM_Free(&result);
    uint32_t variablePages = (program->scn->header.variableSize + VM_PAGE_SIZE - 1) / VM_PAGE_SIZE;
    VM_Snapshot* snapshot = ok && captured != NULL ? malloc(sizeof(VM_Snapshot)) : NULL;
    if (snapshot == NULL) {
        FreeStatePages(NULL, captured, variablePages + VM_GAME_PAGES);
        return NULL;
    }
    snapshot->state = captured;
    snapshot->address = captured->pc;
    snapshot->variablePages = variablePages;
    return snapshot;
}

void VM_FreeSnapshot(VM_Snapshot* snapshot) {
    if (snapshot == NULL)
        return;
    FreeStatePages(NULL, snapshot->state, snapshot->variablePages + VM_GAME_PAGES);
    free(snapshot);
}

uint32_t VM_SnapshotAddress(const VM_Snapshot* snapshot) {
    return snapshot->address;
}

uint32_t VM_SnapshotThreadCount(const VM_Snapshot* snapshot) {
    return snapshot->state->livingCount;
}

uint32_t VM_SnapshotThread(const VM_Snapshot* snapshot, uint32_t index) {
    return snapshot->state->living[index].function;
}

bool VM_ReadSnapshotGame(const VM_Snapshot* snapshot, uint32_t address, uint32_t size, uint8_t* bytes, uint32_t* known) {
    *known = 0;
    if (address < VM_GAME_BASE || size > VM_GAME_SIZE || address - VM_GAME_BASE > VM_GAME_SIZE - size)
        return false;
    for (uint32_t i = 0; i < size; i++) {
        uint32_t at = address - VM_GAME_BASE + i;
        const Page* page = snapshot->state->pages[snapshot->variablePages + at / VM_PAGE_SIZE];
        bytes[i] = page != NULL ? page->bytes[at % VM_PAGE_SIZE] : 0;
        if (page != NULL && page->known[at % VM_PAGE_SIZE] != 0 && i < 32)
            *known |= 1u << i;
    }
    return true;
}

bool VM_LoadSnapshotGame(const VM_Snapshot* snapshot, uint32_t address, uint32_t size, void* bytes) {
    return ReadGame(snapshot->state->pages + snapshot->variablePages, address, size, bytes);
}

// Runs a thread with time until it waits or ends. Before the call of the snapshot, the waits of its thread don't wait
static void RunTimedThread(Machine* machine, uint32_t index, VM_TimedResult* result) {
    Timeline* timeline = machine->timeline;
    State* state = timeline->threads[index];
    uint32_t preWaits = 0;
    timeline->current = index;
    for (;;) {
        state->status = THREAD_RUNNING;
        machine->steps = 0;
        RunPath(machine, state);
        if (state->status == THREAD_RUNNING) {
            state->status = THREAD_ENDED;   // By a limit or an error
            result->stopped++;
        }
        if (index != 0 || timeline->started || state->status != THREAD_WAITING || preWaits++ >= VM_TIMED_PRE_WAITS)
            return;
    }
}

// The variables that a function set to a constant after it started a thread, and before the call of its code at end: they
// are set after what the thread does at its start. E.g. the thread of scene/01/ju00 that turns the head of Ryo to what he
// holds sets var_2C0 to 2 and goes on until it is 0, and the program sets it to 0 before it plays seqdata1.bin and
// seqdata2.bin of CATA1: the thread has ended when they start
#define SET_AFTER   16
typedef struct {
    uint32_t    address;
    uint32_t    size;
    Value       value;
} SetAfter;

static uint32_t FindSetAfter(Machine* machine, State* state, uint32_t start, uint32_t end, SetAfter sets[SET_AFTER]) {
    const BC_Program* program = machine->program;
    int function = BC_FunctionAt(program, start);
    if (function < 0 || function != BC_FunctionAt(program, end))
        return 0;
    uint32_t count = 0;
    BC_Instruction last[2] = { { 0 }, { 0 } }, ins;
    // push &variable, push constant, store
    for (uint32_t pc = start; pc < end && count < SET_AFTER && BC_Decode(program->scn->data, program->codeEnd, pc, &ins); pc += ins.size) {
        const char* name = ins.kind == BC_OPERATOR ? BC_OperatorName(ins.byte) : NULL;
        if (name != NULL && strncmp(name, "store", 5) == 0 && last[0].kind == BC_PUSH && last[0].area == BC_AREA_VARIABLE &&
            last[0].width == 0 && last[1].kind == BC_PUSH && last[1].area == BC_AREA_CONSTANT) {
            SetAfter* set = &sets[count];
            set->address = VM_VARIABLES_BASE + (uint32_t)last[0].operand;
            set->size = strcmp(name, "store.b") == 0 ? 1 : strcmp(name, "store.w") == 0 ? 2 : 4;
            set->value = Load(machine, state, Known(set->address), set->size);
            // Not one of a branch that the path didn't take
            uint32_t bits = set->size == 4 ? 0xFFFFFFFFu : (1u << set->size * 8) - 1;
            count += set->value.known && ((set->value.value ^ (uint32_t)last[1].operand) & bits) == 0;
        }
        last[0] = last[1];
        last[1] = ins;
    }
    return count;
}

// Runs a thread for the frames before the frame 0, its calls told as made before it; the threads that it starts go on from
// the frame 0. sets: the variables that the path has set after it started the thread
static void RunAhead(Machine* machine, uint32_t index, uint32_t frames, const SetAfter* sets, uint32_t setCount,
    VM_TimedResult* result) {
    Timeline* timeline = machine->timeline;
    State* thread = timeline->threads[index];
    uint32_t count = timeline->count;
    timeline->ahead = frames;
    for (uint32_t frame = 0; frame < frames && machine->ok && thread->status != THREAD_ENDED; frame++) {
        timeline->frame = frame;
        if (thread->wake <= frame)
            RunTimedThread(machine, index, result);
        for (uint32_t s = 0; frame == 0 && s < setCount; s++)
            Store(machine, thread, Known(sets[s].address), sets[s].size, sets[s].value);
    }
    timeline->ahead = 0;
    timeline->frame = 0;
    thread->wake = thread->wake > frames ? thread->wake - frames : 0;
    for (uint32_t t = count; t < timeline->count; t++)
        timeline->threads[t]->wake = 0;
}

bool VM_RunTimed(const BC_Program* program, const VM_Snapshot* snapshot, bool rewind, uint32_t frames,
    const VM_TimedEnvironment* environment, VM_TimedResult* result) {
    memset(result, 0, sizeof(*result));
    VM_Result calls;
    memset(&calls, 0, sizeof(calls));
    Timeline timeline;
    memset(&timeline, 0, sizeof(timeline));
    timeline.environment = environment;
    timeline.start = snapshot->address;
    Machine machine;
    InitMachine(&machine, program, &calls);
    machine.timeline = &timeline;
    timeline.threads = calloc(VM_TIMED_THREADS, sizeof(State*));
    State* first = timeline.threads != NULL && machine.ok ? CopyState(&machine, snapshot->state) : NULL;
    if (first == NULL) {
        free(timeline.threads);
        FreeMachine(&machine);
        return false;
    }
    timeline.pages = first->pages;
    first->sharedPages = true;
    first->status = THREAD_RUNNING;
    first->wake = 0;
    // From the start of the function of the call, called from the same place: sp and fp as after the call
    int function = rewind ? BC_FunctionAt(program, snapshot->address) : -1;
    if (function >= 0) {
        first->pc = program->functions[function];
        first->sp = first->fp;
    }
    AddThread(&timeline, first, 0);
    // From the call: the threads that the path started since its last wait run with it, as they would have
    for (uint32_t i = 0; function < 0 && i < snapshot->state->startedCount && timeline.count < VM_TIMED_THREADS; i++) {
        const Started* started = &snapshot->state->started[i];
        State* thread = NewThread(&machine, started->function, started->count, started->arguments, NULL);
        if (thread == NULL)
            break;
        thread->wake = 0;
        timeline.handles[AddThread(&timeline, thread, 0)] = started->handle;
    }
    // Those started before them, by the same thread, run after them
    uint32_t last = timeline.count > 1 ? 1 : 0;
    // The threads started before by the function that called the one of the call, still running (e.g. the thread of
    // scene/03/mend that moves the emitter of the smoke between the funnels of the ship): they go on during the
    // cutscene, from their start run for the frames that the path let pass since (e.g. the thread of the same map that
    // moves the poem of the ending over the screen, started before the cutscene of the slot 8 and still moving it in
    // the next three). Those of the functions further up (the loops of the map, its characters) aren't
    Value caller = Load(&machine, first, Known(snapshot->state->fp), 4);
    Value returns = Load(&machine, first, Known(snapshot->state->fp + 4), 4);
    for (uint32_t i = 0; caller.known && i < snapshot->state->livingCount && timeline.count < VM_TIMED_THREADS; i++) {
        const Started* started = &snapshot->state->living[i];
        // And those that the function of the call started for the cutscene before it, unless the run starts them again (e.g.
        // the one of scene/03/nbik started with its cutscene 17, of 42 frames, that waits 50). Not the older ones: many
        // wait for the end of their cutscene (scene/01/op00), and here they would go on past it
        bool running = started->fp != caller.value &&
            (function >= 0 || !started->last || started->fp != snapshot->state->fp);
        for (uint32_t t = 1; t < timeline.count && !running; t++)
            running = timeline.handles[t] == started->handle;
        if (running)
            continue;
        State* thread = NewThread(&machine, started->function, started->count, started->arguments, NULL);
        if (thread == NULL)
            break;
        thread->wake = 0;
        uint32_t index = AddThread(&timeline, thread, last);
        timeline.handles[index] = started->handle;
        SetAfter sets[SET_AFTER];
        uint32_t setCount = returns.known ? FindSetAfter(&machine, first, started->handle & ~VM_THREAD_HANDLE, returns.value, sets) : 0;
        RunAhead(&machine, index, started->frames, sets, setCount, result);
    }
    for (uint32_t frame = 0; frame < frames && machine.ok; frame++) {
        timeline.frame = frame;
        bool running = false;
        uint32_t t = 0;
        do {
            State* thread = timeline.threads[t];
            if (thread->status != THREAD_ENDED && thread->wake <= frame)
                RunTimedThread(&machine, t, result);
            if (t == 0 && !timeline.started)
                break;      // The thread of the snapshot ended before its call
            running |= thread->status != THREAD_ENDED;
            t = timeline.next[t];
        } while (t != 0 && machine.ok);
        if (!timeline.started)
            break;
        result->frames = frame + 1;
        if (!running)
            break;
    }
    result->started = timeline.started;
    result->threads = timeline.count;
    result->steps = calls.steps;
    for (uint32_t t = 0; t < timeline.count; t++)
        FreeState(&machine, timeline.threads[t]);
    free(timeline.threads);
    ReleasePages(&machine, timeline.pages, machine.pageCount);
    free(timeline.pages);
    FreeMachine(&machine);
    return machine.ok;
}

bool VM_ReadMemory(const VM_Memory* memory, uint32_t address, uint32_t size, uint8_t* bytes, uint32_t* known) {
    *known = 0;
    for (uint32_t i = 0; i < size; i++) {
        bool byteKnown;
        if (!ReadByte(memory->machine, memory->state, address + i, &bytes[i], &byteKnown))
            return false;
        if (byteKnown && i < 32)
            *known |= 1u << i;
    }
    return true;
}

bool VM_LoadGame(const VM_Memory* memory, uint32_t address, uint32_t size, void* bytes) {
    return ReadGame(memory->state->pages + memory->machine->variablePages, address, size, bytes);
}

bool VM_StoreGame(VM_Memory* memory, uint32_t address, uint32_t size, const void* bytes) {
    if (address < VM_GAME_BASE || size > VM_GAME_SIZE || address - VM_GAME_BASE > VM_GAME_SIZE - size)
        return false;
    const uint8_t* from = bytes;
    for (uint32_t at = address - VM_GAME_BASE; size > 0;) {
        uint32_t index = memory->machine->variablePages + at / VM_PAGE_SIZE, offset = at % VM_PAGE_SIZE;
        uint32_t count = VM_PAGE_SIZE - offset < size ? VM_PAGE_SIZE - offset : size;
        // A page that doesn't change stays shared
        const Page* page = memory->state->pages[index];
        if (page == NULL || memcmp(page->bytes + offset, from, count) != 0 || memchr(page->known + offset, 0, count) != NULL) {
            Page* own = WritePage(memory->machine, memory->state, index);
            if (own == NULL)
                return false;
            memcpy(own->bytes + offset, from, count);
            memset(own->known + offset, 1, count);
        }
        from += count;
        at += count;
        size -= count;
    }
    return true;
}

void VM_Free(VM_Result* result) {
    free(result->calls);
    memset(result, 0, sizeof(*result));
}

int64_t VM_DataOffset(const BC_Program* program, uint32_t value) {
    const SCN_Header* header = &program->scn->header;
    if (value < VM_PROGRAM_BASE + header->dataStart || value >= VM_PROGRAM_BASE + header->end)
        return -1;
    return (int64_t)(value - VM_PROGRAM_BASE - header->dataStart);
}

bool VM_DataString(const BC_Program* program, uint32_t value, char* text, size_t size) {
    text[0] = '\0';
    int64_t offset = VM_DataOffset(program, value);
    if (offset < 0)
        return false;
    const SCN_Header* header = &program->scn->header;
    const uint8_t* data = program->scn->data;
    uint32_t i = header->dataStart + (uint32_t)offset, end = header->end < header->size ? header->end : header->size;
    size_t length = 0;
    for (; i < end && data[i] != '\0' && length + 1 < size; i++) {
        if (data[i] < 0x20 || data[i] > 0x7E) {
            text[0] = '\0';
            return false;
        }
        text[length++] = (char)data[i];
    }
    text[length] = '\0';
    return i < end && data[i] == '\0';
}

bool VM_IsDataString(const BC_Program* program, uint32_t value, const char* name) {
    int64_t offset = VM_DataOffset(program, value);
    if (offset < 0)
        return false;
    const SCN_Header* header = &program->scn->header;
    const uint8_t* data = program->scn->data;
    uint32_t end = header->end < header->size ? header->end : header->size;
    uint32_t i = header->dataStart + (uint32_t)offset;
    for (; i < end && *name != '\0'; i++, name++) {
        if (toupper(data[i]) != toupper((unsigned char)*name))
            return false;
    }
    return i < end && data[i] == '\0' && *name == '\0';
}

bool VM_WriteMemory(VM_Memory* memory, uint32_t address, uint32_t size, const uint8_t* bytes, uint32_t known) {
    for (uint32_t i = 0; i < size && i < 32; i++) {
        if (!WriteByte(memory->machine, memory->state, address + i, bytes[i], (known >> i) & 1))
            return false;
    }
    return true;
}
