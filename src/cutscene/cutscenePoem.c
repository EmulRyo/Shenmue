// The poem of the ending, as 1ST_READ.BIN (PAL v1.001) draws it (0x0C17FD64): each texture is a quad of its size whose
// right edge is at x + 1 (0x0C17E866 with the mode 6) and whose middle is at y, in the pixels of the screen
#include <stdlib.h>
#include <string.h>
#include "core/fileSystem.h"
#include "core/log.h"
#include "core/path.h"
#include "cutscene/cutscenePlayer.h"
#include "formats/font/sub.h"
#include "formats/texture/spr.h"

#define SCREEN_WIDTH    640.0f  // Of the game
#define SCREEN_HEIGHT   480.0f

// Of each texture: the move of its right edge from x and of its middle from y
static const float g_offsets[CUTSCENEPOEM_TEXTURES][2] = { { 0.0f, 0.0f }, { -512.0f, 0.0f }, { -1024.0f, -42.0f } };

// The subtitles of the voice: the seconds after the poem is loaded from which each text is shown, then the end of the
// last one (0x140A517A0 of the Shenmue.exe of the PC version; 3 seconds later with the Japanese voices), in real time.
// The program loads the poem before it loads the cutscenes and the sound banks of the ending, and only then starts the
// streamed music that has the voice (scene/03/mend), which here takes no time: the times are given from the start of the
// music, where the lines of the voice start 19.87 seconds earlier (at 77.0, 82.1, 87.6 and 95.6 seconds of the clip END
// for the first four). The texts are shown 0.9 seconds before the voice, the first one from the start of the cutscene
// where the voice starts (seqdata9.bin of ENDAUTH, 76.03 seconds of the music)
#define LOADING_SECONDS 20.77f
static const float g_times[CUTSCENEPOEM_LINES + 1] = { 96.8f, 101.955f, 107.553f, 115.502f, 121.524f, 124.766f, 128.233f,
    135.99f, 138.974f, 141.913f, 146.702f };

static void Load(CutscenePlayer* player) {
    CutscenePoem* poem = &player->poem;
    if (poem->read)
        return;
    poem->read = true;
    // Next to the scene folder (.../scene/03)
    char root[CUTSCENEPLAYER_PATH_SIZE], path[CUTSCENEPLAYER_PATH_SIZE + 32];
    snprintf(root, sizeof(root), "%s", player->sceneFolder);
    if (root[0] == '\0' || !Path_ToParent(root) || !Path_ToParent(root))
        return;
    snprintf(path, sizeof(path), "%s/sprite/endmoji0.spr", root);
    SPR_File file;
    if (!FS_FileExists(path) || !SPR_Open(path, &file)) {
        Log_Warning("[CutscenePoem_Draw]: Textures not found: %s\n", path);
        return;
    }
    for (uint32_t i = 0; i < CUTSCENEPOEM_TEXTURES && i < file.count; i++) {
        uint32_t* pixels = NULL;
        uint16_t width = 0, height = 0;
        if (!SPR_Decode(&file, i, &width, &height, &pixels))
            continue;
        poem->textures[i] = LoadTextureFromImage((Image) { pixels, width, height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 });
        free(pixels);
        if (poem->textures[i].id != 0) {
            SetTextureFilter(poem->textures[i], TEXTURE_FILTER_BILINEAR);
            SetTextureWrap(poem->textures[i], TEXTURE_WRAP_CLAMP);
        }
    }
    SPR_Close(&file);
}

