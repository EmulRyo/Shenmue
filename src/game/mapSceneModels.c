// The models of the view of the maps: of the map, of its doors and of the characters of its CHRT scripts, and the
// packages of the characters
#include "core/fileSystem.h"
#include "core/log.h"
#include "core/path.h"
#include "game/mapScene.h"

#define MAPINFOVIEW_PACKAGE      "mpk00" // Base package of the map (PKF/PKS files or their extracted folder)
static bool IsCharacterCommand(const CHRT_Script* script, uint32_t command) {
    return script->commands[command].parent == -1 && CHRT_IsCommand(&script->commands[command], "Character");
}

static uint32_t CountCharacters(const CHRT_Script* script) {
    uint32_t count = 0;
    for (uint32_t c = 0; c < script->commandCount; c++)
        count += IsCharacterCommand(script, c);
    return count;
}

// Appends the characters of a script of scene->scripts, of a package of scene->packages (-1 for the CHRD chunk)
static void AddCharacters(MapScene* scene, uint32_t script, int package) {
    const CHRT_Script* source = &scene->scripts[script];
    MapCharacter* characters = realloc(scene->characters, (scene->characterCount + source->commandCount + 1) * sizeof(MapCharacter));
    if (characters == NULL)
        return;
    scene->characters = characters;
    for (uint32_t c = 0; c < source->commandCount; c++) {
        if (!IsCharacterCommand(source, c))
            continue;
        MapCharacter* character = &characters[scene->characterCount++];
        memset(character, 0, sizeof(*character));
        CHRT_ReadCharacter(source, c, &character->info);
        character->original = character->info;
        character->script = script;
        character->package = package;
        character->model = -1;
        character->shop = -1;
    }
}

// The shutters and the insides of the shops of cycleman.bin (e.g. BS01 and BN01 of the package shuki of scene/01/d000,
// sleeping and without position in its script) at their places, both at the angle of the shop
static void PlaceShops(MapScene* scene, const char* folder) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/cycleman.bin", folder);
    if (!FS_FileExists(path) || !CYCLEMAN_Load(path, &scene->cycleman))
        return;
    for (uint32_t i = 0; i < scene->characterCount; i++) {
        MapCharacter* character = &scene->characters[i];
        for (uint32_t s = 0; s < scene->cycleman.shopCount && character->shop < 0 && !character->info.hasPosition; s++) {
            const CYCLEMAN_Shop* shop = &scene->cycleman.shops[s];
            bool shutter = strcmp(character->info.id, shop->shutter) == 0;
            if (!shutter && (shop->shop[0] == '\0' || strcmp(character->info.id, shop->shop) != 0))
                continue;
            character->shop = (int)s;
            character->shutter = shutter;
            memcpy(character->info.position, shutter ? shop->shutterPosition : shop->shopPosition, sizeof(character->info.position));
            character->info.angle[0] = character->info.angle[2] = 0.0f;
            // The models of the insides are turned already in their vertices: the angle is the one of the shutter
            character->info.angle[1] = shutter ? shop->angle : 0.0f;
            character->info.hasPosition = character->info.positioned = true;
            character->original = character->info;
        }
    }
}

const char* MapSceneModels_PackageName(MapScene* scene, int package) {
    return package >= 0 ? scene->packages[package].name : NULL;
}

Vector3 MapSceneModels_CharacterPosition(const CHRT_Character* character) {
    return (Vector3) { character->position[0], character->position[1], character->position[2] };
}

// Drawn with its model: in the scene, with an image, also the sleeping ones (e.g. the taxi TAXI of scene/01/jd99). The
// arms of Ryo for the close-ups aren't: they are 10 times bigger than the map and wait at the origin of the map or at
// the place of the close-up
static bool IsDisplayed(const CHRT_Character* character) {
    return character->positioned && !character->arm && character->image != NULL;
}

// As the nodes of the models: rotation around X, Y and Z, and translation. The models of the persons have their origin
// at the hips (the motions place them), so they are lifted to stand at their position
static Matrix CharacterTransform(const CHRT_Character* character, const MT5Render_Model* model) {
    return Scene3D_PlaceTransform(character->human ? -MT5Render_Bottom(model) : 0.0f, character->angle, character->position);
}

