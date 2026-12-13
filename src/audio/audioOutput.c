#include <stddef.h>
#include <stdint.h>
#include <raylib.h>
#include "audio/audioLimiter.h"
#include "audio/audioOutput.h"

// raylib mixes the sounds in the centre at 0.6875 of their level (its pan law), the game at their level
#define OUTPUT_CENTRE_GAIN  (1.0f / 0.6875f)

static AudioLimiter* g_limiter;
static volatile float g_volume = 1.0f;
static float g_level = 1.0f;    // The volume at the end of the last buffer, only of the audio thread

// The mix of everything that sounds, in the audio thread
static void Process(void* buffer, unsigned int frames) {
    float* samples = buffer;
    if (g_limiter != NULL) {
        for (uint32_t i = 0; i < frames * 2; i++)
            samples[i] *= OUTPUT_CENTRE_GAIN;
        AudioLimiter_Process(g_limiter, samples, frames);
    }
    // The volume changes along the buffer, so it doesn't click
    float start = g_level, change = g_volume - start;
    for (uint32_t i = 0; i < frames; i++) {
        float level = start + change * (i + 1) / frames;
        samples[i * 2] *= level;
        samples[i * 2 + 1] *= level;
    }
    g_level = start + change;
}

void AudioOutput_Open(void) {
    if (IsAudioDeviceReady())
        return;
    InitAudioDevice();
    if (!IsAudioDeviceReady())
        return;
    // The rate of the device is set in CMakeLists.txt
    g_limiter = AudioLimiter_Create(AUDIO_OUTPUT_RATE);
    g_level = g_volume;
    AttachAudioMixedProcessor(Process);
}

void AudioOutput_Close(void) {
    if (!IsAudioDeviceReady())
        return;
    DetachAudioMixedProcessor(Process);
    CloseAudioDevice();
    if (g_limiter != NULL)
        AudioLimiter_Destroy(g_limiter);
    g_limiter = NULL;
}

void AudioOutput_SetVolume(float volume) {
    g_volume = volume;
}
