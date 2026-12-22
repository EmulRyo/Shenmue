#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <raylib.h>
#include "audio/audioOutput.h"
#include "core/fileSystem.h"
#include "core/log.h"
#include "core/path.h"
#include "core/thread.h"
#include "formats/archive/afs.h"
#include "formats/archive/idx.h"
#include "formats/map/mapinfo.h"
#include "formats/sound/lipsync.h"
#include "formats/sound/snd.h"
#include "formats/sound/xwm.h"
#include "cutscene/cutsceneMusic.h"
#include "cutscene/cutsceneSounds.h"

#define CUTSCENESOUNDS_PATH_SIZE    1024
#define CUTSCENESOUNDS_NAME_SIZE    64
#define CUTSCENESOUNDS_PROGRAM_BANKS 16     // Banks and names of the cutscene compared in the program of the map
#define CUTSCENESOUNDS_ALL_BANKS    128     // Banks loaded by the whole program of a map (77 at most)
#define CUTSCENESOUNDS_SEQUENCE_EVENTS 16   // Events read of an effect sequence
#define CUTSCENESOUNDS_TAIL         0.498f  // Seconds that the length of a sound command adds to its sample
#define CUTSCENESOUNDS_TAIL_ERROR   0.02f
// Seconds: a bigger step of the time is a jump. More than the longest frame (Scene3D_FrameTime) from the time before the
// start, or a slow first frame would skip the sounds of the start
#define CUTSCENESOUNDS_JUMP         0.3f

// A voice clip or an effect, played by one or more commands
typedef struct {
    char    key[CUTSCENESOUNDS_NAME_SIZE];  // Clip name, or "<bank>#<effect>"
    Sound   sound;
    bool    paused;
} AUTHSound;

// A sound started at a time with a volume, or stopped (volume 0): the voice of a command, or an effect of the sequence of
// a sound command
typedef struct {
    float   time;
    int     sound;
    float   volume;
} AUTHCue;

typedef struct {
    uint32_t        soundCount;
    AUTHSound*      sounds;
    uint32_t        commandCount;
    int*            commandSounds;  // First sound of each command, -1 if none
    LIPSYNC_Record* lipSyncs;       // Of the voice of each command, zeroed if none
    const SCNCutscene* program;     // While it loads, NULL if none
    uint32_t        programCount;
    int*            programSounds;  // First sound of each sound command of the program, -1 if none
    uint32_t        cueCount;
    AUTHCue*        cues;           // In order of time
    float           lastTime;       // Time of the last update: the cues after it are played
    bool            wasPlaying;
    CutsceneSounds_Info info;
} SoundsState;

// The sounds played, and the state that CutsceneSounds_Load fills in a thread instead of them (CutsceneSounds_LoadApart)
static SoundsState g_played;
static THREAD_LOCAL SoundsState* g_loading;
static SoundsState* SoundsTarget(void) {
    return g_loading != NULL ? g_loading : &g_played;
}
#define g_sounds (*SoundsTarget())

struct CutsceneSounds_Loaded {
    SoundsState             sounds;
    CutsceneMusic_State*    music;
};

// The sounds of the previous cutscene that were playing when the next one started, until they end
static Sound*   g_ending;
static uint32_t g_endingCount;

static uint32_t Arg(const AUTH_Command* command, uint32_t arg) {
    return arg < command->argCount ? command->args[arg] : 0;
}

// Sound with a key, -1 if it isn't loaded yet
static int FindSound(const char* key) {
    for (uint32_t i = 0; i < g_sounds.soundCount; i++) {
        if (strcmp(g_sounds.sounds[i].key, key) == 0)
            return (int)i;
    }
    return -1;
}

// Uploads a mono 16-bit sound. Returns its index, -1 if it can't be loaded
static int AddSound(const char* key, const int16_t* pcm, uint32_t frameCount, uint32_t sampleRate) {
    AUTHSound* sound = &g_sounds.sounds[g_sounds.soundCount];
    snprintf(sound->key, sizeof(sound->key), "%s", key);
    Wave wave = { .frameCount = frameCount, .sampleRate = sampleRate, .sampleSize = 16, .channels = 1, .data = (void*)pcm };
    sound->sound = LoadSoundFromWave(wave);
    if (!IsSoundValid(sound->sound))
        return -1;
    return (int)g_sounds.soundCount++;
}

// Clip name and voice AFS name of a voice path: the file name, and the file name without its last 4 characters (the
// speaker and the number), e.g. "E1020B001" and "e1020" for .../01YAMA/SOUND/E1020B001.aiff
static bool VoiceNames(const char* path, char* afs, char* clip) {
    const char* name = Path_LastComponent(path);
    const char* dot = strrchr(name, '.');
    int length = (int)(dot != NULL ? dot - name : strlen(name));
    if (length <= 4 || length >= CUTSCENESOUNDS_NAME_SIZE)
        return false;
    snprintf(clip, CUTSCENESOUNDS_NAME_SIZE, "%.*s", length, name);
    snprintf(afs, CUTSCENESOUNDS_NAME_SIZE, "%.*s", length - 4, name);
    for (char* c = afs; *c != '\0'; c++)
        *c = (char)tolower((unsigned char)*c);
    return true;
}

// Decodes a voice clip: the extracted clip <scene>/stream/pc/<language>/<afs>/<clip>.xwm, or the clip in <afs>.afs, in
// the scene folders of AudioScenes, in English or else in Japanese
static int16_t* DecodeVoice(const FilePathList* scenes, const char* afs, const char* clip, XWM_Info* info) {
    const char* languages[2] = { "eng", "jap" };
    for (int l = 0; l < 2; l++) {
        for (unsigned int r = 0; r < scenes->count; r++) {
            char path[CUTSCENESOUNDS_PATH_SIZE];
            snprintf(path, sizeof(path), "%s/stream/pc/%s/%s/%s.xwm", scenes->paths[r], languages[l], afs, clip);
            if (FS_FileExists(path))
                return XWM_Decode(path, info);
            snprintf(path, sizeof(path), "%s/stream/pc/%s/%s.afs", scenes->paths[r], languages[l], afs);
            if (!FS_FileExists(path))
                continue;
            size_t size = 0;
            uint8_t* data = AFS_LoadNamedEntry(path, clip, &size);
            if (data == NULL)
                continue;
            int16_t* pcm = XWM_DecodeMemory(data, size, clip, info);
            free(data);
            return pcm;
        }
    }
    return NULL;
}