// Models of the map: MAP.mt5, MAP01.mt5... in the folder, in its subfolders (mpk00, map0...) and in its PKF/PKS files,
// and the packed files of types MAPM and MAPD (loaded hidden), whatever their name (e.g. JYUU.MAPM in the packages of
// op99.afs of scene/01/op00, SOUKO12.MAPD of scene/02/mfsy)
static bool IsMapModel(const MapFile* file) {
    if (!IsFileExtension(file->name, ".mt5"))
        return false;
    if (file->packed != NULL && (strcmp(file->packed->type, "MAPM") == 0 || strcmp(file->packed->type, "MAPD") == 0))
        return true;
    const char* name = GetFileName(file->name);
    if (toupper((unsigned char)name[0]) != 'M' || toupper((unsigned char)name[1]) != 'A' || toupper((unsigned char)name[2]) != 'P')
        return false;
    for (name += 3; isdigit((unsigned char)*name); name++)
        ;
    return *name == '.';
}

// The external textures of the packed files are searched in the files of all the PKF/PKS files (e.g. the MAP.mt5 of
// mpk00.pks uses the textures of mpk00.pkf)
static bool LoadMapModel(const MapFile* file, const IPAC_FileList* packed, MT5Render_Model* model) {
    return file->packed != NULL ? MT5Render_LoadPackedModel(file->packed, packed, model) : MT5Render_LoadModel(file->path, model);
}

static bool LoadMapScript(const MapFile* file, CHRT_Script* script) {
    return file->packed != NULL ? CHRT_LoadFromMemory(file->packed->data, file->packed->size, file->name, script) : CHRT_Load(file->path, script);
}

// Model file (MT5 or CHRM) of a model name of the CHRT scripts, preferably of a package (the variants can have models
// with the same name), of any package if it is NULL. Returns -1 if there is none
static int ModelFile(const MapFile* files, uint32_t count, const char* name, const char* package) {
    char base[64];
    CHRT_ModelBase(name, base, sizeof(base));
    int found = -1;
    for (uint32_t i = 0; i < count; i++) {
        if (IsFileExtension(files[i].name, ".chrt") || !Text_EqualsIgnoreCase(GetFileNameWithoutExt(files[i].name), base))
            continue;
        if (package == NULL || Text_EqualsIgnoreCase(files[i].package, package))
            return (int)i;
        if (found < 0)
            found = (int)i;
    }
    return found;
}

// The files of the models of the doors: those of the map, or of the map whose door table it takes (see BorrowDoors)
typedef struct {
    const MapFile*          files;
    uint32_t                count;
    int*                    fileModels;     // Model of each file, -1 if not loaded
    const IPAC_FileList*    packed;
    const CHRT_Script*      scripts;        // The CHRD chunk and the CHRT files of the map
    uint32_t                scriptCount;
} DoorFiles;

// Model file of the model of a door: the file with its name, or the file of the DefImage with its name in the CHRT
// scripts of the map (the CHRD chunk and the CHRT files, e.g. mpk00/CHARA.chrt). Returns -1 if there is none
static int DoorModelFile(const DoorFiles* doorFiles, const char* name) {
    int file = ModelFile(doorFiles->files, doorFiles->count, name, NULL);
    for (uint32_t i = 0; file < 0 && i < doorFiles->scriptCount; i++) {
        const char* image = CHRT_ImageFile(&doorFiles->scripts[i], name);
        if (image != NULL)
            file = ModelFile(doorFiles->files, doorFiles->count, image, NULL);
    }
    return file;
}

// Model name of the image of a character: the file of the DefImage with its name in its script or in the other scripts
// of the map, or the name itself (some names are defined in other files, and they are usually the name of the model
// file)
static const char* CharacterModelName(MapScene* scene, const MapCharacter* character) {
    const char* name = character->info.image;
    const char* image = CHRT_ImageFile(&scene->scripts[character->script], name);
    for (uint32_t i = 0; image == NULL && i < scene->scriptCount; i++)
        image = CHRT_ImageFile(&scene->scripts[i], name);
    return image != NULL ? image : name;
}

