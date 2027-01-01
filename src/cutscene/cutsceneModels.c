// The models of the characters of a cutscene, found in the CHRT scripts of its package, of its scene, of its map and of
// the packages that the program of the map loads
#include "core/fileSystem.h"
#include "core/log.h"
#include "cutscene/cutscenePlayer.h"

#define CUTSCENEMODELS_HUMANS         "stream/humans" // Folder (or PKF/PKS pair) of each character of the scene, with its script and models
#define CUTSCENEMODELS_STREAM         "stream"        // Packages of the scene that the programs load (e.g. vend, the vending machine)
#define CUTSCENEMODELS_PROGRAM        "the program of the map" // Source of the characters that no script declares
#define CUTSCENEMODELS_LAMP           "model/object/tals500g.mt5" // The glow of the tail lamp of a motorbike
#define CUTSCENEMODELS_INSTANCES      (4 + CUTSCENEPLAYER_LAMP_COPIES) // Of each character of the cutscene

// Model file of a model name of the CHRT scripts in the files of a PKF/PKS pair (e.g. FUK_M.MT5 of
// scene/01/stream/humans/FUKU.pkf). Returns NULL if there is none
static const IPAC_File* PackageModel(const IPAC_FileList* files, const char* file) {
    char base[64];
    CHRT_ModelBase(file, base, sizeof(base));
    for (uint32_t i = 0; i < files->count; i++) {
        const IPAC_File* candidate = &files->files[i];
        if (IsFileExtension(candidate->filename, ".chrm;.mt5") && Text_EqualsIgnoreCase(Path_FileBase(candidate->filename), base))
            return candidate;
    }
    return NULL;
}

// Model file of a model name of the CHRT scripts in the files of the map of a cutscene of a mapinfo.bin, preferably of a
// package (the PKF/PKS files can have models with the same name). path is the file, or <package>/<name> for a packed
// file. Returns NULL if there is none
static const MapFile* MapModel(CutscenePlayer* player, const char* file, const char* package, char* path, size_t size) {
    char base[64];
    CHRT_ModelBase(file, base, sizeof(base));
    const MapFile* found = NULL;
    for (uint32_t i = 0; i < player->mapFiles.count; i++) {
        const MapFile* candidate = &player->mapFiles.files[i];
        if (!IsFileExtension(candidate->name, ".chrm;.mt5") || !Text_EqualsIgnoreCase(Path_FileBase(candidate->name), base))
            continue;
        if (found == NULL || (package != NULL && Text_EqualsIgnoreCase(candidate->package, package) && !Text_EqualsIgnoreCase(found->package, package)))
            found = candidate;
    }
    if (found != NULL && found->packed != NULL)
        snprintf(path, size, "%s/%s", found->package, found->name);
    else if (found != NULL)
        snprintf(path, size, "%s", found->path);
    return found;
}

// The file of a model name of a CHRT script: in the folder of the script (none for a packed script), in the files of the
// PKF/PKS pair of the script (files, NULL if none), in the files of the map of a cutscene of a mapinfo.bin (preferably of
// the package of the script), or in the folder of the models of the scene (e.g. scene/01/model/chara/ykb_m.mt5, Ryo). id:
// for the path of a file of files. packed is the file if it is packed, NULL otherwise, and textures the files with its
// textures. Returns false if it isn't found
static bool ModelFile(CutscenePlayer* player, const char* file, const char* id, const char* folder, const char* package,
    const IPAC_FileList* files, char* path, size_t size, const IPAC_File** packed, const IPAC_FileList** textures) {
    const IPAC_File* packageFile = files != NULL ? PackageModel(files, file) : NULL;
    if (packageFile != NULL) {
        snprintf(path, size, "%s/%s", id, packageFile->filename);
        *packed = packageFile;
        *textures = files;
        return true;
    }
    char models[CUTSCENEPLAYER_PATH_SIZE];
    snprintf(models, sizeof(models), "%s/%s", player->sceneFolder, MAPFILES_SCENE_MODELS);
    const MapFile* mapFile = NULL;
    if ((folder != NULL && CHRT_ModelPath(folder, file, path, size)) || (mapFile = MapModel(player, file, package, path, size)) != NULL ||
        (player->sceneFolder[0] != '\0' && CHRT_ModelPath(models, Text_ToLower(file), path, size))) {
        *packed = mapFile != NULL ? mapFile->packed : NULL;
        *textures = &player->mapFiles.packed;
        return true;
    }
    return false;
}

// Model of a character of a CHRT script: the file of its first Image (of the DefImage with that name, or the name itself),
// as ModelFile finds it. info is its Character block if not NULL (its image points into the script). id NULL takes any
// character of the script. Returns false if the script has no such character with a model file
static bool ScriptModel(CutscenePlayer* player, const CHRT_Script* script, const char* id, const char* folder, const char* package, const IPAC_FileList* files,
    char* path, size_t size, const IPAC_File** packed, const IPAC_FileList** textures, bool* human, CHRT_Character* info) {
    for (uint32_t i = 0; i < script->commandCount; i++) {
        const CHRT_Command* command = &script->commands[i];
        if (!CHRT_IsCommand(command, "Character") || command->argCount == 0 || command->args[0].type != CHRT_ARG_LITERAL ||
            (id != NULL && strcmp(command->args[0].literal, id) != 0))
            continue;
        CHRT_Character character;
        CHRT_ReadCharacter(script, i, &character);
        if (character.image == NULL || character.arm)
            continue;
        if (info != NULL)
            *info = character;
        const char* file = CHRT_ImageFile(script, character.image);
        if (file == NULL)
            file = character.image;
        if (ModelFile(player, file, command->args[0].literal, folder, package, files, path, size, packed, textures)) {
            *human = character.human;
            return true;
        }
    }
    return false;
}

