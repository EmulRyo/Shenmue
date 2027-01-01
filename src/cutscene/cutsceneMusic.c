#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <raylib.h>
#include "audio/audioOutput.h"
#include "audio/sndSynth.h"
#include "core/fileSystem.h"
#include "core/log.h"
#include "core/thread.h"
#include "core/text.h"
#include "formats/animation/auth.h"
#include "formats/map/mapinfo.h"
#include "formats/sound/snd.h"
#include "cutscene/cutsceneMusic.h"
#include "cutscene/cutsceneSounds.h"
#include "render/scene3D.h"

#define CUTSCENEMUSIC_MAX_BANKS     128     // Banks named by the program of a map (77 at most)
#define CUTSCENEMUSIC_NAME_SIZE     32
#define CUTSCENEMUSIC_PATH_SIZE     1024
// Frames of each of the two buffers of the audio stream: 0.37 s at 44100 Hz, so that the music doesn't run out while the
// next cutscene of a chain is opened (tens of ms without an update). A start or a jump restarts the stream, so a big
// buffer doesn't delay them
#define CUTSCENEMUSIC_BUFFER        16384
// Frames of the next buffer rendered at each update (23 ms of music), so that the buffer is ready when the stream asks for
// it: rendering it whole then takes the time of several frames of the view
#define CUTSCENEMUSIC_AHEAD         1024
#define CUTSCENEMUSIC_RENDERED      2.0f    // Seconds of music rendered before the time where it starts in its middle
#define CUTSCENEMUSIC_JUMP          0.25f   // Seconds: a bigger step of the time is a jump
#define CUTSCENEMUSIC_FULL_VOLUME   127

// A bank of the sound folder of the scene, loaded when a music command needs it
typedef struct {
    char        name[CUTSCENEMUSIC_NAME_SIZE];
    bool        valid;
    SND_Bank    bank;
} MusicBank;

// A bank played in a slot: its synthesizer and its stream
typedef struct {
    int         bank;           // Index of g_music.banks
    int         slot;           // -1 if not known, or for a shot
    int         shot;           // A continuous sound of the bank instead of its music, -1 if it isn't one
    uint32_t    channel;        // Of the shot
    SND_Synth*  synth;
    AudioStream stream;
    int         sequence;       // Played, -1 if none
    float       start;          // Time of the command that plays it
    bool        ambient;        // Its channels follow the sources of the ambient sound
    bool        streaming;
    int16_t*    ahead;          // The next buffer of the stream, of CUTSCENEMUSIC_BUFFER stereo frames
    uint32_t    aheadFrames;    // Rendered of it
    int16_t*    ready;          // The first two buffers of the first sequence that it plays, rendered while the cutscene is
                                // prepared in a thread; NULL if not, or once used
    int         readySequence;
    float       readyStart;
} MusicTrack;

// A music command of the program with the track and the sequence it plays
typedef struct {
    int         track;          // -1 if the bank wasn't found
    int         sequence;
} MusicCommand;

// A music clip streamed by the program (StreamMusic, DiscTrack), played from its call to its end
typedef struct {
    uint32_t    bank;           // Index of the banks of the program
    char        name[CUTSCENEMUSIC_NAME_SIZE];
    int16_t*    pcm;            // Mono
    uint32_t    frameCount;
    uint32_t    sampleRate;
    AudioStream stream;
    float       start;          // Time of the call
    uint64_t    position;       // Next frame given to the stream
    bool        streaming;
} MusicStream;

struct CutsceneMusic_State {
    const SCNCutscene*  program;
    uint32_t            bankCount;
    MusicBank*          banks;
    uint32_t            trackCount;
    MusicTrack*         tracks;
    uint32_t            streamCount;
    MusicStream*        streams;
    MusicCommand*       commands;   // One per sound command of the program
    uint32_t            commandCount;
    float               lastTime;
    bool                restart;    // The time has changed while paused: the music starts again at the new time
    int16_t*            buffer;     // Of CUTSCENEMUSIC_BUFFER stereo frames
    CutsceneMusic_Info      info;
};

// The music played, and the state that CutsceneMusic_Load fills in a thread instead of it (CutsceneMusic_SetLoading)
static CutsceneMusic_State g_played;
static THREAD_LOCAL CutsceneMusic_State* g_loading;

// What the ambient sound is heard from (CutsceneMusic_SetListener), of the thread of the window or of the one that prepares a
// cutscene
static THREAD_LOCAL const AUTH_Curve* g_camera;
static THREAD_LOCAL SCNCutscene_Listener g_listener;

static CutsceneMusic_State* MusicState(void) {
    return g_loading != NULL ? g_loading : &g_played;
}
#define g_music (*MusicState())

// Operation of a sound command: its low byte
static uint32_t Operation(uint32_t command) {
    return command & 0xFF;
}