// Model of a file, loaded the first time. Returns -1 if it can't be loaded
static int FileModel(MapScene* scene, const MapFile* files, int f, int* fileModels, const IPAC_FileList* packed) {
    if (fileModels[f] < 0 && LoadMapModel(&files[f], packed, &scene->models[scene->modelCount]))
        fileModels[f] = (int)scene->modelCount++;
    return fileModels[f];
}

static void AddInstance(MapScene* scene, uint32_t model, Matrix transform, bool unshadowed) {
    MT5Render_Model* instanced = &scene->models[model];
    scene->instances[scene->instanceCount++] = (MT5Render_Instance) { instanced, transform,
        Vector3Transform(instanced->mesh.center, transform), .unshadowed = unshadowed };
}

// In the bounding sphere of a model of the map, or true if there is none. Some characters wait outside the map at
// positions below CHRT_OFF_SCENE, e.g. (300, 0, 0)
static bool InMapModels(MapScene* scene, Vector3 position) {
    for (uint32_t i = 0; i < scene->mapModelCount; i++) {
        const MT5Mesh* mesh = &scene->models[i].mesh;
        if (Vector3Distance(position, mesh->center) <= mesh->radius)
            return true;
    }
    return scene->mapModelCount == 0;
}

// A model of the folder of the scene, loaded or not
typedef struct {
    char    name[64];   // Without prefixes and extension
    int     model;      // -1 if it can't be loaded
} SceneModel;

// Model of a model name in the folder of the scene of the map (e.g. scene/01/model/chara/ykb_m.mt5, Ryo, for
// scene/01/d000, and scene/01/model/chara/c85n310g.mt5, the taxi, for scene/01/jd99), loaded the first time, for the
// characters whose model isn't in the map. Returns -1 if there is none or it can't be loaded
static int FolderSceneModel(MapScene* scene, const char* folder, const char* name, SceneModel* sceneModels, uint32_t* sceneModelCount) {
    char base[64];
    CHRT_ModelBase(name, base, sizeof(base));
    for (uint32_t i = 0; i < *sceneModelCount; i++) {
        if (Text_EqualsIgnoreCase(sceneModels[i].name, base))
            return sceneModels[i].model;
    }
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s/%s.mt5", GetPrevDirectoryPath(folder), MAPFILES_SCENE_MODELS, TextToLower(base));
    SceneModel* added = &sceneModels[(*sceneModelCount)++];
    snprintf(added->name, sizeof(added->name), "%s", base);
    added->model = FS_FileExists(path) && MT5Render_LoadModel(path, &scene->models[scene->modelCount]) ? (int)scene->modelCount++ : -1;
    return added->model;
}

// A character is shown if its package is (the CHRD chunk always is) and no character shown before has its ID: the
// first shown package with an ID wins. The instances of the characters are those of the shown ones with their model
bool MapSceneModels_HasInstance(MapScene* scene, uint32_t character, bool* leftToCutscene) {
    const MapCharacter* c = &scene->characters[character];
    *leftToCutscene = false;
    if (c->model < 0)
        return false;
    if (c->shown && MapScene_Visible(scene, MAPSCENE_CHARACTER, (int32_t)character))
        return true;
    // A package that the program loads, hidden as a variant of another one or not loaded at the date
    const MapPackage* package = c->package >= 0 ? &scene->packages[c->package] : NULL;
    *leftToCutscene = scene->visibleHidesDate && package != NULL && package->byProgram &&
        (!package->shown || MapSceneDate_IsPackageUnloaded(scene, character));
    return *leftToCutscene;
}

bool MapScene_HasCharacter(const MapScene* scene, const char* id) {
    for (uint32_t i = 0; scene != NULL && i < scene->characterCount; i++) {
        if (scene->characters[i].model >= 0 && strcmp(scene->characters[i].info.id, id) == 0)
            return true;
    }
    return false;
}

void MapSceneModels_ShowCharacters(MapScene* scene) {
    scene->instanceCount = scene->characterInstances;
    scene->modelledCharacters = 0;
    for (uint32_t i = 0; i < scene->characterCount; i++) {
        MapCharacter* character = &scene->characters[i];
        character->shown = character->package < 0 || scene->packages[character->package].shown;
        for (uint32_t c = 0; c < i && character->shown; c++) {
            const MapCharacter* previous = &scene->characters[c];
            character->shown = !previous->shown || previous->script == character->script || strcmp(previous->info.id, character->info.id) != 0;
        }
        bool leftToCutscene;
        if (MapSceneModels_HasInstance(scene, i, &leftToCutscene)) {
            AddInstance(scene, (uint32_t)character->model, CharacterTransform(&character->info, &scene->models[character->model]),
                character->info.human || character->info.unshadowed);
            scene->modelledCharacters += !leftToCutscene;
        }
    }
}

