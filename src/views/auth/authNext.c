// The next cutscene that the program of the map plays: prepared in a thread while the current one plays, then opened
#include "audio/audioOutput.h"
#include "core/log.h"
#include "core/path.h"
#include "core/thread.h"
#include "cutscene/cutsceneMusic.h"
#include "cutscene/cutsceneSounds.h"
#include "game/mapDate.h"
#include "game/mapProgram.h"
#include "views/auth/authView.h"
#include "views/auth/authViewInternal.h"
#include "views/mapinfo/mapinfoView.h"

#define UPLOAD_SECONDS 0.002    // Of each frame, to upload the models of the next cutscene

// The next cutscene that the program of the map plays, prepared in a thread while the current one plays (the run of the
// program, the models and the sounds), so that it plays on without a stop
static struct {
    Thread                  thread;     // NULL when not preparing
    AtomicInt               done;
    int                     cutscene;   // Prepared or being prepared, -1 if none
    char                    path[CUTSCENEPLAYER_PATH_SIZE];
    MapScene*               map;
    const SD_Reference*     sequence;   // The AUTH file that the program loads in the slot (NextSequence), NULL if none
    char                    motionBank[1024];   // Its motion file, empty if none
    char                    soundMapinfo[1024]; // The mapinfo.bin with the banks of its sounds
    char                    package[SD_NAME_SIZE]; // Its package, set by the thread
    CutscenePlayer*         player;     // Prepared (CutscenePlayer_Prepare), NULL if it failed
    CutsceneSounds_Loaded*  sounds;
    int                     hour;       // At which the game plays it, in minutes (MapProgram_CutsceneHour)
    bool                    otherDate;  // The map is shown at another hour with it
    SCNDisplay_Time         time;       // That hour
    SCNCutscene_Listener    listener;   // Of its ambient sound
    SCNDisplay*             display;    // The map at that hour, set by the thread, NULL if none
} g_next = { .cutscene = -1 };

static void PrepareNext(void* arg) {
    (void)arg;
    if (g_next.otherDate) {
        g_next.display = malloc(sizeof(SCNDisplay));
        if (g_next.display != NULL && !MapDate_Compute(&g_next.time, g_next.display)) {
            free(g_next.display);
            g_next.display = NULL;
        }
    }
    // Without the map at its hour, it is opened at the end of this one
    CutscenePlayer* player = !g_next.otherDate || g_next.display != NULL ? malloc(sizeof(CutscenePlayer)) : NULL;
    AUTH_Sequence sequence;
    const SD_Reference* reference = g_next.sequence;
    g_next.package[0] = '\0';
    if (player != NULL && (!(reference != NULL ? CutscenePlayer_LoadMapSequence(g_next.path, reference, &sequence, g_next.package) :
        CutscenePlayer_LoadMapCutscene(g_next.path, (uint32_t)g_next.cutscene, &sequence)) ||
        !CutscenePlayer_Prepare(player, &sequence, g_next.path, g_next.cutscene, reference,
            reference != NULL && g_next.motionBank[0] != '\0' ? g_next.motionBank : NULL, g_next.map, g_next.display) ||
        !CutscenePlayer_Load(player, reference != NULL ? g_next.package : NULL))) {
        free(player);
        player = NULL;
    }
    if (player != NULL) {
        // As Show: the bank of the sounds with the name of the package of the AUTH file, or of the map
        char folder[CUTSCENEPLAYER_PATH_SIZE];
        Path_Directory(player->path, folder, sizeof(folder));
        CutsceneMusic_SetListener(player->sequence.camera, &g_next.listener);
        g_next.sounds = CutsceneSounds_LoadApart(player->sceneFolder[0] != '\0' ? player->sceneFolder : NULL,
            reference != NULL ? g_next.soundMapinfo : player->mapinfoPath,
            reference != NULL && g_next.package[0] != '\0' ? g_next.package : Path_LastComponent(folder), &player->sequence,
            player->program.found ? &player->program : NULL);
    }
    g_next.player = player;
    Atomic_Store(&g_next.done, 1);
}

// Waits for the thread that prepares the next cutscene, if any
static void JoinNext(void) {
    if (g_next.thread != NULL)
        Thread_Join(g_next.thread);
    g_next.thread = NULL;
}

void AUTHNext_Cancel(void) {
    JoinNext();
    if (g_next.player != NULL) {
        CutscenePlayer_Close(g_next.player);
        free(g_next.player);
    }
    CutsceneSounds_FreeLoaded(g_next.sounds);
    free(g_next.display);
    g_next.display = NULL;
    g_next.player = NULL;
    g_next.sounds = NULL;
    g_next.cutscene = -1;
}

// The SCEX chunk of the map has a cutscene in a slot
static bool HasMapCutscene(const MapScene* map, int slot) {
    return (uint32_t)slot < map->file.cutsceneCount && map->cutscenes[slot].valid;
}

// The cutscene that the program of the map plays after this one, none if its file isn't known (CutsceneProgram_FindNext)
static CutsceneProgram_Next FindNext(void) {
    const CutscenePlayer* player = &g_auth.player;
    MapScene* map = MAPINFOView_Scene();
    int next = player->cutscene >= 0 && player->program.found ? player->program.next : -1;
    if (next < 0 || map == NULL)
        return (CutsceneProgram_Next) { next, -1 };
    return CutsceneProgram_FindNext(&map->program, next, player->nextFile, player->nextFolder, HasMapCutscene(map, next));
}

// The AUTH file that the program loads for the next cutscene (e.g. seqdata3.bin of BIKE after seqdata2.bin in
// scene/03/TERY), NULL if it is of the SCEX chunk
static const SD_Reference* NextSequence(void) {
    CutsceneProgram_Next next = FindNext();
    return next.load >= 0 ? &MAPINFOView_Scene()->program.references[next.load] : NULL;
}

