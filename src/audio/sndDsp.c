#include <stdint.h>
#include <string.h>
#include "audio/sndDsp.h"

static uint16_t DSP_Pack(int32_t value) {
    int sign = (value >> 23) & 1;
    uint32_t temp = (uint32_t)(value ^ (value << 1)) & 0xFFFFFF;
    int exponent = 0;
    for (int k = 0; k < 12; k++) {
        if (temp & 0x800000)
            break;
        temp <<= 1;
        exponent++;
    }
    if (exponent < 12)
        value = (value << exponent) & 0x3FFFFF;
    else
        value <<= 11;
    value >>= 11;
    value &= 0x7FF;
    value |= sign << 15;
    value |= exponent << 11;
    return (uint16_t)value;
}

static int32_t DSP_Unpack(uint16_t value) {
    int sign = (value >> 15) & 1;
    int exponent = (value >> 11) & 0xF;
    int32_t result = (value & 0x7FF) << 11;
    if (exponent > 11) {
        exponent = 11;
        result |= sign << 22;
    }
    else
        result |= (sign ^ 1) << 22;
    result |= sign << 23;
    result = (int32_t)((uint32_t)result << 8) >> 8;
    return result >> exponent;
}

static int32_t SignExtend24(int32_t value) {
    return (int32_t)((uint32_t)value << 8) >> 8;
}

static int32_t Clamp24(int64_t value) {
    if (value > 0x7FFFFF) return 0x7FFFFF;
    if (value < -0x800000) return -0x800000;
    return (int32_t)value;
}

// Whether a step uses the accumulator of the previous one
static bool UsesAccumulator(const DSP_Step* step) {
    return step->shifted || step->b == DSP_B_ACCUMULATOR;
}

static DSP_Step DecodeStep(const SND_DSP* program, int index) {
    const uint16_t* ins = program->mpro[index];
    bool odd = (index & 1) != 0; // The memory is accessed on the odd steps only
    bool zero = (ins[2] >> 1) & 0x01;
    DSP_Step step = { 0 };
    step.tempRead = (ins[0] >> 9) & 0x7F;
    step.tempWrite = (ins[0] >> 8) & 0x01;
    step.tempWriteAddress = (ins[0] >> 1) & 0x7F;
    step.xInput = (ins[1] >> 15) & 0x01;
    step.y = (ins[1] >> 13) & 0x03;
    step.input = (ins[1] >> 7) & 0x3F;
    step.inputWrite = (ins[1] >> 6) & 0x01;
    step.inputWriteAddress = (ins[1] >> 1) & 0x1F;
    step.table = (ins[2] >> 15) & 0x01;
    step.memoryWrite = odd && ((ins[2] >> 14) & 0x01);
    step.memoryRead = odd && ((ins[2] >> 13) & 0x01);
    step.output = (ins[2] >> 12) & 0x01;
    step.outputAddress = (ins[2] >> 8) & 0x0F;
    step.addressLoad = (ins[2] >> 7) & 0x01;
    step.fractionLoad = (ins[2] >> 6) & 0x01;
    step.shift = (ins[2] >> 4) & 0x03;
    step.yLoad = (ins[2] >> 3) & 0x01;
    step.negative = (ins[2] >> 2) & 0x01;
    step.b = zero ? DSP_B_ZERO : (ins[2] & 0x01) ? DSP_B_ACCUMULATOR : DSP_B_TEMP;
    step.raw = (ins[3] >> 15) & 0x01;
    step.addressOffset = (ins[3] >> 8) & 0x01;
    step.address = program->madrs[(ins[3] >> 9) & 0x1F] + ((ins[3] >> 7) & 0x01);
    step.coefficient = ((int16_t)program->coef[index]) >> 3;
    step.shifted = step.tempWrite || step.fractionLoad || step.memoryWrite || step.output || (step.addressLoad && step.shift == 3);
    return step;
}

