#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <raylib.h>
#include <rlgl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "core/frameTime.h"
#include "core/log.h"
#include "core/processMemory.h"
#include "app/controlPipe.h"
#include "app/dialog.h"
#include "app/fileOpen.h"
#include "app/headless.h"
#include "app/pictureFile.h"
#include "app/thumbnails.h"
#include "audio/audioOutput.h"
#include "render/gpuMemory.h"
#include "render/textureCache.h"
#include "shell/shell.h"
#include "shell/windowFrame.h"
#include "views/views.h"
#include "views/auth/authView.h"
#include "views/mapinfo/mapinfoView.h"
#include "views/mt5View.h"

// The commands come from a script, then from the control pipe if there is one: each command of the pipe is answered
// when it ends, after the frames it draws, with the errors and the output it gave, or "ok".
//
// The input is given to the callbacks that raylib registered in GLFW, as if it came from the system: raylib and ImGui
// see the same key, character, button, cursor and wheel events, and the hidden window gets none of the real ones

#define STEP_MAX    1024
#define LINE_SIZE   1024
#define REPLY_SIZE  16384

typedef enum {
    STEP_MOVE,      // a, b: position
    STEP_BUTTON,    // a: button, b: pressed
    STEP_SCROLL,    // a: offset
    STEP_KEY,       // a: key, b: pressed, c: modifiers
    STEP_CHAR,      // a: codepoint
    STEP_SHOT,      // path: image
} StepType;

typedef struct {
    StepType    type;
    int         a, b, c;
    const char* path;
    int         frames; // Frames to draw after the step, before the next one
} Step;

static struct {
    char*   text;       // The script, cut into lines
    char*   next;       // Start of the next line to run, NULL at the end
    int     line;       // Number of the next line
    int     wait;       // Frames to draw before the next step or command
    int     errors;
    Step    steps[STEP_MAX];    // Of the running command
    int     stepCount;
    int     stepIndex;
    const char* shot;   // Image to save at the end of this frame
    int     thumbWidth, thumbHeight; // Of the shot, for a thumbnail; 0 for the whole window
    int     thumbErrors;        // Errors at the last thumbnail: the next one is skipped if a command failed since
    bool    active;
    bool    pipe;       // The commands come from the control pipe after the script
    bool    replying;   // A command of the pipe is running, and its client waits for the reply
    char    pipeLine[LINE_SIZE];
    char    reply[REPLY_SIZE];
} g_script;

static struct {
    GLFWwindow*             window;
    GLFWkeyfun              key;
    GLFWcharfun             character;
    GLFWmousebuttonfun      button;
    GLFWcursorposfun        cursor;
    GLFWscrollfun           scroll;
} g_input;

// Names of the keys, besides the letters and the digits
static const struct {
    const char* name;
    int         key;
} g_keys[] = {
    { "enter", KEY_ENTER }, { "escape", KEY_ESCAPE }, { "tab", KEY_TAB }, { "backspace", KEY_BACKSPACE },
    { "delete", KEY_DELETE }, { "insert", KEY_INSERT }, { "space", KEY_SPACE }, { "home", KEY_HOME }, { "end", KEY_END },
    { "pageup", KEY_PAGE_UP }, { "pagedown", KEY_PAGE_DOWN }, { "left", KEY_LEFT }, { "right", KEY_RIGHT },
    { "up", KEY_UP }, { "down", KEY_DOWN }, { "f1", KEY_F1 }, { "f2", KEY_F2 }, { "f3", KEY_F3 }, { "f4", KEY_F4 },
    { "f5", KEY_F5 }, { "f6", KEY_F6 }, { "f7", KEY_F7 }, { "f8", KEY_F8 }, { "f9", KEY_F9 }, { "f10", KEY_F10 },
    { "f11", KEY_F11 }, { "f12", KEY_F12 }, { "shift", KEY_LEFT_SHIFT }, { "ctrl", KEY_LEFT_CONTROL },
    { "alt", KEY_LEFT_ALT },
};

