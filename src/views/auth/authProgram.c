// What the program of the map does while a cutscene plays: its run, its items in the tree and their properties
#include <stddef.h>
#include "core/log.h"
#include "cutscene/cutsceneMusic.h"
#include "views/auth/authViewInternal.h"
#include "views/mapinfo/mapinfoView.h"

static const char* g_programFields[] = { "rotation", "position", "scale" };

// How the records of all the kinds of calls start
typedef struct {
    uint32_t    frame;
    uint32_t    address;
} Call;

// A kind of item of the program: where its calls are in SCNCutscene, and what is shown of them
typedef struct {
    size_t      count;          // Offsets of the number of calls and of their records
    size_t      calls;
    size_t      size;           // Of a record
    // Whether a call goes on with the item whose last call is last, at most a frame after it. NULL: each call is an item
    bool        (*continues)(const void* last, const void* call);
    // The text of the item in the tree, after its frames
    void        (*text)(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size);
    // The rows of its properties, between the number of calls and the address
    void        (*properties)(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last);
} KindInfo;

// ---------------------------------------------------------------------------------------------------------------------
// Rows and texts shared by the kinds

// The name of a function of the game and its ID
static void FunctionRow(Properties* properties, int id) {
    const char* name = GameDB_GameFunctionName(id);
    Properties_Text(properties, "Function", name != NULL ? TextFormat("%s (0x%03X)", name, id) : TextFormat("0x%03X", id));
}

static void CharacterRow(Properties* properties, const char* name, uint32_t character) {
    Properties_Text(properties, name, GameDB_CharacterDisplay(IDText(character)));
}

// The model of a character placed by the program. Returns the CHRT script that has it, NULL if the cutscene declares it
static const char* ModelRow(Properties* properties, uint32_t character) {
    const char* model = "declared by the cutscene";
    const char* source = NULL;
    for (uint32_t i = 0; i < g_auth.player.placedCount; i++) {
        const CutscenePlayer_Placed* placed = &g_auth.player.placed[i];
        if (placed->idValue == character) {
            model = placed->model >= 0 ? GetFileName(g_auth.player.models[placed->model].path) : "not found";
            source = placed->source;
        }
    }
    Properties_Text(properties, "Model", model);
    return source;
}

static float FloatOfBits(uint32_t bits) {
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

// Three values of a call: angles in degrees or the bits of floats, unknown for those without their bit in known
static const char* VectorText(const uint32_t bits[3], bool angles, uint32_t known, const char* unknown) {
    char values[3][24];
    for (int v = 0; v < 3; v++) {
        if (!(known & (1u << v)))
            snprintf(values[v], sizeof(values[v]), "%s", unknown);
        else if (angles)
            snprintf(values[v], sizeof(values[v]), "%.1f", (int32_t)bits[v] * 360.0f / 65536.0f);
        else
            snprintf(values[v], sizeof(values[v]), "%g", FloatOfBits(bits[v]));
    }
    return TextFormat("%s, %s, %s", values[0], values[1], values[2]);
}

// ---------------------------------------------------------------------------------------------------------------------
// The nodes moved

static bool NodeContinues(const void* lastCall, const void* call) {
    const SCNCutscene_Node* last = lastCall, * node = call;
    return last->character == node->character && last->node == node->node && last->field == node->field && last->add == node->add;
}

static void NodeText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    const SCNCutscene_Node* node = first;
    snprintf(text, size, "Node %s %u %s%s", IDText(node->character), node->node, node->add ? "+" : "", g_programFields[node->field]);
}

static const char* NodeValues(const SCNCutscene_Node* node) {
    return VectorText(node->values, node->field == SCNCUTSCENE_ROTATION, node->known, "?");
}

static void NodeProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* firstCall, const void* last) {
    const SCNCutscene_Node* first = firstCall;
    FunctionRow(properties, SCNGAME_NODE);
    CharacterRow(properties, "Character", first->character);
    Properties_Int(properties, "Node", first->node);
    Properties_Text(properties, "Value", TextFormat("%s, %s", g_programFields[first->field], first->add ? "added" : "set"));
    Properties_Text(properties, "First", NodeValues(first));
    if (item->count > 1)
        Properties_Text(properties, "Last", NodeValues(last));
}

// ---------------------------------------------------------------------------------------------------------------------
// The characters placed, shown and attached

static bool PlaceContinues(const void* lastCall, const void* call) {
    const SCNCutscene_Place* last = lastCall, * place = call;
    return last->character == place->character && last->angle == place->angle && last->flags == place->flags;
}

static void PlaceText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    const SCNCutscene_Place* place = first;
    snprintf(text, size, "Place %s %s%s", IDText(place->character), (place->flags & SCNCUTSCENE_PLACE_ADD) ? "+" : "",
        place->angle ? "angle" : "position");
}

// "-" for the values not set
static const char* PlaceValues(const SCNCutscene_Place* place) {
    return VectorText(place->values, place->angle, place->known, "-");
}

static void PlaceProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* firstCall, const void* last) {
    const SCNCutscene_Place* first = firstCall;
    FunctionRow(properties, first->angle ? SCNGAME_SET_ANGLE : SCNGAME_SET_POSITION);
    CharacterRow(properties, "Character", first->character);
    Properties_Text(properties, "Value", TextFormat("%s, %s", first->angle ? "angles" : "position",
        (first->flags & SCNCUTSCENE_PLACE_ADD) ? "added" : "set"));
    Properties_Hex(properties, "Flags", first->flags);
    Properties_Text(properties, "First", PlaceValues(first));
    if (item->count > 1)
        Properties_Text(properties, "Last", PlaceValues(last));
    ModelRow(properties, first->character);
}

static void DisplayText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    const SCNCutscene_Display* display = first;
    snprintf(text, size, "%s %s", display->active ? (display->on ? "Wake" : "Sleep") : (display->on ? "Show" : "Hide"),
        IDText(display->character));
}

static void DisplayProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_Display* display = first;
    FunctionRow(properties, display->active ? SCNGAME_ACTIVE : SCNGAME_CHARACTER_DISPLAY);
    CharacterRow(properties, "Character", display->character);
    Properties_Text(properties, "Value", display->active ? (display->on ? "woken" : "put to sleep") :
        (display->on ? "shown" : "hidden"));
}

