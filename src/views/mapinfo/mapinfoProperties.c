// The properties of the selected item of the view of the maps
#include "views/mapinfo/mapinfoViewInternal.h"

// The calls that read it and those that set it, with the values set
static void FlagProperties(Properties* properties, uint32_t index) {
    int32_t key = g_map.scene.flags[index];
    bool byte = key >= SD_FLAGS;
    Properties_Text(properties, "Kind", byte ? "byte value of the game (0x0C225B68 in 1ST_READ.BIN)" :
        "flag of the game (bits at 0x0C225AE8 in 1ST_READ.BIN)");
    Properties_Int(properties, "Number", byte ? key - SD_FLAGS : key);
    Properties_Text(properties, "Read by the program", MAPINFOItems_ProgramCalls(byte ? SD_BYTE_READ : SD_FLAG_READ, byte ? key - SD_FLAGS : key, NULL));
    Properties_Text(properties, "Set by the program", MAPINFOItems_ProgramCalls(byte ? SD_BYTE_SET : SD_FLAG_SET, byte ? key - SD_FLAGS : key, NULL));
    // The different values set, each one once (SD_UNKNOWN for those that aren't constant)
    int32_t values[8];
    uint32_t valueCount = 0;
    for (uint32_t i = 0; i < g_map.scene.program.count; i++) {
        const SD_Reference* reference = &g_map.scene.program.references[i];
        if ((reference->kind != SD_FLAG_SET && reference->kind != SD_BYTE_SET) || MAPINFOItems_FlagKey(reference) != key)
            continue;
        bool found = false;
        for (uint32_t v = 0; v < valueCount && !found; v++)
            found = values[v] == reference->value;
        if (!found && valueCount < 8)
            values[valueCount++] = reference->value;
    }
    char text[MAPSCENE_LABEL_SIZE] = "";
    int length = 0;
    for (uint32_t v = 0; v < valueCount && length < (int)sizeof(text); v++)
        length += snprintf(text + length, sizeof(text) - length, v > 0 ? ", %s" : "%s",
            values[v] == SD_UNKNOWN ? "computed" : TextFormat("%d", values[v]));
    if (valueCount > 0)
        Properties_Text(properties, "Values set", text);
}

static const char* g_cameraCurves[AUTH_CAMERA_CURVES] = { "X", "Y", "Z", "Target X", "Target Y", "Target Z", "Roll", "Field of view" };

// A model of the map: its slot and package, and what the program does with it at the date
static void MapModelProperties(Properties* properties, uint32_t index) {
    bool loaded;
    int slot = MapSceneDate_ModelSlot(&g_map.scene, index, &loaded);
    const char* package = g_map.scene.mapModelPackages != NULL ? g_map.scene.mapModelPackages[index] : "";
    if (slot >= 0)
        Properties_Int(properties, "Slot", slot);
    Properties_Text(properties, "Package", package[0] != '\0' ? package : "none");
    if (g_map.scene.mapModelUnloaded != NULL && g_map.scene.mapModelUnloaded[index]) {
        uint32_t count = 0;
        MAPINFO_ChunkValue(&g_map.scene.file, "MAPR", &count);
        Properties_Text(properties, "Loaded by the game", TextFormat("no: MAPR is %d", (int32_t)count));
    }
    if (g_map.scene.hasDate && g_mapOptions.scene.date)
        Properties_Text(properties, "At the date", MapSceneDate_MapModelText(&g_map.scene, index));
    float translation[3], angle;
    if (SCNMap_SlotPlace(MapSceneDate_MapState(&g_map.scene, false), slot, translation, &angle)) {
        Properties_Text(properties, "Moved by", TextFormat("%.3f, %.3f, %.3f", translation[0], translation[1],
            translation[2]));
        if (angle != 0.0f)
            Properties_Float(properties, "Turned by", angle * RAD2DEG);
    }
    Properties_Section(properties, "Model");
}

// The chunks of the file, when nothing is selected
static void FileProperties(Properties* properties) {
    const MAPINFO_File* file = &g_map.scene.file;
    const GameDB_Map* map = GameDB_MapOfFile(g_map.scene.filename);
    Properties_Note(properties, "Select an item of the tree");
    if (map != NULL) {
        Properties_Text(properties, "Map", map->name);
        if (map->area[0] != '\0')
            Properties_Text(properties, "Area", map->area);
    }
    MapSceneDate_Properties(properties);
    Properties_Section(properties, TextFormat("%u chunks", file->chunkCount));
    for (uint32_t i = 0; i < file->chunkCount; i++)
        Properties_Text(properties, file->chunks[i].id, TextFormat("0x%X bytes at 0x%X", file->chunks[i].size, file->chunks[i].offset));
}