// Takes the callbacks of the window, putting them back: glfwSet...Callback returns the previous one
static void TakeInput(void) {
    GLFWwindow* window = glfwGetCurrentContext();
    g_input.window = window;
    g_input.key = glfwSetKeyCallback(window, NULL);
    glfwSetKeyCallback(window, g_input.key);
    g_input.character = glfwSetCharCallback(window, NULL);
    glfwSetCharCallback(window, g_input.character);
    g_input.button = glfwSetMouseButtonCallback(window, NULL);
    glfwSetMouseButtonCallback(window, g_input.button);
    g_input.cursor = glfwSetCursorPosCallback(window, NULL);
    glfwSetCursorPosCallback(window, g_input.cursor);
    g_input.scroll = glfwSetScrollCallback(window, NULL);
    glfwSetScrollCallback(window, g_input.scroll);
}

bool Headless_Start(const char* scriptPath, const char* pipeName) {
    if (scriptPath != NULL) {
        g_script.text = LoadFileText(scriptPath);
        if (g_script.text == NULL) {
            Log_Error("[Headless_Start]: Can't read the script %s\n", scriptPath);
            return false;
        }
        g_script.next = g_script.text;
        g_script.line = 1;
    }
    if (pipeName != NULL) {
        if (!ControlPipe_Open(pipeName))
            return false;
        g_script.pipe = true;
    }
    g_script.active = true;
    TakeInput();
    // The mouse starts out of the window, so it isn't over a control
    if (g_input.cursor != NULL)
        g_input.cursor(g_input.window, -1.0, -1.0);
    FrameTime_SetFixed(1.0f / 60.0f);
    Dialog_SetHeadless();
    // The views open the audio device when they need it: it is opened now, muted, so nothing is heard
    AudioOutput_Open();
    if (IsAudioDeviceReady())
        SetMasterVolume(0.0f);
    return true;
}

// The next line without the line end and the spaces around it, or NULL at the end of the script
static char* NextLine(void) {
    if (g_script.next == NULL || *g_script.next == '\0')
        return NULL;
    char* line = g_script.next;
    char* end = strchr(line, '\n');
    if (end != NULL) {
        *end = '\0';
        g_script.next = end + 1;
    }
    else
        g_script.next = NULL;
    while (isspace((unsigned char)*line))
        line++;
    size_t length = strlen(line);
    while (length > 0 && isspace((unsigned char)line[length - 1]))
        line[--length] = '\0';
    return line;
}

// Adds a line to the reply of the running command of the pipe
static void AddReply(const char* text) {
    if (!g_script.replying)
        return;
    size_t length = strlen(g_script.reply);
    snprintf(g_script.reply + length, sizeof(g_script.reply) - length, "%s%s", length > 0 ? "\n" : "", text);
}

// line is 0 for the commands of the pipe
static void Fail(int line, const char* message) {
    if (line > 0)
        Log_Error("[Headless] Line %d: %s\n", line, message);
    else
        Log_Error("[Headless] %s\n", message);
    AddReply(TextFormat("error: %s", message));
    g_script.errors++;
}

static void AddStep(StepType type, int a, int b, int c, int frames) {
    if (g_script.stepCount < STEP_MAX)
        g_script.steps[g_script.stepCount++] = (Step) { type, a, b, c, NULL, frames };
}

// The button named by text: left if there is none
static bool ParseButton(const char* text, int* button) {
    if (text == NULL || *text == '\0' || strcmp(text, "left") == 0)
        *button = GLFW_MOUSE_BUTTON_LEFT;
    else if (strcmp(text, "right") == 0)
        *button = GLFW_MOUSE_BUTTON_RIGHT;
    else if (strcmp(text, "middle") == 0)
        *button = GLFW_MOUSE_BUTTON_MIDDLE;
    else
        return false;
    return true;
}