static void AttachText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    const SCNCutscene_Attach* attach = first;
    if (attach->parent != 0)
        snprintf(text, size, "Attach %s to %s %u", IDText(attach->character), IDText(attach->parent), attach->node);
    else
        snprintf(text, size, "Detach %s", IDText(attach->character));
}

static void AttachProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_Attach* attach = first;
    FunctionRow(properties, attach->parent != 0 ? SCNGAME_ATTACH : SCNGAME_DETACH);
    CharacterRow(properties, "Character", attach->character);
    if (attach->parent != 0) {
        CharacterRow(properties, "To", attach->parent);
        Properties_Int(properties, "Bone", attach->node);
        Properties_Text(properties, "Position", VectorText(attach->position, false, attach->known, "?"));
        Properties_Text(properties, "Angles", VectorText((const uint32_t*)attach->angles, true, attach->known >> 3, "?"));
    }
    const char* source = ModelRow(properties, attach->character);
    if (source != NULL)
        Properties_Text(properties, "Script", source);
}

static void PhoneText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    const SCNCutscene_Phone* phone = first;
    if (phone->operation == SCNCUTSCENE_PHONE_TAKE)
        snprintf(text, size, "Phone %s to %s", IDText(phone->phone), IDText(phone->holder));
    else
        snprintf(text, size, "Phone %s %s", IDText(phone->phone), phone->operation == SCNCUTSCENE_PHONE_HANG ? "hung up" :
            phone->operation == SCNCUTSCENE_PHONE_POSITION ? "position" : "angles");
}

static void PhoneProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_Phone* phone = first;
    FunctionRow(properties, SCNGAME_PHONE);
    CharacterRow(properties, "Telephone", phone->phone);
    if (phone->operation == SCNCUTSCENE_PHONE_TAKE) {
        CharacterRow(properties, "Character", phone->holder);
        Properties_Text(properties, "Hand", phone->side == SCNCUTSCENE_PHONE_LEFT ? "left" : "right");
    } else if (phone->operation == SCNCUTSCENE_PHONE_POSITION) {
        Properties_Text(properties, "Position", VectorText(phone->values, false, phone->known, "?"));
    } else if (phone->operation == SCNCUTSCENE_PHONE_ANGLES) {
        Properties_Text(properties, "Angles", VectorText(phone->values, true, phone->known, "?"));
    }
}

static void ScaleText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    snprintf(text, size, "Scale %s", IDText(((const SCNCutscene_Scale*)first)->character));
}

static void ScaleProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_Scale* scale = first;
    FunctionRow(properties, SCNGAME_CHARACTER_SCALE);
    CharacterRow(properties, "Character", scale->character);
    Properties_Text(properties, "Scale", TextFormat("%g, %g, %g", scale->scale[0], scale->scale[1], scale->scale[2]));
}

// ---------------------------------------------------------------------------------------------------------------------
// The hair and the clothes

static void ClothText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    snprintf(text, size, "Cloth of %s", IDText(((const SCNCutscene_ClothType*)first)->character));
}

static void ClothProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_ClothType* cloth = first;
    FunctionRow(properties, SCNGAME_CLOTH_TYPE);
    CharacterRow(properties, "Character", cloth->character);
    Properties_Int(properties, "Type", cloth->type);
}

static void ClothFlagsText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    snprintf(text, size, "Cloth of %s", IDText(((const SCNCutscene_ClothFlags*)first)->character));
}

static void ClothFlagsProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_ClothFlags* cloth = first;
    FunctionRow(properties, SCNGAME_CLOTH_FLAGS);
    CharacterRow(properties, "Character", cloth->character);
    Properties_Text(properties, "Flag", cloth->bits == SCNCUTSCENE_CLOTH_REST ? "At rest" :
        cloth->bits == SCNCUTSCENE_CLOTH_STILL ? "Still" : cloth->bits == SCNCUTSCENE_CLOTH_NO_GROUND ? "Through the ground" :
        TextFormat("0x%02X", cloth->bits));
    Properties_Text(properties, "Value", cloth->on ? "On" : "Off");
}

// Those that the program repeats every frame are one item, but not two in the same frame
static bool ClothResetContinues(const void* lastCall, const void* call) {
    const SCNCutscene_ClothReset* last = lastCall, * reset = call;
    return last->character == reset->character && last->frame + 1 == reset->frame;
}

static void ClothResetText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    snprintf(text, size, "Reset cloth of %s", IDText(((const SCNCutscene_ClothReset*)first)->character));
}

static void ClothResetProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    FunctionRow(properties, SCNGAME_CLOTH_RESET);
    CharacterRow(properties, "Character", ((const SCNCutscene_ClothReset*)first)->character);
}

// ---------------------------------------------------------------------------------------------------------------------
// The sound

// The operation of a command of a slot (bits 8 to 15 of a sound command 0xA0)
static uint32_t SlotOperation(const SCNCutscene_Sound* sound) {
    return (sound->command >> 8) & 0xFF;
}

static bool IsSlotCommand(const SCNCutscene_Sound* sound) {
    return (sound->command & 0xFF) == SCNCUTSCENE_SOUND_SLOT && (sound->known & 3) == 3;
}

// The intensity of a continuous sound
static bool IsShotCommand(const SCNCutscene_Sound* sound) {
    return (sound->command & 0xFF) == SCNCUTSCENE_SOUND_SHOT && (sound->known & 3) == 3;
}

// The music and the bank of its sequence, the volume or the fade of a slot, the intensity of a shot, or the command
static void SoundText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    const SCNCutscene_Sound* sound = first;
    if ((sound->command & 0xFF) == SCNCUTSCENE_SOUND_MUSIC) {
        const char* bank = CutsceneMusic_BankOf(item->first);
        snprintf(text, size, "Music 0x%X%s%s", sound->command, bank != NULL ? " " : "", bank != NULL ? bank : "");
    }
    else if (IsSlotCommand(sound) && SlotOperation(sound) == SCNCUTSCENE_SLOT_VOLUME)
        snprintf(text, size, "Volume %u: %u", sound->slot, sound->value & 0x7F);
    else if (IsSlotCommand(sound) && SlotOperation(sound) == SCNCUTSCENE_SLOT_FADE)
        snprintf(text, size, "Fade out %u: %u frames", sound->slot, sound->value);
    else if (IsShotCommand(sound)) {
        const char* bank = CutsceneMusic_BankOf(item->first);
        snprintf(text, size, "Shot %u intensity: %u%s%s", sound->slot, sound->value, bank != NULL ? " " : "", bank != NULL ? bank : "");
    }
    else if (IsSlotCommand(sound))
        snprintf(text, size, "Slot %u 0x%X: %u", sound->slot, sound->command, sound->value);
    else
        snprintf(text, size, "Sound 0x%08X", sound->command);
}

