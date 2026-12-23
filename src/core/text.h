#ifndef __TEXT_H__
#define __TEXT_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The same text, ignoring the case of the ASCII letters
bool        Text_EqualsIgnoreCase(const char* a, const char* b);
// The text ends with end, ignoring the case
bool        Text_EndsWithIgnoreCase(const char* text, const char* end);
// The text with its ASCII letters in lower or upper case, in a buffer of the caller (usable from any thread), which can
// be the text itself
void        Text_Lower(const char* text, char* out, size_t size);
void        Text_Upper(const char* text, char* out, size_t size);
// Four characters of an ID (letters, digits, underscores), as stored in memory, e.g. 'AKIR'
bool        Text_IsFourCC(uint32_t value);
// A time as minutes, seconds and centiseconds, e.g. "1:05.20". In a buffer of TextFormat (raylib): valid until it is
// called 4 more times
const char* Text_FormatCentiseconds(uint32_t centiseconds);
const char* Text_FormatTime(float seconds);

#endif