static int KeyByName(const char* text) {
    char name[16];
    size_t length = 0;
    for (; text[length] != '\0' && length < sizeof(name) - 1; length++)
        name[length] = (char)tolower((unsigned char)text[length]);
    name[length] = '\0';
    if (length == 1) {
        char c = name[0];
        if (c >= 'a' && c <= 'z')
            return KEY_A + (c - 'a');
        if (c >= '0' && c <= '9')
            return KEY_ZERO + (c - '0');
    }
    for (size_t i = 0; i < sizeof(g_keys) / sizeof(g_keys[0]); i++)
        if (strcmp(g_keys[i].name, name) == 0)
            return g_keys[i].key;
    return KEY_NULL;
}

// Adds the steps to press the keys joined by + (the modifiers, then the key), hold them during frames and release them
static bool AddKeySteps(char* keys, int frames) {
    int pressed[8], count = 0, mods = 0;
    for (char* name = strtok(keys, "+"); name != NULL; name = strtok(NULL, "+")) {
        int key = KeyByName(name);
        if (key == KEY_NULL || count == 8)
            return false;
        pressed[count++] = key;
        mods |= key == KEY_LEFT_SHIFT ? GLFW_MOD_SHIFT : key == KEY_LEFT_CONTROL ? GLFW_MOD_CONTROL :
            key == KEY_LEFT_ALT ? GLFW_MOD_ALT : 0;
    }
    if (count == 0)
        return false;
    for (int i = 0; i < count; i++)
        AddStep(STEP_KEY, pressed[i], GLFW_PRESS, mods, i == count - 1 ? frames : 0);
    for (int i = count - 1; i >= 0; i--)
        AddStep(STEP_KEY, pressed[i], GLFW_RELEASE, mods, i == 0 ? 1 : 0);
    return true;
}

// Prints what a command answers, after what it is of, and replies it
static void Answer(const char* what, const char* text) {
    printf("[Headless] %s%s\n", what, text);
    fflush(stdout);
    AddReply(text);
}

// ---------------------------------------------------------------------------------------------------------------------
// The commands

#define MAX_WORDS   6

// A command with its arguments
typedef struct {
    int         line;       // In the script, 0 for the commands of the pipe
    const char* name;
    char*       argument;   // The rest of the line, which lives until the steps of the command run
    int         count;      // Words of the argument, at most MAX_WORDS
    char*       words[MAX_WORDS];   // In copy, NULL those missing
    char        copy[LINE_SIZE];
} Command;

// The rest of the line from a word: a path or a name, which can have spaces
static const char* RestFrom(const Command* c, int word) {
    return c->argument + (c->words[word] - c->copy);
}

// The functions of the commands return false if the arguments are wrong

// With a file, or the item selected in the home screen, at the next frame
static bool RunOpen(const Command* c) {
    if (*c->argument != '\0')
        FileOpen_Open(c->argument);
    else if (!Shell_HomeOpen())
        Fail(c->line, "No item of the home screen is selected (see select)");
    return true;
}

static bool RunClose(const Command* c) {
    (void)c;
    Views_CloseAll();
    return true;
}

// Shows the tab, which reads the catalog, then makes the pictures
static bool RunThumbs(const Command* c) {
    static const char* const kinds[] = { "maps", "characters", "cutscenes" };
    static const CatalogKind values[] = { CATALOG_MAPS, CATALOG_CHARACTERS, CATALOG_CUTSCENES };
    int kind = 0;
    while (kind < 3 && strcmp(kinds[kind], c->words[0]) != 0)
        kind++;
    int made = kind < 3 && Shell_Home(c->words[0]) >= 0 ? Thumbnails_Make(values[kind], (uint32_t)atoi(c->words[1])) : -1;
    if (made < 0)
        Fail(c->line, TextFormat("No game folder, or unknown kind %s (maps, characters, cutscenes)", c->words[0]));
    else
        Answer("", TextFormat("%d pictures asked", made));
    return true;
}

