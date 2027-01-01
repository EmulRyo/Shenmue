#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <raylib.h>
#include "audio/audioLimiter.h"
#include "audio/sndSynth.h"
#include "core/path.h"
#include "core/thread.h"
#include "cutscene/cutsceneMusic.h"
#include "cutscene/cutsceneSounds.h"
#include "render/scene3D.h"
#include "testPlayer.h"

// The sounds, the music and the subtitles of the cutscenes

// The next cutscene of a chain, prepared in another thread as the cutscene view does while the previous one plays
typedef struct {
    const char*             path;
    uint32_t                cutscene;
    CutscenePlayer          player;
    bool                    prepared;
    CutsceneSounds_Loaded*  sounds;
} PreparedCutscene;

static void PrepareCutscene(void* arg) {
    PreparedCutscene* next = arg;
    AUTH_Sequence sequence;
    next->prepared = CutscenePlayer_LoadMapCutscene(next->path, next->cutscene, &sequence) &&
        CutscenePlayer_Prepare(&next->player, &sequence, next->path, (int)next->cutscene, NULL, NULL, NULL, NULL);
    if (!next->prepared)
        return;
    char folder[1024];
    Path_Directory(next->player.path, folder, sizeof(folder));
    next->sounds = CutsceneSounds_LoadApart(next->player.sceneFolder, next->player.mapinfoPath, Path_LastComponent(folder),
        &next->player.sequence, next->player.program.found ? &next->player.program : NULL);
}

// The cutscene 21 of scene/01/op00, prepared in another thread while the cutscene 20 plays, is the same as opened on
// its own, and the streamed music OPEN2 of the cutscene 20 goes on into it
static void CheckChain(const TestContext* context) {
    CutscenePlayer current;
    if (!TestPlayer_OpenCutscene(context, "01/op00", 20, NULL, &current))
        return;
    CHECK(current.program.next == 21, "op00 cutscene 20: the cutscene %d next, expected 21", current.program.next);
    CutsceneSounds_Load(current.sceneFolder, current.mapinfoPath, "op00", &current.sequence, &current.program);
    PreparedCutscene* next = calloc(1, sizeof(PreparedCutscene));
    if (next != NULL) {
        next->path = current.path;
        next->cutscene = 21;
    }
    Thread thread = next != NULL ? Thread_Create(PrepareCutscene, next) : NULL;
    // The cutscene 20 plays while the thread prepares the next one
    float duration = current.sequence.duration / AUTH_FRAME_RATE;
    for (float time = 0.0f; time <= duration; time += 1.0f / 60.0f)
        CutsceneSounds_Update(time, true, time == 0.0f);
    if (thread != NULL)
        Thread_Join(thread);
    if (next == NULL || thread == NULL || !next->prepared) {
        CHECK(false, "op00 cutscene 21: prepared in a thread");
        free(next);
        CutsceneSounds_Free();
        CutscenePlayer_Close(&current);
        return;
    }
    CHECK(CutscenePlayer_Finish(&next->player, NULL), "op00 cutscene 21: finished");
    CutscenePlayer alone;
    if (TestPlayer_OpenCutscene(context, "01/op00", 21, NULL, &alone)) {
        const SCNCutscene* a = &next->player.program;
        const SCNCutscene* b = &alone.program;
        CHECK(next->player.ran == alone.ran && a->found == b->found && a->previous == b->previous && a->next == b->next &&
            a->carriedFrames == b->carriedFrames && a->nodeCount == b->nodeCount && a->soundCount == b->soundCount &&
            a->bankCount == b->bankCount && next->player.modelCount == alone.modelCount,
            "op00 cutscene 21: prepared in a thread as opened alone");
        CutscenePlayer_Close(&alone);
    }
    // The current cutscene is closed before the next one plays, as in the view
    CutscenePlayer_Close(&current);
    CutsceneSounds_Use(next->sounds, &next->player.program, true);
    CutsceneMusic_Info info;
    CutsceneMusic_GetInfo(&info);
    if (IsAudioDeviceReady())
        CHECK(info.carried == 1, "op00 cutscene 21: %u music going on from the cutscene 20, expected 1 (OPEN2)", info.carried);
    Test_Info("op00 cutscene 21 after 20: %u music, %u found, %u going on", info.music, info.found, info.carried);
    for (float time = 0.0f; time <= 1.0f; time += 1.0f / 60.0f)
        CutsceneSounds_Update(time, true, false);
    CutsceneSounds_Free();
    CutscenePlayer_Close(&next->player);
    free(next);
}