// Model of a character in a CHRT file
static bool ScriptFileModel(CutscenePlayer* player, const char* scriptPath, const char* id, char* path, size_t size, const IPAC_File** packed,
    const IPAC_FileList** textures, bool* human, CHRT_Character* info) {
    CHRT_Script script;
    if (!FS_FileExists(scriptPath) || !CHRT_Load(scriptPath, &script))
        return false;
    char folder[CUTSCENEPLAYER_PATH_SIZE];
    snprintf(folder, sizeof(folder), "%s", Path_Folder(scriptPath));
    bool found = ScriptModel(player, &script, id, folder, NULL, NULL, path, size, packed, textures, human, info);
    CHRT_Free(&script);
    return found;
}

// Model of a character in the CHRT script of its PKF/PKS pair in the scene when it isn't extracted (e.g.
// scene/01/stream/humans/FUKU.pkf, with CHARA.chrt and FUK_M.MT5, or the same files of humans.afs), whose files are loaded
// into files. The second package of a character (e.g. TJM2, the other clothes of TJMA) declares the character of the first
// one: with declared, without a character of its ID, its script gives the model of the character that it declares.
// Returns the script where it was found, NULL if none
static const char* HumanPackageModel(CutscenePlayer* player, const char* id, bool declared, IPAC_FileList* files, char* path, size_t size,
    const IPAC_File** packed, const IPAC_FileList** textures, bool* human, CHRT_Character* info) {
    const char* extensions[2] = { "pkf", "pks" };
    uint32_t pksFirst = 0;
    for (int i = 0; i < 2; i++) {
        char package[CUTSCENEPLAYER_PATH_SIZE];
        snprintf(package, sizeof(package), "%s/%s/%s.%s", player->sceneFolder, CUTSCENEMODELS_HUMANS, id, extensions[i]);
        if (!FS_FileExists(package))
            snprintf(package, sizeof(package), "%s/%s.afs/%s.%s", player->sceneFolder, CUTSCENEMODELS_HUMANS, id, extensions[i]);
        if (FS_FileExists(package) && i == 0)
            PKF_LoadFiles(package, files);
        else if (FS_FileExists(package))
            PKS_LoadFiles(package, files);
        if (i == 0)
            pksFirst = files->count;
    }
    for (int pass = 0; pass < (declared ? 2 : 1); pass++) {
        for (uint32_t i = 0; i < files->count; i++) {
            const IPAC_File* file = &files->files[i];
            CHRT_Script script;
            if (!IsFileExtension(file->filename, ".chrt") || !CHRT_LoadFromMemory(file->data, file->size, file->filename, &script))
                continue;
            bool found = ScriptModel(player, &script, pass == 0 ? id : NULL, NULL, NULL, files, path, size, packed, textures, human, info);
            CHRT_Free(&script);
            if (!found)
                continue;
            if (*packed != NULL)
                snprintf(path, size, "%s/%s", id, (*packed)->filename);
            return Text_Format("%s/%s.%s/%s", CUTSCENEMODELS_HUMANS, id, extensions[i < pksFirst ? 0 : 1], file->filename);
        }
    }
    return NULL;
}

bool CutsceneModels_Human(const char* sceneFolder, const char* id, IPAC_FileList* files, char* path, size_t size, const IPAC_File** packed) {
    // Only the folder of the scene of a player is used, without a map
    CutscenePlayer* player = calloc(1, sizeof(CutscenePlayer));
    if (player == NULL)
        return false;
    snprintf(player->sceneFolder, sizeof(player->sceneFolder), "%s", sceneFolder);
    const IPAC_FileList* textures = NULL;
    bool human = false;
    *packed = NULL;
    bool found = HumanPackageModel(player, id, true, files,path, size, packed, &textures, &human, NULL) != NULL;
    free(player);
    return found;
}

// Model of a character in the CHRT scripts of a PKF/PKS pair (the PKF file and the PKS file of the same name), whose
// files are then loaded into files. Returns the script where it was found (a file name of the package), NULL if none
static const char* PackageScriptsModel(CutscenePlayer* player, const char* pkf, const char* id, IPAC_FileList* files, char* path, size_t size,
    const IPAC_File** packed, const IPAC_FileList** textures, bool* human, CHRT_Character* info) {
    if (!FS_FileExists(pkf))
        return NULL;
    IPAC_FileList loaded = { 0 };
    char pks[CUTSCENEPLAYER_PATH_SIZE];
    snprintf(pks, sizeof(pks), "%.*ss", (int)strlen(pkf) - 1, pkf);
    PKF_LoadFiles(pkf, &loaded);
    if (FS_FileExists(pks))
        PKS_LoadFiles(pks, &loaded);
    const char* source = NULL;
    for (uint32_t i = 0; i < loaded.count && source == NULL; i++) {
        const IPAC_File* file = &loaded.files[i];
        CHRT_Script script;
        if (!IsFileExtension(file->filename, ".chrt") || !CHRT_LoadFromMemory(file->data, file->size, file->filename, &script))
            continue;
        if (ScriptModel(player, &script, id, NULL, NULL, &loaded, path, size, packed, textures, human, info))
            source = file->filename;
        CHRT_Free(&script);
    }
    if (source != NULL) {
        // The files of the package stay with the character (its model and textures point into them)
        IPAC_FreeFiles(files);
        *files = loaded;
        if (*textures == &loaded)
            *textures = files;
    } else
        IPAC_FreeFiles(&loaded);
    return source;
}