static bool RunHome(const Command* c) {
    int items = Shell_Home(c->words[0]);
    if (items < 0)
        Fail(c->line, TextFormat("No game folder, or unknown kind %s (maps, characters, cutscenes, sounds, files)", c->words[0]));
    else
        Answer(TextFormat("Home %s: ", c->words[0]), TextFormat("%d items", items));
    return true;
}

static bool RunMemory(const Command* c) {
    ProcessMemory memory;
    if (!ProcessMemory_Get(&memory)) {
        Fail(c->line, "The system doesn't tell the memory of the application");
        return true;
    }
    const double mb = 1024.0 * 1024.0;
    size_t pictureBytes;
    int pictures = Shell_HomePictures(&pictureBytes);
    GpuMemory gpu;
    GpuMemory_Get(&gpu);
    uint32_t shared, references;
    TextureCache_Count(&shared, &references);
    Answer("Memory: ", TextFormat("%.0f MB in RAM (peak %.0f), %.0f MB allocated, %.0f MB of them with malloc; %d textures, %.1f MB "
        "(%d of them pictures of the home screen, %.1f MB; %u of the models, used %u times); %d buffers of vertices, %.1f MB; %d of the scene, %.1f MB",
        memory.resident / mb, memory.peak / mb, memory.allocated / mb, memory.heap / mb, gpu.textures, gpu.textureBytes / mb,
        pictures, pictureBytes / mb, shared, references, gpu.buffers, gpu.bufferBytes / mb, gpu.renderbuffers, gpu.renderbufferBytes / mb));
    return true;
}

static bool RunMapKind(const Command* c) {
    int items = Shell_HomeItemKind("maps", c->words[0]);
    if (items < 0)
        Fail(c->line, TextFormat("No game folder, or unknown kind of map %s (playable, cutscene, event, beta, test, duplicate, "
            "unknown, all)", c->words[0]));
    else
        Answer(TextFormat("Maps %s: ", c->words[0]), TextFormat("%d maps", items));
    return true;
}

static bool RunCutsceneKind(const Command* c) {
    int items = Shell_HomeItemKind("cutscenes", c->words[0]);
    if (items < 0)
        Fail(c->line, TextFormat("No game folder, or unknown kind of cutscene %s (used, unused, all)", c->words[0]));
    else
        Answer(TextFormat("Cutscenes %s: ", c->words[0]), TextFormat("%d cutscenes", items));
    return true;
}

static bool RunEntry(const Command* c) {
    const char* name = Shell_HomeEntry(c->argument);
    if (name == NULL)
        Fail(c->line, TextFormat("The selected item isn't an archive with an entry %s", c->argument));
    else
        Answer("Selected the entry ", name);
    return true;
}

static bool RunSelect(const Command* c) {
    const char* title = Shell_HomeSelect(c->argument);
    if (title == NULL)
        Fail(c->line, TextFormat("Nothing of the home screen matches %s", c->argument));
    else
        Answer("Selected ", title);
    return true;
}

static bool RunFrames(const Command* c) {
    g_script.wait = atoi(c->argument) > 0 ? atoi(c->argument) : 0;
    return true;
}

static bool RunShot(const Command* c) {
    AddStep(STEP_SHOT, 0, 0, 0, 1);
    g_script.steps[g_script.stepCount - 1].path = c->argument;
    return true;
}

static bool RunThumb(const Command* c) {
    int width = atoi(c->words[0]), height = atoi(c->words[1]);
    if (width <= 0 || height <= 0)
        return false;
    AddStep(STEP_SHOT, width, height, 0, 1);
    g_script.steps[g_script.stepCount - 1].path = RestFrom(c, 2);
    return true;
}

