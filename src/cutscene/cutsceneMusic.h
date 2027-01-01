#ifndef __CUTSCENEMUSIC_H__
#define __CUTSCENEMUSIC_H__

#include <stdbool.h>
#include <stdint.h>
#include "formats/animation/auth.h"
#include "formats/map/mapinfo.h"
#include "scenario/scnCutscene.h"

// The music and the ambient sounds that the program of the map plays with a cutscene (SoundCommand, 0x06C, see
// scnCutscene.h), played with the timeline. A command 0xA8 plays the music sequence of its group in the bank that has
// it: one of the banks that the program loads during the cutscene (SoundBank 0x16D and SoundBanks 0x0F3), or else the
// only one with that group among the banks loaded by the functions of the program with the names of the cutscene, the
// banks of the SNDD chunk of the map (those of the date first), or all the banks of the program (e.g. 0x3FA8, the group of almost all the bgm*.snd
// banks, plays bgm127.snd in the cutscene of scene/01/betd). Each bank plays in its slot: the commands 0xA0 of the slot
// set its volume (0x04) and fade it out (0x0A, in frames), a new music of the slot or a new bank in it stops it. The
// commands 0xA6 set the intensity of a continuous sound of a bank (Shot 0x1B8, the rain of scene/01/op00). The music
// clips that the program streams (StreamMusic 0x15C, e.g. OPEN1 in scene/01/op00, and DiscTrack 0x1CA) are the xWMA entries with their name
// in the music AFS files of the scene (bgm01.afs...), played from their call to their end. The ambient sound
// (AmbientControl 0x18A, e.g. the birds of scene/03/dxms) is played as a music, with the volume and the pan of each
// channel set by its source (SCNCutscene_SourcesAt), heard from the camera of the cutscene

typedef struct {
    uint32_t    music;          // Commands that play a music sequence, and streamed music clips
    uint32_t    found;          // With the bank of their sequence, or their clip
    uint32_t    shotVoices;     // Voices of the shots that sound now
    uint32_t    carried;        // Tracks and streamed clips that went on from the previous music (CutsceneMusic_Use)
} CutsceneMusic_Info;

// Finds the banks of the music commands of the program of the map with a cutscene, replacing the previous ones:
// sceneFolder, the scene folder (e.g. .../scene/01, with / separators); map, the mapinfo.bin of the map (NULL if none);
// keys, the names the program loads with the cutscene (the name of its PKS and of the AFS of its voices)
void CutsceneMusic_Load(const char* sceneFolder, const MAPINFO_File* map, const char* const* keys, uint32_t keyCount,
    const SCNCutscene* program);
void CutsceneMusic_Free(void);
// The music loaded apart, without changing the music played, e.g. in another thread: CutsceneMusic_SetLoading(state)
// makes CutsceneMusic_Load of this thread fill state (NULL: back to the music played). CutsceneMusic_Use plays it
// instead of the music played (freed), with program where the program given to the load is now; with carry (a cutscene
// played right after the one of the music played), the tracks and the streamed clips that it goes on with at its start
// keep playing. state is freed by CutsceneMusic_Use, else by CutsceneMusic_FreeState
typedef struct CutsceneMusic_State CutsceneMusic_State;
CutsceneMusic_State* CutsceneMusic_NewState(void);
void CutsceneMusic_SetLoading(CutsceneMusic_State* state);
void CutsceneMusic_Use(CutsceneMusic_State* state, const SCNCutscene* program, bool carry);
void CutsceneMusic_FreeState(CutsceneMusic_State* state);
// Plays the music at a time (seconds) while playing; pauses it when not playing, and starts it again at the new time
// when the time jumps (seek)
void CutsceneMusic_Update(float time, bool playing, bool jumped);
// What the ambient sound is heard from at the next update, before it: the curves of the camera of the cutscene (used in
// the update only, for the times of the audio that it renders), the hour and the weather (the position and the direction
// of listener aren't read). NULL camera: the ambient sound is silent
void CutsceneMusic_SetListener(const AUTH_Curve* camera, const SCNCutscene_Listener* listener);
void CutsceneMusic_GetInfo(CutsceneMusic_Info* info);
// The bank of a command of music or of a shot of the program (an index of its sounds), NULL if it isn't one or the bank wasn't found
const char* CutsceneMusic_BankOf(uint32_t sound);
// Whether the clip of a streamed music of the program (an index of its banks) was found
bool CutsceneMusic_HasStream(uint32_t bank);

#endif