static void CameraProperties(Properties* properties, uint32_t index) {
    const MAPINFO_Camera* camera = &g_map.scene.file.cameras[index];
    float values[AUTH_CAMERA_CURVES];
    MAPINFOView_MapCameraValues(camera, values);
    Properties_Text(properties, "ID", camera->id);
    Properties_Hex(properties, "Flags", camera->flags);
    Properties_Bool(properties, "From the current camera", (camera->flags & MAPINFO_CAMERA_FROM_CURRENT) != 0);
    Properties_Bool(properties, "Relative", (camera->flags & MAPINFO_CAMERA_RELATIVE) != 0);
    if (g_map.scene.program.count > 0 && MAPINFOItems_CameraNumber(camera->id) >= 0) {
        Properties_Text(properties, "Shown by the program", MAPINFOItems_ProgramCalls(SD_CAMERA, MAPINFOItems_CameraNumber(camera->id), NULL));
        const char* characters = MAPINFOItems_CameraCharacters(MAPINFOItems_CameraNumber(camera->id));
        if (characters[0] != '\0')
            Properties_Text(properties, "With the characters", characters);
    }
    Properties_Int(properties, "Keys", MAPINFOView_CameraKeys(camera));
    Properties_Text(properties, "Duration", TextFormat("%.2f s", MAPINFOView_CameraDuration(camera)));
    Properties_Section(properties, "Now");
    Properties_Vector(properties, "Position", &values[AUTH_CAMERA_X], 3);
    Properties_Vector(properties, "Target", &values[AUTH_CAMERA_TARGET_X], 3);
    Properties_Float(properties, "Roll", values[AUTH_CAMERA_ROLL]);
    Properties_Float(properties, "Field of view", values[AUTH_CAMERA_FOV]);
    Properties_Section(properties, "Keys of the curves");
    for (int c = 0; c < AUTH_CAMERA_CURVES; c++)
        Properties_Int(properties, g_cameraCurves[c], camera->curves[c].count);
}

// Its color, intensity, position, direction and angle can be edited
static void LightProperties(Properties* properties, uint32_t index) {
    MAPINFO_Light* light = &g_map.scene.file.lights[index];
    const MAPINFO_Light* original = &g_map.scene.originalLights[index];
    Properties_Int(properties, "Group", light->group);
    Properties_Int(properties, "ID", light->id);
    Properties_Hex(properties, "Flags", light->flags);
    Properties_Text(properties, "Switched on", light->on ? "yes" : "no");
    Properties_EditVector(properties, "Color", light->color, original->color, 3, 0.005f);
    Properties_EditFloat(properties, "Intensity", &light->intensity, &original->intensity, 0.01f);
    Properties_EditFloat(properties, "Range", &light->range, &original->range, 0.05f);
    Properties_EditFloat(properties, "Full part", &light->full, &original->full, 0.01f);
    Properties_EditVector(properties, "Position", light->position, original->position, 3, 0.01f);
    Properties_EditVector(properties, "Direction", light->direction, original->direction, 3, 0.01f);
    Properties_EditFloat(properties, "Angle", &light->angle, &original->angle, 0.5f);
}

// The fields of the prefix that the group of the shape has, then its points
static void ShapeProperties(Properties* properties, uint32_t index) {
    const MAPINFO_Shape* shape = &g_map.scene.file.shapes[index];
    Properties_Text(properties, "Group", TextFormat("%s (%s)", g_mapLayerNames[LAYER_GROUPS + shape->group],
        MAPINFO_GroupName(shape->group)));
    Properties_Text(properties, "Type", MAPINFOItems_ShapeType(shape));
    Properties_Int(properties, "Block", shape->block);
    if (shape->group == MAPINFO_GROUP_COLI)
        Properties_Int(properties, "Collision type", shape->value);
    else if (shape->group == MAPINFO_GROUP_EVNT || shape->group == MAPINFO_GROUP_SOND)
        Properties_Int(properties, "Value", shape->value);
    else if (shape->group == MAPINFO_GROUP_PROP) {
        Properties_Text(properties, "Property", shape->property);
        Properties_Hex(properties, "First word", shape->value);
    }
    if (shape->group == MAPINFO_GROUP_HGHT)
        Properties_Float(properties, "Height", shape->height);
    if (shape->group == MAPINFO_GROUP_UNDU)
        Properties_Vector(properties, "Heights", shape->heights, 4);
    Vector3 center = MAPINFOItems_ShapeCenter(shape);
    Properties_Vector(properties, "Center", (const float[]) { center.x, center.y, center.z }, 3);
    Properties_Section(properties, TextFormat("%u values", shape->valueCount));
    // Circles: radius, x, z; rectangles: x, z of the center and the half axes; the others: x, z of each point
    for (uint32_t v = 0; v < shape->valueCount; v++)
        Properties_Float(properties, TextFormat("%u", v), shape->values[v]);
}