// The ID, then the scene folder
static bool RunCharacter(const Command* c) {
    const char* folder = RestFrom(c, 1);
    if (!MT5View_OpenCharacter(folder, c->words[0]))
        Fail(c->line, TextFormat("No model of %s in %s", c->words[0], folder));
    else
        Views_CloseOthers(&MT5View_View);
    return true;
}

static bool RunPortrait(const Command* c) {
    if (!MT5View_Portrait())
        Fail(c->line, "No model is open");
    return true;
}

static bool RunStatus(const Command* c) {
    (void)c;
    ViewStatus status;
    Answer("Status: ", Views_Status(&status) ? TextFormat("file=%s | info=%s | hint=%s", status.file, status.info, status.hint) :
        "no view open");
    return true;
}

static bool RunMove(const Command* c) {
    AddStep(STEP_MOVE, atoi(c->words[0]), atoi(c->words[1]), 0, 1);
    return true;
}

// The mouse goes to the point a frame before the button is pressed: in the frame of the press, the views that drag
// with it (the cameras) would take the jump of the mouse to the point as a movement of the drag
static bool RunClick(const Command* c) {
    int button;
    if (!ParseButton(c->words[2], &button))
        return false;
    AddStep(STEP_MOVE, atoi(c->words[0]), atoi(c->words[1]), 0, 1);
    AddStep(STEP_BUTTON, button, GLFW_PRESS, 0, 1);
    AddStep(STEP_BUTTON, button, GLFW_RELEASE, 0, 1);
    return true;
}

static bool RunDrag(const Command* c) {
    int button;
    if (!ParseButton(c->words[4], &button))
        return false;
    int x1 = atoi(c->words[0]), y1 = atoi(c->words[1]), x2 = atoi(c->words[2]), y2 = atoi(c->words[3]);
    AddStep(STEP_MOVE, x1, y1, 0, 1);
    AddStep(STEP_BUTTON, button, GLFW_PRESS, 0, 1);
    for (int i = 1; i <= 8; i++)
        AddStep(STEP_MOVE, x1 + (x2 - x1) * i / 8, y1 + (y2 - y1) * i / 8, 0, 1);
    AddStep(STEP_BUTTON, button, GLFW_RELEASE, 0, 1);
    return true;
}

static bool RunWheel(const Command* c) {
    AddStep(STEP_MOVE, atoi(c->words[0]), atoi(c->words[1]), 0, 0);
    AddStep(STEP_SCROLL, -atoi(c->words[2]), 0, 0, 1);
    return true;
}

// key and hold, with the frames that they are held
static bool RunKey(const Command* c) {
    int frames = c->count > 1 && atoi(c->words[1]) > 0 ? atoi(c->words[1]) : 1;
    if (!AddKeySteps(c->words[0], frames))
        Fail(c->line, TextFormat("Unknown key %s", c->words[0]));
    return true;
}

static bool RunType(const Command* c) {
    for (const char* text = c->argument; *text != '\0';) {
        int size = 0;
        int codepoint = GetCodepointNext(text, &size);
        AddStep(STEP_CHAR, codepoint, 0, 0, 1);
        text += size > 0 ? size : 1;
    }
    return true;
}

// on or off, then the name
static bool RunLayer(const Command* c) {
    bool on = strcmp(c->words[0], "on") == 0;
    if (!on && strcmp(c->words[0], "off") != 0)
        return false;
    if (!MAPINFOView_ShowLayer(RestFrom(c, 1), on))
        Fail(c->line, TextFormat("No layer %s in the map view", RestFrom(c, 1)));
    return true;
}

static bool RunMapCamera(const Command* c) {
    if (!MAPINFOView_LookFromCamera((uint32_t)strtoul(c->words[0], NULL, 10)))
        Fail(c->line, "No map is open, or it has no such camera");
    return true;
}