// The folders where the audio archives can be: the folders next to the folder that contains the scene folders, and
// that folder
static FilePathList AudioRoots(const char* sceneFolder) {
    char root[CUTSCENESOUNDS_PATH_SIZE], outer[CUTSCENESOUNDS_PATH_SIZE];
    snprintf(root, sizeof(root), "%s", sceneFolder);
    Path_ToParent(root);  // scene
    Path_ToParent(root);  // The folder that contains the scene folders
    snprintf(outer, sizeof(outer), "%s", root);
    FilePathList roots = { 0 };
    if (Path_ToParent(outer))
        roots = FS_ListFilesEx(outer, "DIRS*", false);
    // The folder of the scene folders first
    FilePathList all = { 0 };
    all.paths = calloc(roots.count + 1, sizeof(char*));
    if (all.paths == NULL) {
        FS_FreeList(roots);
        return all;
    }
    all.paths[all.count] = malloc(strlen(root) + 1);
    if (all.paths[all.count] != NULL)
        strcpy(all.paths[all.count++], root);
    for (unsigned int i = 0; i < roots.count; i++) {
        all.paths[all.count] = malloc(strlen(roots.paths[i]) + 1);
        if (all.paths[all.count] == NULL)
            break;
        strcpy(all.paths[all.count], roots.paths[i]);
        Path_ToSlashes(all.paths[all.count]);
        if (strcmp(all.paths[all.count], root) != 0)
            all.count++;
        else
            free(all.paths[all.count]);
    }
    FS_FreeList(roots);
    return all;
}

static void FreeRoots(FilePathList* roots) {
    for (unsigned int i = 0; i < roots->count; i++)
        free(roots->paths[i]);
    free(roots->paths);
}

// Adds a copy of a path to a list with room for it
static void AddPath(FilePathList* list, const char* path) {
    list->paths[list->count] = malloc(strlen(path) + 1);
    if (list->paths[list->count] != NULL)
        strcpy(list->paths[list->count++], path);
}

// The scene folders where the voices of a scene folder can be (e.g. scene/01): that one in each of the audio roots
// (AudioRoots), then the other scene folders of the roots. A map of a disk can be played by the scenes of another one,
// whose voices are only in the scene folder of that disk (scene/01/yd8s by the scenes of scene/02, whose 01gar.afs is
// in scene/02/stream)
static FilePathList AudioScenes(const char* sceneFolder) {
    FilePathList roots = AudioRoots(sceneFolder);
    const char* scene = Path_LastComponent(sceneFolder);
    FilePathList* others = calloc(roots.count + 1, sizeof(FilePathList));
    unsigned int total = roots.count;
    for (unsigned int r = 0; others != NULL && r < roots.count; r++) {
        char folder[CUTSCENESOUNDS_PATH_SIZE];
        snprintf(folder, sizeof(folder), "%s/scene", roots.paths[r]);
        if (FS_DirectoryExists(folder))
            others[r] = FS_ListFilesEx(folder, "DIRS*", false);
        total += others[r].count;
    }
    FilePathList all = { 0 };
    all.paths = calloc(total + 1, sizeof(char*));
    for (unsigned int r = 0; all.paths != NULL && r < roots.count; r++) {
        char path[CUTSCENESOUNDS_PATH_SIZE];
        snprintf(path, sizeof(path), "%s/scene/%s", roots.paths[r], scene);
        AddPath(&all, path);
    }
    for (unsigned int r = 0; others != NULL && r < roots.count; r++) {
        for (unsigned int i = 0; all.paths != NULL && i < others[r].count; i++) {
            char path[CUTSCENESOUNDS_PATH_SIZE], stream[CUTSCENESOUNDS_PATH_SIZE];
            snprintf(path, sizeof(path), "%s", others[r].paths[i]);
            Path_ToSlashes(path);
            snprintf(stream, sizeof(stream), "%s/stream", path);
            if (strcmp(Path_LastComponent(path), scene) != 0 && FS_DirectoryExists(stream))
                AddPath(&all, path);
        }
        FS_FreeList(others[r]);
    }
    free(others);
    FreeRoots(&roots);
    return all;
}

// The lip-sync record of a voice clip: in the table that the IDX file of its voice AFS gives for it, in English or else in
// Japanese. Returns false if there is none
static bool LoadLipSync(const FilePathList* scenes, const char* afs, const char* clip, LIPSYNC_Record* record) {
    const char* languages[2] = { "eng", "jap" };
    for (int l = 0; l < 2; l++) {
        for (unsigned int r = 0; r < scenes->count; r++) {
            char path[CUTSCENESOUNDS_PATH_SIZE], idx[CUTSCENESOUNDS_PATH_SIZE];
            snprintf(path, sizeof(path), "%s/stream/pc/%s/%s.afs", scenes->paths[r], languages[l], afs);
            snprintf(idx, sizeof(idx), "%s/stream/pc/%s/%s.idx", scenes->paths[r], languages[l], afs);
            uint32_t table, offset, count;
            if (!FS_FileExists(path) || !FS_FileExists(idx) || !IDX_FindLipSync(idx, clip, &table, &offset))
                continue;
            size_t size = 0;
            uint8_t* data = AFS_LoadEntry(path, table, &size, &count);
            if (data == NULL)
                continue;
            bool read = LIPSYNC_Read(data, size, offset, record);
            free(data);
            if (read)
                return true;
        }
    }
    return false;
}

// The folder of the authoring tool of a voice path, lower-case: "01114" for .../AUTH01/01114/SOUND/01201014166.aiff
static bool VoiceFolder(const char* path, char* folder) {
    const char* sound = strstr(path, "/SOUND/");
    if (sound == NULL)
        return false;
    const char* start = sound;
    while (start > path && start[-1] != '/')
        start--;
    int length = (int)(sound - start);
    if (length == 0 || length >= CUTSCENESOUNDS_NAME_SIZE)
        return false;
    for (int i = 0; i < length; i++)
        folder[i] = (char)tolower((unsigned char)start[i]);
    folder[length] = '\0';
    return true;
}

static int CompareNames(const void* a, const void* b) {
    return strcmp((const char*)a, (const char*)b);
}

// The voice clips of an AFS, in the order of their names, from its IDX, in the first scene folder that has it, in
// English or else in Japanese. Returns their number, 0 if there is no such AFS
static uint32_t ArchiveClips(const FilePathList* scenes, const char* afs, char (**clips)[IDX_NAME_SIZE]) {
    const char* languages[2] = { "eng", "jap" };
    for (int l = 0; l < 2; l++) {
        for (unsigned int r = 0; r < scenes->count; r++) {
            char path[CUTSCENESOUNDS_PATH_SIZE], idx[CUTSCENESOUNDS_PATH_SIZE];
            snprintf(path, sizeof(path), "%s/stream/pc/%s/%s.afs", scenes->paths[r], languages[l], afs);
            snprintf(idx, sizeof(idx), "%s/stream/pc/%s/%s.idx", scenes->paths[r], languages[l], afs);
            FS_File* file = FS_Open(path);
            if (file == NULL)
                continue;
            uint32_t header[2] = { 0 };
            bool read = FS_Read(file, header, sizeof(header)) == sizeof(header) && memcmp(header, "AFS\0", 4) == 0;
            FS_Close(file);
            if (!read || header[1] == 0 || header[1] > 4096)
                continue;
            char (*names)[IDX_NAME_SIZE] = calloc(header[1], IDX_NAME_SIZE);
            if (names == NULL || !IDX_LoadEntryNames(idx, names, header[1])) {
                free(names);
                continue;
            }
            // The lip-sync tables have no name
            uint32_t count = 0;
            for (uint32_t i = 0; i < header[1]; i++) {
                if (names[i][0] != '\0')
                    memmove(names[count++], names[i], IDX_NAME_SIZE);
            }
            qsort(names, count, IDX_NAME_SIZE, CompareNames);
            *clips = names;
            return count;
        }
    }
    return 0;
}