void CutscenePoem_Draw(CutscenePlayer* player, uint32_t frame, Rectangle view) {
    float place[2];
    if (view.width <= 0.0f || view.height <= 0.0f || !SCNCutscene_PoemAt(&player->program, frame, place))
        return;
    Load(player);
    float scale = fminf(view.width / SCREEN_WIDTH, view.height / SCREEN_HEIGHT);
    float left = view.x + (view.width - SCREEN_WIDTH * scale) * 0.5f, top = view.y + view.height - SCREEN_HEIGHT * scale;
    // The game truncates the place to whole pixels (0x0C17FDCE)
    BeginScissorMode((int)view.x, (int)view.y, (int)view.width, (int)view.height);
    for (int i = 0; i < CUTSCENEPOEM_TEXTURES; i++) {
        Texture texture = player->poem.textures[i];
        if (texture.id == 0)
            continue;
        float right = (float)(int)(place[0] + g_offsets[i][0]) + 1.0f;
        float middle = (float)(int)(place[1] + g_offsets[i][1]);
        float y = middle - (float)(texture.height / 2);
        Rectangle source = { 0.0f, 0.0f, (float)texture.width, (float)texture.height };
        Rectangle target = { left + (right - texture.width) * scale, top + y * scale, texture.width * scale, texture.height * scale };
        DrawTexturePro(texture, source, target, (Vector2) { 0.0f, 0.0f }, 0.0f, WHITE);
    }
    EndScissorMode();
}

// The English texts of the PC version, with "..." for the ellipsis (UTF-8 E2 80 A6), which the font of the subtitles
// hasn't
void CutscenePoem_LoadLines(CutscenePlayer* player) {
    CutscenePoem* poem = &player->poem;
    if (poem->linesRead || player->program.poemCount == 0)
        return;
    poem->linesRead = true;
    char root[CUTSCENEPLAYER_PATH_SIZE], folder[CUTSCENEPLAYER_PATH_SIZE + 32];
    snprintf(root, sizeof(root), "%s", player->sceneFolder);
    if (root[0] == '\0' || !Path_ToParent(root) || !Path_ToParent(root))
        return;
    snprintf(folder, sizeof(folder), "%s/tex/assets/subs", root);
    if (!FS_DirectoryExists(folder))
        return;
    FilePathList files = FS_ListFilesEx(folder, ".sub", false);
    SUB_File sub = { 0 };
    bool found = false;
    for (unsigned int i = 0; i < files.count && !found; i++) {
        const char* name = GetFileName(files.paths[i]);
        found = strncmp(name, "english.", 8) == 0 && SUB_Load(files.paths[i], &sub);
    }
    FS_FreeList(files);
    if (!found)
        return;
    for (int l = 0; l < CUTSCENEPOEM_LINES; l++) {
        const char* text = SUB_Find(&sub, Text_Format("ENDSQ%03d", l + 1));
        if (text == NULL || text[0] == '\0')
            continue;
        char* line = malloc(strlen(text) + 1);
        if (line == NULL)
            break;
        size_t length = 0;
        for (const char* c = text; *c != '\0'; c++) {
            if ((uint8_t)c[0] == 0xE2 && (uint8_t)c[1] == 0x80 && (uint8_t)c[2] == 0xA6) {
                memcpy(line + length, "...", 3);
                length += 3;
                c += 2;
            }
            else
                line[length++] = *c;
        }
        line[length] = '\0';
        poem->lines[l] = line;
    }
    SUB_Free(&sub);
}

const char* CutscenePoem_Line(const CutscenePlayer* player, uint32_t frame) {
    float place[2];
    int32_t stream = SCNCutscene_StreamAt(&player->program, frame, NULL);
    if (stream < 0 || !SCNCutscene_PoemAt(&player->program, frame, place))
        return NULL;
    float time = (float)stream / AUTH_FRAME_RATE + LOADING_SECONDS;
    if (time < g_times[0] || time >= g_times[CUTSCENEPOEM_LINES])
        return NULL;
    int line = 0;
    while (line + 1 < CUTSCENEPOEM_LINES && time >= g_times[line + 1])
        line++;
    return player->poem.lines[line];
}

bool CutscenePoem_IsLine(const CutscenePoem* poem, const char* text) {
    for (int l = 0; text != NULL && l < CUTSCENEPOEM_LINES; l++) {
        if (poem->lines[l] == text)
            return true;
    }
    return false;
}

void CutscenePoem_Free(CutscenePoem* poem) {
    for (int i = 0; i < CUTSCENEPOEM_TEXTURES; i++) {
        if (poem->textures[i].id != 0)
            UnloadTexture(poem->textures[i]);
    }
    for (int l = 0; l < CUTSCENEPOEM_LINES; l++)
        free(poem->lines[l]);
    memset(poem, 0, sizeof(*poem));
}