// Loads a bank of the sound folder of the scene (CutsceneSounds_BankPath, or of the misc folder next to it) the first time. Returns its index,
// -1 if it can't be loaded
static int LoadBank(const char* sceneFolder, const char* name) {
    for (uint32_t i = 0; i < g_music.bankCount; i++) {
        if (Text_EqualsIgnoreCase(g_music.banks[i].name, name))
            return g_music.banks[i].valid ? (int)i : -1;
    }
    if (!MAPINFO_IsBankName(name) || strlen(name) >= CUTSCENEMUSIC_NAME_SIZE)
        return -1;
    MusicBank* banks = realloc(g_music.banks, (g_music.bankCount + 1) * sizeof(MusicBank));
    if (banks == NULL)
        return -1;
    g_music.banks = banks;
    MusicBank* bank = &g_music.banks[g_music.bankCount++];
    memset(bank, 0, sizeof(*bank));
    snprintf(bank->name, sizeof(bank->name), "%s", name);
    char lower[CUTSCENEMUSIC_NAME_SIZE], path[CUTSCENEMUSIC_PATH_SIZE];
    Text_Lower(name, lower, sizeof(lower));
    bank->valid = CutsceneSounds_BankPath(sceneFolder, name, path, sizeof(path)) && SND_Load(path, &bank->bank);
    if (!bank->valid) {
        snprintf(path, sizeof(path), "%s/../../misc/%s", sceneFolder, lower);
        bank->valid = FS_FileExists(path) && SND_Load(path, &bank->bank);
    }
    return bank->valid ? (int)(g_music.bankCount - 1) : -1;
}

// Index of the music sequence of a command in a bank, -1 if it doesn't have it
static int MusicSequence(int bank, uint32_t command) {
    if (bank < 0)
        return -1;
    const SND_Bank* snd = &g_music.banks[bank].bank;
    for (uint32_t i = 0; i < snd->sequenceCount; i++) {
        const SND_Sequence* sequence = &snd->sequences[i];
        if (sequence->groupID == (command & 0xFFFF) && sequence->index == command >> 16)
            return sequence->type == SND_SEQUENCE_MUSIC ? (int)i : -1;
    }
    return -1;
}

static bool IsShot(const SCNCutscene_Sound* sound) {
    return (sound->command & 0xFF) == SCNCUTSCENE_SOUND_SHOT && (sound->known & 3) == 3 && sound->shot >= 0;
}

// Index of the music sequence or of the shot of a command in a bank, -1 if it doesn't have it
static int SoundIndex(int bank, const SCNCutscene_Sound* sound) {
    if (!IsShot(sound))
        return MusicSequence(bank, sound->command);
    if (bank < 0)
        return -1;
    const SND_Bank* snd = &g_music.banks[bank].bank;
    uint32_t index = (uint32_t)sound->shot & 0xFF;
    return snd->shotBank == sound->shot >> 8 && index < snd->shotCount && snd->shots[index].layerCount > 0 ? (int)index : -1;
}

// The only bank of a list with the sound of a command, -1 if none or more than one
static int OnlyBank(const char* sceneFolder, const char* const* names, uint32_t count, const SCNCutscene_Sound* sound,
    const char* source) {
    int found = -1;
    uint32_t matches = 0;
    for (uint32_t i = 0; i < count; i++) {
        int bank = LoadBank(sceneFolder, names[i]);
        if (SoundIndex(bank, sound) < 0 || bank == found)
            continue;
        found = bank;
        matches++;
    }
    if (matches > 1)
        Log_Info("[CutsceneMusic_Load]: music 0x%X in %u banks of %s\n", sound->command, matches, source);
    return matches == 1 ? found : -1;
}

// The track of a bank in a slot, or of a shot of a bank in a channel (shot -1: none), added the first time. -1 on memory
// error
static int TrackOf(int bank, int slot, int shot, uint32_t channel) {
    for (uint32_t i = 0; i < g_music.trackCount; i++) {
        const MusicTrack* track = &g_music.tracks[i];
        if (track->bank == bank && track->slot == slot && track->shot == shot && track->channel == channel)
            return (int)i;
    }
    MusicTrack* tracks = realloc(g_music.tracks, (g_music.trackCount + 1) * sizeof(MusicTrack));
    if (tracks == NULL)
        return -1;
    g_music.tracks = tracks;
    g_music.tracks[g_music.trackCount] = (MusicTrack) { .bank = bank, .slot = slot, .shot = shot, .channel = channel,
        .sequence = -1 };
    return (int)g_music.trackCount++;
}