// Its placement can be edited
static void DoorProperties(Properties* properties, uint32_t index) {
    MAPINFO_Door* door = &g_map.scene.file.doors[index];
    const MAPINFO_Door* original = &g_map.scene.originalDoors[index];
    const char* error = g_map.scene.doorErrors != NULL ? g_map.scene.doorErrors[index] : NULL;
    Properties_Text(properties, "Model", door->model);
    Properties_Text(properties, "Type", door->type == MAPINFO_DOOR_DOOR ? "door" : door->type == MAPINFO_DOOR_MODEL ? "model" :
        TextFormat("%u", door->type));
    bool changed = Properties_EditVector(properties, "Position", door->position, original->position, 3, 0.01f);
    changed |= Properties_EditFloat(properties, "Angle", &door->angle, &original->angle, 0.5f);
    changed |= Properties_EditVector(properties, "Scale", door->scale, original->scale, 3, 0.01f);
    Properties_Text(properties, "Model file", error != NULL ? error : "loaded");
    if (door->record >= 0)
        Properties_Int(properties, "Record of the program", door->record);
    const char* state = MapSceneDate_DoorText(&g_map.scene, index);
    if (state != NULL)
        Properties_Text(properties, "State at the date", state);
    if (g_map.scene.doorSource[0] != '\0')
        Properties_Text(properties, "Door table", TextFormat("of %s: this map has none", g_map.scene.doorSource));
    if (changed)
        MAPINFOView_UpdateDoor(index);
}

static void ModelProperties(Properties* properties, const MT5Render_Model* model) {
    Properties_Int(properties, "Nodes", model->nodeCount);
    Properties_Int(properties, "Triangles", model->mesh.triangleCount);
    if (model->mesh.skippedTriangles > 0)
        Properties_Int(properties, "Skipped triangles", model->mesh.skippedTriangles);
    Properties_Text(properties, "Textures", TextFormat("%u/%u", model->loadedTextures, model->textureCount));
    Properties_Int(properties, "Animation frames", model->mesh.frameCount);
    Properties_Vector(properties, "Center", (const float[]) { model->mesh.center.x, model->mesh.center.y, model->mesh.center.z }, 3);
    Properties_Float(properties, "Radius", model->mesh.radius);
}

// Its position, if it is in the scene, and its angle can be edited
static void CharacterProperties(Properties* properties, uint32_t index) {
    MapCharacter* character = &g_map.scene.characters[index];
    CHRT_Character* info = &character->info;
    const char* package = MapSceneModels_PackageName(&g_map.scene, character->package);
    Properties_Text(properties, "ID", info->id);
    Views_CharacterProperties(properties, info->id);
    Properties_Text(properties, "Package", package != NULL ? package : "CHRD chunk");
    Properties_Text(properties, "Image", info->image != NULL ? info->image : "none");
    bool changed = false;
    if (info->positioned)
        changed = Properties_EditVector(properties, "Position", info->position, character->original.position, 3, 0.01f);
    else
        Properties_Text(properties, "Position", info->hasPosition ? "off the scene" : "none");
    changed |= Properties_EditVector(properties, "Angle", info->angle, character->original.angle, 3, 0.5f);
    if (changed)
        MapSceneModels_ShowCharacters(&g_map.scene);
    Properties_Bool(properties, "Sleep", info->sleep);
    Properties_Bool(properties, "Human", info->human);
    Properties_Bool(properties, "Arm of Ryo", info->arm);
    if (g_map.scene.program.count > 0) {
        Properties_Text(properties, "Woken by the program", MAPINFOItems_ProgramCalls(SD_WAKE, -1, info->id));
        Properties_Text(properties, "Put to sleep by it", MAPINFOItems_ProgramCalls(SD_SLEEP, -1, info->id));
        Properties_Text(properties, "Used by it", MAPINFOItems_ProgramCalls(SD_CHARACTER, -1, info->id));
    }
    // A shown package can have it hidden by a character with its ID of a previous package
    Properties_Text(properties, "Shown", character->shown ? "yes" : character->package >= 0 && !g_map.scene.packages[character->package].shown ?
        "no, its package is hidden" : "no, another package has its ID");
    if (MapSceneDate_IsPackageUnloaded(&g_map.scene, index))
        Properties_Text(properties, "At the date", "hidden: the program doesn't load its package at the start");
    const char* shop = MapSceneDate_CharacterText(&g_map.scene, index);
    if (shop != NULL)
        Properties_Text(properties, character->shutter ? "Shutter of a shop" : "Inside of a shop", shop);
    if (character->model >= 0) {
        Properties_Section(properties, "Model");
        ModelProperties(properties, &g_map.scene.models[character->model]);
    }
    else
        Properties_Text(properties, "Model", character->error != NULL ? character->error : "none");
}

