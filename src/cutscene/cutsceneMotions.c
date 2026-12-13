// The motions of a cutscene: the MOTN banks of its folder, of its family, of its map and of the game, and the
// motions that its commands play, decoded from them
#include "core/fileSystem.h"
#include "cutscene/cutscenePlayer.h"

#define CUTSCENEMOTIONS_COMMON "/motion/motion.bin" // Motions shared by the whole game, from the parent of the scene folder

// Loads a MOTN file at the end of the banks. Returns false if there is no memory
static bool AddMotionBank(CutscenePlayer* player, const char* path) {
    MOTN_Bank* banks = realloc(player->banks, (player->bankCount + 1) * sizeof(MOTN_Bank));
    if (banks == NULL)
        return false;
    player->banks = banks;
    if (MOTN_Load(path, &player->banks[player->bankCount]))
        player->bankCount++;
    return true;
}

// Loads the MOTN files (.motn) of a folder
static void AddFolderMotionBanks(CutscenePlayer* player, const char* folder) {
    FilePathList files = FS_ListFilesEx(folder, ".motn", false);
    for (unsigned int i = 0; i < files.count; i++)
        AddMotionBank(player, files.paths[i]);
    FS_FreeList(files);
}

static int CompareFolders(const void* a, const void* b) {
    return strcmp(*(const char* const*)a, *(const char* const*)b);
}

// Loads the MOTN files of the folders of the other PKS of the family of a folder named <family>_<suffix> (e.g. djhn_07):
// the folders <family>_* of the same parent, first <family>_mot, then the others in order. The cutscenes of such a PKS
// without motions play those of its family (scene/01/d000/djhn_07/SEQDATA7 plays the motions of djhn_01/M_JUCE1)
static void AddFamilyMotionBanks(CutscenePlayer* player, const char* folder) {
    const char* name = GetFileName(folder);
    const char* underscore = strrchr(name, '_');
    if (underscore == NULL || underscore == name)
        return;
    int familyLength = (int)(underscore - name + 1); // With the underscore
    char parent[CUTSCENEPLAYER_PATH_SIZE];
    snprintf(parent, sizeof(parent), "%s", GetPrevDirectoryPath(folder));
    FilePathList folders = FS_ListFilesEx(parent, "DIRS*", false); // Only the folders
    const char** family = calloc(folders.count + 1, sizeof(const char*));
    unsigned int count = 0;
    for (unsigned int i = 0; family != NULL && i < folders.count; i++) {
        const char* other = GetFileName(folders.paths[i]);
        if (FS_DirectoryExists(folders.paths[i]) && strncmp(other, name, familyLength) == 0 && strcmp(other, name) != 0)
            family[count++] = folders.paths[i];
    }
    if (family != NULL) {
        qsort(family, count, sizeof(const char*), CompareFolders);
        for (int mot = 1; mot >= 0; mot--) {
            for (unsigned int i = 0; i < count; i++) {
                if (Text_EqualsIgnoreCase(GetFileName(family[i]) + familyLength, "mot") == (mot == 1))
                    AddFolderMotionBanks(player, family[i]);
            }
        }
    }
    free(family);
    FS_FreeList(folders);
}

// The MOTN files of the PKF/PKS files of the map of a cutscene of a mapinfo.bin, extracted or not (e.g. M_01JA of
// scene/01/jomo/common01.pks), of a package (NULL: of all of them), but those already loaded (loaded: per file of the
// map). Returns the number of files loaded
static uint32_t AddMapMotionBanks(CutscenePlayer* player, const char* package, bool* loaded) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < player->mapFiles.count; i++) {
        const MapFile* file = &player->mapFiles.files[i];
        if (loaded[i] || !IsFileExtension(file->name, ".motn") || (package != NULL && !Text_EqualsIgnoreCase(file->package, package)))
            continue;
        loaded[i] = true;
        MOTN_Bank* banks = realloc(player->banks, (player->bankCount + 1) * sizeof(MOTN_Bank));
        if (banks == NULL)
            return count;
        player->banks = banks;
        bool read = file->packed != NULL ?
            MOTN_LoadFromMemory(file->packed->data, file->packed->size, file->name, &player->banks[player->bankCount]) :
            MOTN_Load(file->path, &player->banks[player->bankCount]);
        if (read) {
            player->bankCount++;
            count++;
        }
    }
    return count;
}