// The clip of a voice whose name is in no voice AFS: the clips of /AUTH01/01114/SOUND/01201014166.aiff and
// 01201014167.aiff of scene/01/yq14 are A01114A001 and A01114B001 of a01114.afs, the AFS of the folder (that the
// program of the map also names). The voices of the folder in the cutscene are taken in the order of their names, as
// the clips of the AFS, when there are as many
static bool RenamedVoice(const AUTH_Sequence* sequence, const FilePathList* scenes, uint32_t name, char* afs, char* clip) {
    char folder[CUTSCENESOUNDS_NAME_SIZE];
    if (!VoiceFolder(sequence->sounds[name], folder))
        return false;
    // The distinct clips of the voices of the folder, sorted
    char (*voices)[CUTSCENESOUNDS_NAME_SIZE] = calloc(sequence->commandCount + 1, CUTSCENESOUNDS_NAME_SIZE);
    if (voices == NULL)
        return false;
    uint32_t voiceCount = 0;
    for (uint32_t i = 0; i < sequence->commandCount; i++) {
        const AUTH_Command* command = &sequence->commands[i];
        char other[CUTSCENESOUNDS_NAME_SIZE], otherAfs[CUTSCENESOUNDS_NAME_SIZE], otherClip[CUTSCENESOUNDS_NAME_SIZE];
        if (command->opcode != AUTH_COMMAND_VOICE || Arg(command, 1) >= sequence->soundCount ||
            !VoiceFolder(sequence->sounds[Arg(command, 1)], other) || strcmp(other, folder) != 0 ||
            !VoiceNames(sequence->sounds[Arg(command, 1)], otherAfs, otherClip))
            continue;
        bool known = false;
        for (uint32_t k = 0; k < voiceCount && !known; k++)
            known = strcmp(voices[k], otherClip) == 0;
        if (!known)
            snprintf(voices[voiceCount++], CUTSCENESOUNDS_NAME_SIZE, "%s", otherClip);
    }
    qsort(voices, voiceCount, CUTSCENESOUNDS_NAME_SIZE, CompareNames);
    char archive[CUTSCENESOUNDS_NAME_SIZE + 1];
    snprintf(archive, sizeof(archive), "a%s", folder);
    char (*clips)[IDX_NAME_SIZE] = NULL;
    uint32_t clipCount = ArchiveClips(scenes, archive, &clips);
    bool found = false;
    for (uint32_t k = 0; clipCount == voiceCount && k < voiceCount && !found; k++) {
        if (strcmp(voices[k], clip) == 0) {
            snprintf(afs, CUTSCENESOUNDS_NAME_SIZE, "%s", archive);
            snprintf(clip, CUTSCENESOUNDS_NAME_SIZE, "%s", clips[k]);
            found = true;
        }
    }
    free(clips);
    free(voices);
    return found;
}

int16_t* CutsceneSounds_DecodeMusicClip(const char* sceneFolder, const char* clip, uint32_t* frameCount, uint32_t* sampleRate) {
    FilePathList scenes = AudioScenes(sceneFolder);
    int16_t* pcm = NULL;
    XWM_Info info = { 0 };
    for (int n = 1; n <= 9 && pcm == NULL; n++) {
        char afs[CUTSCENESOUNDS_NAME_SIZE];
        snprintf(afs, sizeof(afs), "bgm%02d", n);
        pcm = DecodeVoice(&scenes, afs, clip, &info);
    }
    FreeRoots(&scenes);
    // The clips are mono: the first channel of another
    if (pcm != NULL && info.channels > 1) {
        for (uint32_t i = 0; i < info.frameCount; i++)
            pcm[i] = pcm[i * info.channels];
    }
    *frameCount = pcm != NULL ? info.frameCount : 0;
    *sampleRate = pcm != NULL ? info.sampleRate : 0;
    return pcm;
}

static void LoadVoices(const AUTH_Sequence* sequence, const char* sceneFolder) {
    FilePathList scenes = AudioScenes(sceneFolder);
    for (uint32_t i = 0; i < sequence->commandCount; i++) {
        const AUTH_Command* command = &sequence->commands[i];
        if (command->opcode != AUTH_COMMAND_VOICE)
            continue;
        g_sounds.info.voiceCommands++;
        uint32_t name = Arg(command, 1);
        char afs[CUTSCENESOUNDS_NAME_SIZE], clip[CUTSCENESOUNDS_NAME_SIZE];
        if (name >= sequence->soundCount || !VoiceNames(sequence->sounds[name], afs, clip))
            continue;
        int sound = FindSound(clip);
        if (sound < 0) {
            XWM_Info info;
            int16_t* pcm = DecodeVoice(&scenes, afs, clip, &info);
            char renamedAfs[CUTSCENESOUNDS_NAME_SIZE], renamed[CUTSCENESOUNDS_NAME_SIZE];
            snprintf(renamed, sizeof(renamed), "%s", clip);
            if (pcm == NULL && RenamedVoice(sequence, &scenes, name, renamedAfs, renamed)) {
                Log_Info("[CutsceneSounds_Load]: Voice clip %s is %s of %s.afs\n", clip, renamed, renamedAfs);
                snprintf(afs, sizeof(afs), "%s", renamedAfs);
                snprintf(clip, sizeof(clip), "%s", renamed);
                sound = FindSound(clip);
                if (sound < 0)
                    pcm = DecodeVoice(&scenes, afs, clip, &info);
            }
            if (sound < 0 && pcm == NULL) {
                Log_Warning("[CutsceneSounds_Load]: Voice clip %s not found in %s.afs\n", clip, afs);
                continue;
            }
            if (sound < 0) {
                sound = AddSound(clip, pcm, info.frameCount, info.sampleRate);
                free(pcm);
            }
        }
        g_sounds.commandSounds[i] = sound;
        g_sounds.info.voices += sound >= 0;
        if (LoadLipSync(&scenes, afs, clip, &g_sounds.lipSyncs[i]))
            g_sounds.info.lipSyncs++;
    }
    FreeRoots(&scenes);
}

// Group and sequence of the sound of a sound command: the low and the high 16 bits of its sound ID. Returns false if the
// command plays no sound (another command, or the sound ID 0xFFFFFFFF)
static bool CommandSequence(const AUTH_Command* command, uint16_t* group, uint32_t* index) {
    uint32_t id = Arg(command, 1);
    if (command->opcode != AUTH_COMMAND_SOUND || command->argCount < 2 || id == 0xFFFFFFFF)
        return false;
    *group = (uint16_t)(id & 0xFFFF);
    *index = id >> 16;
    return true;
}

