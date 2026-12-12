#ifndef __AUDIOOUTPUT_H__
#define __AUDIOOUTPUT_H__

// Opens the audio device if it isn't open. Everything played goes through the limiter of the game (audioLimiter.h)
void AudioOutput_Open(void);
void AudioOutput_Close(void);

#endif