// The slot of the volume command that follows a music command at the same frame (the programs set the volume of the
// slot of the music right after they play it), -1 if none
static int FollowingSlot(uint32_t sound) {
    const SCNCutscene* program = g_music.program;
    const SCNCutscene_Sound* music = &program->sounds[sound];
    for (uint32_t i = sound + 1; i < program->soundCount && program->sounds[i].frame == music->frame; i++) {
        const SCNCutscene_Sound* next = &program->sounds[i];
        if (Operation(next->command) == SCNCUTSCENE_SOUND_SLOT && ((next->command >> 8) & 0xFF) == SCNCUTSCENE_SLOT_VOLUME &&
            (next->known & 1) && next->slot < SCNCUTSCENE_SOUND_SLOTS)
            return (int)next->slot;
        if (Operation(next->command) == SCNCUTSCENE_SOUND_MUSIC)
            break;
    }
    return -1;
}

// The first slot whose bank has the sound of a command, and its bank. Returns -1 if none
static int FindSlot(const char* sceneFolder, const char* const* slots, int slotCount, const SCNCutscene_Sound* sound, int* bank) {
    for (int s = 0; s < slotCount; s++) {
        *bank = slots[s] != NULL ? LoadBank(sceneFolder, slots[s]) : -1;
        if (SoundIndex(*bank, sound) >= 0)
            return s;
    }
    *bank = -1;
    return -1;
}

// The bank of a music command, or of the intensity of a shot: in a slot loaded by the program during the cutscene, or else the only one with its
// sequence among the banks of the program with the names of the cutscene, the one that the SNDD chunk loads in a slot at
// the date of the cutscene (e.g. the ambient sound of scene/01/d000, by the day), or the only one of the SNDD chunk or of
// the whole program
static void FindMusic(const char* sceneFolder, const MAPINFO_File* map, const char* const* keys, uint32_t keyCount,
    uint32_t sound) {
    const SCNCutscene* program = g_music.program;
    const SCNCutscene_Sound* music = &program->sounds[sound];
    MusicCommand* command = &g_music.commands[sound];
    // The banks of the slots up to the command
    const char* slots[SCNCUTSCENE_SOUND_SLOTS] = { NULL };
    for (uint32_t i = 0; i < program->bankCount && program->banks[i].frame <= music->frame; i++) {
        if (program->banks[i].slot < SCNCUTSCENE_SOUND_SLOTS)
            slots[program->banks[i].slot] = program->banks[i].name;
    }
    int bank;
    int slot = FindSlot(sceneFolder, slots, SCNCUTSCENE_SOUND_SLOTS, music, &bank);
    if (bank < 0 && map != NULL) {
        const char* names[CUTSCENEMUSIC_MAX_BANKS];
        uint32_t count = MAPINFO_ProgramBanks(map, keys, keyCount, names, CUTSCENEMUSIC_MAX_BANKS);
        bank = OnlyBank(sceneFolder, names, count, music, "the program with the cutscene");
        if (bank < 0) {
            const char* mapSlots[MAPINFO_SOUND_SLOTS];
            MAPINFO_SlotBanks(map, program->month, program->day, mapSlots);
            slot = FindSlot(sceneFolder, mapSlots, MAPINFO_SOUND_SLOTS, music, &bank);
        }
        if (bank < 0) {
            count = 0;
            for (uint32_t i = 0; i < map->bankCount && count < CUTSCENEMUSIC_MAX_BANKS; i++)
                names[count++] = map->banks[i].name;
            bank = OnlyBank(sceneFolder, names, count, music, "the SNDD chunk");
            for (uint32_t i = 0; bank >= 0 && i < map->bankCount; i++) {
                if (Text_EqualsIgnoreCase(map->banks[i].name, g_music.banks[bank].name))
                    slot = (int)map->banks[i].slot;
            }
        }
        if (bank < 0) {
            count = MAPINFO_ProgramBanks(map, NULL, 0, names, CUTSCENEMUSIC_MAX_BANKS);
            bank = OnlyBank(sceneFolder, names, count, music, "the program");
        }
        if (slot < 0)
            slot = FollowingSlot(sound);
        for (uint32_t i = 0; bank >= 0 && slot < 0 && i < program->bankCount; i++) {
            if (Text_EqualsIgnoreCase(program->banks[i].name, g_music.banks[bank].name))
                slot = (int)program->banks[i].slot;
        }
    }
    command->sequence = SoundIndex(bank, music);
    if (bank < 0)
        command->track = -1;
    else if (IsShot(music))
        command->track = TrackOf(bank, -1, command->sequence, music->slot);
    else
        command->track = TrackOf(bank, slot, -1, 0);
    if (command->track >= 0)
        g_music.tracks[command->track].ambient = music->ambient;
    g_music.info.found += command->track >= 0;
    if (bank < 0)
        Log_Warning("[CutsceneMusic_Load]: The bank of the music 0x%X of the frame %u isn't known\n", music->command, music->frame);
}