static void SoundProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_Sound* sound = first;
    FunctionRow(properties, sound->ambient ? SCNGAME_AMBIENT_CONTROL : SCNGAME_SOUND);
    Properties_Hex(properties, "Command", sound->command);
    if (IsSlotCommand(sound)) {
        uint32_t operation = SlotOperation(sound);
        Properties_Text(properties, "Operation", operation == SCNCUTSCENE_SLOT_VOLUME ? "volume of the slot" :
            operation == SCNCUTSCENE_SLOT_FADE ? "fade out of the slot" : TextFormat("0x%02X, unknown", operation));
        Properties_Int(properties, "Slot", (int)sound->slot);
        Properties_Text(properties, "Value", operation == SCNCUTSCENE_SLOT_FADE ? TextFormat("%u frames", sound->value) :
            TextFormat("%u", sound->value));
        return;
    }
    if (IsShotCommand(sound)) {
        const char* shotBank = CutsceneMusic_BankOf(item->first);
        Properties_Text(properties, "Operation", "intensity of a shot");
        Properties_Int(properties, "Channel", (int)sound->slot);
        Properties_Int(properties, "Intensity", (int)sound->value);
        Properties_Text(properties, "Bank", shotBank != NULL ? shotBank : "not found");
        return;
    }
    bool music = (sound->command & 0xFF) == SCNCUTSCENE_SOUND_MUSIC;
    Properties_Text(properties, "Sequence", TextFormat("%s, group 0x%04X, sequence %u", music ? "music" : "effect",
        sound->command & 0xFFFF, sound->command >> 16));
    const char* bank = CutsceneMusic_BankOf(item->first);
    if (music)
        Properties_Text(properties, "Bank", bank != NULL ? bank : "not found");
    else
        Properties_Text(properties, "Audio", CutsceneSounds_HasProgramSound(item->first) ? "found" : "not found");
}

static void BankText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    const SCNCutscene_Bank* bank = first;
    if (bank->slot == SCNCUTSCENE_STREAM_SLOT)
        snprintf(text, size, "Music stream %s", bank->name);
    else
        snprintf(text, size, "Bank %u %s", bank->slot, bank->name);
}

static void BankProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_Bank* bank = first;
    FunctionRow(properties, (int)bank->function);
    if (bank->slot == SCNCUTSCENE_STREAM_SLOT) {
        Properties_Text(properties, "Clip", bank->name);
        Properties_Text(properties, "Audio", CutsceneMusic_HasStream(item->first) ? "found" : "not found");
    }
    else {
        Properties_Int(properties, "Slot", (int)bank->slot);
        Properties_Text(properties, "Bank", bank->name);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The opacity of the characters and of the MAP models

static bool FadeContinues(const void* lastCall, const void* call) {
    const SCNCutscene_Fade* last = lastCall, * fade = call;
    return fade->kind != SCNCUTSCENE_SHOW_MAP_MODEL && last->kind == fade->kind && last->target == fade->target;
}

// The opacity of the first call and of the last one
static void FadeText(const AUTHView_ProgramItem* item, const void* firstCall, const void* lastCall, char* text, size_t size) {
    const SCNCutscene_Fade* first = firstCall, * last = lastCall;
    const char* target = first->kind == SCNCUTSCENE_FADE_CHARACTER ? IDText(first->target) : TextFormat("map model %u", first->target);
    if (first->kind == SCNCUTSCENE_SHOW_MAP_MODEL)
        snprintf(text, size, "%s %s", first->value != 0.0f ? "Show" : "Hide", target);
    else if (item->count > 1)
        snprintf(text, size, "Opacity %s %.2g-%.2g", target, first->value, last->value);
    else
        snprintf(text, size, "Opacity %s %.2g", target, first->value);
}

static void FadeProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* firstCall, const void* lastCall) {
    const SCNCutscene_Fade* first = firstCall, * last = lastCall;
    if (first->kind == SCNCUTSCENE_SHOW_MAP_MODEL) {
        FunctionRow(properties, SCNGAME_MAP_DISPLAY);
        Properties_Int(properties, "Slot", (int)first->target);
        Properties_Text(properties, "Value", first->value != 0.0f ? "shown" : "hidden");
        return;
    }
    if (first->kind == SCNCUTSCENE_FADE_CHARACTER) {
        FunctionRow(properties, SCNGAME_CHARACTER_OPACITY);
        CharacterRow(properties, "Character", first->target);
    }
    else {
        FunctionRow(properties, SCNGAME_MAP_OPACITY);
        Properties_Int(properties, "Slot", (int)first->target);
    }
    Properties_Text(properties, "First", TextFormat("%g", first->value));
    if (item->count > 1)
        Properties_Text(properties, "Last", TextFormat("%g", last->value));
}

// ---------------------------------------------------------------------------------------------------------------------
// The lights

static bool LightContinues(const void* lastCall, const void* call) {
    const SCNCutscene_Light* last = lastCall, * light = call;
    return light->function != SCNGAME_LIGHT_GROUP && light->function != SCNGAME_LIGHTS_RESET &&
        light->function != SCNGAME_BAKE_LIGHTS && light->function != SCNGAME_LIGHT_ENABLE && light->function != SCNGAME_OWN_LIGHT && light->function != SCNGAME_OWN_LIGHT_MODE &&
        last->function == light->function && last->light == light->light &&
        last->operation == light->operation;
}

// The values of a call, into text
static void LightValues(const SCNCutscene_Light* light, char* text, size_t size) {
    int length = 0;
    for (int v = 0; v < SCNCutscene_LightValues(light) && length < (int)size; v++) {
        length += (light->known & (1 << v)) ? snprintf(text + length, size - length, "%s%.2f", v > 0 ? ", " : "", light->values[v]) :
            snprintf(text + length, size - length, "%s?", v > 0 ? ", " : "");
    }
}