// The loudest sample that a synthesizer renders in some seconds
static int RenderPeak(SND_Synth* synth, float seconds) {
    int16_t buffer[2048];
    int peak = 0;
    for (int b = 0; b < (int)(seconds * SND_SYNTH_RATE / 1024.0f); b++) {
        SND_SynthRender(synth, buffer, 1024);
        for (int i = 0; i < 2048; i++)
            peak = abs(buffer[i]) > peak ? abs(buffer[i]) : peak;
    }
    return peak;
}

// The reverb of the DSP of the sound banks: it starts silent, goes on when the music stops and dies away. tsm009.snd
// sounds mostly through it. The volume of the slot lowers the music
static void CheckReverb(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/03/sound/tsm009.snd", context->content);
    static SND_Bank bank;
    if (!SND_Load(path, &bank)) {
        CHECK(false, "tsm009.snd: loaded");
        return;
    }
    SND_Synth* synth = SND_SynthCreate(&bank);
    if (synth != NULL) {
        int silent = RenderPeak(synth, 2.0f);
        SND_SynthPlaySequence(synth, 0);
        int music = RenderPeak(synth, 10.0f);
        SND_SynthStop(synth);
        int tail = RenderPeak(synth, 0.2f);
        RenderPeak(synth, 10.0f);
        int end = RenderPeak(synth, 1.0f);
        SND_SynthSetVolume(synth, 64);
        SND_SynthPlaySequence(synth, 0);
        int low = RenderPeak(synth, 10.0f);
        Test_Info("tsm009.snd: peak %d before, %d playing, %d stopped, %d at the end, %d at the volume 64", silent, music, tail,
            end, low);
        CHECK(silent <= 8, "tsm009.snd: silent before it plays (%d)", silent);
        CHECK(tail > 100, "tsm009.snd: reverb after the music (%d)", tail);
        CHECK(end <= 8, "tsm009.snd: the reverb dies away (%d)", end);
        CHECK(low > 0 && low < music / 2, "tsm009.snd: quieter with the volume of the slot (%d, %d at the full one)", low, music);
        SND_SynthDestroy(synth);
    }
    SND_Free(&bank);
}

// The limiter of the output raises the quiet sounds and keeps the peaks of the loud ones: the gains of a tone of 440 Hz
// measured in the effect of Microsoft that the PC version uses
static void CheckLimiter(void) {
    static const struct {
        float level, gain;  // dB
    } TONES[] = { { -60.0f, 26.02f }, { -36.0f, 18.67f }, { -18.0f, 11.01f }, { -6.0f, 5.74f }, { 6.0f, -6.0f } };
    enum { RATE = 48000 };
    float* samples = malloc(RATE * 2 * 2 * sizeof(float));
    for (int t = 0; samples != NULL && t < (int)(sizeof(TONES) / sizeof(TONES[0])); t++) {
        AudioLimiter* limiter = AudioLimiter_Create(RATE);
        if (limiter == NULL)
            break;
        float level = powf(10.0f, TONES[t].level / 20.0f);
        for (int i = 0; i < RATE * 2; i++)
            samples[i * 2] = samples[i * 2 + 1] = level * (float)sin(i * 2.0 * PI * 440.0 / RATE);
        AudioLimiter_Process(limiter, samples, RATE * 2);
        double sum = 0.0;
        for (int i = RATE * 2; i < RATE * 4; i++)
            sum += samples[i] * samples[i];
        float gain = (float)(10.0 * log10(sum / RATE)) - TONES[t].level;
        CHECK(fabsf(gain - TONES[t].gain) < 0.05f, "Limiter: %.2f dB at %.0f dB, expected %.2f", gain, TONES[t].level,
            TONES[t].gain);
        AudioLimiter_Destroy(limiter);
    }
    free(samples);
}