// The MOTN files of the other packages of the map of the family of a package named <family>_<suffix> (e.g. DJHN_05):
// first <family>_mot, then the others in order, as AddFamilyMotionBanks
static void AddMapFamilyMotionBanks(CutscenePlayer* player, const char* package, bool* loaded) {
    const char* underscore = strrchr(package, '_');
    if (underscore == NULL || underscore == package)
        return;
    int familyLength = (int)(underscore - package + 1); // With the underscore
    char name[IPAC_FILENAME_SIZE], prefix[IPAC_FILENAME_SIZE];
    snprintf(name, sizeof(name), "%.*s", familyLength, package);
    const char** family = calloc(player->mapFiles.count + 1, sizeof(const char*));
    if (family == NULL)
        return;
    uint32_t count = 0;
    for (uint32_t i = 0; i < player->mapFiles.count; i++) {
        const char* other = player->mapFiles.files[i].package;
        bool known = false;
        for (uint32_t f = 0; f < count && !known; f++)
            known = Text_EqualsIgnoreCase(family[f], other);
        snprintf(prefix, sizeof(prefix), "%.*s", familyLength, other);
        if (!known && (int)strlen(other) > familyLength && Text_EqualsIgnoreCase(prefix, name) && !Text_EqualsIgnoreCase(other, package))
            family[count++] = other;
    }
    qsort(family, count, sizeof(const char*), CompareFolders);
    for (int mot = 1; mot >= 0; mot--) {
        for (uint32_t i = 0; i < count; i++) {
            if (Text_EqualsIgnoreCase(family[i] + familyLength, "mot") == (mot == 1))
                AddMapMotionBanks(player, family[i], loaded);
        }
    }
    free(family);
}

// The m_*.bin files of a map folder of the scene (e.g. scene/01/yq14)
static void AddMapFolderMotionBanks(CutscenePlayer* player, const char* name) {
    if (player->sceneFolder[0] == '\0' || name == NULL || name[0] == '\0')
        return;
    const char* map = TextFormat("%s/%s", player->sceneFolder, name);
    if (!FS_DirectoryExists(map))
        return;
    // The motion file that the program loads for the cutscene is already loaded
    char bankFolder[CUTSCENEPLAYER_PATH_SIZE];
    snprintf(bankFolder, sizeof(bankFolder), "%s", player->motionBank[0] != '\0' ? GetFileName(GetDirectoryPath(player->motionBank)) : "");
    FilePathList mapFiles = FS_ListFilesEx(map, ".bin", false);
    for (unsigned int i = 0; i < mapFiles.count; i++) {
        const char* file = GetFileName(mapFiles.paths[i]);
        bool loaded = Text_EqualsIgnoreCase(bankFolder, name) && Text_EqualsIgnoreCase(file, GetFileName(player->motionBank));
        if ((file[0] == 'm' || file[0] == 'M') && file[1] == '_' && !loaded)
            AddMotionBank(player, mapFiles.paths[i]);
    }
    FS_FreeList(mapFiles);
}

