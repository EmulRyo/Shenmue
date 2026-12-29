// The tail lamp of a motorbike (the component LAMP of 1ST_READ.BIN, 0x0C0F54E8), that the program of the map switches on and
// off (TailLamp, 0x16A): the glow that the game leaves on the screen every frame, and its red light
#include "cutscene/cutscenePlayer.h"

#define LAMP_OPACITY    0.5f    // Of a new copy: 0.25 + brightness / 512, with the brightness that it always has, 0x80
#define LAMP_FADE       0.0375f // Taken away every frame
#define LAMP_RANGE      1.4f    // Of the light, whose first quarter is fully lit

static bool IsOn(const CutscenePlayer* player, uint32_t character, uint32_t frame) {
    return SCNCutscene_LampAt(&player->program, player->sequence.characters[character].idValue, SCNCutscene_ProgramFrame(frame));
}

// Where the character is at another time, without simulating the hair and the clothes there
static Matrix PlaceAt(CutscenePlayer* player, uint32_t character, float time) {
    float now = player->time;
    bool busy = player->clothBusy;
    player->time = time;
    player->clothBusy = true;
    Matrix place = CutscenePose_CharacterTransform(player, character);
    player->clothBusy = busy;
    player->time = now;
    return place;
}

uint32_t CutsceneLamp_Copies(CutscenePlayer* player, uint32_t character, CutscenePlayer_LampCopy copies[CUTSCENEPLAYER_LAMP_COPIES]) {
    uint32_t count = 0, frame = CutscenePlayer_Frame(player);
    if (player->characterModels[character].lamp < 0)
        return 0;
    for (uint32_t k = 0; k < CUTSCENEPLAYER_LAMP_COPIES && k <= frame; k++) {
        if (!IsOn(player, character, frame - k))
            continue;
        CutscenePlayer_LampCopy* copy = &copies[count++];
        copy->time = fmaxf(player->time - (float)k / AUTH_FRAME_RATE, 0.0f);
        copy->place = PlaceAt(player, character, copy->time);
        copy->opacity = LAMP_OPACITY - LAMP_FADE * (float)k;
    }
    return count;
}

bool CutsceneLamp_Light(CutscenePlayer* player, uint32_t character, MT5Render_Light* light) {
    const CutscenePlayer_CharacterModel* characterModel = &player->characterModels[character];
    if (characterModel->lamp < 0 || !characterModel->lampLight || !IsOn(player, character, CutscenePlayer_Frame(player)))
        return false;
    // Behind the motorbike, which faces -Z
    Vector3 place = Vector3Transform((Vector3) { 0.0f, 0.5f, 1.2f }, CutscenePose_CharacterTransform(player, character));
    *light = (MT5Render_Light) { .position = { place.x, place.y, place.z }, .color = { 1.0f, 0.0f, 0.0f }, .intensity = 1.0f,
        .fullRange = LAMP_RANGE * 0.25f, .range = LAMP_RANGE };
    return true;
}