void DSP_Init(DSP* dsp, const SND_DSP* program) {
    // The delay memory starts silent: in its 16-bit floats, the bits of the 0 aren't the value 0
    for (int i = 0; i <= DSP_RAM_MASK; i++)
        dsp->ram[i] = DSP_Pack(0);
    dsp->stepCount = 0;
    for (int step = 0; step < DSP_STEPS; step++) {
        if (program->mpro[step][0] | program->mpro[step][1] | program->mpro[step][2] | program->mpro[step][3])
            dsp->stepCount = step + 1;
    }
    for (int i = 0; i < dsp->stepCount; i++)
        dsp->steps[i] = DecodeStep(program, i);
    for (int i = 0; i < dsp->stepCount; i++) {
        DSP_Step* step = &dsp->steps[i];
        step->accumulate = UsesAccumulator(&dsp->steps[(i + 1) % dsp->stepCount]);
        step->inputs = (step->accumulate && step->xInput) || step->yLoad || (step->addressLoad && step->shift != 3);
    }
}

void DSP_Run(DSP* dsp) {
    memset(dsp->efreg, 0, sizeof(dsp->efreg));
    const DSP_Step* end = dsp->steps + dsp->stepCount;
    uint32_t dec = dsp->dec;
    for (const DSP_Step* step = dsp->steps; step < end; step++) {
        // Input: the memory registers, the mixed voices (20 bits) or the external inputs (silent)
        int32_t inputs = 0;
        if (step->inputs) {
            if (step->inputWrite && step->input == step->inputWriteAddress)
                inputs = dsp->memVal;
            else if (step->input <= 0x1F)
                inputs = (int32_t)((uint32_t)dsp->mems[step->input] << 8) >> 8;
            else if (step->input <= 0x2F)
                inputs = (int32_t)((uint32_t)dsp->mixs[step->input - 0x20] << 12) >> 8;
        }
        if (step->inputWrite)
            dsp->mems[step->inputWriteAddress] = dsp->memVal;

        int32_t shifted = 0;
        if (step->shifted) {
            if (step->shift == 0)
                shifted = Clamp24(dsp->acc);
            else if (step->shift == 1)
                shifted = Clamp24((int64_t)dsp->acc * 2);
            else if (step->shift == 2)
                shifted = (int32_t)((uint32_t)dsp->acc << 9) >> 8;
            else
                shifted = (int32_t)((uint32_t)dsp->acc << 8) >> 8;
        }

        if (step->accumulate) {
            int32_t temp = dsp->temp[(step->tempRead + dec) & 0x7F]; // Always 24 bits with sign
            int32_t b = step->b == DSP_B_ZERO ? 0 : step->b == DSP_B_ACCUMULATOR ? dsp->acc : temp;
            if (step->negative)
                b = -b;
            int32_t y;
            if (step->y == 0)
                y = dsp->frcReg;
            else if (step->y == 1)
                y = step->coefficient;
            else if (step->y == 2)
                y = (dsp->yReg >> 11) & 0x1FFF;
            else
                y = (dsp->yReg >> 4) & 0x0FFF;
            y = (int32_t)((uint32_t)y << 19) >> 19; // 13 bits
            dsp->acc = (int32_t)(((int64_t)(step->xInput ? inputs : temp) * y) >> 12) + b;
        }
        if (step->yLoad)
            dsp->yReg = inputs;

        if (step->tempWrite)
            dsp->temp[(step->tempWriteAddress + dec) & 0x7F] = shifted;
        if (step->fractionLoad)
            dsp->frcReg = step->shift == 3 ? shifted & 0x0FFF : (shifted >> 11) & 0x1FFF;

        if (step->memoryRead || step->memoryWrite) {
            uint32_t address = step->address;
            if (!step->table)
                address += dec;
            if (step->addressOffset)
                address += dsp->adrsReg & 0x0FFF;
            address &= DSP_RAM_MASK;
            if (step->memoryRead)
                dsp->memVal = step->raw ? dsp->ram[address] << 8 : DSP_Unpack(dsp->ram[address]);
            if (step->memoryWrite)
                dsp->ram[address] = step->raw ? (uint16_t)(shifted >> 8) : DSP_Pack(shifted);
        }

        if (step->addressLoad)
            dsp->adrsReg = step->shift == 3 ? (shifted >> 12) & 0x0FFF : inputs >> 16;
        if (step->output)
            dsp->efreg[step->outputAddress] += shifted >> 8;
    }
    dsp->dec--;
    memset(dsp->mixs, 0, sizeof(dsp->mixs));
}