// The MOTN files of the folder of an AUTH file; if it has none, those of the other PKS of its family (see
// AddFamilyMotionBanks); the m_*.bin files of the map of the scene with the name of that folder, the name of its PKS
// (e.g. scene/01/yq14/m_01114.bin for scene/01/d000/yq14/SEQDATA2.auth); then the common motions of the game
// (motion/motion.bin, next to the scene folder), with the small motion IDs (e.g. 0x2DF, the walk of Ryo). For a
// cutscene of a mapinfo.bin loaded by the program of the map from a package (package, e.g. "YQ14"), the same with the
// files of the map: the MOTN files of the package, or of its family, and the m_*.bin files of the map with its name
// (the motions 0x1001 to 0x1003 of SEQDATA2 of yq14.pks of scene/01/d000 are those of scene/01/yq14/m_01114.bin, not
// those of the m_*.bin of d000, which have the same IDs). Then, for every cutscene of a mapinfo.bin, the m_*.bin files
// of its map (e.g. scene/03/nbik/m_01bike.bin), the other MOTN files of the PKF/PKS files of its map, and the common
// motions. Before all of them, the motion file that the program of the map loads for the cutscene (player->motionBank):
// the m_*.bin files of a map can have the same IDs (scene/01/dnoz/m_01ful.bin and m_01ski.bin, 0x1000 to 0x1006)
void CutsceneMotions_LoadBanks(CutscenePlayer* player, const char* filepath, const char* package) {
    char folder[CUTSCENEPLAYER_PATH_SIZE];
    snprintf(folder, sizeof(folder), "%s", GetDirectoryPath(filepath));
    if (player->motionBank[0] != '\0')
        AddMotionBank(player, player->motionBank);
    if (player->cutscene < 0) {
        AddFolderMotionBanks(player, folder);
        if (player->bankCount == 0)
            AddFamilyMotionBanks(player, folder);
        AddMapFolderMotionBanks(player, GetFileName(folder));
    } else {
        bool* loaded = calloc(player->mapFiles.count + 1, sizeof(bool));
        if (loaded == NULL)
            return;
        if (package != NULL && package[0] != '\0') {
            if (AddMapMotionBanks(player, package, loaded) == 0)
                AddMapFamilyMotionBanks(player, package, loaded);
            char lower[IPAC_FILENAME_SIZE];
            snprintf(lower, sizeof(lower), "%s", package);
            for (char* c = lower; *c != '\0'; c++)
                *c = (char)tolower((unsigned char)*c);
            if (!Text_EqualsIgnoreCase(lower, GetFileName(folder)))
                AddMapFolderMotionBanks(player, lower);
        }
        AddMapFolderMotionBanks(player, GetFileName(folder));
        AddMapMotionBanks(player, NULL, loaded);
        free(loaded);
    }
    char common[CUTSCENEPLAYER_PATH_SIZE];
    snprintf(common, sizeof(common), "%s", player->sceneFolder);
    if (common[0] != '\0' && Path_ToParent(common) && Path_ToParent(common)) {
        strncat(common, CUTSCENEMOTIONS_COMMON, sizeof(common) - strlen(common) - 1);
        if (FS_FileExists(common))
            AddMotionBank(player, common);
    }
}

// Last frame that the commands play of a motion, from 0 (their frames count from 1)
static uint32_t LastPlayedFrame(CutscenePlayer* player, uint32_t id) {
    uint32_t last = 0;
    for (uint32_t i = 0; i < player->sequence.commandCount; i++) {
        const AUTH_Command* command = &player->sequence.commands[i];
        if (command->opcode == AUTH_COMMAND_MOTION && Arg(command, 1) == id && Arg(command, 3) > last)
            last = Arg(command, 3);
    }
    return last > 0 ? last - 1 : 0;
}

// Decodes a motion, once, lasting up to a frame if possible
static void AddMotion(CutscenePlayer* player, uint32_t id, uint32_t last) {
    for (uint32_t m = 0; m < player->motionCount; m++) {
        if (player->motions[m].id == id)
            return;
    }
    CutscenePlayer_Motion* motion = &player->motions[player->motionCount++];
    motion->id = id;
    for (uint32_t b = 0; b < player->bankCount && !(motion->valid && motion->motion.frames >= last); b++) {
        int32_t index = MOTN_FindMotion(&player->banks[b], id);
        MOTN_Motion candidate;
        if (index < 0 || !MOTN_ReadMotion(&player->banks[b], (uint32_t)index, &candidate))
            continue;
        if (motion->valid && candidate.frames < last) {
            MOTN_FreeMotion(&candidate);
            continue;
        }
        if (motion->valid)
            MOTN_FreeMotion(&motion->motion);
        motion->motion = candidate;
        motion->valid = true;
        motion->name = MOTN_FindName(&player->banks[b], id);
    }
}

// The decoded motion with an ID, NULL if none
static CutscenePlayer_Motion* FindMotion(CutscenePlayer* player, uint32_t id) {
    for (uint32_t i = 0; i < player->motionCount; i++) {
        if (player->motions[i].id == id)
            return player->motions[i].valid ? &player->motions[i] : NULL;
    }
    return NULL;
}

// Whether a motion command plays its motion mirrored, left and right swapped: bit 0 of its last argument (code at
// 0x0C1547F6 of 1ST_READ.BIN). Only the one at the frame 1072 of the cutscene 5 of scene/03/dxms: Ryo, who has looked
// both ways, turns to his right with AKI_AKI_WALK090_L
static bool IsMirrored(const AUTH_Command* command) {
    return (Arg(command, 4) & 1) != 0;
}