// Effect sequence of a bank with a group ID and an index in its group, NULL if none
static const SND_Sequence* FindSequence(const SND_Bank* bank, uint16_t group, uint32_t index) {
    for (uint32_t i = 0; i < bank->sequenceCount; i++) {
        const SND_Sequence* sequence = &bank->sequences[i];
        if (sequence->groupID == group && sequence->index == index)
            return sequence->type == SND_SEQUENCE_EFFECT ? sequence : NULL;
    }
    return NULL;
}

// Effect sequence of a sound command in a bank, NULL if none
static const SND_Sequence* CommandSoundSequence(const SND_Bank* bank, const AUTH_Command* command) {
    uint16_t group;
    uint32_t index;
    return CommandSequence(command, &group, &index) ? FindSequence(bank, group, index) : NULL;
}

// Effect sequence of a sound command of the program (its sound ID), NULL if none
static const SND_Sequence* ProgramSequence(const SND_Bank* bank, uint32_t id) {
    return id != 0xFFFFFFFF ? FindSequence(bank, (uint16_t)(id & 0xFFFF), id >> 16) : NULL;
}

// Split of the effect program that plays an effect, NULL if none
static const SND_Split* EffectSplit(const SND_Bank* bank, int effect) {
    if (!bank->hasEffectProgram || bank->effectProgram.layerCount == 0 || effect < 0 || effect > 127)
        return NULL;
    const SND_Layer* layer = &bank->effectProgram.layers[0];
    int split = layer->keyMap[effect];
    if (split < 0 || (uint32_t)split >= layer->splitCount || layer->splits[split].sample >= bank->sampleCount)
        return NULL;
    return &layer->splits[split];
}

// Path of a bank in the sound folder of a scene folder, as named or in lower case. Returns false if there is none
static bool SceneBankPath(const char* sceneFolder, const char* name, char* path, size_t size) {
    snprintf(path, size, "%s/sound/%s", sceneFolder, name);
    if (FS_FileExists(path))
        return true;
    char lower[CUTSCENESOUNDS_NAME_SIZE];
    Text_Lower(name, lower, sizeof(lower));
    snprintf(path, size, "%s/sound/%s", sceneFolder, lower);
    return FS_FileExists(path);
}

bool CutsceneSounds_BankPath(const char* sceneFolder, const char* name, char* path, size_t size) {
    if (SceneBankPath(sceneFolder, name, path, size))
        return true;
    char parent[CUTSCENESOUNDS_PATH_SIZE];
    snprintf(parent, sizeof(parent), "%s", sceneFolder);
    if (!Path_ToParent(parent) || !FS_DirectoryExists(parent))
        return false;
    FilePathList others = FS_ListFilesEx(parent, "DIRS*", false);
    bool found = false;
    for (unsigned int i = 0; i < others.count && !found; i++)
        found = !Path_Equals(others.paths[i], sceneFolder) && SceneBankPath(others.paths[i], name, path, size);
    FS_FreeList(others);
    return found;
}

// Names the program of the map loads with the cutscene: its name (the name of its PKS, e.g. DJHN_07) and the names of
// the AFS of its voices (e.g. 01JUCEA). Returns their number
static uint32_t CutsceneKeys(const AUTH_Sequence* sequence, const char* name, char keys[][CUTSCENESOUNDS_NAME_SIZE], uint32_t maxKeys) {
    uint32_t count = 0;
    snprintf(keys[count++], CUTSCENESOUNDS_NAME_SIZE, "%s", name);
    for (uint32_t i = 0; i < sequence->commandCount && count < maxKeys; i++) {
        const AUTH_Command* command = &sequence->commands[i];
        char afs[CUTSCENESOUNDS_NAME_SIZE], clip[CUTSCENESOUNDS_NAME_SIZE];
        if (command->opcode != AUTH_COMMAND_VOICE || Arg(command, 1) >= sequence->soundCount ||
            !VoiceNames(sequence->sounds[Arg(command, 1)], afs, clip))
            continue;
        bool known = false;
        for (uint32_t k = 0; k < count && !known; k++)
            known = strcmp(keys[k], afs) == 0;
        if (!known)
            snprintf(keys[count++], CUTSCENESOUNDS_NAME_SIZE, "%s", afs);
    }
    return count;
}

// A bank loaded by the program of the map in a slot
typedef struct {
    const char* name;
    bool        valid;
    SND_Bank    bank;
} SlotBank;

// The banks of the slots, and the bank of each sound command, NULL if none has its sequence: those of the cutscene, then
// those of the program
typedef struct {
    uint32_t            bankCount;
    SlotBank*           banks;      // Of each bank of the program, not valid if it isn't found or is the same as another
    const SlotBank**    commands;
    bool*               silent;     // Of each command, without a sequence in the bank of the slots that plays others
} SlotBanks;

static void FreeSlotBanks(SlotBanks* slots) {
    for (uint32_t i = 0; slots->banks != NULL && i < slots->bankCount; i++) {
        if (slots->banks[i].valid)
            SND_Free(&slots->banks[i].bank);
    }
    free(slots->banks);
    free(slots->commands);
    free(slots->silent);
    memset(slots, 0, sizeof(*slots));
}

// The bank of a sound command given at a frame: the one with its sequence in the slots at that frame. NULL if none
static const SlotBank* SlotBankAt(const SlotBanks* slots, uint32_t frame, uint32_t id) {
    const SlotBank* loaded[SCNCUTSCENE_SOUND_SLOTS] = { NULL };
    for (uint32_t i = 0; i < slots->bankCount; i++) {
        const SCNCutscene_Bank* bank = &g_sounds.program->banks[i];
        if (bank->frame > frame || bank->slot >= SCNCUTSCENE_SOUND_SLOTS)
            continue;
        loaded[bank->slot] = NULL;
        for (uint32_t b = 0; b < slots->bankCount && loaded[bank->slot] == NULL; b++) {
            if (slots->banks[b].valid && Path_Equals(slots->banks[b].name, bank->name))
                loaded[bank->slot] = &slots->banks[b];
        }
    }
    for (int s = 0; s < SCNCUTSCENE_SOUND_SLOTS; s++) {
        if (loaded[s] != NULL && ProgramSequence(&loaded[s]->bank, id) != NULL)
            return loaded[s];
    }
    return NULL;
}