// The date of the open map: "date 1986-12-02 10:00", "date off" (without date) or "date default" (as at the start)
static bool RunDate(const Command* c) {
    WEATHER_Date date = { 0 };
    bool off = strcmp(c->words[0], "off") == 0, byDefault = strcmp(c->words[0], "default") == 0;
    bool valid = off || byDefault || (c->count == 2 && sscanf(c->words[0], "%d-%d-%d", &date.year, &date.month, &date.day) == 3 &&
        sscanf(c->words[1], "%d:%d", &date.hour, &date.minute) == 2);
    if (!valid)
        Fail(c->line, "Use date <yyyy-mm-dd> <hh:mm>, date off or date default");
    else if (!MAPINFOView_SetDate(off || byDefault ? NULL : &date, !off))
        Fail(c->line, "No map is open");
    return true;
}

static bool RunCamera(const Command* c) {
    float v[6];
    for (int i = 0; i < 6; i++)
        v[i] = (float)atof(c->words[i]);
    if (!Views_Look((Vector3) { v[0], v[1], v[2] }, (Vector3) { v[3], v[4], v[5] }))
        Fail(c->line, "The open view has no free camera");
    return true;
}

// The cutscenes of the open map, one per line
static bool RunCutscenes(const Command* c) {
    uint32_t count = MAPINFOView_CutsceneCount();
    if (count == 0)
        Fail(c->line, MAPINFOView_IsOpen() ? "The map has no cutscenes" : "No map is open");
    for (uint32_t i = 0; i < count; i++)
        Answer("", MAPINFOView_CutsceneText(i));
    return true;
}

// The references of the calls of the program of the open map, one per line
static bool RunProgram(const Command* c) {
    uint32_t count = MAPINFOView_ProgramCount();
    if (count == 0)
        Fail(c->line, MAPINFOView_IsOpen() ? "The map has no program" : "No map is open");
    for (uint32_t i = 0; i < count; i++)
        Answer("", MAPINFOView_ProgramText(i));
    return true;
}

// The frame of the open cutscene, its duration and whether it plays (after cutscene, seek, play and pause)
static void PrintPlayback(const Command* c) {
    uint32_t frame, duration;
    bool playing;
    if (AUTHView_Playback(&frame, &duration, &playing))
        Answer("Cutscene: ", TextFormat("frame %u/%u %s", frame, duration, playing ? "playing" : "paused"));
    else
        Fail(c->line, "No cutscene is open");
}

// Opens a cutscene of the map paused at its first frame: the number of one of the SCEX chunk, or the name (and the
// folder) of one loaded by the program
static bool RunCutscene(const Command* c) {
    if (!MAPINFOView_IsOpen())
        Fail(c->line, "No map is open");
    else if (!MAPINFOView_PlayCutscene(c->words[0], c->words[1]))
        Fail(c->line, TextFormat("Cutscene %s not found or not loaded (see cutscenes)", c->argument));
    else {
        AUTHView_SetPlaying(false);
        AUTHView_Seek(0);
        PrintPlayback(c);
    }
    return true;
}

static bool RunSeek(const Command* c) {
    AUTHView_Seek((uint32_t)strtoul(c->words[0], NULL, 10));
    PrintPlayback(c);
    return true;
}

// play and pause
static bool RunPlay(const Command* c) {
    AUTHView_SetPlaying(strcmp(c->name, "play") == 0);
    PrintPlayback(c);
    return true;
}

// The image is of the first frame drawn before the mouse is released
static bool RunResize(const Command* c) {
    g_script.shot = c->words[3];
    if (!WindowFrame_SimulateResize(atoi(c->words[0]), atoi(c->words[1]), atoi(c->words[2])))
        Fail(c->line, "The window has no title bar of its own");
    g_script.shot = NULL;
    return true;
}

static bool RunDialog(const Command* c) {
    Dialog_Answer(c->argument);
    return true;
}