// As the nodes of the models: scale, rotation and translation
Matrix MapSceneModels_DoorTransform(const MAPINFO_Door* door) {
    Matrix transform = MatrixMultiply(MatrixScale(door->scale[0], door->scale[1], door->scale[2]), MatrixRotateY(door->angle * DEG2RAD));
    return MatrixMultiply(transform, MatrixTranslate(door->position[0], door->position[1], door->position[2]));
}

// Whether the game loads a MAP model of the folder of the map: with the chunk MAPT it loads the packages MPKnn instead
// (the MAP.MT5 of scene/02/mfsy differs from that of MPK00); else, without the chunk MAPE (a table of the models), it
// loads MAP.MT5 in the slot 0 and MAP01.MT5 to MAPnn.MT5 in the slots 1 to nn, nn being the value of the chunk MAPR (at
// most 31), none with a negative MAPR (scene/0N/jhd0, whose program loads them from its package JHD0). True if not known:
// with MAPE, or without MAPR
static bool IsLoadedMapModel(MapScene* scene, const MapFile* file, int slot) {
    const MAPINFO_File* mapinfo = &scene->file;
    uint32_t count;
    if (file->package[0] != '\0' || slot < 0 || MAPINFO_FindChunk(mapinfo, "MAPE") != NULL)
        return true;
    if (MAPINFO_FindChunk(mapinfo, "MAPT") != NULL)
        return false;
    if (!MAPINFO_ChunkValue(mapinfo, "MAPR", &count))
        return true;
    return (int32_t)count >= 0 && slot <= ((int32_t)count < 31 ? (int32_t)count : 31);
}

// The instances of the models of the map, of the doors at their placements and of the shown characters in the map. The
// characters whose model isn't in the map are drawn with the model of the folder of the scene
static void PlaceModels(MapScene* scene, const char* folder, const MapFile* files, uint32_t count, int* fileModels, const IPAC_FileList* packed,
    const DoorFiles* doorFiles) {
    const MAPINFO_File* file = &scene->file;
    for (uint32_t i = 0; i < count; i++) {
        if (IsMapModel(&files[i]) && FileModel(scene, files, (int)i, fileModels, packed) >= 0) {
            snprintf(scene->mapModelNames[scene->instanceCount], MAPSCENE_LABEL_SIZE, "%s%s%s", files[i].name,
                files[i].package[0] != '\0' ? "  " : "", files[i].package);
            scene->mapModelSlots[scene->instanceCount] = SCNDisplay_SlotOfFile(files[i].name);
            scene->mapModelUnloaded[scene->instanceCount] = !IsLoadedMapModel(scene, &files[i], scene->mapModelSlots[scene->instanceCount]);
            scene->mapModelHidden[scene->instanceCount] = files[i].packed != NULL && strcmp(files[i].packed->type, "MAPD") == 0;
            snprintf(scene->mapModelPackages[scene->instanceCount], IPAC_FILENAME_SIZE, "%s", files[i].package);
            snprintf(scene->mapModelFiles[scene->instanceCount], SCNMAP_NAME_SIZE, "%s",
                TextToUpper(GetFileNameWithoutExt(files[i].name)));
            AddInstance(scene, (uint32_t)fileModels[i], MatrixIdentity(), false);
        }
    }
    scene->mapModelCount = scene->modelCount;

    for (uint32_t i = 0; i < file->doorCount; i++) {
        const MAPINFO_Door* door = &file->doors[i];
        scene->doorInstances[i] = -1;
        int f = DoorModelFile(doorFiles, door->model);
        if (f < 0) {
            scene->doorErrors[i] = "no model file";
            continue;
        }
        if (FileModel(scene, doorFiles->files, f, doorFiles->fileModels, doorFiles->packed) < 0) {
            scene->doorErrors[i] = "invalid model file";
            continue;
        }
        scene->doorInstances[i] = (int32_t)scene->instanceCount;
        AddInstance(scene, (uint32_t)doorFiles->fileModels[f], MapSceneModels_DoorTransform(door), false);
        scene->loadedDoors++;
    }

    scene->characterInstances = scene->instanceCount;
    SceneModel* sceneModels = calloc(scene->characterCount + 1, sizeof(SceneModel));
    uint32_t sceneModelCount = 0;
    for (uint32_t i = 0; i < scene->characterCount && sceneModels != NULL; i++) {
        MapCharacter* character = &scene->characters[i];
        if (!IsDisplayed(&character->info) || !InMapModels(scene, MapSceneModels_CharacterPosition(&character->info)))
            continue;
        const char* name = CharacterModelName(scene, character);
        int f = ModelFile(files, count, name, MapSceneModels_PackageName(scene, character->package));
        int model = f >= 0 ? FileModel(scene, files, f, fileModels, packed) : FolderSceneModel(scene, folder, name, sceneModels, &sceneModelCount);
        if (model < 0)
            character->error = f < 0 ? "no model file" : "invalid model file";
        character->model = model;
    }
    free(sceneModels);
    MapSceneModels_ShowCharacters(scene);
}