// Its slot of the table of cutscenes of the map, -1 if none
int AUTHNext_Slot(void) {
    return FindNext().slot;
}

// The motion file of a cutscene that the program loads (MapProgram_SequenceMotionBank), empty if none
static void SequenceMotionBank(const SD_Reference* sequence, char* path, size_t size) {
    MapScene* map = MAPINFOView_Scene();
    if (map == NULL || !MapProgram_SequenceMotionBank(map->filename, &map->program, sequence, path, size))
        path[0] = '\0';
}

// Starts preparing the next cutscene in a thread, if it isn't yet
void AUTHNext_Prepare(void) {
    int next = AUTHNext_Slot();
    if (next >= 0 && next == g_next.cutscene && NextSequence() == g_next.sequence) {
        if (g_next.player != NULL && AUTHNext_IsReady())
            CutscenePlayer_Upload(g_next.player, UPLOAD_SECONDS);
        return;
    }
    if (next < 0)
        return;
    AUTHNext_Cancel();
    // At another hour, which changes the map (e.g. GBTM, then NIGHT2 of scene/03/mfsy), with the map at that one
    WEATHER_Date date;
    g_next.hour = MapProgram_CutsceneHour(g_auth.player.path, next, NextSequence());
    g_next.otherDate = g_next.hour != MapProgram_CutsceneHour(g_auth.player.path, g_auth.player.cutscene, g_auth.sequence) &&
        MAPINFOView_CutsceneDate(g_next.hour, &date);
    g_next.listener = AUTHView_Listener();
    if (g_next.otherDate) {
        g_next.time = MapDate_TimeOf(&date);
        g_next.listener.hour = date.hour;
        g_next.listener.minute = date.minute;
    }
    // The sounds are loaded in the thread with the audio device ready
    AudioOutput_Open();
    g_next.cutscene = next;
    snprintf(g_next.path, sizeof(g_next.path), "%s", g_auth.player.path);
    g_next.map = MAPINFOView_Scene();
    g_next.sequence = NextSequence();
    g_next.motionBank[0] = '\0';
    if (g_next.sequence != NULL) {
        SequenceMotionBank(g_next.sequence, g_next.motionBank, sizeof(g_next.motionBank));
        MapProgram_SequenceMapinfo(g_next.path, g_next.sequence, g_next.soundMapinfo, sizeof(g_next.soundMapinfo));
    }
    Atomic_Store(&g_next.done, 0);
    g_next.thread = Thread_Create(PrepareNext, NULL);
    if (g_next.thread == NULL)
        Atomic_Store(&g_next.done, 1);
}

bool AUTHNext_IsReady(void) {
    return g_next.thread == NULL || Atomic_Load(&g_next.done) != 0;
}

// Opens the next cutscene, which plays from its start with what this one leaves: the one prepared if any (waiting for
// it), the music and the sounds of this one playing on into it with carry (at the end of this one)
void AUTHNext_Open(bool carry) {
    int next = AUTHNext_Slot();
    if (next < 0)
        return;
    JoinNext();
    if (next == g_next.cutscene && NextSequence() == g_next.sequence && g_next.player != NULL) {
        CutscenePlayer* player = g_next.player;
        CutsceneSounds_Loaded* sounds = g_next.sounds;
        const SD_Reference* sequence = g_next.sequence;
        if (g_next.otherDate) {
            MapDate_Keep(g_next.display);
            MAPINFOView_SetCutsceneHour(g_next.hour);
            free(g_next.display);
            g_next.display = NULL;
        }
        char package[SD_NAME_SIZE];
        snprintf(package, sizeof(package), "%s", g_next.package);
        g_next.player = NULL;
        g_next.sounds = NULL;
        g_next.cutscene = -1;
        double start = GetTime();
        // The hair and the clothes of the characters go on from where this one leaves them
        uint32_t clothCount = 0;
        CutscenePlayer_CarriedCloth* cloth = carry ? CutsceneCloth_Save(&g_auth.player, &clothCount) : NULL;
        AUTHView_Clear(sounds == NULL);
        double cleared = GetTime();
        g_auth.player = *player;
        free(player);
        if (AUTHView_Show(sequence != NULL ? package : NULL, NULL, sounds, carry)) {
            g_auth.sequence = sequence;
            CutsceneCloth_Carry(&g_auth.player, cloth, clothCount);
        }
        CutsceneCloth_FreeCarried(cloth, clothCount);
        Log_Info("[Timing]: next cutscene: the previous one closed in %.1f ms, opened in %.1f ms\n", (cleared - start) * 1000.0,
            (GetTime() - cleared) * 1000.0);
        return;
    }
    char path[CUTSCENEPLAYER_PATH_SIZE];
    snprintf(path, sizeof(path), "%s", g_auth.player.path);
    const SD_Reference* sequence = NextSequence();
    if (sequence != NULL) {
        char motionBank[1024];
        SequenceMotionBank(sequence, motionBank, sizeof(motionBank));
        if (!AUTHView_OpenMapSequence(path, sequence, motionBank[0] != '\0' ? motionBank : NULL)) {
            Log_Error("[AUTHView_Open]: Failed to load the cutscene %s of %s\n", sequence->name, sequence->folder);
            // This one ends here, instead of trying again at every frame
            g_auth.playing = false;
        }
    }
    else if (!AUTHView_OpenMapCutscene(path, (uint32_t)next)) {
        Log_Error("[AUTHView_Open]: Failed to load the cutscene %d\n", next);
        g_auth.playing = false;
    }
}