static void LightText(const AUTHView_ProgramItem* item, const void* firstCall, const void* lastCall, char* text, size_t size) {
    const SCNCutscene_Light* first = firstCall, * last = lastCall;
    if (first->function == SCNGAME_LIGHT_GROUP) {
        snprintf(text, size, "Light group %u", first->light);
        return;
    }
    if (first->function == SCNGAME_LIGHTS_RESET) {
        snprintf(text, size, first->light == SCNMAP_LIGHTS_SUN ? "Light of the sun" : "Lights off");
        return;
    }
    if (first->function == SCNGAME_BAKE_LIGHTS) {
        char slot[32] = "the map";
        if (first->light != UINT32_MAX)
            snprintf(slot, sizeof(slot), "the MAP slot %u", first->light);
        snprintf(text, size, first->operation == 1 ? "Lamps baked in %s" : "Lamps not baked in %s", slot);
        return;
    }
    if (first->function == SCNGAME_LIGHT_ENABLE || first->function == SCNGAME_LIGHT_RESET) {
        snprintf(text, size, "Light %u %s", first->light, first->function == SCNGAME_LIGHT_RESET ? "reset" : first->operation != 0 ?
            "on" : "off");
        return;
    }
    if (first->function == SCNGAME_LIGHT_SETUP) {
        snprintf(text, size, "Light %u of type %u", first->light, first->operation);
        return;
    }
    if (first->function == SCNGAME_CHARACTER_LIGHTS) {
        snprintf(text, size, "Lights of the characters %s", first->operation != 0 ? "on" : "off");
        return;
    }
    if (first->function == SCNGAME_OWN_LIGHT) {
        snprintf(text, size, "Light of %s %s", IDText(first->light), first->operation == 1 ? "on" : "off");
        return;
    }
    if (first->function == SCNGAME_OWN_LIGHT_MODE) {
        snprintf(text, size, "Light of %s mode %u", first->light != 0 ? IDText(first->light) : "the characters", first->operation);
        return;
    }
    char what[48], values[2][48];
    if (first->function == SCNGAME_AMBIENT)
        snprintf(what, sizeof(what), "Ambient color");
    else if (first->function == SCNGAME_CHARACTER_LIGHT_COLOR)
        snprintf(what, sizeof(what), "Light of the characters");
    else if (first->function == SCNGAME_OWN_LIGHT_COLOR)
        snprintf(what, sizeof(what), "Light of %s", IDText(first->light));
    else if (first->function != SCNGAME_LIGHT)
        snprintf(what, sizeof(what), first->function == SCNGAME_DIRECTIONAL_LIGHT ? "Directional light %u" :
            first->function == SCNGAME_POINT_LIGHT ? "Point light %u" : "Spot light %u", first->light);
    else {
        static const char* names[] = { "type", NULL, "color", NULL, "intensity", "range", "full range", "position", "direction" };
        if (first->operation < sizeof(names) / sizeof(names[0]) && names[first->operation] != NULL)
            snprintf(what, sizeof(what), "Light %u %s", first->light, names[first->operation]);
        else
            snprintf(what, sizeof(what), "Light %u operation %u", first->light, first->operation);
    }
    LightValues(first, values[0], sizeof(values[0]));
    LightValues(last, values[1], sizeof(values[1]));
    if (item->count > 1)
        snprintf(text, size, "%s %s to %s", what, values[0], values[1]);
    else
        snprintf(text, size, "%s %s", what, values[0]);
}

static void LightProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* firstCall, const void* last) {
    const SCNCutscene_Light* first = firstCall;
    FunctionRow(properties, (int)first->function);
    if (first->function == SCNGAME_LIGHT_GROUP) {
        Properties_Int(properties, "Group", (int)first->light);
        return;
    }
    if (first->function == SCNGAME_LIGHTS_RESET) {
        Properties_Int(properties, "Mode", (int)first->light);
        return;
    }
    if (first->function == SCNGAME_BAKE_LIGHTS) {
        Properties_Int(properties, "Slot", (int)first->light);
        Properties_Int(properties, "Baked", (int)first->operation);
        return;
    }
    if (first->function == SCNGAME_LIGHT_ENABLE || first->function == SCNGAME_LIGHT_RESET || first->function == SCNGAME_LIGHT_SETUP) {
        Properties_Int(properties, "Light", (int)first->light);
        if (first->function != SCNGAME_LIGHT_RESET)
            Properties_Int(properties, first->function == SCNGAME_LIGHT_ENABLE ? "On" : "Type", (int)first->operation);
        return;
    }
    if (first->function == SCNGAME_DIRECTIONAL_LIGHT || first->function == SCNGAME_POINT_LIGHT || first->function == SCNGAME_SPOT_LIGHT)
        Properties_Int(properties, "Light", (int)first->light);
    bool own = first->function == SCNGAME_OWN_LIGHT || first->function == SCNGAME_OWN_LIGHT_MODE;
    if (own || first->function == SCNGAME_CHARACTER_LIGHTS) {
        if (first->light != 0)
            CharacterRow(properties, "Character", first->light);
        Properties_Int(properties, first->function == SCNGAME_OWN_LIGHT_MODE ? "Mode" : "On", (int)first->operation);
        return;
    }
    if (first->function == SCNGAME_OWN_LIGHT_COLOR)
        CharacterRow(properties, "Character", first->light);
    if (first->function == SCNGAME_LIGHT) {
        Properties_Int(properties, "Light", (int)first->light);
        Properties_Int(properties, "Operation", (int)first->operation);
    }
    char values[48];
    LightValues(first, values, sizeof(values));
    Properties_Text(properties, "First", values);
    if (item->count > 1) {
        LightValues(last, values, sizeof(values));
        Properties_Text(properties, "Last", values);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The camera and the screen

static bool ImageNumberContinues(const void* lastCall, const void* call) {
    const SCNCutscene_ImageNumber* last = lastCall, * number = call;
    return last->character == number->character && number->frame <= last->frame + 1;
}

static void ImageNumberText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    snprintf(text, size, "Images of %s", IDText(((const SCNCutscene_ImageNumber*)first)->character));
}

static void ImageNumberProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_ImageNumber* number = first;
    FunctionRow(properties, SCNGAME_IMAGE_NUMBER);
    CharacterRow(properties, "Object", number->character);
    Properties_Int(properties, "Image now", (int)SCNCutscene_ImageNumberAt(&g_auth.player.program, number->character,
        CutscenePlayer_ProgramFrame(&g_auth.player)));
}