// The base package first, then those with more characters
static int ComparePackages(const void* a, const void* b) {
    const MapPackage* first = a;
    const MapPackage* second = b;
    bool firstBase = Text_EqualsIgnoreCase(first->name, MAPINFOVIEW_PACKAGE), secondBase = Text_EqualsIgnoreCase(second->name, MAPINFOVIEW_PACKAGE);
    if (firstBase != secondBase)
        return firstBase ? -1 : 1;
    if (first->characterCount != second->characterCount)
        return first->characterCount > second->characterCount ? -1 : 1;
    return strcmp(first->name, second->name);
}

static bool ShareCharacter(MapScene* scene, int package, int other) {
    for (uint32_t i = 0; i < scene->characterCount; i++) {
        if (scene->characters[i].package != package)
            continue;
        for (uint32_t j = 0; j < scene->characterCount; j++) {
            if (scene->characters[j].package == other && strcmp(scene->characters[i].info.id, scene->characters[j].info.id) == 0)
                return true;
        }
    }
    return false;
}

// The scripts of the map: the CHRD chunk, then the CHRT files of the packages (CHARA.chrt), with their characters
static void LoadScripts(MapScene* scene, const MapFile* files, uint32_t count) {
    const MAPINFO_File* file = &scene->file;
    if (file->characters != NULL &&
        CHRT_LoadFromMemory(file->characters, file->charactersSize, scene->filename, &scene->scripts[scene->scriptCount]))
        AddCharacters(scene, scene->scriptCount++, -1);
    scene->packages = calloc(count + 1, sizeof(MapPackage));
    if (scene->packages == NULL)
        return;
    for (uint32_t i = 0; i < count; i++) {
        if (!IsFileExtension(files[i].name, ".chrt") || !LoadMapScript(&files[i], &scene->scripts[scene->scriptCount]))
            continue;
        MapPackage* package = &scene->packages[scene->packageCount++];
        package->script = scene->scriptCount++;
        snprintf(package->name, sizeof(package->name), "%s", files[i].package[0] != '\0' ? files[i].package : GetFileNameWithoutExt(files[i].name));
        package->characterCount = CountCharacters(&scene->scripts[package->script]);
    }
    qsort(scene->packages, scene->packageCount, sizeof(MapPackage), ComparePackages);
    for (uint32_t p = 0; p < scene->packageCount; p++)
        AddCharacters(scene, scene->packages[p].script, (int)p);
    for (uint32_t p = 0; p < scene->packageCount; p++) {
        MapPackage* package = &scene->packages[p];
        package->variantOf = -1;
        for (uint32_t q = 0; q < p && package->variantOf < 0; q++) {
            if (ShareCharacter(scene, (int)p, (int)q))
                package->variantOf = (int)q;
        }
        package->shown = package->variantOf < 0;
        package->expanded = false;
    }
}

