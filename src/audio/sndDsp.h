#ifndef __SNDDSP_H__
#define __SNDDSP_H__

#include <stdbool.h>
#include <stdint.h>
#include "formats/sound/snd.h"

// DSP: the effect processor of the AICA, running the program of the bank once per output sample

#define DSP_RAM_MASK        0xFFFF
#define DSP_STEPS           128

// What a step adds to its product
typedef enum {
    DSP_B_ZERO,
    DSP_B_TEMP,
    DSP_B_ACCUMULATOR
} DSP_B;

// An instruction of the program, decoded once, as it runs at each output sample
typedef struct {
    uint8_t     tempRead, tempWriteAddress;
    bool        tempWrite;
    uint8_t     input, inputWriteAddress;   // IRA and IWA
    bool        inputWrite;
    bool        xInput;             // The product is of the input, else of the temporary register
    uint8_t     y;                  // YSEL: the fraction register, the coefficient or the high or low bits of Y
    uint8_t     b;                  // DSP_B
    bool        negative;
    uint8_t     shift;
    bool        yLoad, fractionLoad, addressLoad;
    bool        memoryRead, memoryWrite;
    bool        raw;                // The memory has 16 bits without exponent
    bool        table;              // The address doesn't move with the samples
    bool        addressOffset;      // Plus the address register
    bool        output;
    uint8_t     outputAddress;
    int32_t     coefficient;
    uint32_t    address;
    // What has to be computed, because something uses it
    bool        inputs, shifted, accumulate;
} DSP_Step;

typedef struct {
    int32_t     temp[128];
    int32_t     mems[32];
    int32_t     mixs[16];
    int32_t     efreg[16];
    int32_t     acc;
    int32_t     frcReg;
    int32_t     yReg;
    int32_t     adrsReg;
    int32_t     memVal;
    uint32_t    dec;
    int         stepCount;
    DSP_Step    steps[DSP_STEPS];
    uint16_t    ram[DSP_RAM_MASK + 1];
} DSP;

// Decodes the program, which ends after its last step that isn't 0
void DSP_Init(DSP* dsp, const SND_DSP* program);
// Runs the program for one sample: reads the voices mixed in mixs, writes the effect outputs in efreg and clears mixs
void DSP_Run(DSP* dsp);

#endif
