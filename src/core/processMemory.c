#include <string.h>
#include "core/processMemory.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
// The function of kernel32, without psapi.lib
#define PSAPI_VERSION 2
#include <psapi.h>
#endif

bool ProcessMemory_Get(ProcessMemory* memory) {
    memset(memory, 0, sizeof(*memory));
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters = { sizeof(counters) };
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
        return false;
    memory->resident = counters.WorkingSetSize;
    memory->peak = counters.PeakWorkingSetSize;
    memory->allocated = counters.PagefileUsage;
    HANDLE heap = GetProcessHeap();
    if (HeapLock(heap)) {
        PROCESS_HEAP_ENTRY entry = { 0 };
        while (HeapWalk(heap, &entry)) {
            if (entry.wFlags & PROCESS_HEAP_ENTRY_BUSY)
                memory->heap += entry.cbData;
        }
        HeapUnlock(heap);
    }
    return true;
#else
    return false;
#endif
}