// The ambient sound of scene/03/dxms (AmbientControl and AmbientSource, the birds of amb021.snd) sounds in its cutscene 0
// next to the music (tsm009.snd), although the program starts both before it. Each source sounds by its distance to the
// camera, its hours and the weather: the birds sing by day, and not in the rain
static void CheckAmbientSound(const TestContext* context) {
    CutscenePlayer player;
    if (!TestPlayer_OpenCutscene(context, "03/dxms", 0, NULL, &player))
        return;
    const SCNCutscene* program = &player.program;
    bool ambient = false, music = false;
    for (uint32_t s = 0; s < program->soundCount; s++) {
        ambient |= program->sounds[s].ambient && program->sounds[s].command == 0x5DA8;
        music |= program->sounds[s].command == 0x1BA8;
    }
    CHECK(ambient && music, "dxms cutscene 0: ambient sound 0x5DA8 and music 0x1BA8");
    CHECK(program->sourceCount == 13, "dxms cutscene 0: %u sources of the ambient sound, expected 13", program->sourceCount);

    static const struct { int hour; float rain; const char* name; } listeners[] = {
        { 10, 0.0f, "10:00" }, { 10, 1.0f, "10:00 in the rain" }, { 22, 0.0f, "22:00" } };
    uint32_t sounding[3] = { 0 };
    for (uint32_t l = 0; l < 3; l++)
        for (float time = 0.0f; time < player.sequence.duration / AUTH_FRAME_RATE; time += 5.0f) {
            Camera3D camera = Scene3D_CurveCamera(player.sequence.camera, time, SCENE3D_FOVY);
            SCNCutscene_Listener listener = { .position = { camera.position.x, camera.position.y, camera.position.z },
                .forward = { camera.target.x - camera.position.x, 0.0f, camera.target.z - camera.position.z },
                .hour = listeners[l].hour, .clouds = listeners[l].rain, .rain = listeners[l].rain };
            int volumes[SCNCUTSCENE_SOURCES], pans[SCNCUTSCENE_SOURCES];
            SCNCutscene_SourcesAt(program, time * AUTH_FRAME_RATE, &listener, volumes, pans);
            char text[256] = "";
            for (int s = 0; s < SCNCUTSCENE_SOURCES; s++) {
                sounding[l] += volumes[s] > 0;
                if (volumes[s] > 0)
                    snprintf(text + strlen(text), sizeof(text) - strlen(text), " %d:%d(%d)", s + 1, volumes[s], pans[s]);
            }
            Test_Info("dxms cutscene 0 at %s, %.0f s:%s", listeners[l].name, time, text);
        }
    CHECK(sounding[0] > 0, "dxms cutscene 0: ambient sound by day");

    CutsceneSounds_Load(player.sceneFolder, player.mapinfoPath, "dxms", &player.sequence, program);
    CutsceneMusic_Info info;
    CutsceneMusic_GetInfo(&info);
    if (IsAudioDeviceReady())
        CHECK(info.music == 2 && info.found == 2, "dxms cutscene 0: %u of %u music found, expected 2", info.found, info.music);
    SCNCutscene_Listener listener = { .hour = 10 };
    CutsceneMusic_SetListener(player.sequence.camera, &listener);
    for (float time = 0.0f; time <= 1.0f; time += 1.0f / 60.0f)
        CutsceneSounds_Update(time, true, time == 0.0f);
    CutsceneMusic_SetListener(NULL, NULL);
    CutsceneSounds_Free();
    CutscenePlayer_Close(&player);
}