// Model of a character in the CHRT script of the packages of the stream folder of the scene, which the programs load
// (e.g. the vending machine JIHN of scene/01/stream/vend.pkf, loaded by the program of scene/01/d000 for its event),
// whose files are loaded into files. Returns the script where it was found, NULL if none
static const char* StreamPackageModel(CutscenePlayer* player, const char* id, IPAC_FileList* files, char* path, size_t size, const IPAC_File** packed,
    const IPAC_FileList** textures, bool* human, CHRT_Character* info) {
    char folder[CUTSCENEPLAYER_PATH_SIZE];
    snprintf(folder, sizeof(folder), "%s/%s", player->sceneFolder, CUTSCENEMODELS_STREAM);
    if (!FS_DirectoryExists(folder))
        return NULL;
    const char* source = NULL;
    FilePathList packages = FS_ListFilesEx(folder, ".pkf", false);
    for (unsigned int p = 0; p < packages.count && source == NULL; p++) {
        const char* script = PackageScriptsModel(player, packages.paths[p], id, files, path, size, packed, textures, human, info);
        if (script != NULL)
            source = Text_Format("%s/%s/%s", CUTSCENEMODELS_STREAM, GetFileName(packages.paths[p]), script);
    }
    FS_FreeList(packages);
    return source;
}

// Model of a character in the package that the program of the map loads for it (scnCutscene.h, e.g. the can CAN1 of
// scene/01/stream/sprt.pkf, the drink of the vending machine of scene/01/d000 before the choice of the player), whose
// files are loaded into files. The folder of the package is in the folder of the scene (e.g. "/scene/01/stream/").
// Returns the script where it was found, NULL if none
static const char* ProgramPackageModel(CutscenePlayer* player, uint32_t idValue, const char* id, IPAC_FileList* files, char* path, size_t size,
    const IPAC_File** packed, const IPAC_FileList** textures, bool* human, CHRT_Character* info) {
    const SCNCutscene_Package* package = SCNCutscene_PackageOf(&player->program, idValue);
    if (package == NULL || player->sceneFolder[0] == '\0')
        return NULL;
    // After /scene/NN/
    const char* folder = package->folder;
    for (int parts = 0; parts < 3 && folder != NULL; parts++) {
        const char* slash = strpbrk(folder, "/\\");
        folder = slash != NULL ? slash + 1 : NULL;
    }
    if (folder == NULL)
        return NULL;
    char name[SCNCUTSCENE_NAME_SIZE];
    snprintf(name, sizeof(name), "%s", Text_ToLower(package->name));
    size_t length = strlen(folder);
    bool separator = length > 0 && (folder[length - 1] == '/' || folder[length - 1] == '\\');
    char pkf[CUTSCENEPLAYER_PATH_SIZE];
    snprintf(pkf, sizeof(pkf), "%s/%.*s/%s.pkf", player->sceneFolder, (int)(separator ? length - 1 : length), folder, name);
    const char* script = PackageScriptsModel(player, pkf, id, files, path, size, packed, textures, human, info);
    return script != NULL ? Text_Format("%.*s/%s.pkf/%s", (int)(separator ? length - 1 : length), folder, name, script) : NULL;
}

// Model of a character in the CHRT files of the map of a cutscene of a mapinfo.bin (e.g. the CHARA.chrt of
// scene/01/jomo/common01.pks), extracted or not. Returns the script where it was found, NULL if none
static const char* MapScriptsModel(CutscenePlayer* player, const char* id, char* path, size_t size, const IPAC_File** packed, const IPAC_FileList** textures,
    bool* human, CHRT_Character* info) {
    for (uint32_t i = 0; i < player->mapFiles.count; i++) {
        const MapFile* file = &player->mapFiles.files[i];
        CHRT_Script script;
        if (!IsFileExtension(file->name, ".chrt") || !(file->packed != NULL ?
            CHRT_LoadFromMemory(file->packed->data, file->packed->size, file->name, &script) : CHRT_Load(file->path, &script)))
            continue;
        char folder[CUTSCENEPLAYER_PATH_SIZE];
        if (file->path != NULL)
            snprintf(folder, sizeof(folder), "%s", Path_Folder(file->path));
        bool found = ScriptModel(player, &script, id, file->path != NULL ? folder : NULL, file->package, NULL, path, size, packed, textures, human, info);
        CHRT_Free(&script);
        if (found)
            return Text_Format("%s%s%s", file->package, file->package[0] != '\0' ? "/" : "", file->name);
    }
    return NULL;
}