void CutsceneMusic_Free(void) {
    for (uint32_t i = 0; i < g_music.trackCount; i++) {
        MusicTrack* track = &g_music.tracks[i];
        if (IsAudioStreamValid(track->stream)) {
            StopAudioStream(track->stream);
            UnloadAudioStream(track->stream);
        }
        SND_SynthDestroy(track->synth);
        free(track->ahead);
        free(track->ready);
    }
    for (uint32_t i = 0; i < g_music.streamCount; i++) {
        MusicStream* stream = &g_music.streams[i];
        if (IsAudioStreamValid(stream->stream)) {
            StopAudioStream(stream->stream);
            UnloadAudioStream(stream->stream);
        }
        free(stream->pcm);
    }
    free(g_music.streams);
    for (uint32_t i = 0; i < g_music.bankCount; i++) {
        if (g_music.banks[i].valid)
            SND_Free(&g_music.banks[i].bank);
    }
    free(g_music.tracks);
    free(g_music.banks);
    free(g_music.commands);
    free(g_music.buffer);
    memset(&g_music, 0, sizeof(g_music));
}

// Frees the banks loaded to find the music that no track plays
static void FreeUnusedBanks(void) {
    for (uint32_t i = 0; i < g_music.bankCount; i++) {
        bool used = false;
        for (uint32_t t = 0; t < g_music.trackCount && !used; t++)
            used = g_music.tracks[t].bank == (int)i;
        if (!used && g_music.banks[i].valid) {
            SND_Free(&g_music.banks[i].bank);
            g_music.banks[i].valid = false;
        }
    }
}

static void RenderFirst(MusicTrack* track, uint32_t t);

// The time of a call of the program (negative for one carried from before the cutscene)
static float CallTime(uint32_t frame, uint32_t before) {
    return ((float)SCNCutscene_DrawnFrame(frame) - (float)before) / AUTH_FRAME_RATE;
}

void CutsceneMusic_Load(const char* sceneFolder, const MAPINFO_File* map, const char* const* keys, uint32_t keyCount,
    const SCNCutscene* program) {
    CutsceneMusic_Free();
    if (sceneFolder == NULL || program == NULL || (program->soundCount == 0 && program->bankCount == 0))
        return;
    g_music.program = program;
    g_music.commandCount = program->soundCount;
    g_music.commands = malloc((program->soundCount + 1) * sizeof(MusicCommand));
    g_music.streams = calloc(program->bankCount + 1, sizeof(MusicStream));
    g_music.buffer = malloc(CUTSCENEMUSIC_BUFFER * 2 * sizeof(int16_t));
    if (g_music.commands == NULL || g_music.streams == NULL || g_music.buffer == NULL) {
        CutsceneMusic_Free();
        return;
    }
    double start = GetTime();
    for (uint32_t i = 0; i < program->soundCount; i++) {
        g_music.commands[i] = (MusicCommand) { -1, -1 };
        if (Operation(program->sounds[i].command) != SCNCUTSCENE_SOUND_MUSIC && !IsShot(&program->sounds[i]))
            continue;
        g_music.info.music++;
        FindMusic(sceneFolder, map, keys, keyCount, i);
    }
    FreeUnusedBanks();
    AudioOutput_Open();
    SetAudioStreamBufferSizeDefault(CUTSCENEMUSIC_BUFFER);
    for (uint32_t i = 0; i < g_music.trackCount; i++) {
        MusicTrack* track = &g_music.tracks[i];
        track->synth = SND_SynthCreate(&g_music.banks[track->bank].bank);
        track->ahead = malloc(CUTSCENEMUSIC_BUFFER * 2 * sizeof(int16_t));
        track->stream = LoadAudioStream(SND_SYNTH_RATE, 16, 2);
        if (track->synth == NULL || track->ahead == NULL || !IsAudioStreamValid(track->stream))
            Log_Error("[CutsceneMusic_Load]: Failed to create the synthesizer of %s\n", g_music.banks[track->bank].name);
        else if (g_loading != NULL)
            RenderFirst(track, i);
        if (track->shot >= 0)
            Log_Info("[CutsceneMusic_Load]: shot %d of %s in the channel %u\n", track->shot, g_music.banks[track->bank].name,
                track->channel);
        else
            Log_Info("[CutsceneMusic_Load]: music of %s in the slot %d\n", g_music.banks[track->bank].name, track->slot);
    }
    // The streamed music clips
    for (uint32_t i = 0; i < program->bankCount; i++) {
        const SCNCutscene_Bank* bank = &program->banks[i];
        if (bank->slot != SCNCUTSCENE_STREAM_SLOT)
            continue;
        g_music.info.music++;
        MusicStream* stream = &g_music.streams[g_music.streamCount];
        stream->bank = i;
        snprintf(stream->name, sizeof(stream->name), "%s", bank->name);
        stream->start = CallTime(bank->frame, bank->before);
        stream->pcm = CutsceneSounds_DecodeMusicClip(sceneFolder, bank->name, &stream->frameCount, &stream->sampleRate);
        if (stream->pcm == NULL || stream->frameCount == 0) {
            Log_Warning("[CutsceneMusic_Load]: The streamed music %s isn't in the music AFS files of the scene\n", bank->name);
            free(stream->pcm);
            stream->pcm = NULL;
            continue;
        }
        stream->stream = LoadAudioStream(stream->sampleRate, 16, 1);
        if (!IsAudioStreamValid(stream->stream)) {
            free(stream->pcm);
            stream->pcm = NULL;
            continue;
        }
        g_music.info.found++;
        g_music.streamCount++;
        Log_Info("[CutsceneMusic_Load]: streamed music %s (%.1f s) from %.2f s\n", bank->name,
            (float)stream->frameCount / (float)stream->sampleRate, stream->start);
    }
    SetAudioStreamBufferSizeDefault(0);
    g_music.lastTime = -1.0f;
    if (g_music.info.music > 0)
        Log_Info("[CutsceneMusic_Load]: %u/%u music commands of the program in %.2f s\n", g_music.info.found, g_music.info.music,
            GetTime() - start);
}

