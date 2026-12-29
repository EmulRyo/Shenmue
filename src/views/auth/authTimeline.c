// The commands of the cutscene and its characters: their texts, the lanes of the timeline, the tree and the properties
#include "app/gameDB.h"
#include "core/text.h"
#include "cutscene/cutsceneSounds.h"
#include "shell/shellUi.h"
#include "views/auth/authView.h"
#include "views/auth/authViewInternal.h"
#include "views/views.h"

#define AUTHVIEW_SOUND_TIME     0.5f    // Seconds a sound with no length is shown

static const char* g_groupNames[GROUP_COUNT] = { "Characters", "Motions", "Voices", "Sounds", "Other", "Program" };

static const Color g_characterColors[] = {
    { 230, 120, 80, 255 }, { 90, 170, 255, 255 }, { 120, 210, 110, 255 }, { 230, 200, 80, 255 },
    { 200, 120, 230, 255 }, { 80, 210, 200, 255 }, { 240, 140, 170, 255 }, { 170, 170, 170, 255 },
};

static const Color g_motionColor = { 90, 140, 220, 255 };
static const Color g_soundColor = { 110, 200, 110, 255 };
static const Color g_otherColor = { 170, 120, 220, 255 };
static const Color g_programColor = { 80, 200, 220, 255 };

#define COLOR_COUNT (sizeof(g_characterColors) / sizeof(g_characterColors[0]))

Color AUTHTimeline_CharacterColor(int character) {
    return character >= 0 ? g_characterColors[character % COLOR_COUNT] : LIGHTGRAY;
}

// ---------------------------------------------------------------------------------------------------------------------
// The texts

// Name of the character of an ID value, its ID if it has none
static const char* CharacterText(uint32_t id) {
    return GameDB_CharacterDisplay(IDText(id));
}

// File name of a sound path, without the extension
static const char* SoundName(uint32_t sound) {
    if (sound >= g_auth.player.sequence.soundCount)
        return TextFormat("sound %u", sound);
    return GetFileNameWithoutExt(g_auth.player.sequence.sounds[sound]);
}

const char* AUTHTimeline_MotionName(uint32_t id) {
    for (uint32_t i = 0; i < g_auth.player.motionCount; i++) {
        if (g_auth.player.motions[i].id == id && g_auth.player.motions[i].name != NULL)
            return g_auth.player.motions[i].name;
    }
    for (uint32_t i = 0; i < g_auth.player.bankCount; i++) {
        const char* name = MOTN_FindName(&g_auth.player.banks[i], id);
        if (name != NULL)
            return name;
    }
    return NULL;
}

// Seconds a voice or a sound is heard
static float CommandLength(const AUTH_Command* command) {
    if (command->opcode == AUTH_COMMAND_VOICE)
        return AUTH_ArgFloat(command, 4);
    if (command->opcode == AUTH_COMMAND_SOUND && command->argCount >= 9)
        return AUTH_ArgFloat(command, 8);
    return AUTHVIEW_SOUND_TIME;
}

static const char* CommandText(const AUTH_Command* command) {
    const char* id = CharacterText(Arg(command, 0));
    switch (command->opcode) {
    case AUTH_COMMAND_START:
        return "Start";
    case AUTH_COMMAND_CHARACTER:
        return TextFormat("Character %s = %u", id, Arg(command, 1));
    case AUTH_COMMAND_MOTION: {
        const char* name = AUTHTimeline_MotionName(Arg(command, 1));
        return TextFormat("Motion %s 0x%X %u-%u%s%s", id, Arg(command, 1), Arg(command, 2), Arg(command, 3),
            name != NULL ? " " : "", name != NULL ? name : "");
    }
    case AUTH_COMMAND_EXPRESSION:
        return TextFormat("Expression %s %u, mouth %u, %u frames", id, Arg(command, 1), Arg(command, 2), Arg(command, 3));
    case AUTH_COMMAND_VOICE:
        return TextFormat("Voice %s %s %.2f s", id, SoundName(Arg(command, 1)), AUTH_ArgFloat(command, 4));
    case AUTH_COMMAND_SOUND:
        if (command->argCount >= 9)
            return TextFormat("Sound %s %s 0x%08X to %s %.2f s", id, SoundName(Arg(command, 2)), Arg(command, 1),
                CharacterText(Arg(command, 3)), AUTH_ArgFloat(command, 8));
        return TextFormat("Sound %s %s 0x%08X", id, SoundName(Arg(command, 2)), Arg(command, 1));
    default:
        return TextFormat("Command %u (%u arguments)", command->opcode, command->argCount);
    }
}