// Model file of a character: in the CHRT scripts of the folder of the cutscene (e.g. the bus driver BUSS of
// scene/01/d000/buss), or of the PKF/PKS files and the mapinfo.bin of the map for a cutscene of a mapinfo.bin; in the
// folder of the character in the scene (scene/01/stream/humans/YAMA), or in its PKF/PKS pair if it isn't extracted
// (loaded into humanFiles); or in the characters of the mapinfo.bin of the map, the parent folder of an AUTH file (Ryo,
// AKIR, in scene/01/d000). packed is the file if it is packed, and textures the files with its textures. Returns the
// script where it was found, NULL if none
static const char* FindCharacterModel(CutscenePlayer* player, const char* id, const CHRT_Script* mapScript, const char* mapFolder, IPAC_FileList* humanFiles,
    char* path, size_t size, const IPAC_File** packed, const IPAC_FileList** textures, bool* human, CHRT_Character* info) {
    const char* source = NULL;
    if (player->cutscene >= 0)
        source = MapScriptsModel(player, id, path, size, packed, textures, human, info);
    else {
        char folder[CUTSCENEPLAYER_PATH_SIZE];
        snprintf(folder, sizeof(folder), "%s", Path_Folder(player->path));
        FilePathList scripts = FS_ListFilesEx(folder, ".chrt", false);
        for (unsigned int i = 0; i < scripts.count && source == NULL; i++) {
            if (ScriptFileModel(player, scripts.paths[i], id, path, size, packed, textures, human, info))
                source = Text_Format("%s", GetFileName(scripts.paths[i]));
        }
        FS_FreeList(scripts);
    }
    if (source != NULL)
        return source;
    // The characters that the mapinfo.bin of the cutscene declares are those that the game loads with the map, with the
    // model of the cutscenes (e.g. JOJ_M of ETKO in scene/02/arar, whose package of humans.afs has only JOJ_L, without
    // the bones of a body)
    if (player->cutscene >= 0 && mapScript != NULL && ScriptModel(player, mapScript, id, mapFolder, NULL, NULL, path, size, packed, textures, human, info))
        return "mapinfo.bin";
    char humans[CUTSCENEPLAYER_PATH_SIZE];
    snprintf(humans, sizeof(humans), "%s/%s/%s/CHARA.chrt", player->sceneFolder, CUTSCENEMODELS_HUMANS, id);
    if (player->sceneFolder[0] != '\0' && ScriptFileModel(player, humans, id, path, size, packed, textures, human, info))
        return Text_Format("%s/%s/CHARA.chrt", CUTSCENEMODELS_HUMANS, id);
    if (player->sceneFolder[0] != '\0' && (source = HumanPackageModel(player, id, false, humanFiles,path, size, packed, textures, human, info)) != NULL)
        return source;
    if (player->cutscene < 0 && mapScript != NULL && ScriptModel(player, mapScript, id, mapFolder, NULL, NULL, path, size, packed, textures, human, info))
        return "mapinfo.bin of the map";
    if (player->sceneFolder[0] != '\0' && (source = StreamPackageModel(player, id, humanFiles, path, size, packed, textures, human, info)) != NULL)
        return source;
    return NULL;
}

// Model file of a character that the program creates (ItemModel), in the folder of the first character of its name. The
// European version of the game loads another file for two of them (0x0C0C90C0). Returns false if it isn't found
static bool ItemModel(CutscenePlayer* player, const char* name, const char* id, const char* mapFolder, char* path, size_t size,
    const IPAC_File** packed, const IPAC_FileList** textures) {
    static const char* const s_replaced[][2] = { { "GACRCASG", "GAPRCASG.MT5" }, { "GACGSHEG", "GACGSHPG.MT5" } };
    const char* file = strchr("$#@%", name[0]) != NULL ? name + 1 : name;
    for (int i = 0; i < 2; i++) {
        if (strncmp(file, s_replaced[i][0], 8) == 0)
            file = s_replaced[i][1];
    }
    if (name[0] == '$')
        return ModelFile(player, file, id, mapFolder, NULL, NULL, path, size, packed, textures);
    if (player->sceneFolder[0] == '\0')
        return false;
    // The models of all the scenes are in the folder of the one of scene/NN
    char root[CUTSCENEPLAYER_PATH_SIZE], folder[CUTSCENEPLAYER_PATH_SIZE];
    snprintf(root, sizeof(root), "%s", player->sceneFolder);
    for (int i = 0; i < 2 && name[0] != '#' && name[0] != '@'; i++) {
        snprintf(folder, sizeof(folder), "%s", Path_ParentFolder(root));
        snprintf(root, sizeof(root), "%s", folder);
    }
    snprintf(folder, sizeof(folder), "%s/model/%s", root, name[0] == '#' || name[0] == '%' ? "item" : "chara");
    if (!CHRT_ModelPath(folder, Text_ToLower(file), path, size))
        return false;
    *packed = NULL;
    *textures = &player->mapFiles.packed;
    return true;
}

// Model file of an image that the program gives to a character (CharacterImage): the game looks it up by its name in the
// DefImage of all the scripts loaded. Those of the files of the map (e.g. ETCS of scene/03/dxms/xmas.pkf), then of its
// mapinfo.bin (mapScript, NULL if none) and of the package of the character (files). That of a character created by the
// program (ItemModel) is a file. Returns false if it isn't found
static bool ImageModel(CutscenePlayer* player, const SCNCutscene_Image* programImage, const char* id, const CHRT_Script* mapScript,
    const char* mapFolder, const IPAC_FileList* files, char* path, size_t size, const IPAC_File** packed, const IPAC_FileList** textures) {
    const char* image = programImage->name;
    if (programImage->item)
        return ItemModel(player, image, id, mapFolder, path, size, packed, textures);
    for (uint32_t i = 0; i < player->mapFiles.count; i++) {
        const MapFile* mapFile = &player->mapFiles.files[i];
        CHRT_Script script;
        if (!IsFileExtension(mapFile->name, ".chrt") || !(mapFile->packed != NULL ?
            CHRT_LoadFromMemory(mapFile->packed->data, mapFile->packed->size, mapFile->name, &script) : CHRT_Load(mapFile->path, &script)))
            continue;
        char folder[CUTSCENEPLAYER_PATH_SIZE];
        if (mapFile->path != NULL)
            snprintf(folder, sizeof(folder), "%s", Path_Folder(mapFile->path));
        const char* file = CHRT_ImageFile(&script, image);
        bool found = file != NULL && ModelFile(player, file, id, mapFile->path != NULL ? folder : NULL, mapFile->package, NULL, path, size,
            packed, textures);
        CHRT_Free(&script);
        if (found)
            return true;
    }
    const char* file = mapScript != NULL ? CHRT_ImageFile(mapScript, image) : NULL;
    if (file != NULL && ModelFile(player, file, id, mapFolder, NULL, NULL, path, size, packed, textures))
        return true;
    for (uint32_t i = 0; i < files->count; i++) {
        CHRT_Script script;
        if (!IsFileExtension(files->files[i].filename, ".chrt") ||
            !CHRT_LoadFromMemory(files->files[i].data, files->files[i].size, files->files[i].filename, &script))
            continue;
        file = CHRT_ImageFile(&script, image);
        bool found = file != NULL && ModelFile(player, file, id, NULL, NULL, files, path, size, packed, textures);
        CHRT_Free(&script);
        if (found)
            return true;
    }
    return false;
}