CutsceneMusic_State* CutsceneMusic_NewState(void) {
    return calloc(1, sizeof(CutsceneMusic_State));
}

void CutsceneMusic_SetLoading(CutsceneMusic_State* state) {
    g_loading = state;
}

void CutsceneMusic_FreeState(CutsceneMusic_State* state) {
    if (state == NULL)
        return;
    CutsceneMusic_State* loading = g_loading;
    g_loading = state;
    CutsceneMusic_Free();
    g_loading = loading;
    free(state);
}

static int PlayedSequence(const SCNCutscene* program, uint32_t t, float time, float* start);

// Moves to the tracks of the music played those of the previous music that it goes on with at its start (the same
// sequence of the same bank in the same slot, played by a command before the cutscene), with their synthesizer and
// their stream, and its streamed clips playing
static void CarryMusic(CutsceneMusic_State* previous) {
    bool* swapped = calloc(g_music.bankCount + 1, sizeof(bool));
    for (uint32_t t = 0; swapped != NULL && t < g_music.trackCount; t++) {
        MusicTrack* track = &g_music.tracks[t];
        float start = 0.0f;
        int sequence = track->synth != NULL ? PlayedSequence(g_music.program, t, 0.0f, &start) : -1;
        if (sequence < 0 || start >= 0.0f)
            continue;
        for (uint32_t p = 0; p < previous->trackCount; p++) {
            MusicTrack* from = &previous->tracks[p];
            if (from->synth == NULL || !from->streaming || from->sequence != sequence || from->slot != track->slot ||
                !Text_EqualsIgnoreCase(previous->banks[from->bank].name, g_music.banks[track->bank].name))
                continue;
            // The data of the bank that the synthesizer plays goes on in the bank of the track
            if (!swapped[track->bank]) {
                SND_Bank bank = g_music.banks[track->bank].bank;
                g_music.banks[track->bank].bank = previous->banks[from->bank].bank;
                previous->banks[from->bank].bank = bank;
                swapped[track->bank] = true;
            }
            SND_Synth* synth = track->synth;
            AudioStream stream = track->stream;
            int16_t* ahead = track->ahead;
            track->synth = from->synth;
            track->stream = from->stream;
            track->ahead = from->ahead;
            track->aheadFrames = from->aheadFrames;
            SND_SynthSetBank(track->synth, &g_music.banks[track->bank].bank);
            track->sequence = sequence;
            track->start = start;
            track->streaming = true;
            from->synth = synth;
            from->stream = stream;
            from->ahead = ahead;
            from->aheadFrames = 0;
            from->streaming = false;
            g_music.info.carried++;
            Log_Info("[CutsceneMusic_Use]: the music of %s in the slot %d goes on\n", g_music.banks[track->bank].name, track->slot);
            break;
        }
    }
    free(swapped);
    for (uint32_t s = 0; s < g_music.streamCount; s++) {
        MusicStream* stream = &g_music.streams[s];
        if (stream->start >= 0.0f || -stream->start >= (float)stream->frameCount / (float)stream->sampleRate)
            continue;
        const char* name = stream->name;
        for (uint32_t p = 0; p < previous->streamCount; p++) {
            MusicStream* from = &previous->streams[p];
            if (!from->streaming || from->frameCount != stream->frameCount || !Text_EqualsIgnoreCase(from->name, name))
                continue;
            AudioStream audio = stream->stream;
            stream->stream = from->stream;
            stream->position = from->position;
            stream->streaming = true;
            from->stream = audio;
            from->streaming = false;
            g_music.info.carried++;
            Log_Info("[CutsceneMusic_Use]: the streamed music %s goes on\n", name);
            break;
        }
    }
}