// Decodes the motions of the motion commands, and the sampled motions that the program plays on the characters
// (ObjectMotion) and the motions of the banks that it plays on them (PlayMotion) or on a part of their body
// (PartMotion). Several banks can have the same ID (e.g. 0x1001 in m_01114.bin and m_0114.bin of scene/01/yq14): the
// motion is the first one that lasts up to the last frame that the commands play, or else the first one found
bool CutsceneMotions_Load(CutscenePlayer* player) {
    const AUTH_Sequence* sequence = &player->sequence;
    const SCNCutscene* program = &player->program;
    player->motions = calloc(sequence->commandCount + program->objectMotionCount + program->playMotionCount +
        program->partMotionCount + 1, sizeof(CutscenePlayer_Motion));
    if (player->motions == NULL)
        return false;
    for (uint32_t i = 0; i < sequence->commandCount; i++) {
        const AUTH_Command* command = &sequence->commands[i];
        if (command->opcode != AUTH_COMMAND_MOTION)
            continue;
        AddMotion(player, Arg(command, 1), LastPlayedFrame(player, Arg(command, 1)));
        CutscenePlayer_Motion* motion = FindMotion(player, Arg(command, 1));
        if (IsMirrored(command) && motion != NULL && !motion->hasMirrored)
            motion->hasMirrored = MT5Pose_Mirror(&motion->motion, &motion->mirrored);
    }
    for (uint32_t i = 0; i < program->objectMotionCount; i++) {
        if (program->objectMotions[i].motion != 0)
            AddMotion(player, program->objectMotions[i].motion, 0);
    }
    for (uint32_t i = 0; i < program->playMotionCount; i++) {
        if (program->playMotions[i].motion != 0)
            AddMotion(player, program->playMotions[i].motion, 0);
    }
    for (uint32_t i = 0; i < program->partMotionCount; i++) {
        const SCNCutscene_PartMotion* part = &program->partMotions[i];
        if (part->motion == 0)
            continue;
        AddMotion(player, part->motion, 0);
        CutscenePlayer_Motion* motion = FindMotion(player, part->motion);
        if (part->mirrored && motion != NULL && !motion->hasMirrored)
            motion->hasMirrored = MT5Pose_Mirror(&motion->motion, &motion->mirrored);
    }
    for (uint32_t i = 0; i < player->motionCount; i++) {
        CutscenePlayer_Motion* motion = &player->motions[i];
        if (motion->valid && motion->motion.mirrored && !motion->hasMirrored)
            motion->hasMirrored = MT5Pose_Mirror(&motion->motion, &motion->mirrored);
    }
    return true;
}

const MOTN_Motion* CutsceneMotions_Find(CutscenePlayer* player, uint32_t id) {
    const CutscenePlayer_Motion* motion = FindMotion(player, id);
    if (motion == NULL)
        return NULL;
    return motion->motion.mirrored && motion->hasMirrored ? &motion->mirrored : &motion->motion;
}

// The flag of the call turns over what the attributes say (code at 0x0C10D7F6 of 1ST_READ.BIN): before the cutscene of the
// bus of scene/03/mend, the motion 657, the left hand on the shoulder, is played on the right arm, with the bag of Ryo
const MOTN_Motion* CutsceneMotions_FindOfPart(CutscenePlayer* player, const SCNCutscene_PartMotion* part) {
    const CutscenePlayer_Motion* motion = FindMotion(player, part->motion);
    if (motion == NULL)
        return NULL;
    return motion->motion.mirrored != part->mirrored && motion->hasMirrored ? &motion->mirrored : &motion->motion;
}

// The commands ignore the attributes of the motion (code at 0x0C10D5EE of 1ST_READ.BIN): the walk 0x2DF of Ryo, which is
// mirrored for the programs, isn't in the cutscenes
const MOTN_Motion* CutsceneMotions_FindOfCommand(CutscenePlayer* player, const AUTH_Command* command) {
    const CutscenePlayer_Motion* motion = FindMotion(player, Arg(command, 1));
    if (motion == NULL)
        return NULL;
    return IsMirrored(command) && motion->hasMirrored ? &motion->mirrored : &motion->motion;
}