// Index of the loaded model of a file (on disk, or packed: path is then its package and name), for one character.
// Returns -1 if it can't be loaded
static int LoadModelFile(CutscenePlayer* player, uint32_t character, const char* path, const IPAC_File* packed, const IPAC_FileList* textures) {
    CutscenePlayer_Model* model = &player->models[player->modelCount++];
    snprintf(model->path, sizeof(model->path), "%s", path);
    if (SCNCutscene_PhoneAt(&player->program, character, 0, &(SCNCutscene_PhoneState) { 0 }))
        model->loaded = CutscenePhone_LoadModel(path, packed, textures, &model->model);
    else
        model->loaded = packed != NULL ? MT5Render_LoadPackedModel(packed, textures, &model->model) :
            MT5Render_LoadModel(path, &model->model);
    if (model->loaded) {
        model->lift = -MT5Render_Bottom(&model->model);
        model->top = MT5Render_Top(&model->model);
        model->body = MT5Pose_FindBody(&model->model.mesh, &model->bodyNodes);
        if (model->body)
            model->pose = malloc((model->model.mesh.nodeCount + 1) * sizeof(Matrix));
    }
    return model->loaded ? (int)(model - player->models) : -1;
}

// Loads the tail lamp of a motorbike that the program switches on: a model of the folder of the game, next to the one of
// the scenes. The light of the lamp is the 29 of the game, set up when the character is created, and LightGroup resets all of
// them: the light is left only to the characters that the program loads after it (BIKE of scene/03/tery, not that of
// scene/03/nbik, of the script of the map)
static void LoadLamp(CutscenePlayer* player, CutscenePlayer_CharacterModel* characterModel, uint32_t idValue) {
    bool used = false;
    for (uint32_t i = 0; i < player->program.lampCount && !used; i++)
        used = player->program.lamps[i].character == idValue;
    char root[CUTSCENEPLAYER_PATH_SIZE], path[CUTSCENEPLAYER_PATH_SIZE + 32];
    snprintf(root, sizeof(root), "%s", player->sceneFolder);
    if (!used || root[0] == '\0' || !Path_ToParent(root) || !Path_ToParent(root))
        return;
    snprintf(path, sizeof(path), "%s/%s", root, CUTSCENEMODELS_LAMP);
    if (FS_FileExists(path))
        characterModel->lamp = LoadModelFile(player, idValue, path, NULL, NULL);
    else
        Log_Warning("[AUTHView_Open]: No model for the tail lamp: %s\n", path);
    characterModel->lampLight = strncmp(characterModel->source, "mapinfo.bin", 11) != 0;
}

// Loads the model of the trail of a character that the program switches on, as many times as it is drawn at once: of its
// package, or of the characters of the scene
static void LoadBlur(CutscenePlayer* player, CutscenePlayer_CharacterModel* characterModel, const AUTH_Character* character, const char* file,
    const char* mapFolder, const IPAC_FileList* files) {
    uint32_t count = CutsceneBlur_Most(&player->program, character->idValue);
    char path[CUTSCENEPLAYER_PATH_SIZE];
    const IPAC_File* packed = NULL;
    const IPAC_FileList* textures = NULL;
    if (count == 0)
        return;
    if (!ModelFile(player, file, character->id, mapFolder, NULL, files, path, sizeof(path), &packed, &textures)) {
        Log_Warning("[AUTHView_Open]: No model for the trail of %s: %s\n", character->id, file);
        return;
    }
    for (uint32_t i = 0; i < count; i++) {
        int model = LoadModelFile(player, character->idValue, path, packed, textures);
        if (model < 0)
            return;
        if (i == 0)
            characterModel->blur = model;
        characterModel->blurCount++;
    }
}

// Loads the model of a character from a file, with its face, its hands and its hair and clothes
static void LoadCharacterModel(CutscenePlayer* player, uint32_t index, const CHRT_Character* info, const char* path, const IPAC_File* packed,
    const IPAC_FileList* textures) {
    CutscenePlayer_CharacterModel* characterModel = &player->characterModels[index];
    const char* body = packed != NULL ? packed->filename : path;
    characterModel->model = LoadModelFile(player, player->sequence.characters[index].idValue, path, packed, textures);
    if (characterModel->model < 0 || !characterModel->human)
        return;
    CutsceneFaces_Load(player, index, info->face, body, packed);
    CutsceneHands_Load(player, index, info->hand, body, packed);
    CutsceneCloth_Load(player, index, body, packed, info->cloth);
}