static void CutsceneProperties(Properties* properties, uint32_t index) {
    const MapCutscene* cutscene = &g_map.scene.cutscenes[index];
    const MAPINFO_Cutscene* chunk = &g_map.scene.file.cutscenes[index];
    Properties_Text(properties, "Chunk", TextFormat("0x%X bytes at 0x%X", chunk->size, chunk->offset));
    Properties_Text(properties, "Played by the program", MAPINFOItems_ProgramCalls(SD_CUTSCENE, (int32_t)index, NULL));
    if (!cutscene->valid) {
        Properties_Note(properties, chunk->size <= 8 ? "Empty TRCK chunk" : "Invalid TRCK chunk");
        return;
    }
    Properties_Text(properties, "Duration", TextFormat("%s (%u frames)", Text_FormatTime(cutscene->duration / AUTH_FRAME_RATE), cutscene->duration));
    Properties_Int(properties, "Characters", cutscene->characterCount);
    Properties_Text(properties, "IDs", cutscene->ids);
    Properties_Text(properties, "Names", MAPINFOItems_CutsceneNames(cutscene, INT32_MAX));
    Properties_Int(properties, "Commands", cutscene->commandCount);
    Properties_Int(properties, "Motions", cutscene->motions);
    Properties_Int(properties, "Voices", cutscene->voices);
    Properties_Int(properties, "Sounds", cutscene->sounds);
    Properties_Note(properties, "Play it with the Play button of the toolbar (Enter)");
}

// A cutscene loaded by the program in a slot of the table of cutscenes: its AUTH file is loaded when it is played
static void SequenceProperties(Properties* properties, uint32_t index) {
    const SD_Reference* sequence = MAPINFOItems_Sequence(index);
    const GameDB_SlotCutscene* slot = MAPINFOItems_SequenceSlot(index);
    Properties_Int(properties, "Slot", sequence->number);
    Properties_Text(properties, "File", sequence->name);
    if (slot != NULL) {
        Properties_Text(properties, "Package", slot->package);
        Properties_Text(properties, "Loaded by the map", GameDB_FindMap(slot->source, NULL) != NULL ?
            TextFormat("%s (%s)", slot->source, GameDB_FindMap(slot->source, NULL)->name) : slot->source);
        if (slot->notes[0] != '\0')
            Properties_Text(properties, "Notes", slot->notes);
    } else {
        Properties_Text(properties, strchr(sequence->folder, '/') != NULL ? "Folder" : "Package", sequence->folder);
        uint32_t loads = 0;
        for (uint32_t i = 0; i < g_map.scene.program.count; i++)
            loads += MAPINFOItems_SameReference(&g_map.scene.program.references[i], sequence);
        Properties_Int(properties, "Loaded by calls", loads);
    }
    Properties_Text(properties, "Played by the program", MAPINFOItems_ProgramCalls(SD_CUTSCENE, sequence->number, NULL));
    if ((uint32_t)sequence->number < g_map.scene.file.cutsceneCount)
        Properties_Note(properties, "The slot of a TRCK chunk of the map: the program replaces its cutscene");
    if (slot != NULL)
        Properties_Note(properties, "The program plays the slot without loading it: another map loads the cutscene there "
            "before (Shenmue1Slots.tsv)");
    if (g_map.scene.sequenceFound[index])
        Properties_Note(properties, "Play it with the Play button of the toolbar (Enter)");
    else
        Properties_Note(properties, "Its file isn't in the game files: it can't be played");
}

