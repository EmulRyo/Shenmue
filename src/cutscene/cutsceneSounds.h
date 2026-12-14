#ifndef __CUTSCENESOUNDS_H__
#define __CUTSCENESOUNDS_H__

#include <stdbool.h>
#include <stdint.h>
#include "formats/animation/auth.h"
#include "formats/sound/lipsync.h"
#include "scenario/scnCutscene.h"

// Sounds of an AUTH cutscene, played with the timeline. The voice clips are the xWMA clips of the voice AFS files of the
// scene (extracted or not), in English or else in Japanese. The sound commands play an effect sequence of the SND banks
// of the sound folder of the scene that the program of the map has in its slots at their frame, or else, when they aren't
// known, of the one that it loads with the cutscene (see LoadProgramBank): the low 16 bits of their sound ID are the ID
// of the group of the sequence, the high 16 bits its index in the group, and the events of the sequence start or stop
// effects of the effect program. The sound commands that the program of the map runs with the cutscene (SoundCommand,
// 0x06C, see scnCutscene.h) play the sequences of the same banks, and its music commands the music of the banks of the
// slots (cutsceneMusic.h)

typedef struct {
    uint32_t    voices;         // Voice commands with a clip
    uint32_t    lipSyncs;       // Voice commands with the shapes of the mouth (lip-sync record of the clip)
    uint32_t    voiceCommands;
    uint32_t    effects;        // Sound commands with an effect
    uint32_t    effectCommands; // Without those with no sound (the sound ID 0xFFFFFFFF)
    uint32_t    programEffects; // Sound commands of the program of the map with an effect
    uint32_t    programCommands;
    char        bank[128];      // File names of the SND banks of the effects, empty if none was found
} CutsceneSounds_Info;

// Finds and decodes the sounds of the commands of a cutscene of a scene folder (e.g. .../scene/01, with / separators),
// replacing the previous ones: mapinfo is the mapinfo.bin of its map, whose program loads the bank of the effects with
// the name of the cutscene (name: the name of its PKS, or of the map for a cutscene of a mapinfo.bin). program: what the
// program of the map runs with the cutscene, NULL if not known. Without a scene folder (NULL) the cutscene has no sound
void CutsceneSounds_Load(const char* sceneFolder, const char* mapinfo, const char* name, const AUTH_Sequence* sequence,
    const SCNCutscene* program);
void CutsceneSounds_Free(void);
// Path of a bank named by a program (e.g. "a1_yanji.snd", as named or in lower case) in the sound folder of a scene
// folder, or else of another scene folder next to it: a map of a disk can be played by the scenes of another one, whose
// banks are only in the scene folder of that disk (a1_sokos.snd of scene/01/yd8s, in scene/02/sound). Returns false if
// there is none
bool CutsceneSounds_BankPath(const char* sceneFolder, const char* name, char* path, size_t size);
// The same loaded apart, without changing the sounds played, e.g. in another thread (the audio device must be ready, as
// CutsceneSounds_Load leaves it). CutsceneSounds_Use plays them instead of the sounds played, with program where the
// program given to the load is now; with carry (a cutscene played right after the current one), the music that it goes
// on with at its start keeps playing (cutsceneMusic.h), and the sounds playing end. loaded is freed by
// CutsceneSounds_Use, else by CutsceneSounds_FreeLoaded
typedef struct CutsceneSounds_Loaded CutsceneSounds_Loaded;
CutsceneSounds_Loaded* CutsceneSounds_LoadApart(const char* sceneFolder, const char* mapinfo, const char* name,
    const AUTH_Sequence* sequence, const SCNCutscene* program);
void CutsceneSounds_Use(CutsceneSounds_Loaded* loaded, const SCNCutscene* program, bool carry);
void CutsceneSounds_FreeLoaded(CutsceneSounds_Loaded* loaded);
// Plays the sounds of the commands between the previous time and time (seconds) while playing; pauses them when not
// playing, and stops them when the time jumps (seek)
void CutsceneSounds_Update(float time, bool playing, bool jumped);
void CutsceneSounds_GetInfo(CutsceneSounds_Info* info);
// Whether the sound of a command was found
bool CutsceneSounds_HasSound(uint32_t command);
// Whether the sound of a sound command of the program (an index of its sounds) was found
bool CutsceneSounds_HasProgramSound(uint32_t sound);
// The shapes of the mouth of the voice of a command (its lip-sync record), NULL if none
const LIPSYNC_Record* CutsceneSounds_LipSync(uint32_t command);
// The same also without shapes, for its subtitle: NULL if the voice has no lip-sync record
const LIPSYNC_Record* CutsceneSounds_Voice(uint32_t command);
// Decodes a music clip streamed by the program (StreamMusic, e.g. OPEN1): the entry with its name in the music AFS files
// of the stream folder of the scene (bgm01.afs to bgm09.afs, extracted or not), in English or else in Japanese. Returns
// the mono 16-bit samples (to be freed with free) and their count and rate, NULL if not found
int16_t* CutsceneSounds_DecodeMusicClip(const char* sceneFolder, const char* clip, uint32_t* frameCount, uint32_t* sampleRate);

#endif
