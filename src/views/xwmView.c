#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <raylib.h>
#include "audio/audioOutput.h"
#include "core/log.h"
#include "formats/sound/xwm.h"
#include "ui/toolbar.h"
#include "ui/waveform.h"
#include "views/xwmView.h"

typedef struct {
    bool            open;
    char            path[1024];  // Of the open file
    XWM_Info        info;
    int16_t*        pcm;
    AudioStream     stream;
    // Shared with the audio thread, which advances the position while playing
    volatile uint32_t   position; // Frame
    volatile bool       playing;
    Waveform        waveform;
} XWMView_State;

static XWMView_State g_player;

// Fills the buffer of the audio stream with the next frames, or with silence when paused
static void StreamCallback(void* buffer, unsigned int frames) {
    int16_t* output = buffer;
    uint32_t channels = g_player.info.channels;
    uint32_t position = g_player.position;
    uint32_t count = 0;
    if (g_player.playing) {
        count = g_player.info.frameCount - position;
        if (count > frames)
            count = frames;
        memcpy(output, g_player.pcm + (size_t)position * channels, (size_t)count * channels * sizeof(int16_t));
        position += count;
        g_player.position = position;
        if (position >= g_player.info.frameCount)
            g_player.playing = false;
    }
    memset(output + (size_t)count * channels, 0, (size_t)(frames - count) * channels * sizeof(int16_t));
}

void XWMView_Close(void) {
    if (IsAudioStreamValid(g_player.stream)) {
        StopAudioStream(g_player.stream);
        UnloadAudioStream(g_player.stream);
    }
    free(g_player.pcm);
    memset(&g_player, 0, sizeof(g_player));
}

bool XWMView_Open(const char* filepath) {
    XWM_Info info;
    int16_t* pcm = XWM_Decode(filepath, &info);
    if (pcm == NULL)
        return false;

    XWMView_Close();
    AudioOutput_Open();
    snprintf(g_player.path, sizeof(g_player.path), "%s", filepath);
    g_player.info = info;
    g_player.pcm = pcm;
    Waveform_Compute(&g_player.waveform, pcm, info.frameCount, info.channels);

    g_player.stream = LoadAudioStream(info.sampleRate, 16, info.channels);
    if (!IsAudioStreamValid(g_player.stream)) {
        Log_Error("[XWMView_Open]: Failed to create the audio stream\n");
        XWMView_Close();
        return false;
    }
    SetAudioStreamCallback(g_player.stream, StreamCallback);
    PlayAudioStream(g_player.stream);

    Log_Info("%s: %u Hz, %u channel(s), %u packets of %u bytes, %.2f s\n", GetFileName(g_player.path), info.sampleRate, info.channels,
        info.packetCount, info.blockAlign, (float)info.frameCount / info.sampleRate);
    g_player.playing = true;
    g_player.open = true;
    return true;
}

bool XWMView_IsOpen(void) {
    return g_player.open;
}

static void TogglePlay(void) {
    if (!g_player.playing && g_player.position >= g_player.info.frameCount)
        g_player.position = 0; // Play again from the start
    g_player.playing = !g_player.playing;
}

static void Seek(int64_t frame) {
    if (frame < 0)
        frame = 0;
    if (frame > g_player.info.frameCount)
        frame = g_player.info.frameCount;
    g_player.position = (uint32_t)frame;
}

// The same controls as the view of sound banks, with those of its lists and samples disabled
void XWMView_Toolbar(void) {
    int64_t second = g_player.info.sampleRate;
    Toolbar_Section(TOOLBAR_PLAYBACK);
    if (Toolbar_Button(g_player.playing ? ICON_PLAYER_PAUSE : ICON_PLAYER_PLAY, NULL, "Play or pause", KEY_SPACE))
        TogglePlay();
    if (Toolbar_Button(ICON_PLAYER_STOP, NULL, "Stop", 0)) {
        g_player.playing = false;
        Seek(0);
    }
    if (Toolbar_Button(ICON_PLAYER_PREVIOUS, NULL, "Go to the start", KEY_HOME))
        Seek(0);
    if (Toolbar_Button(ICON_ARROW_LEFT_FILL, NULL, "Back 1 second", TOOLBAR_REPEAT | KEY_LEFT))
        Seek((int64_t)g_player.position - second);
    if (Toolbar_Button(ICON_ARROW_RIGHT_FILL, NULL, "Forward 1 second", TOOLBAR_REPEAT | KEY_RIGHT))
        Seek((int64_t)g_player.position + second);
    Toolbar_Disable(true);
    Toolbar_Section("Sound");
    Toolbar_Button(ICON_ARROW_UP_FILL, NULL, "Previous sample", 0);
    Toolbar_Button(ICON_ARROW_DOWN_FILL, NULL, "Next sample", 0);
    Toolbar_Section("Sample");
    bool loop = false;
    Toolbar_Toggle(ICON_REPEAT, "Loop", "Play the loop of the sample", 0, &loop);
    int rate = 0;
    Toolbar_Choice("Auto;11025 Hz;22050 Hz;44100 Hz", "Sample rate of the sample", 0, &rate);
    Toolbar_Disable(false);
}

static void UpdateInput(Rectangle waveform) {
    int64_t frame;
    if (Waveform_UpdateSeek(&g_player.waveform, waveform, &frame))
        Seek(frame);
}

void XWMView_Draw(Rectangle area) {
    if (!g_player.open || area.width <= 0.0f || area.height <= 0.0f)
        return;

    // Only the waveform: the time is in the playback bar
    UpdateInput(area);
    Waveform_Draw(&g_player.waveform, area, g_player.position, NULL);
}

static bool Playback(ViewPlayback* playback) {
    if (!g_player.open)
        return false;
    playback->frame = g_player.position;
    playback->duration = g_player.info.frameCount;
    playback->rate = (float)g_player.info.sampleRate;
    playback->playing = g_player.playing;
    playback->seekable = true;
    return true;
}

static void SeekBar(uint32_t frame, bool seeking) {
    if (seeking)
        Seek(frame);
}

void XWMView_Status(ViewStatus* status) {
    const XWM_Info* info = &g_player.info;
    snprintf(status->file, sizeof(status->file), "%s", g_player.path);
    snprintf(status->info, sizeof(status->info), "xWMA, %u Hz, %s, %u bytes/s", info->sampleRate,
        info->channels == 1 ? "mono" : "stereo", info->avgBytesPerSec);
    snprintf(status->hint, sizeof(status->hint), "Click the waveform: seek");
}

static const ViewFormat g_formats[] = {
    { "XWM", ".xwm", "xwm", NULL, XWMView_Open, "Sounds", "xwm" },
};

const View XWMView_View = {
    .name = "XWM",
    .formatCount = 1,
    .formats = g_formats,
    .sound = true,
    .close = XWMView_Close,
    .isOpen = XWMView_IsOpen,
    .draw = XWMView_Draw,
    .playback = Playback,
    .seek = SeekBar,
    .toolbar = XWMView_Toolbar,
    .status = XWMView_Status,
};