// What the command does, and to what: its character and its motion or sound, without the other arguments
static const char* CommandName(const AUTH_Command* command) {
    const char* id = CharacterText(Arg(command, 0));
    switch (command->opcode) {
    case AUTH_COMMAND_START:
        return "Start";
    case AUTH_COMMAND_CHARACTER:
        return TextFormat("Character %s", id);
    case AUTH_COMMAND_MOTION: {
        const char* name = AUTHTimeline_MotionName(Arg(command, 1));
        return name != NULL ? TextFormat("Motion %s %s", id, name) : TextFormat("Motion %s 0x%X", id, Arg(command, 1));
    }
    case AUTH_COMMAND_EXPRESSION:
        return TextFormat("Expression %s %u", id, Arg(command, 1));
    case AUTH_COMMAND_VOICE:
        return TextFormat("Voice %s %s", id, SoundName(Arg(command, 1)));
    case AUTH_COMMAND_SOUND:
        return TextFormat("Sound %s %s", id, SoundName(Arg(command, 2)));
    default:
        return TextFormat("Command %u", command->opcode);
    }
}

// The frame and the name of the commands; the ID and the name of the characters
bool AUTHTimeline_CreateLabels(void) {
    const AUTH_Sequence* sequence = &g_auth.player.sequence;
    g_auth.labels = malloc((sequence->commandCount + 1) * sizeof(*g_auth.labels));
    g_auth.characterLabels = malloc((sequence->characterCount + 1) * sizeof(*g_auth.characterLabels));
    g_auth.shownCharacters = malloc((sequence->characterCount + 1) * sizeof(bool));
    if (g_auth.labels == NULL || g_auth.characterLabels == NULL || g_auth.shownCharacters == NULL)
        return false;
    for (uint32_t i = 0; i < sequence->commandCount; i++) {
        const AUTH_Command* command = &sequence->commands[i];
        snprintf(g_auth.labels[i], AUTHVIEW_LABEL_SIZE, "%5u  %s", command->frame, CommandName(command));
    }
    for (uint32_t i = 0; i < sequence->characterCount; i++) {
        snprintf(g_auth.characterLabels[i], AUTHVIEW_LABEL_SIZE, "%s", GameDB_CharacterLabel(sequence->characters[i].id));
        g_auth.shownCharacters[i] = true;
    }
    return true;
}

// Is the character speaking, or making a sound, at the current frame: text of the last voice or sound
const char* AUTHTimeline_CharacterSound(uint32_t idValue) {
    const char* text = NULL;
    float time = g_auth.player.time;
    for (uint32_t i = 0; i < g_auth.player.sequence.commandCount; i++) {
        const AUTH_Command* command = &g_auth.player.sequence.commands[i];
        float start = command->frame / AUTH_FRAME_RATE;
        if (start > time)
            break;
        if (Arg(command, 0) != idValue || time > start + CommandLength(command))
            continue;
        if (command->opcode == AUTH_COMMAND_VOICE)
            text = TextFormat("\"%s\"", SoundName(Arg(command, 1)));
        else if (command->opcode == AUTH_COMMAND_SOUND)
            text = SoundName(Arg(command, 2));
    }
    return text;
}

// Motion of the character at the current frame, NULL if none
const AUTH_Command* AUTHTimeline_CharacterMotion(uint32_t idValue) {
    const AUTH_Command* motion = NULL;
    uint32_t frame = CutscenePlayer_Frame(&g_auth.player);
    for (uint32_t i = 0; i < g_auth.player.sequence.commandCount; i++) {
        const AUTH_Command* command = &g_auth.player.sequence.commands[i];
        if (command->frame > frame)
            break;
        if (command->opcode == AUTH_COMMAND_MOTION && Arg(command, 0) == idValue &&
            frame - command->frame <= Arg(command, 3) - Arg(command, 2))
            motion = command;
    }
    return motion;
}

