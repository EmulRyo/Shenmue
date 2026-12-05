#include <stdbool.h>
#include "ui/input.h"

static bool g_typing;   // In this frame
static bool g_typed;    // In the previous frame

void Input_SetTyping(void) {
    g_typing = true;
}

static bool g_blocked;

void Input_SetBlocked(bool blocked) {
    g_blocked = blocked;
}

bool Input_IsBlocked(void) {
    return g_blocked;
}

bool Input_IsTyping(void) {
    return g_blocked || g_typing || g_typed;
}

static bool g_mouseTaken;

void Input_SetMouseTaken(bool taken) {
    g_mouseTaken = taken;
}

bool Input_IsMouseTaken(void) {
    return g_blocked || g_mouseTaken;
}

void Input_EndFrame(void) {
    g_typed = g_typing;
    g_typing = false;
}