// The map whose door table a map without one takes: another map of its scene folder that is the same map in the
// database of the maps (same name and area, e.g. scene/01/dnoz and scene/01/jd00, Sakuragaoka, whose map models are the
// same: the doorways of dnoz are empty without the doors of jd00), the only one with a door table. Loads its mapinfo.bin
// in scene->doorMap. Returns false if there is none, or more than one
static bool FindDoorMap(MapScene* scene, const char* folder, char* doorFolder, size_t size) {
    const GameDB_Map* map = GameDB_MapOfFile(scene->filename);
    if (map == NULL || map->name[0] == '\0' || map->area[0] == '\0')
        return false;
    FilePathList paths = FS_ListFiles(GetPrevDirectoryPath(folder));
    uint32_t found = 0;
    for (uint32_t i = 0; i < paths.count; i++) {
        char path[1024];
        snprintf(path, sizeof(path), "%s/mapinfo.bin", paths.paths[i]);
        const GameDB_Map* other = FS_DirectoryExists(paths.paths[i]) && !Path_Equals(paths.paths[i], folder) && FS_FileExists(path) ?
            GameDB_MapOfFile(path) : NULL;
        if (other == NULL || other == map || strcmp(other->name, map->name) != 0 || strcmp(other->area, map->area) != 0)
            continue;
        MAPINFO_File candidate;
        if (!MAPINFO_Load(path, &candidate))
            continue;
        if (candidate.doorCount > 0 && found++ == 0) {
            scene->doorMap = candidate;
            snprintf(doorFolder, size, "%s", paths.paths[i]);
        } else
            MAPINFO_Free(&candidate);
    }
    FS_FreeList(paths);
    if (found != 1 && found > 0)
        MAPINFO_Free(&scene->doorMap);
    return found == 1;
}

// The scripts of the door map, for the DefImage of its door models: its CHRD chunk and its CHRT files
static uint32_t LoadDoorScripts(MapScene* scene, const MapFiles* files, CHRT_Script* scripts) {
    uint32_t count = 0;
    const MAPINFO_File* file = &scene->doorMap;
    if (file->characters != NULL && CHRT_LoadFromMemory(file->characters, file->charactersSize, "CHRD", &scripts[count]))
        count++;
    for (uint32_t i = 0; i < files->count; i++) {
        if (IsFileExtension(files->files[i].name, ".chrt") && LoadMapScript(&files->files[i], &scripts[count]))
            count++;
    }
    return count;
}

// A map without door table whose folder has only MAP models (e.g. scene/01/dnoz, a copy of the map of scene/01/jd00 for
// its cutscenes) takes the doors of the same map in another folder (FindDoorMap), with the models of its folder. The
// maps with other models have theirs, their doors included (e.g. the doors placed as characters of scene/01/toki and
// scene/02/gmct). Fills the files of the models of the doors and returns true if it takes them; the files and the
// scripts are freed by the caller
static bool BorrowDoors(MapScene* scene, const char* folder, const DoorFiles* own, MapFiles* doorMapFiles, DoorFiles* doorFiles) {
    char doorFolder[1024];
    if (scene->file.doorCount > 0)
        return false;
    for (uint32_t i = 0; i < own->count; i++) {
        if (!IsFileExtension(own->files[i].name, ".chrt") && !IsMapModel(&own->files[i]))
            return false;
    }
    if (!FindDoorMap(scene, folder, doorFolder, sizeof(doorFolder)))
        return false;
    const MAPINFO_File* doorMap = &scene->doorMap;
    bool ok = MapFiles_Load(doorFolder, ".mt5;.chrm;.chrt", doorMapFiles);
    CHRT_Script* scripts = ok ? calloc(doorMapFiles->count + 2, sizeof(CHRT_Script)) : NULL;
    MAPINFO_Door* doors = ok ? malloc((doorMap->doorCount + 1) * sizeof(MAPINFO_Door)) : NULL;
    int* fileModels = ok ? malloc((doorMapFiles->count + 1) * sizeof(int)) : NULL;
    if (scripts != NULL && doors != NULL && fileModels != NULL) {
        *doorFiles = (DoorFiles) { doorMapFiles->files, doorMapFiles->count, fileModels, &doorMapFiles->packed, scripts,
            LoadDoorScripts(scene, doorMapFiles, scripts) };
        for (uint32_t i = 0; i < doorMapFiles->count; i++)
            fileModels[i] = -1;
    }
    else
        ok = false;
    if (ok) {
        memcpy(doors, doorMap->doors, doorMap->doorCount * sizeof(MAPINFO_Door));
        // The records are those of the program of the other map
        for (uint32_t i = 0; i < doorMap->doorCount; i++)
            doors[i].record = -1;
        free(scene->file.doors);
        scene->file.doors = doors;
        scene->file.doorCount = doorMap->doorCount;
        // e.g. "scene/01/jd00"
        char parent[1024];
        snprintf(parent, sizeof(parent), "%s", doorFolder);
        Path_ToSlashes(parent);
        char name[64];
        snprintf(name, sizeof(name), "%s", Path_LastComponent(parent));
        Path_ToParent(parent);
        snprintf(scene->doorSource, sizeof(scene->doorSource), "scene/%s/%s", Path_LastComponent(parent), name);
        Log_Info("[MAPINFOView]: %u doors of %s, which is the same map\n", scene->file.doorCount, scene->doorSource);
        return true;
    }
    for (uint32_t i = 0; scripts != NULL && i < doorMapFiles->count + 2; i++)
        CHRT_Free(&scripts[i]);
    free(scripts);
    free(doors);
    free(fileModels);
    MapFiles_Free(doorMapFiles);
    MAPINFO_Free(&scene->doorMap);
    return false;
}

