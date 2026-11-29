#ifndef __GROW_ARRAY_H__
#define __GROW_ARRAY_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Arrays of a type kept as a pointer and a count, that grow as elements are added at their end. Their capacity follows
// from the count, as it doubles from a first size (first, 2 * first, 4 * first...), so it isn't stored: the count must
// change only by GROWARRAY_PUSH, or go back to 0 (the memory is kept, and reallocated at the next push). The pointer is
// released with free

// Makes room for the element of index count in the array *items. Returns false on a memory error, with the array
// unchanged
bool GrowArray_Reserve(void** items, uint32_t count, uint32_t first, size_t size);

// Adds element at the end of the array items of count elements, and increments count. Evaluates to false on a memory
// error, with the array unchanged
#define GROWARRAY_PUSH(items, count, first, element) \
    (GrowArray_Reserve((void**)&(items), (count), (first), sizeof(*(items))) && ((items)[(count)++] = (element), true))

#endif