// The music that goes on from before the cutscene: that of the fight with Chai (scene/03/mend, 0x47A8 of bgm064.snd), which
// the program starts in the first cutscene of the fight, whose slot had the file of another one before, until the last one
// fades it out; and the ambient sound of the street of scene/01/d000 in the bus, of the bank that the map loads by the date
static void CheckMusicBefore(const TestContext* context) {
    static const struct {
        const char* map;
        const char* name;
        const char* folder;
        uint32_t    command;
        const char* bank;
        bool        carried;
    } cutscenes[] = { { "03/mend", "seqdata0.bin", "M0W0", 0x47A8, "bgm064.snd", false }, { "03/mend", "seqdata1.bin", "M0W0", 0x47A8, "bgm064.snd", true },
        { "03/mend", "seqdata4.bin", "M0W0", 0x47A8, "bgm064.snd", true }, { "03/mend", "seqdata8.bin", "M0W0", 0x47A8, "bgm064.snd", true },
        { "01/d000", "seqdata2.bin", "BUSS", 0x5DA8, "amb021.snd", true }, { "01/d000", "seqdata5.bin", "BUSS", 0x5DA8, "amb021.snd", true } };
    for (size_t n = 0; n < sizeof(cutscenes) / sizeof(cutscenes[0]) && IsAudioDeviceReady(); n++) {
        // The map, for its date
        char path[1024];
        TestPlayer_MapPath(context, cutscenes[n].map, path);
        MAPINFO_File file;
        MapScene_Options options = { .date = true };
        MapScene scene;
        if (!MAPINFO_Load(path, &file) || !MapScene_Load(&scene, path, &file, &options)) {
            CHECK(false, "%s: map loaded", cutscenes[n].map);
            continue;
        }
        CutscenePlayer player;
        if (!TestPlayer_OpenSequence(context, cutscenes[n].map, cutscenes[n].name, cutscenes[n].folder, &scene, &player)) {
            MapScene_Free(&scene);
            continue;
        }
        const SCNCutscene* program = &player.program;
        CutsceneSounds_Load(player.sceneFolder, player.mapinfoPath, cutscenes[n].folder, &player.sequence, program);
        const SCNCutscene_Sound* last = NULL;   // At the start of the cutscene
        const char* bank = NULL;
        for (uint32_t i = 0; i < program->soundCount && program->sounds[i].frame == 0; i++) {
            if (program->sounds[i].command == cutscenes[n].command) {
                last = &program->sounds[i];
                bank = CutsceneMusic_BankOf(i);
            }
        }
        CHECK(last != NULL && last->carried == cutscenes[n].carried && bank != NULL && strcmp(bank, cutscenes[n].bank) == 0,
            "%s %s of %s: music 0x%X %s of %s, %u frames before", cutscenes[n].map, cutscenes[n].name, cutscenes[n].folder,
            cutscenes[n].command, last == NULL ? "missing" : last->carried ? "carried" : "played", bank != NULL ? bank : "no bank",
            last != NULL ? last->before : 0);
        CutsceneSounds_Free();
        CutscenePlayer_Close(&player);
        MapScene_Free(&scene);
    }
}

// The banks of the effects of cutscenes of the SCEX chunk that only the lengths of the sound commands tell, without what
// the program does: several banks have their sequences, or (s1_sekai.snd) no program names the bank
static void CheckEffectBanks(const TestContext* context) {
    static const struct {
        const char* scene;
        const char* map;
        uint32_t    cutscene;
        const char* bank;   // Empty if no bank has its sounds
    } cutscenes[] = { { "01", "tatq", 0, "a1_tatt3.snd" }, { "02", "dski", 0, "s1_sekai.snd" }, { "03", "jomo", 8, "a1_kawak.snd" },
        { "03", "jomo", 21, "a1_kawat.snd" }, { "03", "jomo", 38, "" }, { "03", "ydma", 1, "a1_tabid.snd" } };
    for (size_t n = 0; n < sizeof(cutscenes) / sizeof(cutscenes[0]) && IsAudioDeviceReady(); n++) {
        char sceneFolder[1024], path[1024];
        snprintf(sceneFolder, sizeof(sceneFolder), "%s/scene/%s", context->content, cutscenes[n].scene);
        snprintf(path, sizeof(path), "%s/%s/mapinfo.bin", sceneFolder, cutscenes[n].map);
        AUTH_Sequence sequence;
        if (!CutscenePlayer_LoadMapCutscene(path, cutscenes[n].cutscene, &sequence)) {
            CHECK(false, "%s cutscene %u: loaded for its effects", cutscenes[n].map, cutscenes[n].cutscene);
            continue;
        }
        CutsceneSounds_Load(sceneFolder, path, cutscenes[n].map, &sequence, NULL);
        CutsceneSounds_Info info;
        CutsceneSounds_GetInfo(&info);
        CHECK(strcmp(info.bank, cutscenes[n].bank) == 0 && info.effects == (info.bank[0] != '\0' ? info.effectCommands : 0),
            "%s cutscene %u: %u of %u effects in \"%s\", expected \"%s\"", cutscenes[n].map, cutscenes[n].cutscene, info.effects,
            info.effectCommands, info.bank, cutscenes[n].bank);
        CutsceneSounds_Free();
        AUTH_Free(&sequence);
    }
}