static void ZoomText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    snprintf(text, size, ((const SCNCutscene_Zoom*)first)->on ? "Dolly zoom" : "End dolly zoom");
}

static void ZoomProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_Zoom* zoom = first;
    FunctionRow(properties, SCNGAME_CAMERA_ZOOM);
    if (!zoom->on)
        return;
    Properties_Text(properties, "Duration", TextFormat("%u frames", zoom->frames));
    Properties_Text(properties, "Last field of view", TextFormat("%g\u00B0", 2.0f * atanf(zoom->tangent) * RAD2DEG));
}

static void ShakeText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    snprintf(text, size, "Shake camera");
}

static void ShakeProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_Shake* shake = first;
    FunctionRow(properties, SCNGAME_SHAKE);
    Properties_Text(properties, "Move", TextFormat("%g, %g", shake->x, shake->y));
    Properties_Text(properties, "Damping", TextFormat("%g", shake->damping));
}

// The text without its Japanese characters, which are only its line breaks
static const char* PlainText(const SCNCutscene_Text* text) {
    static char plain[SCNCUTSCENE_TEXT_SIZE];
    uint32_t length = 0;
    for (const uint8_t* c = (const uint8_t*)text->text; *c != 0; c++) {
        if (*c < 0x80)
            plain[length++] = (char)*c;
        else if (c[1] != 0) {
            plain[length++] = ' ';
            c++;
        }
    }
    plain[length] = '\0';
    return plain;
}

static void TextText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    const SCNCutscene_Text* call = first;
    snprintf(text, size, call->shown ? "Text \"%s\"" : "Hide text", PlainText(call));
}

static void TextProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_Text* text = first;
    FunctionRow(properties, text->shown ? SCNGAME_TEXT : SCNGAME_TEXT_HIDE);
    if (!text->shown)
        return;
    Properties_Text(properties, "Text", PlainText(text));
    Properties_Text(properties, "Border", text->blue ? "blue" : "brown");
}

static void BorderText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    snprintf(text, size, ((const SCNCutscene_Border*)first)->shown ? "Show border" : "Hide border");
}

static void BorderProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_Border* border = first;
    FunctionRow(properties, SCNGAME_BORDER);
    if (border->shown)
        Properties_Int(properties, "Kind", (int)border->kind);
    Properties_Int(properties, "Frames", (int)border->frames);
}

static void LampText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    const SCNCutscene_Lamp* lamp = first;
    snprintf(text, size, "Tail lamp of %s %s", IDText(lamp->character), lamp->on ? "on" : "off");
}

static void LampProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_Lamp* lamp = first;
    FunctionRow(properties, SCNGAME_TAIL_LAMP);
    CharacterRow(properties, "Character", lamp->character);
    Properties_Text(properties, "Lamp", lamp->on ? "On" : "Off");
}

static void GripText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    const SCNCutscene_Grip* grip = first;
    snprintf(text, size, "%s %s", IDText(grip->character), grip->held ? "held by a point" : "held by its origin");
}

static void GripProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_Grip* grip = first;
    FunctionRow(properties, grip->held ? SCNGAME_GRIP : SCNGAME_DETACH);
    CharacterRow(properties, "Object", grip->character);
    if (grip->carried)
        Properties_Text(properties, "Called", "before the cutscene");
    if (!grip->held)
        return;
    Properties_Text(properties, "Position", VectorText((const uint32_t*)grip->position, false, 7, "?"));
    Properties_Text(properties, "Angles", VectorText((const uint32_t*)grip->angles, true, 7, "?"));
}

static const char* const g_blurParts[SCNCUTSCENE_BLUR_PARTS + 1] = { "off", "whole body", "upper body", "legs", "left arm",
    "right arm", "left leg", "right leg", "arms" };

static void BlurText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    const SCNCutscene_Blur* blur = first;
    if (blur->sized)
        snprintf(text, size, "Trail of %s: %d frames", IDText(blur->character), blur->copies);
    else
        snprintf(text, size, "Trail of %s: %s", IDText(blur->character), g_blurParts[blur->part]);
}

static void BlurProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_Blur* blur = first;
    FunctionRow(properties, blur->sized ? SCNGAME_BLUR_COPIES : SCNGAME_BLUR);
    CharacterRow(properties, "Character", blur->character);
    if (blur->carried)
        Properties_Text(properties, "Called", "before the cutscene");
    if (blur->sized) {
        Properties_Int(properties, "Frames", blur->copies);
        Properties_Int(properties, "Poses between", blur->steps);
    } else
        Properties_Text(properties, "Part", g_blurParts[blur->part]);
}

// The lights of the bits, "none" if none
static void ShadowLights(uint32_t lights, char* text, size_t size) {
    int length = snprintf(text, size, "%s", lights == 0 ? "none" : "");
    for (int l = 0; l < 32 && length < (int)size - 4; l++) {
        if (lights & (1u << l))
            length += snprintf(text + length, size - length, "%s%d", length > 0 ? ", " : "", l);
    }
}

static void ShadowText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    const SCNCutscene_Shadow* shadow = first;
    const char* id = IDText(shadow->character);
    switch (shadow->operation) {
    case SCNCUTSCENE_SHADOW_REMOVE_OP: snprintf(text, size, "Shadow of %s without the light %u", id, shadow->value); break;
    case SCNCUTSCENE_SHADOW_ADD_OP: snprintf(text, size, "Shadow of %s from the light %u", id, shadow->value); break;
    case SCNCUTSCENE_SHADOW_FIRST_OP: snprintf(text, size, shadow->value == 0 ? "Shadow of %s from no light" :
        "Shadow of %s from the first lights: %u", id, shadow->value); break;
    case SCNCUTSCENE_SHADOW_REACH_OP: snprintf(text, size, "Reach of the shadow of %s", id); break;
    case SCNCUTSCENE_SHADOW_ON_OP: snprintf(text, size, "Shadow of %s %s", id, shadow->value != 0 ? "on" : "off"); break;
    case SCNCUTSCENE_SHADOW_KIND_OP: snprintf(text, size, "Shadow of %s of kind %u", id, shadow->value); break;
    case SCNCUTSCENE_SHADOW_GROUND_OP: snprintf(text, size, "Ground of the shadow of %s", id); break;
    default: snprintf(text, size, "Shadow of %s", id); break;
    }
}