// The commands with the number of words of their arguments, but quit
static const struct {
    const char* name;
    int         least, most;
    bool        (*run)(const Command* command);
} g_commands[] = {
    { "open", 0, MAX_WORDS, RunOpen },
    { "close", 0, MAX_WORDS, RunClose },
    { "home", 1, 1, RunHome },
    { "memory", 0, 0, RunMemory },
    { "mapkind", 1, 1, RunMapKind },
    { "cutscenekind", 1, 1, RunCutsceneKind },
    { "select", 1, MAX_WORDS, RunSelect },
    { "entry", 1, MAX_WORDS, RunEntry },
    { "thumbs", 2, 2, RunThumbs },
    { "frames", 0, MAX_WORDS, RunFrames },
    { "shot", 0, MAX_WORDS, RunShot },
    { "thumb", 3, MAX_WORDS, RunThumb },
    { "character", 2, MAX_WORDS, RunCharacter },
    { "portrait", 0, MAX_WORDS, RunPortrait },
    { "status", 0, MAX_WORDS, RunStatus },
    { "move", 2, 2, RunMove },
    { "click", 2, MAX_WORDS, RunClick },
    { "drag", 4, MAX_WORDS, RunDrag },
    { "wheel", 3, 3, RunWheel },
    { "key", 1, 1, RunKey },
    { "hold", 2, 2, RunKey },
    { "type", 0, MAX_WORDS, RunType },
    { "layer", 2, MAX_WORDS, RunLayer },
    { "mapcamera", 1, 1, RunMapCamera },
    { "date", 1, MAX_WORDS, RunDate },
    { "camera", 6, 6, RunCamera },
    { "cutscenes", 0, MAX_WORDS, RunCutscenes },
    { "program", 0, MAX_WORDS, RunProgram },
    { "cutscene", 1, MAX_WORDS, RunCutscene },
    { "seek", 1, 1, RunSeek },
    { "play", 0, 0, RunPlay },
    { "pause", 0, 0, RunPlay },
    { "resize", 3, MAX_WORDS, RunResize },
    { "dialog", 1, MAX_WORDS, RunDialog },
};