// Of the selected item, or the chunks of the file
void MAPINFOProperties_Draw(Rectangle bounds) {
    Properties* properties = &g_map.properties;
    if (g_map.selected < 0) {
        Properties_Begin(properties, bounds, GetFileName(g_map.scene.filename));
        FileProperties(properties);
        Properties_End(properties);
        return;
    }
    const Item* item = &g_map.items[g_map.selected];
    const MAPINFO_File* file = &g_map.scene.file;
    switch (item->kind) {
    case ITEM_CAMERA:
        Properties_Begin(properties, bounds, TextFormat("Camera %s", file->cameras[item->index].id));
        CameraProperties(properties, item->index);
        break;
    case ITEM_LIGHT:
        Properties_Begin(properties, bounds, TextFormat("Light %u.%u", file->lights[item->index].group, file->lights[item->index].id));
        LightProperties(properties, item->index);
        break;
    case ITEM_SHAPE:
        Properties_Begin(properties, bounds, TextFormat("Shape %u", item->index));
        ShapeProperties(properties, item->index);
        break;
    case ITEM_DOOR:
        Properties_Begin(properties, bounds, TextFormat("Door %u", item->index));
        DoorProperties(properties, item->index);
        break;
    case ITEM_MAP_MODEL:
        Properties_Begin(properties, bounds, TextFormat("Model %s", g_map.scene.mapModelNames[item->index]));
        MapModelProperties(properties, item->index);
        ModelProperties(properties, &g_map.scene.models[item->index]);
        break;
    case ITEM_CHARACTER:
        Properties_Begin(properties, bounds, TextFormat("Character %s", GameDB_CharacterDisplay(g_map.scene.characters[item->index].info.id)));
        CharacterProperties(properties, item->index);
        break;
    case ITEM_CUTSCENE:
        Properties_Begin(properties, bounds, TextFormat("Cutscene %u", item->index));
        CutsceneProperties(properties, item->index);
        break;
    case ITEM_SEQUENCE:
        Properties_Begin(properties, bounds, TextFormat("Cutscene %d, loaded by %s", MAPINFOItems_Sequence(item->index)->number,
            MAPINFOItems_SequenceSlot(item->index) != NULL ? "another map" : "the program"));
        SequenceProperties(properties, item->index);
        break;
    case ITEM_FLAG:
        Properties_Begin(properties, bounds, MAPINFOItems_FlagName(item->index));
        FlagProperties(properties, item->index);
        break;
    default:
        Properties_Begin(properties, bounds, "Information");
        Properties_Note(properties, g_map.labels[g_map.selected]);
        break;
    }
    Properties_End(properties);
}

