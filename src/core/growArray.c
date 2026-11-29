#include <stdlib.h>
#include "core/growArray.h"

bool GrowArray_Reserve(void** items, uint32_t count, uint32_t first, size_t size) {
    // Full when the count is 0 (no memory, or kept from before with any capacity) or the capacity it has reached
    uint32_t ratio = count / first;
    if (count != 0 && (count < first || count % first != 0 || (ratio & (ratio - 1)) != 0))
        return true;
    if (count > UINT32_MAX / 2)
        return false;
    uint32_t capacity = count == 0 ? first : count * 2;
    void* grown = realloc(*items, (size_t)capacity * size);
    if (grown == NULL)
        return false;
    *items = grown;
    return true;
}