// The scripts, the models of the map, the models of the doors at their placements and the models of the characters,
// from the MT5, CHRM and CHRT files of the map (see mapFiles.h). Each file is loaded once
void MapSceneModels_Load(MapScene* scene, const char* folder) {
    const MAPINFO_File* file = &scene->file;
    MapFiles mapFiles;
    if (!MapFiles_Load(folder, ".mt5;.chrm;.chrt", &mapFiles))
        return;
    const MapFile* files = mapFiles.files;
    uint32_t count = mapFiles.count;
    int* fileModels = malloc((count + 1) * sizeof(int)); // Model of each file, -1 if not loaded
    scene->scripts = calloc(count + 2, sizeof(CHRT_Script));
    scene->mapModelNames = calloc(count + 1, sizeof(*scene->mapModelNames));
    scene->mapModelSlots = calloc(count + 1, sizeof(int));
    scene->mapModelPackages = calloc(count + 1, sizeof(*scene->mapModelPackages));
    scene->mapModelFiles = calloc(count + 1, sizeof(*scene->mapModelFiles));
    scene->mapModelVariants = calloc(count + 1, sizeof(bool));
    scene->mapModelUnloaded = calloc(count + 1, sizeof(bool));
    scene->mapModelHidden = calloc(count + 1, sizeof(bool));
    MapFiles doorMapFiles = { 0 };
    DoorFiles doorFiles = { 0 };
    bool borrowed = false;
    if (fileModels != NULL && scene->scripts != NULL && scene->mapModelNames != NULL && scene->mapModelSlots != NULL &&
        scene->mapModelPackages != NULL && scene->mapModelFiles != NULL && scene->mapModelVariants != NULL &&
        scene->mapModelUnloaded != NULL && scene->mapModelHidden != NULL) {
        for (uint32_t i = 0; i < count; i++)
            fileModels[i] = -1;

        LoadScripts(scene, files, count);
        PlaceShops(scene, folder);
        DoorFiles own = { files, count, fileModels, &mapFiles.packed, scene->scripts, scene->scriptCount };
        borrowed = BorrowDoors(scene, folder, &own, &doorMapFiles, &doorFiles);
        if (!borrowed)
            doorFiles = own;
        scene->doorErrors = calloc(file->doorCount + 1, sizeof(const char*));
        scene->doorInstances = calloc(file->doorCount + 1, sizeof(int32_t));
        // The models of the files (and of those of the door map), and of the folder of the scene for the characters
        uint32_t modelCount = count + (borrowed ? doorFiles.count : 0) + scene->characterCount + 1;
        scene->models = calloc(modelCount, sizeof(MT5Render_Model));
        scene->instances = calloc(count + file->doorCount + scene->characterCount + 1, sizeof(MT5Render_Instance));
        scene->visibleInstances = calloc(count + file->doorCount + scene->characterCount + 1, sizeof(MT5Render_Instance));
        scene->renderLights = calloc(file->lightCount + 1, sizeof(MT5Render_Light));
        scene->characterLighting = calloc(scene->characterCount + 1, sizeof(MT5Render_Lighting));
        if (scene->models != NULL && scene->instances != NULL && scene->visibleInstances != NULL && scene->doorErrors != NULL &&
            scene->doorInstances != NULL)
            PlaceModels(scene, folder, files, count, fileModels, &mapFiles.packed, &doorFiles);
    }
    if (borrowed) {
        for (uint32_t i = 0; i < doorFiles.scriptCount; i++)
            CHRT_Free((CHRT_Script*)&doorFiles.scripts[i]);
        free((void*)doorFiles.scripts);
        free(doorFiles.fileModels);
        MapFiles_Free(&doorMapFiles);
    }
    free(fileModels);
    MapFiles_Free(&mapFiles);
}

