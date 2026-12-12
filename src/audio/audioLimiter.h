#ifndef __AUDIOLIMITER_H__
#define __AUDIOLIMITER_H__

#include <stdint.h>

// Mastering limiter of the PC version of the game (FXMasteringLimiter of XAPOFX 1.5 with its default parameters), the
// last effect of everything it plays. Besides keeping the peaks under the full scale, it raises the quiet passages: the
// gain of each block comes from how loud it is heard, up to 20 (26 dB), so the music, recorded at about -40 dB, is
// heard at the level of the voices. It delays the sound by two blocks (21 ms at 48000 Hz)

typedef struct AudioLimiter AudioLimiter;

AudioLimiter*   AudioLimiter_Create(uint32_t rate);
void            AudioLimiter_Destroy(AudioLimiter* limiter);
// Replaces frames of interleaved stereo samples, 1.0 at full scale, by those of the output
void            AudioLimiter_Process(AudioLimiter* limiter, float* samples, uint32_t frames);

#endif