// Counts the changes of the subtitle of a cutscene of scene/01/op00, frame by frame, and finds a text
static uint32_t CountSubtitles(const TestContext* context, uint32_t cutscene, const char* find, uint32_t* start, uint32_t* end,
    bool* foundRyo) {
    CutscenePlayer player;
    if (!TestPlayer_OpenCutscene(context, "01/op00", cutscene, NULL, &player))
        return 0;
    CutsceneSounds_Load(player.sceneFolder, player.mapinfoPath, "op00", &player.sequence, NULL);
    uint32_t count = 0;
    const char* last = NULL;
    *start = *end = 0;
    for (uint32_t frame = 0; frame <= player.sequence.duration; frame++) {
        bool ryo = false;
        const char* text = CutsceneSubtitles_At(&player, frame / AUTH_FRAME_RATE, &ryo);
        if (text != last && last != NULL && strcmp(last, find) == 0)
            *end = frame;
        if (text != last && text != NULL) {
            count++;
            Test_Info("op00 cutscene %u, frame %u: %s%s", cutscene, frame, ryo ? "Ryo: " : "", text);
            if (strcmp(text, find) == 0) {
                *start = frame;
                *foundRyo = ryo;
            }
        }
        last = text;
    }
    CutsceneSounds_Free();
    CutscenePlayer_Close(&player);
    return count;
}

// The lines of the song of scene/03/nbik, that the threads of its program put on the screen: each one stays through the next
// cutscenes until another one replaces it, and the last one is taken away
static void CheckLyrics(const TestContext* context) {
    static const struct { uint32_t cutscene, frame; const char* text; } lines[] = {
        { 2, 100, NULL },
        { 3, 20, "Like a dream I once saw,\xA1\xF5it passes by as it touches my cheek." },
        { 4, 60, "Like a dream I once saw,\xA1\xF5it passes by as it touches my cheek." },
        { 4, 80, "This street leading to the ocean\xA1\xF5" "carries the smell of sea." },
        { 4, 440, "Before love makes me tell a white lie." },
        // The threads of the cutscene 4 don't start again
        { 5, 100, "Before love makes me tell a white lie." },
        { 6, 80, "This loneliness...\xA1\xF5I want you to hold it in your arms now." },
        { 10, 60, "If you will always be by my side," },
        { 11, 170, "Can't live without you.\xA1\xF5Why did you have to decide?" },
        { 17, 30, "You won't be aware of my pains and lies." },
        // The thread started with the cutscene 17, of 42 frames, waits 50
        { 18, 5, "You won't be aware of my pains and lies." },
        { 18, 12, "Don't leave me alone, stay with me." },
        { 21, 100, "I'll remember you forever." },
        { 21, 160, NULL },
        { 22, 100, NULL },
    };
    CutsceneSounds_Free();
    for (uint32_t i = 0; i < sizeof(lines) / sizeof(lines[0]); i++) {
        CutscenePlayer player;
        if (!TestPlayer_OpenCutscene(context, "03/nbik", lines[i].cutscene, NULL, &player))
            continue;
        bool blue = false;
        const char* text = CutsceneSubtitles_At(&player, (float)lines[i].frame / AUTH_FRAME_RATE, &blue);
        CHECK(lines[i].text == NULL ? text == NULL : text != NULL && strcmp(text, lines[i].text) == 0 && blue,
            "nbik %u, frame %u: \"%s\"%s", lines[i].cutscene, lines[i].frame, text != NULL ? text : "", blue ? ", blue" : "");
        CutscenePlayer_Close(&player);
    }
}