bool MapScene_Load(MapScene* scene, const char* filepath, const MAPINFO_File* file, MapScene_Options* options) {
    memset(scene, 0, sizeof(*scene));
    scene->options = options;
    scene->file = *file;
    snprintf(scene->filename, sizeof(scene->filename), "%s", filepath);
    MT5Render_Init(&scene->render);
    char folder[1024];
    snprintf(folder, sizeof(folder), "%s", GetDirectoryPath(filepath));
    double start = GetTime();
    MapSceneModels_Load(scene, folder);
    double models = GetTime();
    // After the models: a map without door table can take the doors of another one
    scene->originalDoors = malloc((scene->file.doorCount + 1) * sizeof(MAPINFO_Door));
    scene->originalLights = malloc((file->lightCount + 1) * sizeof(MAPINFO_Light));
    if (scene->originalDoors != NULL && scene->originalLights != NULL) {
        memcpy(scene->originalDoors, scene->file.doors, scene->file.doorCount * sizeof(MAPINFO_Door));
        memcpy(scene->originalLights, file->lights, file->lightCount * sizeof(MAPINFO_Light));
    }
    // What the program does with the map, if it has one
    scene->session = MapProgram_OpenSession(filepath);
    if (scene->session != NULL)
        scene->program = scene->session->data;
    if (!MapProgram_ReadSlotCutscenes(filepath, &scene->program, &scene->slotCutscenes)) {
        MapScene_Free(scene);
        return false;
    }
    SCNSky_Find(&scene->file, &scene->program, &scene->sky);
    // The models of the map at the date of the game, if its program can be emulated
    scene->hasDate = MapDate_Open(scene->session);
    MapSceneDate_FindVariants(scene);
    MapSceneDate_Init(scene);
    if (scene->originalDoors == NULL || scene->originalLights == NULL) {
        MapScene_Free(scene);
        return false;
    }
    Log_Info("[Timing]: map: models %.0f ms, program %.0f ms\n", (models - start) * 1000.0, (GetTime() - models) * 1000.0);
    return true;
}

void MapScene_Free(MapScene* scene) {
    for (uint32_t i = 0; i < scene->modelCount; i++)
        MT5Render_FreeModel(&scene->models[i]);
    free(scene->models);
    free(scene->instances);
    free(scene->visibleInstances);
    free(scene->renderLights);
    free(scene->characterLighting);
    free(scene->doorInstances);
    free(scene->mapModelNames);
    free(scene->mapModelSlots);
    free(scene->mapModelPackages);
    free(scene->mapModelFiles);
    free(scene->mapModelVariants);
    free(scene->mapModelUnloaded);
    free(scene->mapModelHidden);
    free((void*)scene->doorErrors);
    free(scene->originalDoors);
    free(scene->originalLights);
    MT5Render_Free(&scene->render);
    free(scene->characters);
    CYCLEMAN_Free(&scene->cycleman);
    free(scene->packages);
    for (uint32_t i = 0; i < scene->scriptCount; i++)
        CHRT_Free(&scene->scripts[i]);
    free(scene->scripts);
    free(scene->cutscenes);
    SD_FreeData(&scene->slotCutscenes);
    free(scene->sequences);
    free(scene->sequenceFound);
    free(scene->flags);
    MapDate_Close();
    MapProgram_CloseSession(scene->session);
    MAPINFO_Free(&scene->file);
    MAPINFO_Free(&scene->doorMap);
    memset(scene, 0, sizeof(*scene));
}