static void ShadowProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_Shadow* shadow = first;
    FunctionRow(properties, shadow->operation == SCNCUTSCENE_SHADOW_ON_OP ? SCNGAME_SHADOW :
        shadow->operation == SCNCUTSCENE_SHADOW_KIND_OP || shadow->operation == SCNCUTSCENE_SHADOW_GROUND_OP ? SCNGAME_SHADOW_KIND :
        SCNGAME_SHADOW_LIGHTS);
    CharacterRow(properties, "Character", shadow->character);
    // As the calls up to this one leave it
    const SCNCutscene* program = &g_auth.player.program;
    SCNCutscene_ShadowState state = { .lights = SCNCUTSCENE_SHADOW_LIGHTS, .reach = SCNCUTSCENE_SHADOW_REACH };
    for (const SCNCutscene_Shadow* call = program->shadows; call <= shadow; call++) {
        if (call->character == shadow->character)
            SCNCutscene_ApplyShadow(&state, call);
    }
    if (state.set & SCNCUTSCENE_SHADOW_ON)
        Properties_Text(properties, "Shadow", state.on ? "On" : "Off");
    if (state.set & SCNCUTSCENE_SHADOW_KIND)
        Properties_Text(properties, "Kind", TextFormat("%u (%s)", state.kind, state.kind == 4 || state.kind == 5 ? "volume" :
            "on the ground"));
    char lights[128];
    ShadowLights(state.lights, lights, sizeof(lights));
    Properties_Text(properties, "Lights", lights);
    Properties_Text(properties, "Reach", TextFormat("%g m", state.reach));
    if (state.fixed)
        Properties_Float(properties, "Ground", state.ground);
}

// The calls made every frame, to follow a point that moves
static bool LookContinues(const void* lastCall, const void* call) {
    const SCNCutscene_LookAt* last = lastCall, * look = call;
    return last->character == look->character && last->mode == look->mode && look->mode >= 0 && last->source == look->source &&
        look->frame <= last->frame + 1;
}

static void LookText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    const SCNCutscene_LookAt* look = first;
    char character[8];
    snprintf(character, sizeof(character), "%s", IDText(look->character));
    if (look->mode < 0)
        snprintf(text, size, "%s stops looking", character);
    else
        snprintf(text, size, "%s looks at %s", character, look->source != 0 ? IDText(look->source) : "a point");
}

static void LookProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_LookAt* look = first;
    FunctionRow(properties, look->restart ? SCNGAME_LOOK_AT_START : SCNGAME_LOOK_AT);
    CharacterRow(properties, "Character", look->character);
    if (look->carried)
        Properties_Text(properties, "Called", "before the cutscene");
    Properties_Text(properties, "Mode", look->mode < 0 ? TextFormat("-0x%X", (unsigned)-look->mode) : TextFormat("0x%X", (unsigned)look->mode));
    if (look->mode < 0)
        return;
    if (look->source != 0)
        CharacterRow(properties, "From", look->source);
    Properties_Text(properties, "Point", TextFormat("%.3f, %.3f, %.3f", look->point[0], look->point[1], look->point[2]));
}

static void NeckText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    const SCNCutscene_Neck* neck = first;
    snprintf(text, size, "%s %s", IDText(neck->character), neck->value == SCNCUTSCENE_NECK_FREE ? "neck free" : "neck limited");
}

static void NeckProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_Neck* neck = first;
    FunctionRow(properties, SCNGAME_NECK);
    CharacterRow(properties, "Character", neck->character);
    if (neck->carried)
        Properties_Text(properties, "Called", "before the cutscene");
    Properties_Int(properties, "Value", neck->value);
    float side = CutsceneLookAt_NeckSide(neck->value);
    Properties_Text(properties, "Turns", side > 0.0f ? TextFormat("up to %.0f degrees, 22.5 down", side) : "as the motion says");
}

static void MotionBlendText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    const SCNCutscene_MotionBlend* blend = first;
    snprintf(text, size, "%s %s", IDText(blend->character), blend->on ? "motions blended" : "motions not blended");
}

static void MotionBlendProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_MotionBlend* blend = first;
    FunctionRow(properties, SCNGAME_MOTION_FLAGS);
    CharacterRow(properties, "Character", blend->character);
    if (blend->carried)
        Properties_Text(properties, "Called", "before the cutscene");
    Properties_Text(properties, "Motions", blend->on ? TextFormat("from the pose before, in %d frames", SCNCUTSCENE_BLEND_FRAMES) : "at once");
}

static void HairSpeedText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    const SCNCutscene_HairSpeed* hair = first;
    snprintf(text, size, "Hair of %s at %.2fx", IDText(hair->character), hair->speed);
}

static void HairSpeedProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_HairSpeed* hair = first;
    FunctionRow(properties, SCNGAME_OSAGE_SPEED);
    CharacterRow(properties, "Character", hair->character);
    if (hair->carried)
        Properties_Text(properties, "Called", "before the cutscene");
    Properties_Text(properties, "Speed", TextFormat("%.3f, of its hair and sleeves", hair->speed));
}

// What a value of OsageValue sets
static const char* HairValueName(uint32_t kind) {
    if (kind == SCNCUTSCENE_HAIR_WIND)
        return "Wind in the hair of Shenhua";
    if (kind == SCNCUTSCENE_HAIR_WIND_NZM)
        return "Wind in the hair of Nozomi";
    if (kind < SCNCUTSCENE_HAIR_WIND)
        return TextFormat("Length of the sleeve %u", kind + 1);
    return TextFormat("Turn %c of the sleeve %u", "XZY"[(kind / SCNCUTSCENE_HAIR_ANGLES - 1) % 3], kind % 10 + 1);
}

static void HairValueText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    snprintf(text, size, "%s", HairValueName(((const SCNCutscene_HairValue*)first)->kind));
}