// The subtitles of the cutscenes: the lines of a text, its image with the fonts of the game, and the time it is shown
static void CheckSubtitles(const TestContext* context) {
    CutsceneSubtitles_Layout layout;
    CutsceneSubtitles_LayOut("No=@ Father!\xA1\xF5NO!!!", &layout);
    CHECK_EQ(layout.lineCount, 2, "subtitle: lines");
    CHECK_EQ(layout.lengths[0], 12, "subtitle: columns of the first line");
    CHECK_EQ(layout.lengths[1], 5, "subtitle: columns of the second line");
    CutsceneSubtitles_LayOut("You have managed to learn it rather quickly I see=@", &layout);
    CHECK_EQ(layout.lengths[0], 45, "subtitle: columns of a line too long");
    CHECK_EQ(layout.lengths[1], 6, "subtitle: the rest of a line too long");
    CutsceneSubtitles_LayOut("\xA4\xA2" "A", &layout);
    CHECK(layout.codes[0][0] == 0x2422 && layout.codes[0][1] == 0 && layout.codes[0][2] == 'A', "subtitle: a kana takes two columns");

    char path[1024];
    snprintf(path, sizeof(path), "%s/misc/dc_kana.fon", context->content);
    FON_Font kana, kanji = { 0 };
    if (!FON_Load(path, &kana)) {
        CHECK(false, "subtitle: dc_kana.fon");
        return;
    }
    static uint16_t pixels[CUTSCENESUBTITLES_WIDTH * CUTSCENESUBTITLES_HEIGHT];
    CutsceneSubtitles_LayOut("I", &layout);
    for (int ryo = 0; ryo < 2; ryo++) {
        CutsceneSubtitles_Render(&layout, &kana, &kanji, ryo != 0, pixels);
        uint32_t ink = 0, text = 0, border = 0;
        for (uint32_t y = 0; y < kana.height; y++) {
            for (uint32_t x = 0; x < kana.width; x++)
                ink += FON_Pixel(&kana, 'I', x, y);
        }
        for (uint32_t i = 0; i < CUTSCENESUBTITLES_WIDTH * CUTSCENESUBTITLES_HEIGHT; i++) {
            text += pixels[i] == 0xFDDD;
            border += pixels[i] >> 12 != 0 && (pixels[i] & 0xFFF) == (ryo ? 0x007 : 0x631);
        }
        CHECK_EQ(text, ink, "subtitle: pixels of the text");
        CHECK(border > ink, "subtitle: %u pixels of the border", border);
    }
    FON_Free(&kana);

    uint32_t start, end;
    bool ryo = false;
    CHECK_EQ(CountSubtitles(context, 21, "No=@ Father!=@ NO!!!", &start, &end, &ryo), 7, "op00 cutscene 21: subtitles");
    CHECK(start == 1327 && ryo, "op00 cutscene 21: subtitle of Ryo at the frame %u, expected 1327", start);
    CHECK_EQ(CountSubtitles(context, 5, "Now then=@", &start, &end, &ryo), 2, "op00 cutscene 5: subtitles");
    CHECK(start == 32 && end > start && end < 120 && !ryo, "op00 cutscene 5: subtitle of Lan Di at the frames %u to %u", start, end);
}