void CutsceneMusic_Use(CutsceneMusic_State* state, const SCNCutscene* program, bool carry) {
    CutsceneMusic_State* previous = CutsceneMusic_NewState();
    if (previous == NULL || state == NULL) {
        free(previous);
        CutsceneMusic_FreeState(state);
        CutsceneMusic_Free();
        return;
    }
    *previous = g_played;
    g_played = *state;
    free(state);
    if (g_played.program != NULL)
        g_played.program = program;
    if (carry && g_played.program != NULL) {
        CarryMusic(previous);
        // Played on from the start, without a jump
        g_played.lastTime = 0.0f;
        g_played.restart = false;
    }
    CutsceneMusic_FreeState(previous);
}

static float SoundTime(const SCNCutscene_Sound* sound) {
    return CallTime(sound->frame, sound->before);
}

// The volume (0 to 127) of the bank of a slot at a time, after its volume and fade commands
static float SlotVolume(const SCNCutscene* program, int slot, float time) {
    float volume = CUTSCENEMUSIC_FULL_VOLUME, fadeStart = -1.0f, fadeFrom = 0.0f, fadeTime = 0.0f;
    for (uint32_t i = 0; slot >= 0 && i < program->soundCount; i++) {
        const SCNCutscene_Sound* sound = &program->sounds[i];
        float at = SoundTime(sound);
        if (at > time)
            break;
        if (Operation(sound->command) != SCNCUTSCENE_SOUND_SLOT || (sound->known & 3) != 3 || sound->slot != (uint32_t)slot)
            continue;
        uint32_t operation = (sound->command >> 8) & 0xFF;
        if (operation == SCNCUTSCENE_SLOT_VOLUME) {
            volume = (float)(sound->value & 0x7F);
            fadeStart = -1.0f;
        } else if (operation == SCNCUTSCENE_SLOT_FADE) {
            fadeFrom = fadeStart >= 0.0f ? fmaxf(fadeFrom * (1.0f - (at - fadeStart) / fadeTime), 0.0f) : volume;
            fadeStart = at;
            fadeTime = fmaxf(sound->value / AUTH_FRAME_RATE, 1.0f / AUTH_FRAME_RATE);
        }
    }
    if (fadeStart >= 0.0f)
        volume = fmaxf(fadeFrom * (1.0f - (time - fadeStart) / fadeTime), 0.0f);
    return volume;
}

// The intensity of the shot of a track at a time
static int ShotIntensity(const SCNCutscene* program, int t, float time) {
    int intensity = 0;
    for (uint32_t i = 0; i < program->soundCount && SoundTime(&program->sounds[i]) <= time; i++) {
        if (g_music.commands[i].track == t)
            intensity = (int)(program->sounds[i].value & 0x7F);
    }
    return intensity;
}

// The sequence that a track plays at a time and the time of its command: the last music command of the track up to the
// time, unless a music command of another track of its slot, or the load of a bank in its slot, comes after it. -1 if
// none. A shot goes on from its first intensity, silent while it is 0
static int PlayedSequence(const SCNCutscene* program, uint32_t t, float time, float* start) {
    const MusicTrack* track = &g_music.tracks[t];
    int sequence = -1;
    for (uint32_t i = 0; i < program->soundCount && SoundTime(&program->sounds[i]) <= time; i++) {
        const MusicCommand* command = &g_music.commands[i];
        if (command->track == (int)t) {
            sequence = command->sequence;
            *start = SoundTime(&program->sounds[i]);
            if (track->shot >= 0)
                break;
        } else if (command->track >= 0 && track->slot >= 0 && g_music.tracks[command->track].slot == track->slot)
            sequence = -1;
    }
    for (uint32_t i = 0; sequence >= 0 && track->slot >= 0 && i < program->bankCount; i++) {
        const SCNCutscene_Bank* bank = &program->banks[i];
        float at = CallTime(bank->frame, bank->before);
        if (at > *start && at <= time && bank->slot == (uint32_t)track->slot &&
            !Text_EqualsIgnoreCase(bank->name, g_music.banks[track->bank].name))
            sequence = -1;
    }
    return sequence;
}

void CutsceneMusic_SetListener(const AUTH_Curve* camera, const SCNCutscene_Listener* listener) {
    g_camera = camera;
    if (listener != NULL)
        g_listener = *listener;
}