// Loads the banks that the program loads in the slots before and during the cutscene, and finds in them those of the
// sound commands. Returns false if there is no memory
static bool LoadSlotBanks(const AUTH_Sequence* sequence, const char* sceneFolder, SlotBanks* slots) {
    const SCNCutscene* program = g_sounds.program;
    memset(slots, 0, sizeof(*slots));
    slots->bankCount = program != NULL ? program->bankCount : 0;
    slots->banks = calloc(slots->bankCount + 1, sizeof(SlotBank));
    slots->commands = calloc(sequence->commandCount + g_sounds.programCount + 1, sizeof(SlotBank*));
    slots->silent = calloc(sequence->commandCount + g_sounds.programCount + 1, sizeof(bool));
    if (slots->banks == NULL || slots->commands == NULL || slots->silent == NULL) {
        FreeSlotBanks(slots);
        return false;
    }
    for (uint32_t i = 0; i < slots->bankCount; i++) {
        SlotBank* bank = &slots->banks[i];
        bank->name = program->banks[i].name;
        bool known = program->banks[i].slot >= SCNCUTSCENE_SOUND_SLOTS;
        for (uint32_t b = 0; b < i && !known; b++)
            known = Path_Equals(slots->banks[b].name, bank->name);
        char path[CUTSCENESOUNDS_PATH_SIZE];
        bank->valid = !known && CutsceneSounds_BankPath(sceneFolder, bank->name, path, sizeof(path)) && SND_Load(path, &bank->bank);
    }
    for (uint32_t i = 0; i < sequence->commandCount; i++) {
        const AUTH_Command* command = &sequence->commands[i];
        if (command->opcode == AUTH_COMMAND_SOUND && command->argCount >= 2)
            slots->commands[i] = SlotBankAt(slots, command->frame, Arg(command, 1));
    }
    for (uint32_t i = 0; i < g_sounds.programCount; i++)
        slots->commands[sequence->commandCount + i] = SlotBankAt(slots, program->sounds[i].frame, program->sounds[i].command);
    // The commands of the cutscene of the group of others that have a bank, without a sequence in it: the bank of the group
    // is known, so they play nothing (e.g. the sequences 6 and 7 of a1_butu.snd, which has 6, in the cutscene 15 of
    // scene/02/jomo)
    for (uint32_t i = 0; i < sequence->commandCount; i++) {
        uint16_t group, otherGroup;
        uint32_t index, otherIndex;
        if (slots->commands[i] != NULL || !CommandSequence(&sequence->commands[i], &group, &index))
            continue;
        for (uint32_t k = 0; k < sequence->commandCount && !slots->silent[i]; k++)
            slots->silent[i] = slots->commands[k] != NULL && CommandSequence(&sequence->commands[k], &otherGroup, &otherIndex) &&
                otherGroup == group;
    }
    return true;
}

// Whether the length of a sound command (argument 8, only with 9 arguments) is that of the sample that it starts in a
// bank, 0.498 s longer. It tells the bank that the cutscene was made for: it is so in nine of ten commands of the
// cutscenes whose bank is known, and only in a few with any other bank
static bool IsLengthOf(const SND_Bank* bank, const SND_Sequence* effects, const AUTH_Command* command) {
    uint8_t runningStatus = 0;
    SND_Event event;
    if (SND_ReadEvent(bank, effects->offset + 1, true, &runningStatus, &event) == 0 || (event.status & 0xF0) != 0xD0)
        return false;
    const SND_Split* split = EffectSplit(bank, event.data[0]);
    if (split == NULL || bank->samples[split->sample].sampleRate == 0)
        return false;
    uint32_t bits = Arg(command, 8);
    float length;
    memcpy(&length, &bits, sizeof(length));
    const SND_Sample* sample = &bank->samples[split->sample];
    return fabsf(length - (float)sample->frameCount / sample->sampleRate - CUTSCENESOUNDS_TAIL) < CUTSCENESOUNDS_TAIL_ERROR;
}

// How well a bank fits the sound commands without a bank in the slots
typedef struct {
    uint32_t    commands;   // With a sequence in the bank
    uint32_t    lengths;    // Different sounds with the length of its sample
} BankScore;

// Whether a sound command without a bank in the slots is the first one of its sound: the steps, repeated and the same in
// many banks, count once
static bool IsFirstOfSound(const AUTH_Sequence* sequence, const SlotBanks* slots, uint32_t command) {
    for (uint32_t i = 0; i < command; i++) {
        if (sequence->commands[i].opcode == AUTH_COMMAND_SOUND && slots->commands[i] == NULL && !slots->silent[i] &&
            sequence->commands[i].argCount >= 9 && Arg(&sequence->commands[i], 1) == Arg(&sequence->commands[command], 1))
            return false;
    }
    return true;
}

static BankScore ScoreBank(const AUTH_Sequence* sequence, const SlotBanks* slots, const SND_Bank* bank) {
    BankScore score = { 0 };
    for (uint32_t i = 0; i < sequence->commandCount; i++) {
        const SND_Sequence* effects = slots->commands[i] == NULL && !slots->silent[i] ?
            CommandSoundSequence(bank, &sequence->commands[i]) : NULL;
        score.commands += effects != NULL;
        score.lengths += effects != NULL && IsFirstOfSound(sequence, slots, i) && IsLengthOf(bank, effects, &sequence->commands[i]);
    }
    for (uint32_t i = 0; i < g_sounds.programCount; i++)
        score.commands += slots->commands[sequence->commandCount + i] == NULL && !slots->silent[sequence->commandCount + i] &&
            ProgramSequence(bank, g_sounds.program->sounds[i].command) != NULL;
    return score;
}

static bool IsBetter(BankScore a, BankScore b, bool sure) {
    return sure && a.lengths != b.lengths ? a.lengths > b.lengths : a.commands > b.commands;
}

// The different sounds of the commands without a bank in the slots that have a length
static uint32_t CountLengths(const AUTH_Sequence* sequence, const SlotBanks* slots) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < sequence->commandCount; i++) {
        uint16_t group;
        uint32_t index;
        uint32_t bits = Arg(&sequence->commands[i], 8);
        float length;
        memcpy(&length, &bits, sizeof(length));
        count += slots->commands[i] == NULL && !slots->silent[i] && CommandSequence(&sequence->commands[i], &group, &index) &&
            sequence->commands[i].argCount >= 9 && length > 0.0f && IsFirstOfSound(sequence, slots, i);
    }
    return count;
}

// A bank chosen by its score
typedef struct {
    bool        found;
    SND_Bank    bank;
    char        name[CUTSCENESOUNDS_NAME_SIZE];
} BestBank;

// Loads, among some banks of the sound folder of the scene, the one that fits best the sound commands of the cutscene and
// of the program without a bank in the slots: the one with a sequence for the most of them, or with sure, the one with the
// samples of the lengths of the most sounds, if they are more than half. It has to have more than any other one. Returns
// false if there is none
static bool LoadBestBank(const AUTH_Sequence* sequence, const SlotBanks* slots, const char* sceneFolder, const char* const* names,
    uint32_t nameCount, const char* source, bool sure, BestBank* best) {
    BankScore bestScore = { 0 }, secondScore = { 0 };
    memset(best, 0, sizeof(*best));
    for (uint32_t n = 0; n < nameCount; n++) {
        char path[CUTSCENESOUNDS_PATH_SIZE];
        SND_Bank candidate;
        if (!CutsceneSounds_BankPath(sceneFolder, names[n], path, sizeof(path)) || !SND_Load(path, &candidate))
            continue;
        BankScore score = ScoreBank(sequence, slots, &candidate);
        if (IsBetter(score, bestScore, sure)) {
            secondScore = bestScore;
            bestScore = score;
            if (best->found)
                SND_Free(&best->bank);
            best->bank = candidate;
            best->found = true;
            snprintf(best->name, sizeof(best->name), "%s", names[n]);
        }
        else {
            if (IsBetter(score, secondScore, sure))
                secondScore = score;
            SND_Free(&candidate);
        }
    }
    uint32_t lengths = CountLengths(sequence, slots);
    Log_Info("[CutsceneSounds_Load]: %u banks of %s: %s, %u commands with a sequence (%u in the next bank), %u of %u lengths "
        "(%u in the next bank)\n", nameCount, source, best->found ? best->name : "none", bestScore.commands, secondScore.commands,
        bestScore.lengths, lengths, secondScore.lengths);
    if (best->found && (!IsBetter(bestScore, secondScore, sure) || (sure && bestScore.lengths * 2 <= lengths))) {
        SND_Free(&best->bank);
        best->found = false;
    }
    return best->found;
}

