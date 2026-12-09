#ifndef __MAPINFOVIEWINTERNAL_H__
#define __MAPINFOVIEWINTERNAL_H__

// The state of the view of the maps, shared by its files: mapinfoView.c (opening, selection, drawing and tree),
// mapinfoItems.c and mapinfoProperties.c. The map is loaded and drawn by game/mapScene.h

#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <raylib.h>
#include <raymath.h>
#include "app/gameDB.h"
#include "core/text.h"
#include "game/mapScene.h"
#include "ui/freeCamera.h"
#include "ui/properties.h"
#include "ui/tree.h"


// Kinds of the items of the tree, in this order
typedef enum {
    ITEM_INFO,
    ITEM_MAP_MODEL,
    ITEM_DOOR,
    ITEM_CAMERA,
    ITEM_LIGHT,
    ITEM_SHAPE,
    ITEM_CHARACTER,
    ITEM_CUTSCENE,
    ITEM_SEQUENCE,      // A cutscene that the program loads in the table of cutscenes
    ITEM_FLAG,          // A flag or a byte value of the game that the program reads or sets
    ITEM_KIND_COUNT,
} ItemKind;

typedef struct {
    ItemKind    kind;
    uint32_t    index;  // In the models of the map, doors, cameras, lights, shapes or characters
} Item;

// Groups of the tree, one per kind of item, shown or hidden by their eye (not the information)
typedef enum {
    LAYER_INFO,
    LAYER_MAP,
    LAYER_DOORS,
    LAYER_CAMERAS,
    LAYER_LIGHTS,
    LAYER_SHAPES,
    LAYER_CHARACTERS,
    LAYER_CUTSCENES,        // Not drawn: a cutscene is played by the view of the cutscenes
    LAYER_FLAGS,            // Not drawn: the flags of the game used by the program
    LAYER_GROUPS,           // Subgroups of the shapes, one per COLS group, MAPINFO_GROUP_COUNT
    LAYER_COUNT = LAYER_GROUPS + MAPINFO_GROUP_COUNT,
} Layer;

// Names of the layers (mapinfoView.c)
extern const char* g_mapLayerNames[LAYER_COUNT];


typedef struct {
    bool                open;
    uint32_t            itemCount;
    Item*               items;          // Of each kind in ItemKind order, and in the order of their arrays
    uint32_t            firstItems[ITEM_KIND_COUNT]; // First item of each kind
    char                (*labels)[MAPSCENE_LABEL_SIZE];
    bool*               failedItems;    // Doors and characters without their model
    bool*               visibleItems;   // Their eye in the tree
    bool*               dateHiddenItems; // The MAP models and characters that the map hides at the date when their eye
                                        // was last closed by it (MAPINFOView_SyncDateEyes)
    Tree                tree;
    Properties          properties;     // Of the selected item
    bool                mapExpanded;    // The characters of the CHRD chunk in the tree
    int                 selected;       // Item, -1 if none
    bool                mapCamera;      // Show the map from the selected camera
    float               start[AUTH_CAMERA_CURVES]; // Active camera when the selected one started, for the transitions
                                                   // from the current camera (AUTH_CameraCurve order)
    FreeCamera         camera;
    bool                fit;            // The camera is fitted to the map in the next draw, when the size of the view is known
    Bounds              bounds;         // Box around the map
    Vector3             center;
    float               radius;
    MapScene            scene;          // The map loaded
} MAPINFOView_State;

// Kept when another map is opened. The groups of shapes, the lights and the cameras are hidden at first
typedef struct {
    bool                layers[LAYER_COUNT];    // Visible
    bool                expanded[LAYER_COUNT];  // In the tree
    bool                labels;
    bool                fly;
    MapScene_Options    scene;          // What the map shows
} MAPINFOView_Options;

// The open map and the options of the view (mapinfoView.c)
extern MAPINFOView_State g_map;
extern MAPINFOView_Options g_mapOptions;

// Point of a shape in the scene: the shapes have x and z coordinates
static inline Vector3 ShapePoint(float x, float y, float z) {
    return (Vector3) { x, y, -z };
}

// Height of the point of a shape: the height of HGHT, the height of each corner of UNDU, 0 for the rest
static inline float ShapeHeight(const MAPINFO_Shape* shape, uint32_t point) {
    if (shape->group == MAPINFO_GROUP_HGHT)
        return shape->height;
    if (shape->group == MAPINFO_GROUP_UNDU)
        return shape->heights[point < 4 ? point : 0];
    return 0.0f;
}

// mapinfoView.c
bool MAPINFOView_IsItemVisible(ItemKind kind, uint32_t index);
float MAPINFOView_CameraDuration(const MAPINFO_Camera* camera);
uint32_t MAPINFOView_CameraKeys(const MAPINFO_Camera* camera);
void MAPINFOView_MapCameraValues(const MAPINFO_Camera* source, float values[AUTH_CAMERA_CURVES]);
void MAPINFOView_UpdateDoor(uint32_t door);

// mapinfoProperties.c (the date)
void MapSceneDate_Properties(Properties* properties);

// mapinfoItems.c
uint32_t MAPINFOItems_ProgramCount(SD_Kind kind, int32_t number, const char* name);
bool MAPINFOItems_SameReference(const SD_Reference* a, const SD_Reference* b);
const char* MAPINFOItems_ProgramCalls(SD_Kind kind, int32_t number, const char* name);
bool MAPINFOItems_FindSequences(void);
const SD_Reference* MAPINFOItems_Reference(uint32_t index);
const SD_Reference* MAPINFOItems_Sequence(uint32_t index);
// The row of the table of the slots filled by another map of a cutscene of the list, NULL if the program loads it
const GameDB_SlotCutscene* MAPINFOItems_SequenceSlot(uint32_t index);
int32_t MAPINFOItems_CameraNumber(const char* id);
const char* MAPINFOItems_CameraCharacters(int32_t number);
int32_t MAPINFOItems_FlagKey(const SD_Reference* reference);
bool MAPINFOItems_FindFlags(void);
const char* MAPINFOItems_FlagName(uint32_t index);
const char* MAPINFOItems_PackageText(const MapPackage* package);
Vector3 MAPINFOItems_ShapeCenter(const MAPINFO_Shape* shape);
const char* MAPINFOItems_ShapeType(const MAPINFO_Shape* shape);
bool MAPINFOItems_ReadCutscenes(void);
const char* MAPINFOItems_CutsceneNames(const MapCutscene* cutscene, int max);
bool MAPINFOItems_Create(void);

// mapinfoProperties.c
void MAPINFOProperties_Draw(Rectangle bounds);

#endif