// Index of the last command at or before the current frame, -1 if none
static int CurrentCommand(void) {
    uint32_t frame = CutscenePlayer_Frame(&g_auth.player);
    int current = -1;
    for (uint32_t i = 0; i < g_auth.player.sequence.commandCount && g_auth.player.sequence.commands[i].frame <= frame; i++)
        current = (int)i;
    return current;
}

// ---------------------------------------------------------------------------------------------------------------------
// The timeline

static const char* const g_laneNames[4] = { "Motions", "Voices", "Sounds", "Other" };

static void DrawBlock(Rectangle block, Color color) {
    ShellUi_Box(block, color, 1.0f);
}

// Lanes of the timeline: motions, voices, sounds, other commands; the cuts of the camera over them
static void DrawTimeline(Rectangle area) {
    const AUTH_Sequence* sequence = &g_auth.player.sequence;
    float duration = Duration();
    ShellUi_Box(area, Fade(BLACK, 0.3f), 4.0f);
    if (duration <= 0.0f)
        return;
    float scale = area.width / duration;
    float laneHeight = area.height / 4.0f;
    for (uint32_t i = 0; i < sequence->commandCount; i++) {
        const AUTH_Command* command = &sequence->commands[i];
        float start = command->frame / AUTH_FRAME_RATE;
        float x = area.x + start * scale;
        Color color = AUTHTimeline_CharacterColor(AUTH_FindCharacter(sequence, Arg(command, 0)));
        switch (command->opcode) {
        case AUTH_COMMAND_MOTION: {
            float length = (Arg(command, 3) - Arg(command, 2)) / AUTH_FRAME_RATE;
            float width = fmaxf(fminf(length, duration - start) * scale, 2.0f);
            DrawBlock((Rectangle) { x, area.y + 2.0f, width, laneHeight - 4.0f }, Fade(color, 0.35f));
            DrawBlock((Rectangle) { x, area.y + 2.0f, 2.0f, laneHeight - 4.0f }, color);
            break;
        }
        case AUTH_COMMAND_VOICE: {
            float width = fmaxf(CommandLength(command) * scale, 2.0f);
            DrawBlock((Rectangle) { x, area.y + laneHeight + 2.0f, width, laneHeight - 4.0f }, Fade(AUTHVIEW_VOICE_COLOR, 0.6f));
            DrawBlock((Rectangle) { x, area.y + laneHeight + 2.0f, 2.0f, laneHeight - 4.0f }, color);
            break;
        }
        case AUTH_COMMAND_SOUND:
            DrawBlock((Rectangle) { x, area.y + 2.0f * laneHeight + 2.0f, 2.0f, laneHeight - 4.0f }, g_soundColor);
            break;
        default:
            DrawBlock((Rectangle) { x, area.y + 3.0f * laneHeight + 2.0f, 2.0f, laneHeight - 4.0f }, g_otherColor);
            break;
        }
    }
    // The calls of the program, in the lane of the other commands
    for (uint32_t i = 0; i < g_auth.programItemCount; i++) {
        const AUTHView_ProgramItem* item = &g_auth.programItems[i];
        float x = area.x + item->firstFrame / AUTH_FRAME_RATE * scale;
        float width = fmaxf((item->lastFrame - item->firstFrame) / AUTH_FRAME_RATE * scale, 2.0f);
        bool sound = item->kind == PROGRAM_SOUND || item->kind == PROGRAM_BANK;
        float y = area.y + 3.0f * laneHeight + (sound ? 2.0f : laneHeight * 0.5f);
        if (item->kind == PROGRAM_DISPLAY || item->kind == PROGRAM_ATTACH || item->kind == PROGRAM_PHONE)
            width = 2.0f;
        DrawBlock((Rectangle) { x, y, width, laneHeight * 0.5f - 2.0f }, Fade(g_programColor, sound ? 1.0f : 0.6f));
    }
    const AUTH_Curve* camera = &sequence->camera[AUTH_CAMERA_X];
    for (uint32_t k = 0; k + 1 < camera->count; k++) {
        if (camera->times[k] == camera->times[k + 1]) {
            float x = area.x + camera->times[k] * scale;
            DrawBlock((Rectangle) { x, area.y, 1.0f, area.height }, Fade(AUTHVIEW_CAMERA_COLOR, 0.25f));
        }
    }
    float x = area.x + g_auth.player.time * scale;
    DrawBlock((Rectangle) { x - 1.0f, area.y, 2.0f, area.height }, RED);
}