// Runs a command, or turns it into steps. line is its line in the script, or 0 if it comes from the pipe. Returns false
// to end the application
static bool RunCommand(int line, char* name, char* argument) {
    if (strcmp(name, "quit") == 0)
        return false;
    Command command = { .line = line, .name = name, .argument = argument };
    snprintf(command.copy, sizeof(command.copy), "%s", argument);
    for (char* word = strtok(command.copy, " \t"); word != NULL && command.count < MAX_WORDS; word = strtok(NULL, " \t"))
        command.words[command.count++] = word;
    for (size_t i = 0; i < sizeof(g_commands) / sizeof(g_commands[0]); i++) {
        if (strcmp(g_commands[i].name, name) == 0 && command.count >= g_commands[i].least && command.count <= g_commands[i].most &&
            g_commands[i].run(&command))
            return true;
    }
    Fail(line, TextFormat("Unknown command or wrong arguments: %s %s", name, argument));
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// The steps

static void RunStep(const Step* step) {
    switch (step->type) {
    case STEP_MOVE:
        if (g_input.cursor != NULL)
            g_input.cursor(g_input.window, step->a, step->b);
        break;
    case STEP_BUTTON:
        if (g_input.button != NULL)
            g_input.button(g_input.window, step->a, step->b, 0);
        break;
    case STEP_SCROLL:
        if (g_input.scroll != NULL)
            g_input.scroll(g_input.window, 0.0, step->a);
        break;
    case STEP_KEY:
        if (g_input.key != NULL)
            g_input.key(g_input.window, step->a, 0, step->b, step->c);
        break;
    case STEP_CHAR:
        if (g_input.character != NULL)
            g_input.character(g_input.window, (unsigned int)step->a);
        break;
    case STEP_SHOT:
        // A thumbnail after a command that failed would be of what was open before
        if (step->a > 0 && g_script.errors != g_script.thumbErrors) {
            g_script.thumbErrors = g_script.errors;
            Log_Info("[Headless] Skipped %s: a command failed before it\n", step->path);
            break;
        }
        g_script.shot = step->path;
        g_script.thumbWidth = step->a;
        g_script.thumbHeight = step->b;
        break;
    }
}

// Saves the back buffer, which holds the frame drawn and not yet swapped, after drawing what rlgl still has in its batch
void Headless_Capture(void) {
    if (g_script.shot == NULL)
        return;
    rlDrawRenderBatchActive();
    Image image = LoadImageFromScreen();
    // Opaque, as on the screen: the alpha of the pixels drawn with blending isn't 255
    ImageFormat(&image, PIXELFORMAT_UNCOMPRESSED_R8G8B8);
    // A thumbnail: the middle at its proportions, scaled down
    if (g_script.thumbWidth > 0 && g_script.thumbHeight > 0 && image.width > 0 && image.height > 0) {
        float aspect = (float)g_script.thumbWidth / (float)g_script.thumbHeight;
        int width = image.width, height = image.height;
        if ((float)width / (float)height > aspect)
            width = (int)((float)height * aspect + 0.5f);
        else
            height = (int)((float)width / aspect + 0.5f);
        ImageCrop(&image, (Rectangle) { (float)((image.width - width) / 2), (float)((image.height - height) / 2), (float)width, (float)height });
        ImageResize(&image, g_script.thumbWidth, g_script.thumbHeight);
    }
    // The pictures of the home screen are DDS
    bool saved = IsFileExtension(g_script.shot, ".dds") ? PictureFile_Save(g_script.shot, image) : ExportImage(image, g_script.shot);
    if (saved)
        Log_Info("[Headless] Saved %s (%dx%d)\n", g_script.shot, image.width, image.height);
    else
        Fail(0, TextFormat("Can't save %s", g_script.shot));
    UnloadImage(image);
    g_script.shot = NULL;
    g_script.thumbWidth = g_script.thumbHeight = 0;
}

bool Headless_Bare(void) {
    return g_script.shot != NULL && g_script.thumbWidth > 0;
}

bool Headless_Update(void) {
    while (g_script.wait == 0) {
        if (g_script.stepIndex < g_script.stepCount) {
            const Step* step = &g_script.steps[g_script.stepIndex++];
            RunStep(step);
            g_script.wait = step->frames;
            continue;
        }
        g_script.stepCount = g_script.stepIndex = 0;
        if (g_script.replying) {
            ControlPipe_Reply(g_script.reply[0] != '\0' ? g_script.reply : "ok");
            g_script.replying = false;
        }

        // The next line of the script, or else the next command of the pipe, waited for without drawing frames
        int line = 0;
        char* command = NextLine();
        if (command != NULL)
            line = g_script.line++;
        else if (g_script.pipe && ControlPipe_Receive(g_script.pipeLine, sizeof(g_script.pipeLine))) {
            command = g_script.pipeLine;
            while (isspace((unsigned char)*command))
                command++;
            g_script.replying = true;
            g_script.reply[0] = '\0';
            Log_Info("[Headless] Command: %s\n", command);
        }
        else
            return false;
        if (*command == '\0' || *command == '#')
            continue;
        char* argument = command;
        while (*argument != '\0' && !isspace((unsigned char)*argument))
            argument++;
        if (*argument != '\0') {
            *argument++ = '\0';
            while (isspace((unsigned char)*argument))
                argument++;
        }
        if (!RunCommand(line, command, argument)) {
            if (g_script.replying)
                ControlPipe_Reply("ok");
            return false;
        }
    }
    g_script.wait--;
    return true;
}

bool Headless_IsActive(void) {
    return g_script.active;
}

void Headless_End(void) {
    ControlPipe_Close();
}

int Headless_Errors(void) {
    if (Dialog_PendingAnswers() > 0)
        Log_Warning("[Headless] %d dialog answers not taken\n", Dialog_PendingAnswers());
    return g_script.errors;
}