// Exchanges the model of a character with one of the others that the program gives it
static void SwapLook(CutscenePlayer* player, CutscenePlayer_Look* look) {
    CutscenePlayer_CharacterModel* characterModel = &player->characterModels[look->character];
    CutscenePlayer_Look shown = { look->character, { 0 }, characterModel->model, player->faces[look->character],
        player->hands[look->character], player->cloth[look->character] };
    memcpy(shown.image, characterModel->image, sizeof(shown.image));
    memcpy(characterModel->image, look->image, sizeof(characterModel->image));
    characterModel->model = look->model;
    player->faces[look->character] = look->face;
    player->hands[look->character] = look->hands;
    player->cloth[look->character] = look->cloth;
    *look = shown;
    player->eyelidsSimulated = false;
}

void CutsceneModels_Update(CutscenePlayer* player) {
    uint32_t frame = CutscenePlayer_ProgramFrame(player);
    for (uint32_t i = 0; i < player->lookCount; i++) {
        CutscenePlayer_Look* look = &player->looks[i];
        const SCNCutscene_Image* image = SCNCutscene_ImageAt(&player->program, player->sequence.characters[look->character].idValue, frame);
        if (strcmp(look->image, image != NULL ? image->name : "") == 0)
            SwapLook(player, look);
    }
}

void CutsceneModels_FreeLooks(CutscenePlayer* player) {
    for (uint32_t i = 0; i < player->lookCount; i++) {
        uint32_t character = player->looks[i].character;
        CutsceneFaces_Free(player, character);
        CutsceneHands_Free(player, character);
        CutsceneCloth_Free(player, character);
        SwapLook(player, &player->looks[i]);
    }
    free(player->looks);
    player->looks = NULL;
    player->lookCount = 0;
}

// The models that the program gives to a character (CharacterImage), besides that of its script: one for each image. The
// model of its script isn't loaded if the program changes it before the cutscene. Returns whether one is loaded, with the
// first one as the model of the character
static void LoadImages(CutscenePlayer* player, uint32_t index, const CHRT_Character* info, const CHRT_Script* mapScript,
    const char* mapFolder) {
    const SCNCutscene* program = &player->program;
    CutscenePlayer_CharacterModel* characterModel = &player->characterModels[index];
    for (uint32_t i = 0; i < program->imageCount; i++) {
        const SCNCutscene_Image* image = &program->images[i];
        bool loaded = image->character != player->sequence.characters[index].idValue || strcmp(characterModel->image, image->name) == 0;
        for (uint32_t l = 0; l < player->lookCount && !loaded; l++)
            loaded = player->looks[l].character == index && strcmp(player->looks[l].image, image->name) == 0;
        if (loaded)
            continue;
        char path[CUTSCENEPLAYER_PATH_SIZE];
        const IPAC_File* packed = NULL;
        const IPAC_FileList* textures = NULL;
        if (!ImageModel(player, image, player->sequence.characters[index].id, mapScript, mapFolder, &player->humanFiles[index], path,
            sizeof(path), &packed, &textures)) {
            Log_Warning("[AUTHView_Open]: No model for the image %s of %s\n", image->name, player->sequence.characters[index].id);
            continue;
        }
        // The one loaded before becomes another model of the character
        if (characterModel->model >= 0) {
            CutscenePlayer_Look* look = &player->looks[player->lookCount++];
            look->character = index;
            look->model = -1;
            SwapLook(player, look);
        }
        snprintf(characterModel->image, sizeof(characterModel->image), "%s", image->name);
        Log_Debug("  %s: %s (image %s of the program)\n", player->sequence.characters[index].id, GetFileName(path), image->name);
        LoadCharacterModel(player, index, info, path, packed, textures);
        if (characterModel->model < 0)
            characterModel->image[0] = '\0';
    }
}

// A character of the cutscene that its script hides, but that the program shows before it, out of the path that is run: the
// furniture, and the persons that the path neither shows nor hides (e.g. AKID, Ryo without his jacket, in the cutscene 21
// of scene/01/jomo: shown by the function that starts the scenes of his room). Not the objects, which can have nothing to
// do in it (e.g. the lightning bolt THN2 of the cutscene 24 of scene/01/op00, which the program never shows)
static bool ShownBefore(const SCNCutscene* program, uint32_t character, bool human) {
    bool shown;
    return SCNCutscene_IsShownFurniture(program, character) || (human && !SCNCutscene_IsProp(program, character) &&
        !SCNCutscene_ShownAt(program, character, UINT32_MAX, &shown));
}

// Whether the program creates the character (ItemModel, CreateCharacter, or one of those of the doors)
static bool HasItem(const SCNCutscene* program, uint32_t character) {
    for (uint32_t i = 0; i < program->imageCount; i++) {
        const SCNCutscene_Image* image = &program->images[i];
        if (image->character == character && (image->item || image->created || image->door))
            return true;
    }
    return false;
}