// With the names of the lanes at the left
Rectangle AUTHView_DrawTimeline(Rectangle area) {
    const float names = 62.0f;
    Rectangle lanes = { area.x + names, area.y, area.width - names, area.height };
    float height = area.height / 4.0f;
    for (int i = 0; i < 4; i++)
        ShellUi_Text((Rectangle) { area.x, area.y + i * height, names, height }, area.x, names, g_laneNames[i], GRAY, false, false);
    DrawTimeline(lanes);
    return lanes;
}

// ---------------------------------------------------------------------------------------------------------------------
// The tree

static Group CommandGroup(const AUTH_Command* command) {
    switch (command->opcode) {
    case AUTH_COMMAND_MOTION:
        return GROUP_MOTIONS;
    case AUTH_COMMAND_VOICE:
        return GROUP_VOICES;
    case AUTH_COMMAND_SOUND:
        return GROUP_SOUNDS;
    default:
        return GROUP_OTHER;
    }
}

// The characters, whose eye shows or hides them in the scene; a click on one selects it and looks at it with the free
// camera, or unselects it. Then the commands by lane of the timeline, with the one of the current frame selected while
// no character is; a click on one goes to its frame. The current command is followed while playing or seeking, without
// expanding its group
static void DrawTree(Rectangle bounds) {
    const AUTH_Sequence* sequence = &g_auth.player.sequence;
    Tree* tree = &g_auth.tree;
    int current = CurrentCommand();
    if (current != g_auth.current && (g_auth.playing || g_auth.seeking))
        Tree_Reveal(tree, false);
    g_auth.current = current;

    int clickedCharacter = -1, clickedCommand = -1;
    Tree_Begin(tree, bounds);
    Tree_BeginGroup(tree, g_groupNames[GROUP_CHARACTERS], &g_authOptions.expanded[GROUP_CHARACTERS], &g_authOptions.charactersShown);
    for (uint32_t i = 0; i < sequence->characterCount; i++) {
        bool moves = HasMovement(&sequence->characters[i]);
        int flags = ((int)i == g_auth.selectedCharacter ? TREE_SELECTED : 0) | (moves ? 0 : TREE_DIMMED);
        if (Tree_Item(tree, g_auth.characterLabels[i], flags, moves ? &g_auth.shownCharacters[i] : NULL))
            clickedCharacter = (int)i;
    }
    Tree_EndGroup(tree);
    for (int g = GROUP_MOTIONS; g < GROUP_PROGRAM; g++) {
        Tree_BeginGroup(tree, g_groupNames[g], &g_authOptions.expanded[g], NULL);
        for (uint32_t i = 0; i < sequence->commandCount; i++) {
            if ((int)CommandGroup(&sequence->commands[i]) == g &&
                Tree_Item(tree, g_auth.labels[i], (int)i == current && g_auth.selectedCharacter < 0 ? TREE_SELECTED : 0, NULL))
                clickedCommand = (int)i;
        }
        Tree_EndGroup(tree);
    }
    int clickedProgram = -1;
    if (g_auth.programItemCount > 0) {
        Tree_BeginGroup(tree, g_groupNames[GROUP_PROGRAM], &g_authOptions.expanded[GROUP_PROGRAM], NULL);
        for (uint32_t i = 0; i < g_auth.programItemCount; i++) {
            if (Tree_Item(tree, g_auth.programLabels[i], (int)i == g_auth.selectedProgram ? TREE_SELECTED : 0, NULL))
                clickedProgram = (int)i;
        }
        Tree_EndGroup(tree);
    }
    Tree_End(tree);

    if (clickedCommand >= 0) {
        AUTHView_Seek(sequence->commands[clickedCommand].frame);
        g_auth.selectedCharacter = -1;
        g_auth.selectedProgram = -1;
    }
    if (clickedProgram >= 0) {
        AUTHView_Seek(g_auth.programItems[clickedProgram].firstFrame);
        g_auth.selectedCharacter = -1;
        g_auth.selectedProgram = clickedProgram == g_auth.selectedProgram ? -1 : clickedProgram;
    }
    if (clickedCharacter >= 0 && clickedCharacter == g_auth.selectedCharacter)
        g_auth.selectedCharacter = -1;
    else if (clickedCharacter >= 0) {
        g_auth.selectedCharacter = clickedCharacter;
        g_auth.selectedProgram = -1;
        const AUTH_Character* character = &sequence->characters[clickedCharacter];
        if (!HasMovement(character))
            return;
        g_authOptions.cutsceneCamera = false;
        g_auth.camera.target = Vector3Add(CurvePoint(&character->curves[AUTH_CHARACTER_X], g_auth.player.time),
            (Vector3) { 0.0f, CutscenePose_CharacterHeight(&g_auth.player, (uint32_t)clickedCharacter) * 0.5f, 0.0f });
        g_auth.camera.distance = 6.0f;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The properties

static const char* g_characterCurves[AUTH_CHARACTER_CURVES] = { "X", "Y", "Z", "Rotation X", "Rotation Y", "Rotation Z", "Unknown 6",
    "Unknown 7", "Unknown 8" };

// Its values at the current time, what it does, and the keys of its curves
static void CharacterProperties(Properties* properties, uint32_t index) {
    const AUTH_Character* character = &g_auth.player.sequence.characters[index];
    const CutscenePlayer_CharacterModel* characterModel = &g_auth.player.characterModels[index];
    Properties_Text(properties, "ID", character->id);
    Properties_Hex(properties, "ID value", character->idValue);
    Views_CharacterProperties(properties, character->id);
    if (HasMovement(character)) {
        Properties_Text(properties, "Model", characterModel->model >= 0 ? GetFileName(g_auth.player.models[characterModel->model].path) :
            characterModel->source != NULL ? "invalid model file" : "not found");
        if (characterModel->source != NULL)
            Properties_Text(properties, "Found in", characterModel->source);
        Properties_Bool(properties, "Human", characterModel->human);
        const CutscenePlayer_Face* face = &g_auth.player.faces[index];
        Properties_Text(properties, "Face", face->loaded ? (face->set != NULL ? face->name :
            TextFormat("%s (no FTBL file: not animated)", face->name)) : face->jawCount > 0 ? "none: jaws of the body" : "none");
    }
    if (HasMovement(character)) {
        Properties_Section(properties, "Now");
        Vector3 position = CurvePoint(&character->curves[AUTH_CHARACTER_X], g_auth.player.time);
        Vector3 rotation = CurvePoint(&character->curves[AUTH_CHARACTER_ROTATION_X], g_auth.player.time);
        Properties_Vector(properties, "Position", (const float[]) { position.x, position.y, position.z }, 3);
        Properties_Vector(properties, "Rotation", (const float[]) { rotation.x, rotation.y, rotation.z }, 3);
        const AUTH_Command* motion = AUTHTimeline_CharacterMotion(character->idValue);
        const char* name = motion != NULL ? AUTHTimeline_MotionName(Arg(motion, 1)) : NULL;
        Properties_Text(properties, "Motion", motion == NULL ? "none" : name != NULL ? name : TextFormat("0x%X", Arg(motion, 1)));
        if (characterModel->model >= 0) {
            const CutscenePlayer_Model* model = &g_auth.player.models[characterModel->model];
            Properties_Text(properties, "Pose", model->posed ? "of the motion" : model->programPosed ? "nodes moved by the program" :
                !model->body ? "of the file: not a body" : "of the file: no motion found");
        }
        const char* sound = AUTHTimeline_CharacterSound(character->idValue);
        Properties_Text(properties, "Sound", sound != NULL ? sound : "none");
        if (g_auth.player.faces[index].set != NULL) {
            Properties_Int(properties, "Expression", g_auth.player.faces[index].expression);
            Properties_Int(properties, "Mouth", g_auth.player.faces[index].mouth);
            Properties_Text(properties, "Eyelids", TextFormat("%.0f %% closed", g_auth.player.faces[index].eyelids * 100.0f));
            Properties_Bool(properties, "Frozen", g_auth.player.faces[index].frozen);
            const Vector2* eyes = g_auth.player.faces[index].eyes;
            Properties_Text(properties, "Eyes", TextFormat("%.1f, %.1f / %.1f, %.1f", eyes[0].x, eyes[0].y, eyes[1].x, eyes[1].y));
        }
        if (g_auth.player.faces[index].jawCount > 0)
            Properties_Text(properties, "Jaw", TextFormat("%.0f %% open", g_auth.player.faces[index].jawOpen * 100.0f));
        if (g_auth.player.hands != NULL && g_auth.player.hands[index].loaded) {
            const char* names[CUTSCENEPLAYER_HAND_SIDES] = { "Left hand", "Right hand" };
            for (int side = 0; side < CUTSCENEPLAYER_HAND_SIDES; side++) {
                const CutscenePlayer_Hand* hand = &g_auth.player.hands[index].hands[side];
                Properties_Text(properties, names[side], !hand->shown ? "of the body" : hand->posed ? "detailed, posed" :
                    hand->motion == NULL ? "detailed, open" : TextFormat("detailed, %s frame %.0f", hand->motion->name,
                    hand->motionFrame));
            }
        }
    }
    Properties_Section(properties, "Keys of the curves");
    for (int c = 0; c < AUTH_CHARACTER_CURVES; c++)
        Properties_Int(properties, g_characterCurves[c], character->curves[c].count);
}

// Its frame, its text and its arguments, as integers and as floats
static void CommandProperties(Properties* properties, uint32_t index) {
    const AUTH_Command* command = &g_auth.player.sequence.commands[index];
    Properties_Int(properties, "Frame", command->frame);
    Properties_Text(properties, "Time", Text_FormatTime(command->frame / AUTH_FRAME_RATE));
    Properties_Int(properties, "Opcode", command->opcode);
    Properties_Text(properties, "Command", CommandText(command));
    if (command->opcode == AUTH_COMMAND_VOICE || command->opcode == AUTH_COMMAND_SOUND)
        Properties_Text(properties, "Audio", CutsceneSounds_HasSound(index) ? "found" : "not found");
    Properties_Section(properties, TextFormat("%u arguments", command->argCount));
    for (uint32_t i = 0; i < command->argCount; i++)
        Properties_Text(properties, TextFormat("%u", i), TextFormat("0x%08X  %d  %g", command->args[i], (int32_t)command->args[i],
            AUTH_ArgFloat(command, i)));
}

// Of the selected character or item of the program, or of the command of the current frame
static void DrawProperties(Rectangle bounds) {
    Properties* properties = &g_auth.properties;
    const AUTH_Sequence* sequence = &g_auth.player.sequence;
    int current = CurrentCommand();
    if (g_auth.selectedCharacter >= 0) {
        const AUTH_Character* character = &sequence->characters[g_auth.selectedCharacter];
        Properties_Begin(properties, bounds, TextFormat("Character %s", GameDB_CharacterDisplay(character->id)));
        CharacterProperties(properties, (uint32_t)g_auth.selectedCharacter);
    }
    else if (g_auth.selectedProgram >= 0) {
        Properties_Begin(properties, bounds, "Program of the map");
        AUTHProgram_Properties(properties, (uint32_t)g_auth.selectedProgram);
    }
    else if (current >= 0) {
        Properties_Begin(properties, bounds, TextFormat("Command %d", current));
        CommandProperties(properties, (uint32_t)current);
    }
    else {
        Properties_Begin(properties, bounds, NULL);
        Properties_Note(properties, "No command before the current frame");
    }
    Properties_End(properties);
}

void AUTHTimeline_DrawList(Rectangle area) {
    Rectangle list, properties;
    Properties_Split(area, &list, &properties);
    if (!g_auth.open || list.height <= 0.0f || list.width <= 0.0f)
        return;
    DrawTree(list);
    DrawProperties(properties);
}