// The date, its events and weather, and what the program shows then
void MapSceneDate_Properties(Properties* properties) {
    const WEATHER_Date* date = &g_mapOptions.scene.gameDate;
    const WEATHER_File* weather = MapDate_Weather();
    Properties_Section(properties, "Date of the game");
    if (!g_map.scene.hasDate) {
        Properties_Note(properties, "The program of the map has no bytecode to emulate (SCN file)");
        return;
    }
    Properties_Text(properties, "Date", TextFormat("%s %d %s %d, %02d:%02d", MapSceneDate_WeekdayName(date), date->day,
        MapSceneDate_MonthName(date->month), date->year, date->hour, date->minute));
    if (weather == NULL)
        Properties_Note(properties, "No WEATHER.BIN in misc/coldinit, misc/cold_s or sprite: no events");
    else {
        Properties_Text(properties, "Events", MapSceneDate_EventsText(MapDate_Events(date), false));
        Properties_Text(properties, "Clouds", TextFormat("%.0f%%", WEATHER_Intensity(weather, WEATHER_CLOUDS, date) * 100.0f));
        Properties_Text(properties, "Rain", TextFormat("%.0f%%", WEATHER_Intensity(weather, WEATHER_RAIN, date) * 100.0f));
        Properties_Text(properties, "Snowfall", TextFormat("%.0f%%", WEATHER_Intensity(weather, WEATHER_SNOW, date) * 100.0f));
    }
    if (g_map.scene.sky.source == SCNSKY_WEATHER)
        Properties_Text(properties, "Sky", MapSceneDate_SkyText(&g_map.scene));
    SCNWeather particles;
    if (MapSceneDate_Weather(&g_map.scene, NULL, INT32_MIN, &particles)) {
        Properties_Text(properties, "Rain and snow", TextFormat("rain %.0f%%, snowfall %.0f%% (#%08X, #%08X)",
            particles.levels[SCNMAP_RAIN] * 100.0f, particles.levels[SCNMAP_SNOW] * 100.0f,
            particles.colors[SCNMAP_PARTICLE_RAIN], particles.colors[SCNMAP_PARTICLE_SNOW]));
        SCNMap_State merged;
        const SCNMap_State* state = MapSceneDate_WeatherState(&g_map.scene, NULL, &merged);
        uint32_t volumes = 0, varies = 0, entries = 0;
        for (int v = 0; v < SCNMAP_VOLUMES; v++) {
            volumes += state->volumes[v].set == SCNMAP_SET;
            varies += state->volumes[v].set == SCNMAP_VARIES;
            entries += state->tables[v].count;
        }
        Properties_Text(properties, "Dry volumes", TextFormat("%u set by the program, %u not known, %u in tables", volumes,
            varies, entries));
    }
    else if (MapDate_Current())
        Properties_Text(properties, "Rain and snow", "none: the program doesn't enable the weather module");
    SCNSky_Air air;
    if (MapSceneDate_Air(&g_map.scene, &air)) {
        Properties_Text(properties, "Tables of the hours", TextFormat("clear %.0f%%, clouds %.0f%%, rain %.0f%%, snowfall %.0f%%",
            air.weights[SCNSKY_TABLE_CLEAR] * 100.0f, air.weights[SCNSKY_TABLE_CLOUDS] * 100.0f,
            air.weights[SCNSKY_TABLE_RAIN] * 100.0f, air.weights[SCNSKY_TABLE_SNOW] * 100.0f));
        if (g_map.scene.sky.air & SCNSKY_AIR_FOG)
            Properties_Text(properties, "Fog", TextFormat("%.1f to %.0f, density %.2f, #%06X", air.fog.nearDistance,
                air.fog.farDistance, air.fog.density, air.fog.color));
        if (g_map.scene.sky.air & SCNSKY_AIR_BACK)
            Properties_Text(properties, "Background", TextFormat("#%08X at the top, #%08X at the bottom (ARGB)", air.fog.top,
                air.fog.bottom));
        if (g_map.scene.sky.air & SCNSKY_AIR_LIGHT)
            Properties_Text(properties, "Light", TextFormat("ambient %.2f, light 0 %.2f", air.ambient, air.intensity));
    }
    const SCNDisplay* display = g_map.scene.hasDate ? MapDate_Display() : NULL;
    if (!MapDate_Current())
        Properties_Text(properties, "Program", MapDate_Busy() ? "emulating..." : "not emulated");
    else if (display != NULL) {
        uint32_t counts[4] = { 0 };
        for (int s = 0; s < SCNDISPLAY_SLOTS; s++)
            counts[display->slots[s]]++;
        Properties_Text(properties, "MAP models", TextFormat("%u shown, %u hidden, %u depending on the paths",
            counts[SCNDISPLAY_SHOWN], counts[SCNDISPLAY_HIDDEN], counts[SCNDISPLAY_VARIES]));
        if (display->doorCount > 0) {
            uint32_t doors[4] = { 0 };
            for (uint32_t d = 0; d < display->doorCount; d++)
                doors[display->doors[d]]++;
            Properties_Text(properties, "Doors", TextFormat("%u open, %u closed, %u depending on the paths, %u not set",
                doors[SCNDISPLAY_DOOR_OPEN], doors[SCNDISPLAY_DOOR_CLOSED], doors[SCNDISPLAY_DOOR_VARIES], doors[SCNDISPLAY_DOOR_UNSET]));
        }
        uint32_t variants = 0, loaded = 0;
        for (uint32_t i = 0; i < g_map.scene.mapModelCount; i++) {
            variants += g_map.scene.mapModelVariants[i];
            loaded += g_map.scene.mapModelVariants[i] && SCNDisplay_Loads(display, g_map.scene.mapModelPackages[i]);
        }
        if (variants > 0)
            Properties_Text(properties, "Variants", TextFormat("%u of %u models of packages loaded", loaded, variants));
        Properties_Text(properties, "Packages loaded", TextFormat("%u", display->packageCount));
        if (display->truncated > 0 || display->skipped > 0)
            Properties_Note(properties, "The emulation stopped at its limits: some paths weren't followed");
    }
    if (!g_mapOptions.scene.date)
        Properties_Note(properties, "Not applied: Date is off in the toolbar");
}