bool CutsceneModels_LoadCharacters(CutscenePlayer* player) {
    const AUTH_Sequence* sequence = &player->sequence;
    uint32_t imageCount = player->program.imageCount;
    for (uint32_t i = 0; i < sequence->characterCount; i++)
        player->blurCount += CutsceneBlur_Most(&player->program, sequence->characters[i].idValue);
    player->models = calloc(2 * sequence->characterCount + imageCount + player->blurCount + 1, sizeof(CutscenePlayer_Model));
    player->looks = calloc(imageCount + 1, sizeof(CutscenePlayer_Look));
    player->characterModels = calloc(sequence->characterCount + 1, sizeof(CutscenePlayer_CharacterModel));
    // A body, a face, two hands and the copies of a lamp for each character, and the trails
    player->instances = calloc(CUTSCENEMODELS_INSTANCES * sequence->characterCount + player->blurCount + 1, sizeof(MT5Render_Instance));
    player->humanFiles = calloc(sequence->characterCount + 1, sizeof(IPAC_FileList));
    player->faces = calloc(sequence->characterCount + 1, sizeof(CutscenePlayer_Face));
    player->hands = calloc(sequence->characterCount + 1, sizeof(CutscenePlayer_Hands));
    player->cloth = calloc(sequence->characterCount + 1, sizeof(CutscenePlayer_Cloth));
    if (player->models == NULL || player->characterModels == NULL || player->instances == NULL || player->humanFiles == NULL ||
        player->faces == NULL || player->hands == NULL || player->cloth == NULL || player->looks == NULL)
        return false;

    // The characters of the map
    char mapFolder[CUTSCENEPLAYER_PATH_SIZE];
    snprintf(mapFolder, sizeof(mapFolder), "%s", Path_Folder(player->mapinfoPath));
    MAPINFO_File mapinfo;
    CHRT_Script mapScript;
    bool hasMapinfo = FS_FileExists(player->mapinfoPath) && MAPINFO_Load(player->mapinfoPath, &mapinfo);
    bool hasMapScript = hasMapinfo && mapinfo.characters != NULL &&
        CHRT_LoadFromMemory(mapinfo.characters, mapinfo.charactersSize, player->mapinfoPath, &mapScript);

    for (uint32_t i = 0; i < sequence->characterCount; i++) {
        const AUTH_Character* character = &sequence->characters[i];
        CutscenePlayer_CharacterModel* characterModel = &player->characterModels[i];
        characterModel->model = -1;
        characterModel->lamp = -1;
        characterModel->blur = -1;
        characterModel->displayed = true;
        if (!HasMovement(character))
            continue;
        char path[CUTSCENEPLAYER_PATH_SIZE];
        const IPAC_File* packed = NULL;
        const IPAC_FileList* textures = NULL;
        CHRT_Character info = { 0 };
        characterModel->source = FindCharacterModel(player, character->id, hasMapScript ? &mapScript : NULL, mapFolder, &player->humanFiles[i],
            path, sizeof(path), &packed, &textures, &characterModel->human, &info);
        const SCNCutscene_Image* first = SCNCutscene_ImageAt(&player->program, character->idValue, 0);
        // No script declares the characters that the program creates
        if (characterModel->source == NULL && HasItem(&player->program, character->idValue))
            characterModel->source = CUTSCENEMODELS_PROGRAM;
        bool declared = characterModel->source != NULL && strcmp(characterModel->source, CUTSCENEMODELS_PROGRAM) != 0;
        if (characterModel->source != NULL) {
            // A copy of the source is kept: TextFormat reuses its buffers
            char* source = malloc(strlen(characterModel->source) + 1);
            if (source != NULL)
                strcpy(source, characterModel->source);
            characterModel->source = source;
            characterModel->displayed = !info.flags || info.display ||
                ShownBefore(&player->program, character->idValue, characterModel->human);
            characterModel->mirrored = !info.notMirrored;
            characterModel->refBoard = info.refBoard;
            characterModel->unshadowed = info.unshadowed || characterModel->human;
            characterModel->shadow = !info.shadowOff;
            characterModel->shadowKind = info.shadowKind;
            // That of the script, unless the program changes it before the cutscene
            if (first != NULL || !declared)
                LoadImages(player, i, &info, hasMapScript ? &mapScript : NULL, mapFolder);
            if (characterModel->model < 0 && declared) {
                LoadCharacterModel(player, i, &info, path, packed, textures);
                if (characterModel->model >= 0)
                    Log_Debug("  %s: %s (%s)\n", character->id, GetFileName(path), characterModel->source);
            }
            if (info.tailLamp)
                LoadLamp(player, characterModel, character->idValue);
            if (info.blur[0] != '\0')
                LoadBlur(player, characterModel, character, info.blur, mapFolder, &player->humanFiles[i]);
            if (first == NULL && declared)
                LoadImages(player, i, &info, hasMapScript ? &mapScript : NULL, mapFolder);
        }
        if (characterModel->model < 0)
            Log_Warning("[AUTHView_Open]: No model for %s (%s)\n", character->id, characterModel->source != NULL ? "invalid model file" : "not found");
    }
    CutsceneModels_Update(player);
    if (hasMapScript)
        CHRT_Free(&mapScript);
    if (hasMapinfo)
        MAPINFO_Free(&mapinfo);
    return true;
}

static bool IsDeclared(CutscenePlayer* player, uint32_t idValue) {
    for (uint32_t i = 0; i < player->sequence.characterCount; i++) {
        if (player->sequence.characters[i].idValue == idValue)
            return true;
    }
    return false;
}

