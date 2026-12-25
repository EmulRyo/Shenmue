#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <raylib.h>
#include "core/text.h"
#include "core/thread.h"

#define TEXT_BUFFER_SIZE    1024
#define TEXT_BUFFERS        4

bool Text_EqualsIgnoreCase(const char* a, const char* b) {
    for (; *a != '\0' && *b != '\0'; a++, b++) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
    }
    return *a == *b;
}

bool Text_EndsWithIgnoreCase(const char* text, const char* end) {
    size_t length = strlen(text), endLength = strlen(end);
    return length >= endLength && Text_EqualsIgnoreCase(text + length - endLength, end);
}

static void ChangeCase(const char* text, char* out, size_t size, bool upper) {
    size_t i = 0;
    for (; size > 0 && i < size - 1 && text[i] != '\0'; i++)
        out[i] = (char)(upper ? toupper((unsigned char)text[i]) : tolower((unsigned char)text[i]));
    if (size > 0)
        out[i] = '\0';
}

void Text_Lower(const char* text, char* out, size_t size) {
    ChangeCase(text, out, size, false);
}

void Text_Upper(const char* text, char* out, size_t size) {
    ChangeCase(text, out, size, true);
}

const char* Text_Format(const char* format, ...) {
    static THREAD_LOCAL char s_buffers[TEXT_BUFFERS][TEXT_BUFFER_SIZE];
    static THREAD_LOCAL int s_next;
    char* buffer = s_buffers[s_next];
    s_next = (s_next + 1) % TEXT_BUFFERS;
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, TEXT_BUFFER_SIZE, format, args);
    va_end(args);
    return buffer;
}

const char* Text_ToLower(const char* text) {
    static THREAD_LOCAL char s_buffer[TEXT_BUFFER_SIZE];
    Text_Lower(text, s_buffer, sizeof(s_buffer));
    return s_buffer;
}

const char* Text_ToUpper(const char* text) {
    static THREAD_LOCAL char s_buffer[TEXT_BUFFER_SIZE];
    Text_Upper(text, s_buffer, sizeof(s_buffer));
    return s_buffer;
}

const char* Text_Part(const char* text, int position, int length) {
    static THREAD_LOCAL char s_buffer[TEXT_BUFFER_SIZE];
    int total = (int)strlen(text);
    snprintf(s_buffer, sizeof(s_buffer), "%.*s", length, position < total ? text + position : "");
    return s_buffer;
}

bool Text_IsFourCC(uint32_t value) {
    for (int i = 0; i < 4; i++) {
        uint8_t c = (uint8_t)(value >> (i * 8));
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || (c >= 'a' && c <= 'z')))
            return false;
    }
    return true;
}

const char* Text_FormatCentiseconds(uint32_t centiseconds) {
    return TextFormat("%u:%02u.%02u", centiseconds / 6000, centiseconds / 100 % 60, centiseconds % 100);
}

const char* Text_FormatTime(float seconds) {
    int centiseconds = (int)(seconds * 100.0f);
    return Text_FormatCentiseconds(centiseconds > 0 ? (uint32_t)centiseconds : 0);
}