// Loads the bank of the sounds of the cutscene without a bank in the slots (see LoadBestBank): among the banks loaded by
// the functions of the program of its map (its mapinfo.bin) that also load the name of the cutscene or of the AFS of its
// voices, or else among the banks of the SNDD chunk of the map (e.g. a1_prolg.snd for the cutscenes of scene/01/op00), or
// else among all the banks loaded by the program (e.g. n1014_4.snd, loaded with qtebat.snd, for the cutscene 0 of the SCEX
// chunk of scene/01/d000, whose name is the map), or else in the whole sound folder of the scene (s1_sekai.snd, that no
// program names, for the cutscenes of scene/02/dski). The first one with the samples of the lengths of the commands is
// taken, or else the first one with their sequences, but for the last list. Returns false if there is none
static bool LoadProgramBank(const AUTH_Sequence* sequence, const SlotBanks* slots, const char* sceneFolder, const char* mapinfo,
    const char* cutscene, BestBank* best) {
    char keys[CUTSCENESOUNDS_PROGRAM_BANKS][CUTSCENESOUNDS_NAME_SIZE];
    const char* keyPointers[CUTSCENESOUNDS_PROGRAM_BANKS];
    uint32_t keyCount = CutsceneKeys(sequence, cutscene, keys, CUTSCENESOUNDS_PROGRAM_BANKS);
    for (uint32_t k = 0; k < keyCount; k++)
        keyPointers[k] = keys[k];
    MAPINFO_File map;
    if (!FS_FileExists(mapinfo) || !MAPINFO_Load(mapinfo, &map)) {
        Log_Warning("[CutsceneSounds_Load]: The bank of the sounds isn't known: no mapinfo.bin of the map\n");
        return false;
    }
    bool found = false;
    // First the bank that the lengths tell, if the commands have them
    for (int sure = CountLengths(sequence, slots) > 0; sure >= 0 && !found; sure--) {
        const char* names[CUTSCENESOUNDS_ALL_BANKS];
        uint32_t nameCount = MAPINFO_ProgramBanks(&map, keyPointers, keyCount, names, CUTSCENESOUNDS_PROGRAM_BANKS);
        char source[CUTSCENESOUNDS_NAME_SIZE + 32];
        snprintf(source, sizeof(source), "the program of the map with %s", keys[0]);
        found = nameCount > 0 && LoadBestBank(sequence, slots, sceneFolder, names, nameCount, source, sure, best);
        if (!found && (nameCount == 0 || sure)) {
            nameCount = 0;
            for (uint32_t i = 0; i < map.bankCount && nameCount < CUTSCENESOUNDS_PROGRAM_BANKS; i++) {
                if (strcmp(map.banks[i].name, "FREE") != 0)
                    names[nameCount++] = map.banks[i].name;
            }
            found = LoadBestBank(sequence, slots, sceneFolder, names, nameCount, "the SNDD chunk", sure, best);
        }
        if (!found) {
            nameCount = MAPINFO_ProgramBanks(&map, NULL, 0, names, CUTSCENESOUNDS_ALL_BANKS);
            found = LoadBestBank(sequence, slots, sceneFolder, names, nameCount, "the program of the map", sure, best);
        }
        if (!found && sure) {
            char folder[CUTSCENESOUNDS_PATH_SIZE];
            snprintf(folder, sizeof(folder), "%s/sound", sceneFolder);
            FilePathList files = { 0 };
            if (FS_DirectoryExists(folder))
                files = FS_ListFilesEx(folder, ".snd", false);
            const char** fileNames = calloc(files.count + 1, sizeof(char*));
            for (unsigned int i = 0; fileNames != NULL && i < files.count; i++) {
                Path_ToSlashes(files.paths[i]);
                fileNames[i] = Path_LastComponent(files.paths[i]);
            }
            found = fileNames != NULL && LoadBestBank(sequence, slots, sceneFolder, fileNames, files.count, "the sound folder", sure, best);
            free(fileNames);
            FS_FreeList(files);
        }
    }
    MAPINFO_Free(&map);
    return found;
}

// Adds a cue. Returns false if there is no memory
static bool AddCue(float time, int sound, float volume) {
    AUTHCue* cues = realloc(g_sounds.cues, (g_sounds.cueCount + 1) * sizeof(AUTHCue));
    if (cues == NULL)
        return false;
    g_sounds.cues = cues;
    g_sounds.cues[g_sounds.cueCount++] = (AUTHCue) { time, sound, volume };
    return true;
}

// Sound of an effect of the effect program, uploaded the first time. -1 if the bank doesn't have it
static int EffectSound(const SND_Bank* bank, const char* name, int effect, float* level) {
    const SND_Split* split = EffectSplit(bank, effect);
    if (split == NULL)
        return -1;
    // The level of the split, in steps of 3 dB from 15
    *level = split->level != SND_UNSET ? powf(10.0f, -3.0f * (15 - (split->level & 15)) / 20.0f) : 1.0f;
    char key[CUTSCENESOUNDS_NAME_SIZE];
    snprintf(key, sizeof(key), "%.32s#%d", name, effect);
    int sound = FindSound(key);
    if (sound < 0) {
        const SND_Sample* sample = &bank->samples[split->sample];
        sound = AddSound(key, sample->pcm, sample->frameCount, sample->sampleRate);
    }
    return sound;
}

// Adds the cues of the events of an effect sequence played at a time: each event Dx starts an effect of the effect
// program with a volume (0 stops it), after the delays of the events before it. name: that of the bank. Returns the first
// sound, -1 if none
static int AddSequenceCues(const SND_Bank* bank, const char* name, const SND_Sequence* sequence, float time) {
    uint8_t runningStatus = 0;
    uint32_t pos = sequence->offset + 1; // After the header byte
    int first = -1;
    for (int e = 0; e < CUTSCENESOUNDS_SEQUENCE_EVENTS && pos != 0; e++) {
        SND_Event event;
        pos = SND_ReadEvent(bank, pos, true, &runningStatus, &event);
        if (pos == 0 || event.status == SND_EVENT_END)
            break;
        if ((event.status & 0xF0) == 0xD0) {
            float level;
            int sound = EffectSound(bank, name, event.data[0], &level);
            if (sound >= 0 && AddCue(time, sound, level * event.data[1] / 127.0f) && first < 0 && event.data[1] > 0)
                first = sound;
        }
        time += event.delta / 1000.0f;
    }
    return first;
}