// The song of scene/03/nbik, an audio track of the disc on the Dreamcast and the clip NOZOMIBIKE on PC (DiscTrack): it
// starts at the frame 200 of the cutscene 1 and goes on, without starting again, to the end of the 22
static void CheckDiscTrack(const TestContext* context) {
    uint32_t before = 0;    // Frames of the song before the cutscene
    for (int cutscene = 0; cutscene <= 22; cutscene++) {
        CutscenePlayer player;
        if (!TestPlayer_OpenCutscene(context, "03/nbik", cutscene, NULL, &player))
            return;
        const SCNCutscene* program = &player.program;
        uint32_t duration = (uint32_t)player.sequence.duration, count = 0, index = 0;
        for (uint32_t i = 0; i < program->bankCount; i++) {
            if (program->banks[i].slot == SCNCUTSCENE_STREAM_SLOT) {
                count++;
                index = i;
            }
        }
        const char* name = "";
        int32_t first = SCNCutscene_StreamAt(program, 0, &name), last = SCNCutscene_StreamAt(program, duration, &name);
        if (cutscene == 0)
            CHECK(count == 0 && last == -1, "nbik cutscene 0: %u songs, expected none", count);
        else if (cutscene == 1) {
            CHECK(count == 1 && first == -1 && SCNCutscene_StreamAt(program, 199, NULL) == -1 &&
                SCNCutscene_StreamAt(program, 200, NULL) == 0 && strcmp(name, SCNCUTSCENE_DISC_CLIP) == 0,
                "nbik cutscene 1: %u songs, %s from the frame 200", count, name);
        }
        else {
            // A few frames of the program may pass between two cutscenes
            CHECK(count == 1 && strcmp(name, SCNCUTSCENE_DISC_CLIP) == 0 && first >= (int32_t)before && first <= (int32_t)before + 3,
                "nbik cutscene %d: %u songs, %s since %d frames, expected %u", cutscene, count, name, first, before);
        }
        before = last > 0 ? (uint32_t)last : 0;
        if (cutscene == 1 || cutscene == 22) {
            CutsceneSounds_Load(player.sceneFolder, player.mapinfoPath, "nbik", &player.sequence, program);
            if (IsAudioDeviceReady())
                CHECK(CutsceneMusic_HasStream(index), "nbik cutscene %d: the clip of the song found", cutscene);
            CutsceneSounds_Free();
        }
        CutscenePlayer_Close(&player);
    }
    // The clip is long enough for all of them
    char folder[1024];
    snprintf(folder, sizeof(folder), "%s/scene/03", context->content);
    uint32_t frames = 0, rate = 0;
    int16_t* pcm = CutsceneSounds_DecodeMusicClip(folder, SCNCUTSCENE_DISC_CLIP, &frames, &rate);
    float seconds = pcm != NULL && rate > 0 ? (float)frames / (float)rate : 0.0f;
    int peak = 0;
    for (uint32_t i = 0; pcm != NULL && i < frames; i++)
        peak = abs(pcm[i]) > peak ? abs(pcm[i]) : peak;
    free(pcm);
    CHECK(peak > 3000, "nbik: the song isn't silent, its peak is %d", peak);
    CHECK(seconds > (float)before / AUTH_FRAME_RATE && seconds < 130.0f, "nbik: the song lasts %.1f s, the cutscenes %.1f s", seconds,
        (float)before / AUTH_FRAME_RATE);
}

// Root mean square of some time of a synthesizer, and the peak
static float RenderLevel(SND_Synth* synth, float seconds) {
    static int16_t output[1024 * 2];
    double sum = 0.0;
    uint32_t blocks = (uint32_t)(seconds * SND_SYNTH_RATE / 1024.0f) + 1;
    for (uint32_t b = 0; b < blocks; b++) {
        SND_SynthRender(synth, output, 1024);
        for (int i = 0; i < 2048; i++)
            sum += (double)output[i] * output[i];
    }
    return (float)sqrt(sum / (blocks * 2048.0));
}

