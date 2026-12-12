#include <stddef.h>
#include <stdint.h>
#include <raylib.h>
#include "audio/audioLimiter.h"
#include "audio/audioOutput.h"

// raylib mixes the sounds in the centre at 0.6875 of their level (its pan law), the game at their level
#define OUTPUT_CENTRE_GAIN  (1.0f / 0.6875f)

static AudioLimiter* g_limiter;

// The mix of everything that sounds, in the audio thread
static void Process(void* buffer, unsigned int frames) {
    float* samples = buffer;
    for (uint32_t i = 0; i < frames * 2; i++)
        samples[i] *= OUTPUT_CENTRE_GAIN;
    AudioLimiter_Process(g_limiter, samples, frames);
}

void AudioOutput_Open(void) {
    if (IsAudioDeviceReady())
        return;
    InitAudioDevice();
    if (!IsAudioDeviceReady())
        return;
    // The rate of the device is set in CMakeLists.txt
    g_limiter = AudioLimiter_Create(AUDIO_OUTPUT_RATE);
    if (g_limiter != NULL)
        AttachAudioMixedProcessor(Process);
}

void AudioOutput_Close(void) {
    if (!IsAudioDeviceReady())
        return;
    if (g_limiter != NULL)
        DetachAudioMixedProcessor(Process);
    CloseAudioDevice();
    AudioLimiter_Destroy(g_limiter);
    g_limiter = NULL;
}