// Renders frames of the sequence of a track, with the volume of its slot at the time of the frames rendered, which are
// played later. The channels of the ambient sound follow their sources, as they are heard from the camera at that time
static void Render(MusicTrack* track, int16_t* output, uint32_t frames) {
    while (frames > 0) {
        uint32_t count = frames > CUTSCENEMUSIC_AHEAD ? CUTSCENEMUSIC_AHEAD : frames;
        float time = track->start + SND_SynthTime(track->synth) / 1000.0f;
        if (track->shot >= 0)
            SND_SynthSetIntensity(track->synth, ShotIntensity(g_music.program, (int)(track - g_music.tracks), time));
        else
            SND_SynthSetVolume(track->synth, (int)roundf(SlotVolume(g_music.program, track->slot, time)));
        if (track->ambient) {
            int volumes[SCNCUTSCENE_SOURCES] = { 0 }, pans[SCNCUTSCENE_SOURCES] = { 0 };
            if (g_camera != NULL) {
                time = fmaxf(time, 0.0f);
                Camera3D camera = Scene3D_CurveCamera(g_camera, time, SCENE3D_FOVY);
                SCNCutscene_Listener listener = g_listener;
                listener.position[0] = camera.position.x;
                listener.position[1] = camera.position.y;
                listener.position[2] = camera.position.z;
                listener.forward[0] = camera.target.x - camera.position.x;
                listener.forward[1] = camera.target.y - camera.position.y;
                listener.forward[2] = camera.target.z - camera.position.z;
                SCNCutscene_SourcesAt(g_music.program, SCNCutscene_ProgramTime(time * AUTH_FRAME_RATE), &listener, volumes, pans);
            }
            for (int c = 0; c < SCNCUTSCENE_SOURCES; c++)
                SND_SynthSetChannel(track->synth, c, volumes[c], 64 + pans[c]);
        }
        SND_SynthRender(track->synth, output, count);
        output += count * 2;
        frames -= count;
    }
}

// Starts a sequence of a track at a time after the start of the sequence: the sequence is skipped up to
// CUTSCENEMUSIC_RENDERED seconds before it (without its notes), then rendered and dropped (the notes held from before are
// missing)
static void StartSequence(MusicTrack* track, int sequence, float offset) {
    StopAudioStream(track->stream);
    free(track->ready);
    track->ready = NULL;
    track->streaming = false;
    track->aheadFrames = 0;
    track->sequence = sequence;
    if (sequence < 0) {
        SND_SynthStop(track->synth);
        return;
    }
    if (track->shot >= 0)
        SND_SynthPlayShot(track->synth, (uint32_t)sequence);
    else
        SND_SynthPlaySequence(track->synth, (uint32_t)sequence);
    if (offset > CUTSCENEMUSIC_RENDERED)
        SND_SynthSkip(track->synth, (uint64_t)((offset - CUTSCENEMUSIC_RENDERED) * SND_SYNTH_RATE));
    uint64_t skip = (uint64_t)(fminf(fmaxf(offset, 0.0f), CUTSCENEMUSIC_RENDERED) * SND_SYNTH_RATE);
    while (skip > 0 && SND_SynthIsPlaying(track->synth)) {
        uint32_t frames = skip < CUTSCENEMUSIC_BUFFER ? (uint32_t)skip : CUTSCENEMUSIC_BUFFER;
        Render(track, g_music.buffer, frames);
        skip -= frames;
    }
}

// Renders the two buffers with which the first sequence of a track starts, unless the track plays on from before the
// cutscene: at the start they would take longer than a frame
static void RenderFirst(MusicTrack* track, uint32_t t) {
    const SCNCutscene* program = g_music.program;
    float start = 0.0f;
    if (PlayedSequence(program, t, 0.0f, &start) >= 0 && start < 0.0f)
        return;
    int sequence = -1;
    for (uint32_t i = 0; i < program->soundCount && sequence < 0; i++) {
        start = SoundTime(&program->sounds[i]);
        if (g_music.commands[i].track == (int)t && start >= 0.0f)
            sequence = PlayedSequence(program, t, start, &start);
    }
    if (sequence < 0)
        return;
    track->start = start;
    StartSequence(track, sequence, 0.0f);
    track->sequence = -1;
    track->ready = malloc(2 * CUTSCENEMUSIC_BUFFER * 2 * sizeof(int16_t));
    if (track->ready == NULL)
        return;
    Render(track, track->ready, 2 * CUTSCENEMUSIC_BUFFER);
    track->readySequence = sequence;
    track->readyStart = start;
}

// Starts a stream, or goes on with it if it is paused. Before giving it its first buffers: PlayAudioStream marks the two of
// the stream as played, so those given before would be lost
static void PlayStream(AudioStream stream, bool* streaming) {
    if (!*streaming) {
        PlayAudioStream(stream);
        *streaming = true;
    } else if (!IsAudioStreamPlaying(stream))
        ResumeAudioStream(stream);
}

// Starts the sequence of a track with the buffers rendered by RenderFirst. Returns false if they aren't those of the sequence
static bool StartReady(MusicTrack* track, int sequence, float start) {
    if (track->ready == NULL || sequence != track->readySequence || start != track->readyStart)
        return false;
    StopAudioStream(track->stream);
    track->streaming = false;
    track->aheadFrames = 0;
    track->sequence = sequence;
    PlayStream(track->stream, &track->streaming);
    for (int b = 0; b < 2; b++)
        UpdateAudioStream(track->stream, track->ready + b * CUTSCENEMUSIC_BUFFER * 2, CUTSCENEMUSIC_BUFFER);
    free(track->ready);
    track->ready = NULL;
    return true;
}