// The rain of the cutscene 24 of scene/01/op00, a shot of o15rain.snd (Shot): its program gives it the intensity 30 at the
// start, one more at each frame while it rains harder and 0 at the frame 498. The synthesizer is rendered without playing it
static void CheckRain(const TestContext* context) {
    CutscenePlayer player;
    if (!TestPlayer_OpenCutscene(context, "01/op00", 24, NULL, &player))
        return;
    const SCNCutscene* program = &player.program;
    uint32_t count = 0, first = 0, last = 0, maximum = 0;
    bool grows = true, shot = true;
    for (uint32_t i = 0; i < program->soundCount; i++) {
        const SCNCutscene_Sound* sound = &program->sounds[i];
        if ((sound->command & 0xFF) != SCNCUTSCENE_SOUND_SHOT)
            continue;
        if (count++ == 0)
            first = i;
        else if (sound->value != 0)
            grows &= sound->value == program->sounds[last].value + 1 && sound->frame == program->sounds[last].frame + (count > 2);
        else
            grows &= sound->frame == 498;
        if (count == 2)
            grows = sound->value == 31 && sound->frame == 151;
        maximum = sound->value > maximum ? sound->value : maximum;
        last = i;
        shot &= sound->known == 3 && sound->slot == 0 && sound->shot == 0;
    }
    CHECK(shot, "op00 cutscene 24: the intensities are those of the shot 0 of the bank 0, in the channel 0");
    CHECK(count > 2 && program->sounds[first].frame == 0 && program->sounds[first].value == 30 && grows &&
        program->sounds[last].value == 0, "op00 cutscene 24: %u intensities of the rain, up to %u", count, maximum);
    if (count > 0) {
        CutsceneSounds_Load(player.sceneFolder, player.mapinfoPath, "op00", &player.sequence, program);
        const char* name = CutsceneMusic_BankOf(first);
        CHECK(name != NULL && TextIsEqual(TextToLower(name), "o15rain.snd"), "op00 cutscene 24: the rain of %s", name != NULL ? name : "?");
        // Played at some times, without sound: at its start, in the light rain, in the heavy one and after it
        static const float times[] = { 0.0f, 3.0f, 12.0f, 19.5f, 12.0f };
        static const uint32_t expected[] = { 4, 4, 4, 0, 4 };
        for (int i = 0; IsAudioDeviceReady() && i < 5; i++) {
            CutsceneSounds_Update(times[i], true, true);
            CutsceneMusic_Info info;
            CutsceneMusic_GetInfo(&info);
            CHECK(info.shotVoices == expected[i], "op00 cutscene 24 at %.1f s: %u voices of the rain, expected %u", times[i],
                info.shotVoices, expected[i]);
        }
        CutsceneSounds_Free();
    }
    CutscenePlayer_Close(&player);

    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/sound/o15rain.snd", context->content);
    SND_Bank bank;
    if (!SND_Load(path, &bank)) {
        CHECK(false, "o15rain.snd: loaded");
        return;
    }
    CHECK(bank.shotBank == 0 && bank.shotCount == 1 && bank.shots[0].layerCount == 4, "o15rain.snd: %u shots", bank.shotCount);
    if (bank.shotCount == 1 && bank.shots[0].layerCount == 4) {
        const SND_ShotLayer* layer = &bank.shots[0].layers[0];
        int low = SND_ShotValue(&bank, layer, SND_SHOT_VOLUME, 30), high = SND_ShotValue(&bank, layer, SND_SHOT_VOLUME, 127);
        CHECK(low == 90 && high == 127, "o15rain.snd: the volume of the first layer is %d at 30, %d at 127", low, high);
    }
    SND_Synth* synth = SND_SynthCreate(&bank);
    if (synth != NULL) {
        SND_SynthPlayShot(synth, 0);
        float silent = RenderLevel(synth, 0.5f);
        SND_SynthSetIntensity(synth, 30);
        RenderLevel(synth, 0.5f);
        float light = RenderLevel(synth, 2.0f);
        uint32_t voices = SND_SynthActiveVoices(synth);
        SND_SynthSetIntensity(synth, (int)maximum);
        float heavy = RenderLevel(synth, 2.0f);
        uint32_t same = SND_SynthActiveVoices(synth);
        SND_SynthSetIntensity(synth, 0);
        RenderLevel(synth, 6.0f);
        uint32_t released = SND_SynthActiveVoices(synth);
        float after = RenderLevel(synth, 0.5f);
        CHECK(silent == 0.0f && light > 100.0f && heavy > light * 1.2f && after < light * 0.01f,
            "o15rain.snd: level %.1f before, %.1f at 30, %.1f at %u, %.1f after", silent, light, heavy, maximum, after);
        CHECK(voices == 4 && same == 4 && released == 0, "o15rain.snd: %u voices, %u when it rains harder, %u after", voices, same, released);
        SND_SynthDestroy(synth);
    }
    SND_Free(&bank);
}

void Test_PlayerSound(const TestContext* context) {
    if (!TestPlayer_Start(context))
        return;
    CheckChain(context);
    CheckDiscTrack(context);
    CheckRain(context);
    CheckLimiter();
    CheckReverb(context);
    CheckAmbientSound(context);
    CheckMusicBefore(context);
    CheckSubtitles(context);
    CheckLyrics(context);
    CheckEffectBanks(context);
}