static void HairValueProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_HairValue *hair = first, *end = last;
    FunctionRow(properties, SCNGAME_OSAGE_VALUE);
    if (hair->carried)
        Properties_Text(properties, "Called", "before the cutscene");
    Properties_Text(properties, "Sets", HairValueName(hair->kind));
    Properties_Text(properties, "Value", hair->value == end->value ? TextFormat("%.4g", hair->value) :
        TextFormat("%.4g to %.4g", hair->value, end->value));
}

static void ArmTwistText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    const SCNCutscene_ArmTwist* twist = first;
    snprintf(text, size, "Arms turned back %.0f %%", twist->share * 100.0f);
}

static void ArmTwistProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_ArmTwist* twist = first;
    FunctionRow(properties, SCNGAME_ARM_TWIST);
    if (twist->carried)
        Properties_Text(properties, "Called", "before the cutscene");
    Properties_Text(properties, "Share", TextFormat("%.2f of the twist of the upper arms", twist->share));
}

static void ScreenText(const AUTHView_ProgramItem* item, const void* first, const void* last, char* text, size_t size) {
    snprintf(text, size, "Fade screen");
}

static void ColorRow(Properties* properties, const char* name, const uint8_t color[4]) {
    Properties_Text(properties, name, TextFormat("A %u, R %u, G %u, B %u", color[0], color[1], color[2], color[3]));
}

static void ScreenProperties(Properties* properties, const AUTHView_ProgramItem* item, const void* first, const void* last) {
    const SCNCutscene_Screen* screen = first;
    FunctionRow(properties, screen->function);
    Properties_Int(properties, "Frames", (int)screen->frames);
    ColorRow(properties, "From", screen->from);
    ColorRow(properties, "To", screen->to);
    if (screen->frame >= g_auth.player.sequence.duration)
        Properties_Text(properties, "After", "the end of the cutscene");
}

// ---------------------------------------------------------------------------------------------------------------------
// The items

#define KIND(records, number, type) offsetof(SCNCutscene, number), offsetof(SCNCutscene, records), sizeof(type)

static const KindInfo g_kinds[] = {
    [PROGRAM_NODE] = { KIND(nodes, nodeCount, SCNCutscene_Node), NodeContinues, NodeText, NodeProperties },
    [PROGRAM_PLACE] = { KIND(places, placeCount, SCNCutscene_Place), PlaceContinues, PlaceText, PlaceProperties },
    [PROGRAM_DISPLAY] = { KIND(displays, displayCount, SCNCutscene_Display), NULL, DisplayText, DisplayProperties },
    [PROGRAM_ATTACH] = { KIND(attaches, attachCount, SCNCutscene_Attach), NULL, AttachText, AttachProperties },
    [PROGRAM_PHONE] = { KIND(phones, phoneCount, SCNCutscene_Phone), NULL, PhoneText, PhoneProperties },
    [PROGRAM_SOUND] = { KIND(sounds, soundCount, SCNCutscene_Sound), NULL, SoundText, SoundProperties },
    [PROGRAM_BANK] = { KIND(banks, bankCount, SCNCutscene_Bank), NULL, BankText, BankProperties },
    [PROGRAM_FADE] = { KIND(fades, fadeCount, SCNCutscene_Fade), FadeContinues, FadeText, FadeProperties },
    [PROGRAM_LIGHT] = { KIND(lights, lightCount, SCNCutscene_Light), LightContinues, LightText, LightProperties },
    [PROGRAM_IMAGE_NUMBER] = { KIND(imageNumbers, imageNumberCount, SCNCutscene_ImageNumber), ImageNumberContinues, ImageNumberText,
        ImageNumberProperties },
    [PROGRAM_ZOOM] = { KIND(zooms, zoomCount, SCNCutscene_Zoom), NULL, ZoomText, ZoomProperties },
    [PROGRAM_SHAKE] = { KIND(shakes, shakeCount, SCNCutscene_Shake), NULL, ShakeText, ShakeProperties },
    [PROGRAM_SCALE] = { KIND(scales, scaleCount, SCNCutscene_Scale), NULL, ScaleText, ScaleProperties },
    [PROGRAM_CLOTH] = { KIND(clothTypes, clothTypeCount, SCNCutscene_ClothType), NULL, ClothText, ClothProperties },
    [PROGRAM_CLOTH_FLAGS] = { KIND(clothFlags, clothFlagCount, SCNCutscene_ClothFlags), NULL, ClothFlagsText, ClothFlagsProperties },
    [PROGRAM_CLOTH_RESET] = { KIND(clothResets, clothResetCount, SCNCutscene_ClothReset), ClothResetContinues, ClothResetText,
        ClothResetProperties },
    [PROGRAM_BORDER] = { KIND(borders, borderCount, SCNCutscene_Border), NULL, BorderText, BorderProperties },
    [PROGRAM_LAMP] = { KIND(lamps, lampCount, SCNCutscene_Lamp), NULL, LampText, LampProperties },
    [PROGRAM_GRIP] = { KIND(grips, gripCount, SCNCutscene_Grip), NULL, GripText, GripProperties },
    [PROGRAM_BLUR] = { KIND(blurs, blurCount, SCNCutscene_Blur), NULL, BlurText, BlurProperties },
    [PROGRAM_SHADOW] = { KIND(shadows, shadowCount, SCNCutscene_Shadow), NULL, ShadowText, ShadowProperties },
    [PROGRAM_LOOK] = { KIND(looks, lookCount, SCNCutscene_LookAt), LookContinues, LookText, LookProperties },
    [PROGRAM_NECK] = { KIND(necks, neckCount, SCNCutscene_Neck), NULL, NeckText, NeckProperties },
    [PROGRAM_MOTION_BLEND] = { KIND(blends, blendCount, SCNCutscene_MotionBlend), NULL, MotionBlendText, MotionBlendProperties },
    [PROGRAM_ARM_TWIST] = { KIND(twists, twistCount, SCNCutscene_ArmTwist), NULL, ArmTwistText, ArmTwistProperties },
    [PROGRAM_HAIR_SPEED] = { KIND(hairSpeeds, hairSpeedCount, SCNCutscene_HairSpeed), NULL, HairSpeedText, HairSpeedProperties },
    [PROGRAM_HAIR_VALUE] = { KIND(hairValues, hairValueCount, SCNCutscene_HairValue), NULL, HairValueText, HairValueProperties },
    [PROGRAM_TEXT] = { KIND(texts, textCount, SCNCutscene_Text), NULL, TextText, TextProperties },
    [PROGRAM_SCREEN] = { KIND(screens, screenCount, SCNCutscene_Screen), NULL, ScreenText, ScreenProperties },
};