// Renders up to some frames of the next buffer of the stream of a track
static void RenderAhead(MusicTrack* track, uint32_t frames) {
    uint32_t left = CUTSCENEMUSIC_BUFFER - track->aheadFrames;
    frames = frames < left ? frames : left;
    Render(track, track->ahead + track->aheadFrames * 2, frames);
    track->aheadFrames += frames;
}

// Plays a streamed music clip at a time: from the frame of the time after a jump, else on from where it was, and stops
// it out of the clip
static void UpdateStream(MusicStream* stream, float time, bool jumped) {
    float offset = time - stream->start;
    if (offset < 0.0f || offset >= (float)stream->frameCount / (float)stream->sampleRate) {
        if (stream->streaming)
            StopAudioStream(stream->stream);
        stream->streaming = false;
        return;
    }
    if (jumped || !stream->streaming) {
        StopAudioStream(stream->stream);
        stream->streaming = false;
        stream->position = (uint64_t)(offset * (float)stream->sampleRate);
    }
    int16_t* buffer = g_music.buffer;
    PlayStream(stream->stream, &stream->streaming);
    for (int b = 0; b < 2 && IsAudioStreamProcessed(stream->stream); b++) {
        uint64_t left = stream->position < stream->frameCount ? stream->frameCount - stream->position : 0;
        uint32_t frames = left < CUTSCENEMUSIC_BUFFER ? (uint32_t)left : CUTSCENEMUSIC_BUFFER;
        memcpy(buffer, stream->pcm + stream->position, frames * sizeof(int16_t));
        memset(buffer + frames, 0, (CUTSCENEMUSIC_BUFFER - frames) * sizeof(int16_t));
        UpdateAudioStream(stream->stream, buffer, CUTSCENEMUSIC_BUFFER);
        stream->position += frames;
    }
}

void CutsceneMusic_Update(float time, bool playing, bool jumped) {
    if (g_music.trackCount == 0 && g_music.streamCount == 0)
        return;
    jumped |= time < g_music.lastTime || time - g_music.lastTime > CUTSCENEMUSIC_JUMP;
    if (!playing) {
        // Paused: the music starts again at the new time when it plays
        g_music.restart |= jumped || time != g_music.lastTime;
        g_music.lastTime = time;
        for (uint32_t t = 0; t < g_music.trackCount; t++) {
            if (IsAudioStreamValid(g_music.tracks[t].stream) && IsAudioStreamPlaying(g_music.tracks[t].stream))
                PauseAudioStream(g_music.tracks[t].stream);
        }
        for (uint32_t s = 0; s < g_music.streamCount; s++) {
            if (IsAudioStreamPlaying(g_music.streams[s].stream))
                PauseAudioStream(g_music.streams[s].stream);
        }
        return;
    }
    jumped |= g_music.restart;
    g_music.restart = false;
    g_music.lastTime = time;
    for (uint32_t s = 0; s < g_music.streamCount; s++)
        UpdateStream(&g_music.streams[s], time, jumped);
    for (uint32_t t = 0; t < g_music.trackCount; t++) {
        MusicTrack* track = &g_music.tracks[t];
        if (track->synth == NULL || track->ahead == NULL || !IsAudioStreamValid(track->stream))
            continue;
        float start = 0.0f;
        int sequence = PlayedSequence(g_music.program, t, time, &start);
        if (jumped || sequence != track->sequence || (sequence >= 0 && start != track->start)) {
            track->start = start;
            if (jumped || !StartReady(track, sequence, start))
                StartSequence(track, sequence, time - start);
        }
        if (track->sequence < 0)
            continue;
        PlayStream(track->stream, &track->streaming);
        for (int b = 0; b < 2 && IsAudioStreamProcessed(track->stream); b++) {
            RenderAhead(track, CUTSCENEMUSIC_BUFFER);
            UpdateAudioStream(track->stream, track->ahead, CUTSCENEMUSIC_BUFFER);
            track->aheadFrames = 0;
        }
        RenderAhead(track, CUTSCENEMUSIC_AHEAD);
    }
}

void CutsceneMusic_GetInfo(CutsceneMusic_Info* info) {
    *info = g_music.info;
    info->shotVoices = 0;
    for (uint32_t t = 0; t < g_music.trackCount; t++) {
        const MusicTrack* track = &g_music.tracks[t];
        if (track->shot >= 0 && track->synth != NULL && track->sequence >= 0)
            info->shotVoices += SND_SynthActiveVoices(track->synth);
    }
}

bool CutsceneMusic_HasStream(uint32_t bank) {
    for (uint32_t i = 0; i < g_music.streamCount; i++) {
        if (g_music.streams[i].bank == bank)
            return true;
    }
    return false;
}

const char* CutsceneMusic_BankOf(uint32_t sound) {
    if (sound >= g_music.commandCount || g_music.commands[sound].track < 0)
        return NULL;
    return g_music.banks[g_music.tracks[g_music.commands[sound].track].bank].name;
}