// Adds the name of a bank to those of the effects, once
static void AddBankName(const char* name) {
    char* names = g_sounds.info.bank;
    size_t size = sizeof(g_sounds.info.bank), length = strlen(names);
    if (strstr(names, name) == NULL)
        snprintf(names + length, size - length, "%s%s", length > 0 ? ", " : "", name);
}

// Whether a sound command of the program plays an effect sequence: the operations 0xA9 and 0xAB
static bool IsEffectCommand(uint32_t command) {
    return (command & 0xFF) == 0xA9 || (command & 0xFF) == 0xAB;
}

static void LoadEffects(const AUTH_Sequence* sequence, const char* sceneFolder, const char* mapinfo, const char* name) {
    bool any = false;
    for (uint32_t i = 0; i < sequence->commandCount; i++) {
        uint16_t group;
        uint32_t index;
        bool plays = CommandSequence(&sequence->commands[i], &group, &index);
        g_sounds.info.effectCommands += plays;
        any |= plays;
    }
    g_sounds.info.programCommands = g_sounds.programCount;
    any |= g_sounds.programCount > 0;
    SlotBanks slots;
    if (!any || !LoadSlotBanks(sequence, sceneFolder, &slots))
        return;
    // The banks of the slots are those of the game; the others are only guessed, when the program doesn't tell them
    bool missing = false;
    for (uint32_t i = 0; i < sequence->commandCount + g_sounds.programCount; i++) {
        const SlotBank* bank = slots.commands[i];
        if (bank != NULL)
            AddBankName(bank->name);
        else if (i < sequence->commandCount) {
            uint16_t group;
            uint32_t index;
            missing |= !slots.silent[i] && CommandSequence(&sequence->commands[i], &group, &index);
        }
        else
            missing |= !slots.silent[i] && IsEffectCommand(g_sounds.program->sounds[i - sequence->commandCount].command);
    }
    BestBank best = { 0 };
    SlotBank guessed = { 0 };
    if (missing && mapinfo != NULL && LoadProgramBank(sequence, &slots, sceneFolder, mapinfo, name, &best)) {
        guessed = (SlotBank) { best.name, true, best.bank };
        AddBankName(best.name);
    }
    for (uint32_t i = 0; i < sequence->commandCount; i++) {
        const SlotBank* bank = slots.commands[i] != NULL ? slots.commands[i] : &guessed;
        const SND_Sequence* effects = bank->valid && !slots.silent[i] ? CommandSoundSequence(&bank->bank, &sequence->commands[i]) : NULL;
        if (effects == NULL)
            continue;
        int sound = AddSequenceCues(&bank->bank, bank->name, effects, sequence->commands[i].frame / AUTH_FRAME_RATE);
        g_sounds.commandSounds[i] = sound;
        g_sounds.info.effects += sound >= 0;
    }
    for (uint32_t i = 0; i < g_sounds.programCount; i++) {
        const SCNCutscene_Sound* command = &g_sounds.program->sounds[i];
        const SlotBank* bank = slots.commands[sequence->commandCount + i] != NULL ? slots.commands[sequence->commandCount + i] : &guessed;
        const SND_Sequence* effects = bank->valid && !command->carried && !slots.silent[sequence->commandCount + i] ?
            ProgramSequence(&bank->bank, command->command) : NULL;
        int sound = effects != NULL ? AddSequenceCues(&bank->bank, bank->name, effects, command->frame / AUTH_FRAME_RATE) : -1;
        g_sounds.programSounds[i] = sound;
        g_sounds.info.programEffects += sound >= 0;
    }
    if (guessed.valid)
        SND_Free(&guessed.bank);
    FreeSlotBanks(&slots);
}

static int CompareCues(const void* a, const void* b) {
    float ta = ((const AUTHCue*)a)->time, tb = ((const AUTHCue*)b)->time;
    return ta < tb ? -1 : ta > tb;
}

// The music of the program of the map: the banks of its music commands, with the names of the cutscene
static void LoadMusic(const AUTH_Sequence* sequence, const char* sceneFolder, const char* mapinfo, const char* name,
    const SCNCutscene* program) {
    if (program == NULL || (program->soundCount == 0 && program->bankCount == 0))
        return;
    char keys[CUTSCENESOUNDS_PROGRAM_BANKS][CUTSCENESOUNDS_NAME_SIZE];
    const char* keyPointers[CUTSCENESOUNDS_PROGRAM_BANKS];
    uint32_t keyCount = CutsceneKeys(sequence, name, keys, CUTSCENESOUNDS_PROGRAM_BANKS);
    for (uint32_t k = 0; k < keyCount; k++)
        keyPointers[k] = keys[k];
    MAPINFO_File map;
    bool hasMap = mapinfo != NULL && FS_FileExists(mapinfo) && MAPINFO_Load(mapinfo, &map);
    CutsceneMusic_Load(sceneFolder, hasMap ? &map : NULL, keyPointers, keyCount, program);
    if (hasMap)
        MAPINFO_Free(&map);
}

// Stops and unloads the sounds of the previous cutscene that were playing on, or only those that ended
static void FreeEnding(bool all) {
    uint32_t kept = 0;
    for (uint32_t i = 0; i < g_endingCount; i++) {
        if (!all && IsSoundPlaying(g_ending[i]))
            g_ending[kept++] = g_ending[i];
        else {
            StopSound(g_ending[i]);
            UnloadSound(g_ending[i]);
        }
    }
    g_endingCount = kept;
    if (kept == 0) {
        free(g_ending);
        g_ending = NULL;
    }
}

// Frees what the state holds but the sounds
static void FreeState(SoundsState* state) {
    free(state->sounds);
    free(state->commandSounds);
    for (uint32_t i = 0; state->lipSyncs != NULL && i < state->commandCount; i++)
        LIPSYNC_Free(&state->lipSyncs[i]);
    free(state->lipSyncs);
    free(state->programSounds);
    free(state->cues);
    memset(state, 0, sizeof(*state));
}

void CutsceneSounds_Free(void) {
    CutsceneMusic_Free();
    if (g_loading == NULL)
        FreeEnding(true);
    for (uint32_t i = 0; i < g_sounds.soundCount; i++)
        UnloadSound(g_sounds.sounds[i].sound);
    FreeState(&g_sounds);
}

CutsceneSounds_Loaded* CutsceneSounds_LoadApart(const char* sceneFolder, const char* mapinfo, const char* name,
    const AUTH_Sequence* sequence, const SCNCutscene* program) {
    CutsceneSounds_Loaded* loaded = calloc(1, sizeof(CutsceneSounds_Loaded));
    if (loaded == NULL || (loaded->music = CutsceneMusic_NewState()) == NULL) {
        free(loaded);
        return NULL;
    }
    g_loading = &loaded->sounds;
    CutsceneMusic_SetLoading(loaded->music);
    CutsceneSounds_Load(sceneFolder, mapinfo, name, sequence, program);
    CutsceneMusic_SetLoading(NULL);
    g_loading = NULL;
    return loaded;
}