// The characters placed or attached by the program that the AUTH file doesn't declare, or whose nodes it moves, or that
// it only shows (e.g. the planes SCRT and CVGF in front of Shenhua in seqdataE.bin of ENDAUTH of scene/03/mend), with
// their model and the position and angle of their script. The model that the program gives them before the cutscene
// (CharacterImage) replaces that of their script
bool CutsceneModels_LoadPlaced(CutscenePlayer* player) {
    const SCNCutscene* program = &player->program;
    uint32_t moves = program->placeCount + program->attachCount + program->nodeCount;
    uint32_t calls = moves + program->displayCount;
    if (calls == 0)
        return true;
    player->placed = calloc(calls, sizeof(CutscenePlayer_Placed));
    if (player->placed == NULL)
        return false;
    for (uint32_t i = 0; i < calls; i++) {
        uint32_t idValue = i < program->placeCount ? program->places[i].character :
            i < program->placeCount + program->attachCount ? program->attaches[i - program->placeCount].character :
            i < moves ? program->nodes[i - program->placeCount - program->attachCount].character :
            program->displays[i - moves].character;
        if (i >= moves && (program->displays[i - moves].active || !program->displays[i - moves].on))
            continue;
        bool known = IsDeclared(player, idValue);
        for (uint32_t p = 0; p < player->placedCount && !known; p++)
            known = player->placed[p].idValue == idValue;
        if (!known) {
            CutscenePlayer_Placed* placed = &player->placed[player->placedCount++];
            placed->idValue = idValue;
            memcpy(placed->id, &idValue, 4);
            placed->model = -1;
            placed->shownOnly = i >= moves;
        }
    }
    uint32_t capacity = player->modelCount + player->placedCount + 1;
    CutscenePlayer_Model* models = realloc(player->models, capacity * sizeof(CutscenePlayer_Model));
    if (models != NULL)
        player->models = models;
    // And those of the characters of the cutscene
    MT5Render_Instance* instances = realloc(player->instances, (player->placedCount + 1 + player->blurCount +
        CUTSCENEMODELS_INSTANCES * player->sequence.characterCount) * sizeof(MT5Render_Instance));
    if (instances != NULL)
        player->instances = instances;
    if (models == NULL || instances == NULL)
        return false;
    memset(player->models + player->modelCount, 0, (capacity - player->modelCount) * sizeof(CutscenePlayer_Model));

    char mapFolder[CUTSCENEPLAYER_PATH_SIZE];
    snprintf(mapFolder, sizeof(mapFolder), "%s", Path_Folder(player->mapinfoPath));
    MAPINFO_File mapinfo;
    CHRT_Script mapScript;
    bool hasMapinfo = FS_FileExists(player->mapinfoPath) && MAPINFO_Load(player->mapinfoPath, &mapinfo);
    bool hasMapScript = hasMapinfo && mapinfo.characters != NULL &&
        CHRT_LoadFromMemory(mapinfo.characters, mapinfo.charactersSize, player->mapinfoPath, &mapScript);
    for (uint32_t i = 0; i < player->placedCount; i++) {
        CutscenePlayer_Placed* placed = &player->placed[i];
        char path[CUTSCENEPLAYER_PATH_SIZE];
        const IPAC_File* packed = NULL;
        const IPAC_FileList* textures = NULL;
        CHRT_Character info = { 0 };
        const char* source = ProgramPackageModel(player, placed->idValue, placed->id, &placed->files, path, sizeof(path), &packed,
            &textures, &placed->human, &info);
        if (source == NULL)
            source = FindCharacterModel(player, placed->id, hasMapScript ? &mapScript : NULL, mapFolder, &placed->files, path,
                sizeof(path), &packed, &textures, &placed->human, &info);
        const SCNCutscene_Image* image = SCNCutscene_ImageAt(program, placed->idValue, 0);
        // Of one that the program creates during the cutscene, the first model
        for (uint32_t m = 0; m < program->imageCount && image == NULL; m++) {
            if (program->images[m].character == placed->idValue && (program->images[m].item || program->images[m].created))
                image = &program->images[m];
        }
        // And the doors whose nodes it moves (e.g. dor0 in the cutscene 36 of scene/02/jomo)
        if (source == NULL && image != NULL && !placed->shownOnly &&
            (image->item || image->created || (image->door && SCNCutscene_MovesCharacter(program, placed->idValue))))
            source = CUTSCENEMODELS_PROGRAM;
        if (source == NULL) {
            // The doors that the cutscene doesn't move are drawn with the map
            if (!placed->shownOnly && (image == NULL || !image->door))
                Log_Warning("[AUTHView_Open]: No model for %s, placed by the program (not found)\n", placed->id);
            continue;
        }
        char* copy = malloc(strlen(source) + 1);
        if (copy != NULL)
            strcpy(copy, source);
        placed->source = copy;
        // Its script doesn't say where it is (those of stream/humans only give the model, e.g. the bus BUS_ in
        // scene/03/mfsy), or it is a person, without a motion to pose it
        if (placed->shownOnly && (!info.positioned || placed->human || strncmp(source, "stream/humans/", 14) == 0))
            continue;
        placed->displayed = !info.flags || info.display;
        placed->mirrored = !info.notMirrored;
        placed->refBoard = info.refBoard;
        placed->unshadowed = info.unshadowed || placed->human;
        placed->shadow = !info.shadowOff;
        placed->shadowKind = info.shadowKind;
        memcpy(placed->position, info.position, sizeof(placed->position));
        memcpy(placed->angle, info.angle, sizeof(placed->angle));
        if (image != NULL && !ImageModel(player, image, placed->id, hasMapScript ? &mapScript : NULL, mapFolder, &placed->files, path,
            sizeof(path), &packed, &textures)) {
            Log_Warning("[AUTHView_Open]: No model for the image %s of %s\n", image->name, placed->id);
            if (strcmp(placed->source, CUTSCENEMODELS_PROGRAM) == 0)
                continue;
        }
        placed->model = LoadModelFile(player, placed->idValue, path, packed, textures);
        Log_Debug("  %s: %s (%s), %s by the program\n", placed->id, GetFileName(path), placed->source,
            placed->shownOnly ? "shown" : "placed");
    }
    if (hasMapScript)
        CHRT_Free(&mapScript);
    if (hasMapinfo)
        MAPINFO_Free(&mapinfo);
    return true;
}