#define KIND_COUNT ((int)(sizeof(g_kinds) / sizeof(g_kinds[0])))

static const Call* CallAt(int kind, uint32_t index) {
    const char* program = (const char*)&g_auth.player.program;
    const char* calls = *(const char* const*)(program + g_kinds[kind].calls);
    return (const Call*)(calls + index * g_kinds[kind].size);
}

static uint32_t CallCount(int kind) {
    return *(const uint32_t*)((const char*)&g_auth.player.program + g_kinds[kind].count);
}

// In the order of their first frame
static int CompareItems(const void* a, const void* b) {
    const AUTHView_ProgramItem* x = a;
    const AUTHView_ProgramItem* y = b;
    if (x->firstFrame != y->firstFrame)
        return x->firstFrame < y->firstFrame ? -1 : 1;
    if (x->kind != y->kind)
        return x->kind < y->kind ? -1 : 1;
    return x->first < y->first ? -1 : x->first > y->first;
}

// The items of a kind, added after the count items of the others: the calls that go on with one, or one each
static uint32_t AddItems(int kind, AUTHView_ProgramItem* items, uint32_t count) {
    const KindInfo* info = &g_kinds[kind];
    uint32_t start = count, calls = CallCount(kind);
    for (uint32_t i = 0; i < calls; i++) {
        const Call* call = CallAt(kind, i);
        AUTHView_ProgramItem* item = NULL;
        for (uint32_t j = count; info->continues != NULL && j-- > start && item == NULL;) {
            if (call->frame <= items[j].lastFrame + 1 && info->continues(CallAt(kind, items[j].last), call))
                item = &items[j];
        }
        if (item == NULL) {
            item = &items[count++];
            *item = (AUTHView_ProgramItem) { (uint8_t)kind, i, i, 0, call->frame, call->frame };
        }
        item->last = i;
        item->lastFrame = call->frame;
        item->count++;
    }
    return count;
}

static const char* FramesText(const AUTHView_ProgramItem* item) {
    return item->lastFrame != item->firstFrame ? TextFormat("%u-%u", item->firstFrame, item->lastFrame) :
        TextFormat("%u", item->firstFrame);
}

// The frames of an item in its label. Those of the sounds and the banks carried from before the cutscene are the frames
// since the call
static const char* LabelFrames(const AUTHView_ProgramItem* item) {
    const SCNCutscene* program = &g_auth.player.program;
    if (item->kind == PROGRAM_SOUND && program->sounds[item->first].carried)
        return TextFormat("-%u", program->sounds[item->first].before);
    if (item->kind == PROGRAM_BANK && program->banks[item->first].carried)
        return TextFormat("-%u", program->banks[item->first].before);
    return FramesText(item);
}

bool AUTHProgram_CreateItems(void) {
    uint32_t capacity = 0, count = 0;
    for (int kind = 0; kind < KIND_COUNT; kind++)
        capacity += CallCount(kind);
    if (capacity == 0)
        return true;
    g_auth.programItems = malloc(capacity * sizeof(AUTHView_ProgramItem));
    g_auth.programLabels = malloc(capacity * sizeof(*g_auth.programLabels));
    if (g_auth.programItems == NULL || g_auth.programLabels == NULL)
        return false;
    for (int kind = 0; kind < KIND_COUNT; kind++)
        count = AddItems(kind, g_auth.programItems, count);
    // Shown at the frames of the cutscene drawn with them, where a click goes
    for (uint32_t i = 0; i < count; i++) {
        AUTHView_ProgramItem* item = &g_auth.programItems[i];
        item->firstFrame = SCNCutscene_DrawnFrame(item->firstFrame);
        item->lastFrame = SCNCutscene_DrawnFrame(item->lastFrame);
    }
    qsort(g_auth.programItems, count, sizeof(AUTHView_ProgramItem), CompareItems);
    g_auth.programItemCount = count;
    for (uint32_t i = 0; i < count; i++) {
        const AUTHView_ProgramItem* item = &g_auth.programItems[i];
        char text[AUTHVIEW_LABEL_SIZE];
        g_kinds[item->kind].text(item, CallAt(item->kind, item->first), CallAt(item->kind, item->last), text, sizeof(text));
        snprintf(g_auth.programLabels[i], AUTHVIEW_LABEL_SIZE, "%5s  %s", LabelFrames(item), text);
    }
    return true;
}

// The frames, the calls and their values
void AUTHProgram_Properties(Properties* properties, uint32_t index) {
    const AUTHView_ProgramItem* item = &g_auth.programItems[index];
    const Call* first = CallAt(item->kind, item->first);
    Properties_Text(properties, "Frames", FramesText(item));
    Properties_Text(properties, "Time", Text_FormatTime(item->firstFrame / AUTH_FRAME_RATE));
    Properties_Int(properties, "Calls", item->count);
    g_kinds[item->kind].properties(properties, item, first, CallAt(item->kind, item->last));
    Properties_Hex(properties, "Address", first->address);
    const SCNCutscene* program = &g_auth.player.program;
    Properties_Section(properties, "Program of the map");
    Properties_Hex(properties, "Cutscene played at", program->address);
    Properties_Hex(properties, "Function run", program->function);
    Properties_Hex(properties, "Emulated from", program->start);
    Properties_Int(properties, "Levels up", program->levels);
    Properties_Int(properties, "Threads", program->run.threads);
    Properties_Int(properties, "Frames run", program->run.frames);
    Properties_Text(properties, "Played after", program->previous >= 0 ? TextFormat("Cutscene %d", program->previous) : "None");
    Properties_Text(properties, "Played next", program->next < 0 ? "None" : g_auth.player.nextFile[0] != '\0' ?
        TextFormat("Cutscene %d (%s of %s)", program->next, g_auth.player.nextFile, g_auth.player.nextFolder) :
        TextFormat("Cutscene %d", program->next));
}