void CutsceneSounds_FreeLoaded(CutsceneSounds_Loaded* loaded) {
    if (loaded == NULL)
        return;
    CutsceneMusic_FreeState(loaded->music);
    for (uint32_t i = 0; i < loaded->sounds.soundCount; i++)
        UnloadSound(loaded->sounds.sounds[i].sound);
    FreeState(&loaded->sounds);
    free(loaded);
}

void CutsceneSounds_Use(CutsceneSounds_Loaded* loaded, const SCNCutscene* program, bool carry) {
    if (loaded == NULL) {
        CutsceneSounds_Free();
        return;
    }
    if (!carry)
        FreeEnding(true);
    // The sounds of the previous cutscene that are playing end
    for (uint32_t i = 0; i < g_played.soundCount; i++) {
        Sound sound = g_played.sounds[i].sound;
        Sound* ending = carry && IsSoundPlaying(sound) ? realloc(g_ending, (g_endingCount + 1) * sizeof(Sound)) : NULL;
        if (ending != NULL) {
            g_ending = ending;
            g_ending[g_endingCount++] = sound;
        } else
            UnloadSound(sound);
    }
    FreeState(&g_played);
    g_played = loaded->sounds;
    CutsceneMusic_Use(loaded->music, program, carry);
    free(loaded);
}

void CutsceneSounds_Load(const char* sceneFolder, const char* mapinfo, const char* name, const AUTH_Sequence* sequence,
    const SCNCutscene* program) {
    CutsceneSounds_Free();
    g_sounds.lastTime = -1.0f / AUTH_FRAME_RATE;
    g_sounds.commandCount = sequence->commandCount;
    g_sounds.programCount = program != NULL ? program->soundCount : 0;
    g_sounds.commandSounds = malloc((sequence->commandCount + 1) * sizeof(int));
    g_sounds.lipSyncs = calloc(sequence->commandCount + 1, sizeof(LIPSYNC_Record));
    g_sounds.programSounds = malloc((g_sounds.programCount + 1) * sizeof(int));
    g_sounds.sounds = calloc((sequence->commandCount + g_sounds.programCount) * CUTSCENESOUNDS_SEQUENCE_EVENTS + 1, sizeof(AUTHSound));
    if (g_sounds.commandSounds == NULL || g_sounds.lipSyncs == NULL || g_sounds.programSounds == NULL || g_sounds.sounds == NULL) {
        CutsceneSounds_Free();
        return;
    }
    for (uint32_t i = 0; i < sequence->commandCount; i++)
        g_sounds.commandSounds[i] = -1;
    for (uint32_t i = 0; i < g_sounds.programCount; i++)
        g_sounds.programSounds[i] = -1;

    if (sceneFolder == NULL)
        return;
    AudioOutput_Open();
    double start = GetTime();
    LoadVoices(sequence, sceneFolder);
    for (uint32_t i = 0; i < sequence->commandCount; i++) {
        if (g_sounds.commandSounds[i] >= 0)
            AddCue(sequence->commands[i].frame / AUTH_FRAME_RATE, g_sounds.commandSounds[i], 1.0f);
    }
    g_sounds.program = program;
    LoadEffects(sequence, sceneFolder, mapinfo, name);
    g_sounds.program = NULL;
    LoadMusic(sequence, sceneFolder, mapinfo, name, program);
    // The events of a sequence can come after the next commands
    if (g_sounds.cues != NULL)
        qsort(g_sounds.cues, g_sounds.cueCount, sizeof(AUTHCue), CompareCues);
    Log_Info("[CutsceneSounds_Load]: %u/%u voices (%u with lip-sync), %u/%u sound effects, %u/%u of the program in %.2f s\n",
        g_sounds.info.voices, g_sounds.info.voiceCommands, g_sounds.info.lipSyncs, g_sounds.info.effects, g_sounds.info.effectCommands, g_sounds.info.programEffects,
        g_sounds.info.programCommands, GetTime() - start);
}

static void StopAll(void) {
    for (uint32_t i = 0; i < g_sounds.soundCount; i++) {
        StopSound(g_sounds.sounds[i].sound);
        g_sounds.sounds[i].paused = false;
    }
}

void CutsceneSounds_Update(float time, bool playing, bool jumped) {
    CutsceneMusic_Update(time, playing, jumped);
    if (g_endingCount > 0)
        FreeEnding(jumped || !playing || time < g_sounds.lastTime);
    if (g_sounds.soundCount == 0)
        return;
    jumped |= time < g_sounds.lastTime || time - g_sounds.lastTime > CUTSCENESOUNDS_JUMP;
    if (jumped) {
        // The cues at the new time are played when it plays
        StopAll();
        g_sounds.lastTime = time - 0.5f / AUTH_FRAME_RATE;
        g_sounds.wasPlaying = playing;
        return;
    }
    if (!playing) {
        for (uint32_t i = 0; i < g_sounds.soundCount && g_sounds.wasPlaying; i++) {
            AUTHSound* sound = &g_sounds.sounds[i];
            if (IsSoundPlaying(sound->sound)) {
                PauseSound(sound->sound);
                sound->paused = true;
            }
        }
        g_sounds.wasPlaying = false;
        return;
    }
    if (!g_sounds.wasPlaying) {
        for (uint32_t i = 0; i < g_sounds.soundCount; i++) {
            if (g_sounds.sounds[i].paused)
                ResumeSound(g_sounds.sounds[i].sound);
            g_sounds.sounds[i].paused = false;
        }
    }
    g_sounds.wasPlaying = true;
    for (uint32_t i = 0; i < g_sounds.cueCount && g_sounds.cues[i].time <= time; i++) {
        const AUTHCue* cue = &g_sounds.cues[i];
        if (cue->time <= g_sounds.lastTime)
            continue;
        Sound sound = g_sounds.sounds[cue->sound].sound;
        if (cue->volume <= 0.0f)
            StopSound(sound);
        else {
            SetSoundVolume(sound, cue->volume);
            PlaySound(sound);
        }
    }
    g_sounds.lastTime = time;
}

void CutsceneSounds_GetInfo(CutsceneSounds_Info* info) {
    *info = g_sounds.info;
}

bool CutsceneSounds_HasSound(uint32_t command) {
    return command < g_sounds.commandCount && g_sounds.commandSounds[command] >= 0;
}

bool CutsceneSounds_HasProgramSound(uint32_t sound) {
    return sound < g_sounds.programCount && g_sounds.programSounds[sound] >= 0;
}

const LIPSYNC_Record* CutsceneSounds_Voice(uint32_t command) {
    if (command >= g_sounds.commandCount || g_sounds.lipSyncs == NULL)
        return NULL;
    const LIPSYNC_Record* record = &g_sounds.lipSyncs[command];
    return record->keyCount > 0 || record->text != NULL ? record : NULL;
}

const LIPSYNC_Record* CutsceneSounds_LipSync(uint32_t command) {
    return command < g_sounds.commandCount && g_sounds.lipSyncs != NULL && g_sounds.lipSyncs[command].keyCount > 0 ?
        &g_sounds.lipSyncs[command] : NULL;
}
