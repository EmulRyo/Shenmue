#ifndef __SCNCUTSCENEINTERNAL_H__
#define __SCNCUTSCENEINTERNAL_H__

// The state of the run of a cutscene of a program (scnCutscene.h), shared by its files: scnCutscene.c (the run and the
// functions that place the characters), scnCutsceneCalls.c (what the calls of the program record), scnCutsceneCarry.c
// (the cutscenes played before, and what the path carries to the cutscene) and scnCutsceneQuery.c (the state of the
// cutscene at a frame)

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "core/bytes.h"
#include "core/growArray.h"
#include "scenario/scnCutscene.h"
#include "scenario/scnGoal.h"

// What the program has set of a character on a path, in the memory of the game (VM_GAME_BASE): the entries whose ID is
// known are used. The values are known where the calls have set known values
#define CHARACTER_SIZE          48
#define CUTSCENE_SHOT_CHANNELS  16      // Of the continuous sounds (Shot)
#define CHARACTER_COUNT         (SCNDISPLAY_CLOCK_OFFSET / CHARACTER_SIZE) // Before the clock (scnDisplay.h) and the
                                                                // state of the map (scnMap.h)
_Static_assert(SCNDISPLAY_CLOCK_OFFSET + SCNDISPLAY_CLOCK_SIZE <= SCNMAP_GAME_OFFSET, "the clock before the state of the map");
#define CHARACTER_ID            0       // 4 bytes
#define CHARACTER_POSITION      4       // 3 floats
#define CHARACTER_ANGLE         16      // 3 integers, 0x10000 = 360 degrees
#define CHARACTER_POSITION_CALL 28      // Address of the last call that set the position
#define CHARACTER_ANGLE_CALL    32
#define CHARACTER_DISPLAY       36      // 1 byte: 1 shown, 0 hidden
#define CHARACTER_ACTIVE        37      // 1 byte: 1 awake, 0 asleep
#define CHARACTER_ATTACHED      38      // 1 byte, known when the character has been attached to another one
#define CHARACTER_DISPLAY_CALL  40
#define CHARACTER_ACTIVE_CALL   44

// Where the functions of the program that place a character put it, when they agree: the position and the angles that
// it has when the program reads them before it places it on the path (e.g. VM_0 of scene/01/d000, placed where Ryo is
// by the loop of the map before the event of the vending machine)
typedef struct {
    uint32_t    character;
    uint32_t    values[2][3];   // Position (floats), angles (integers)
    uint8_t     known[2];       // Bit i: values[i] is set by a function
    uint8_t     differ[2];      // Bit i: the functions set different values
} Setter;

// A GetPosition of a node of a character during the cutscene, at the address of the vector
#define NODE_READS  32

typedef struct {
    uint32_t    address;
    uint32_t    character;
    uint32_t    node;       // 0xFFFFFFFF: the character itself
    uint32_t    frame;
} NodeRead;

#define CARRY_SLOTS     256     // Of the table of cutscenes

typedef struct {
    const BC_Program*   program;
    uint32_t            slot;
    const char*         file;
    uint32_t            frames;     // Of the file, less if the program stops the cutscene before its end
    const SCNCutscene_Scene* scene; // NULL if not known
    SCNCutscene*        cutscene;
    bool                waitFirst;  // The call is captured after the first wait of its path
    const char*         folder;     // Of the file (SCNCutscene_Scene.folder), NULL if not known
    bool                loadFirst;  // The call is captured only after the path has loaded the file in the slot
    const bool*         otherCalls; // Per call of the program: it plays the slot after a load of another file (a path that
                                    // hasn't loaded any, as that of a thread, doesn't tell it). NULL if not known
    bool                replaced;   // With loadFirst: also if the path has then loaded one of the same name of another folder
    uint32_t            setterCount;
    Setter*             setters;
    bool                ok;
    NodeRead            nodeReads[NODE_READS]; // The last GetPosition of nodes during the cutscene
    uint32_t            nodeReadNext;
    uint32_t            callFrame;      // Of the call of the run with time
    NodeRead            positionRead;   // The last GetPosition of a character of the cutscene during it (not known)
    uint32_t            angleRead;      // The character of the last GetAngle of the same kind, 0 once used
    uint32_t            loaderCount;
    struct LoaderCall*  loaders;    // Calls to the functions that load the package of a character
    uint16_t            shotsTaken;     // The channels of the shots taken by the run with time, a bit each
    int32_t             shots[CUTSCENE_SHOT_CHANNELS]; // Their shots
    bool                packagesRead; // At the first call of the run with time
    bool                left;       // The program has left the map (MapChange) during the run with time, or goes round a loop
    uint32_t            played[CARRY_SLOTS / 32]; // Bit s: the path has played the cutscene in the slot s before this one
    bool                reloaded;   // The program has loaded another file in the slot of the cutscene
    const SD_Reference* slotFiles[CARRY_SLOTS]; // With a chain: the file in each slot during the run with time, NULL if
                                    // not known or if the map has it
    uint32_t            random;     // State of the random numbers answered to FloatMath (0x009) 16
    const SCNMap_Setup* map;        // What the map loads at its start, NULL if the state of the map isn't followed
    // The calls carried to the cutscene by the paths (their before: the clock at the call), freed by FreeContext
    uint32_t            poolHandCount;
    SCNCutscene_Hand*   poolHands;
    uint32_t            poolSoundCount;
    SCNCutscene_Sound*  poolSounds;
    uint32_t            poolBankCount;
    SCNCutscene_Bank*   poolBanks;
    uint32_t            poolAttachCount;
    SCNCutscene_Attach* poolAttaches;
    uint32_t            poolPartCount;
    SCNCutscene_PartMotion* poolParts;
    uint32_t            poolImageCount;
    SCNCutscene_Image*  poolImages;
    uint32_t            poolScaleCount;
    SCNCutscene_Scale*  poolScales;
    uint32_t            poolClothTypeCount;
    SCNCutscene_ClothType* poolClothTypes;
    uint32_t            poolClothFlagCount;
    SCNCutscene_ClothFlags* poolClothFlags;
    uint32_t            poolClothResetCount;
    SCNCutscene_ClothReset* poolClothResets;
    uint32_t            poolSourceCount;
    SCNCutscene_Source* poolSources;
    uint32_t            poolBorderCount;
    SCNCutscene_Border* poolBorders;
    uint32_t            poolLampCount;
    SCNCutscene_Lamp*   poolLamps;
    uint32_t            poolGripCount;
    SCNCutscene_Grip*   poolGrips;
    uint32_t            poolBlurCount;
    SCNCutscene_Blur*   poolBlurs;
    uint32_t            poolShadowCount;
    SCNCutscene_Shadow* poolShadows;
    uint32_t            poolLookCount;
    SCNCutscene_LookAt* poolLooks;
    uint32_t            poolNeckCount;
    SCNCutscene_Neck*   poolNecks;
    uint32_t            poolBlendCount;
    SCNCutscene_MotionBlend* poolBlends;
    uint32_t            poolTwistCount;
    SCNCutscene_ArmTwist* poolTwists;
    uint32_t            poolHairSpeedCount;
    SCNCutscene_HairSpeed* poolHairSpeeds;
    uint32_t            poolHairValueCount;
    SCNCutscene_HairValue* poolHairValues;
    uint32_t            poolTextCount;
    SCNCutscene_Text*   poolTexts;
    int32_t             screenEnd;  // Of the last fade of the screen made before the cutscene by a thread still running: its
                                    // last frame, from the frame 0 (negative before it)
    bool                fromEntry;  // The capture runs from the entry point: the variables are 0 at the start
    bool                startMap;   // Found from a function of the program: the state of the map is that of its start
                                    // (SCNCutscene_Scene.mapStart) until the path sets it
} Context;

// What the path carries to the cutscene, in the memory of the game after the state of the map: the clock (the frames of
// the cutscenes played), the last music and volume commands, the bank of each slot, the last calls for each hand, the
// characters attached to another one, the motions played on a part of their body, the models changed, the scales, the
// types and the flags of the cloth, the sources of the ambient sound, the text and the color over the screen. The calls are
// in the pools of the context (their before: the clock at the call)
#define CARRY_OFFSET    0x2600
#define CARRY_MARKER    0x59525243u     // "CRRY"
#define CARRY_HANDS     16
#define CARRY_HAND_CONTROLS 8
#define CARRY_SOUNDS    64      // The longest path, to the ending of scene/03/mend, gives more than 24
#define CARRY_BANKS     (SCNCUTSCENE_STREAM_SLOT + 1)
#define CARRY_ATTACHES  8
#define CARRY_PARTS     4
#define CARRY_IMAGES    32      // The 16 lamps of jomo, 10 doors and Ryo
#define CARRY_SCALES    8
#define CARRY_CLOTHS    8
#define CARRY_LOOKS     8
#define CARRY_SHADOWS   24
#define CARRY_NECKS     24
#define CARRY_BLURS     8
#define CARRY_GRIPS     2       // Only the pipe of scene/03/mfbt
#define CARRY_BLENDS    32
#define CARRY_HAIR_SPEEDS 4     // Only Ryo and Lan Di in scene/01/op00
#define CARRY_HAIR_VALUES 10    // All the kinds
#define CARRY_CLOTH_FLAGS 32
#define CARRY_CLOTH_RESETS 16

typedef struct {
    uint32_t    character;      // 0 for a free entry
    uint32_t    side;
    int32_t     on;             // Index of the last HandMotion in the pool, -1 if none
    int32_t     last;           // Of the last call for the hand, but HandTurn
    int32_t     turn;           // Of a HandTurn that sets the angles of the wrist left by those before, -1 if none
    int32_t     shape;          // Of the last BodyHand or BodyHandPose, -1 if none
} CarryHand;

// The file that the path loaded in a slot, other than the one of the chain
#define CARRY_OTHERS    16
typedef struct {
    uint32_t    slot;           // Plus 1, 0 for a free entry
    uint32_t    frames;
    uint32_t    load;           // Its index in the loads of the chain
} CarryOther;

typedef struct {
    uint32_t    marker;
    int32_t     previous;       // The last cutscene played, -1 if none
    uint32_t    clock;
    uint32_t    soundCount;
    int32_t     sounds[CARRY_SOUNDS];   // The oldest first
    int32_t     banks[CARRY_BANKS];     // Of the slots, and the streamed music
    CarryHand   hands[CARRY_HANDS];
    int32_t     handControls[CARRY_HAND_CONTROLS]; // Of the HandControl calls after the last motion of each hand, the oldest
                                        // first, -1 if none
    int32_t     attaches[CARRY_ATTACHES]; // Index in the pool of the Attach of each attached character, -1 if none
    int32_t     parts[CARRY_PARTS];     // Index in the pool of the PartMotion of each character, -1 if none
    int32_t     images[CARRY_IMAGES];   // Index in the pool of the CharacterImage of each character, -1 if none
    uint32_t    itemList;               // Address of the names of the models of ItemModel, 0 if not known
    uint32_t    door;                   // Record of the door whose placement the program has asked for, plus 1, until it
                                        // gives its model to a character, 0 if none
    uint32_t    nearDoor;               // Record of the last door that the program has searched by a position, plus 1,
                                        // 0 if none
    int32_t     scales[CARRY_SCALES];   // Index in the pool of the CharacterScale of each character, -1 if none
    int32_t     cloths[CARRY_CLOTHS];   // Index in the pool of the ClothType of each character, -1 if none
    int32_t     shadows[CARRY_SHADOWS]; // Of the state of the shadow of each character that the program changes, -1 if none
    int32_t     looks[CARRY_LOOKS];     // Of the LookAt of each character that looks somewhere, -1 if none
    int32_t     necks[CARRY_NECKS];     // Of the last Neck of each character, -1 if none
    int32_t     blends[CARRY_BLENDS];   // Of the last MotionFlags of each character that changes the blend, -1 if none
    int32_t     clothFlags[CARRY_CLOTH_FLAGS]; // And of the ClothFlags of each character and bits, -1 if none
    int32_t     clothResets[CARRY_CLOTH_RESETS]; // And of the OsageReset of each character since the last cutscene played
    int32_t     sources[SCNCUTSCENE_SOURCES]; // Of the state of each source of the ambient sound, -1 if none
    int32_t     text;                   // Index in the pool of the text left on the screen, -1 if none
    int32_t     border;                 // Index in the pool of the Border left on the screen, -1 if none
    int32_t     hairSpeeds[CARRY_HAIR_SPEEDS]; // Of the last OsageSpeed of each character, -1 if none
    int32_t     hairValues[CARRY_HAIR_VALUES]; // Of the last OsageValue of each kind, -1 if none
    int32_t     twist;                  // Index in the pool of the last ArmTwist, -1 if none
    int32_t     lamp;                   // Index in the pool of the last TailLamp (only BIKE has it), -1 if none
    int32_t     grips[CARRY_GRIPS];     // Of the Grip of each object not detached since then, -1 if none
    int32_t     blurs[CARRY_BLURS];     // Of the Blur of each character that has it on, -1 if none
    int32_t     blurSizes[CARRY_BLURS]; // Of the last BlurCopies of each character, -1 if none
    SCNCutscene_Screen screenCall;      // The last fade, at the clock screenClock
    uint32_t    screenClock;
    uint32_t    screenEnded;            // The path has asked whether it goes on (-1): it waits for its end
    SCNCutscene_Screen screen;          // The color that the last fade leaves over the screen (its frames 0), alpha 0 if none
    uint32_t    otherFiles[CARRY_SLOTS / 32]; // Bit s: the path has loaded in the slot s another file than the one of the
                                        // chain
    uint32_t    played[CARRY_SLOTS / 32]; // Bit s: the path has played the cutscene in the slot s
    CarryOther  others[CARRY_OTHERS];   // Those other files, if the chain knows their frames
} Carry;

_Static_assert(SCNMAP_GAME_OFFSET + sizeof(SCNMap_State) <= CARRY_OFFSET, "the carried state after the state of the map");
_Static_assert(CARRY_OFFSET + sizeof(Carry) <= VM_GAME_SIZE, "the carried state in the memory of the game");

// scnCutsceneCalls.c: the characters in the memory of the game, and the calls recorded
// A call that loads an AUTH file in a slot (SCNGAME_SEQUENCE) loads that one: its name, and its folder if it is known
// (folder not NULL) and the call gives it (only its last folder: scene/02/ms08 loads the same files from MS08 and from
// SCENE/02/MS08)
bool CutsceneCalls_LoadsFile(const BC_Program* program, const VM_Call* call, const char* file, const char* folder);
// The same of the strings of the call (loadedFolder: NULL if not known, empty if loaded is a package, whose AUTH file
// number slot is loaded: the slots are those of the call and of the file, which the callers compare)
bool CutsceneCalls_IsFile(const char* loaded, const char* loadedFolder, const char* file, const char* folder);
uint32_t CutsceneCalls_ReadWord(VM_Memory* memory, uint32_t address, bool* known);
void CutsceneCalls_WriteWord(VM_Memory* memory, uint32_t address, uint32_t value, bool known);
uint32_t CutsceneCalls_CharacterEntry(VM_Memory* memory, uint32_t character, bool create);
void CutsceneCalls_Attaches(VM_Memory* memory, const VM_Call* call);
bool CutsceneCalls_ReadAttach(uint32_t frame, const VM_Call* call, VM_Memory* memory, SCNCutscene_Attach* attach);
void CutsceneCalls_AddAttach(Context* c, const SCNCutscene_Attach* attach);
bool CutsceneCalls_ReadPartMotion(uint32_t frame, const VM_Call* call, SCNCutscene_PartMotion* part);
// The same motion on the same part of the body
bool CutsceneCalls_SamePartMotion(const SCNCutscene_PartMotion* a, const SCNCutscene_PartMotion* b);
void CutsceneCalls_AddPartMotion(Context* c, const SCNCutscene_PartMotion* part);
// The model that a CharacterImage or an ItemModel gives to a character, and the scale of the model of a door: its character
// is 0 if there is none. Both can change the carried state in the memory (its list of items and its door)
bool CutsceneCalls_ReadModel(const Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory,
    SCNCutscene_Image* image, SCNCutscene_Scale* scale);
void CutsceneCalls_AddImage(Context* c, const SCNCutscene_Image* image);
bool CutsceneCalls_ReadScale(uint32_t frame, const VM_Call* call, VM_Memory* memory, SCNCutscene_Scale* scale);
void CutsceneCalls_AddScale(Context* c, const SCNCutscene_Scale* scale);
bool CutsceneCalls_ReadClothType(uint32_t frame, const VM_Call* call, SCNCutscene_ClothType* cloth);
void CutsceneCalls_AddClothType(Context* c, const SCNCutscene_ClothType* cloth);
bool CutsceneCalls_ReadClothFlags(uint32_t frame, const VM_Call* call, SCNCutscene_ClothFlags* cloth);
void CutsceneCalls_AddClothFlags(Context* c, const SCNCutscene_ClothFlags* cloth);
bool CutsceneCalls_ReadClothReset(uint32_t frame, const VM_Call* call, SCNCutscene_ClothReset* reset);
void CutsceneCalls_AddClothReset(Context* c, const SCNCutscene_ClothReset* reset);
bool CutsceneCalls_ReadBorder(uint32_t frame, const VM_Call* call, SCNCutscene_Border* border);
void CutsceneCalls_AddBorder(Context* c, const SCNCutscene_Border* border);
bool CutsceneCalls_ReadLamp(uint32_t frame, const VM_Call* call, SCNCutscene_Lamp* lamp);
void CutsceneCalls_AddLamp(Context* c, const SCNCutscene_Lamp* lamp);
// A Grip, or a Detach
bool CutsceneCalls_ReadGrip(uint32_t frame, const VM_Call* call, VM_Memory* memory, SCNCutscene_Grip* grip);
void CutsceneCalls_AddGrip(Context* c, const SCNCutscene_Grip* grip);
bool CutsceneCalls_ReadBlur(uint32_t frame, const VM_Call* call, SCNCutscene_Blur* blur);
void CutsceneCalls_AddBlur(Context* c, const SCNCutscene_Blur* blur);
// known: whether the point is, that of the calls that stop is
bool CutsceneCalls_ReadShadow(uint32_t frame, const VM_Call* call, SCNCutscene_Shadow* shadow);
void CutsceneCalls_AddShadow(Context* c, const SCNCutscene_Shadow* shadow);
bool CutsceneCalls_ReadLookAt(const Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory, SCNCutscene_LookAt* look,
    bool* known);
void CutsceneCalls_AddLookAt(Context* c, const SCNCutscene_LookAt* look);
bool CutsceneCalls_ReadNeck(uint32_t frame, const VM_Call* call, SCNCutscene_Neck* neck);
void CutsceneCalls_AddNeck(Context* c, const SCNCutscene_Neck* neck);
bool CutsceneCalls_ReadBlend(uint32_t frame, const VM_Call* call, SCNCutscene_MotionBlend* blend);
void CutsceneCalls_AddBlend(Context* c, const SCNCutscene_MotionBlend* blend);
bool CutsceneCalls_ReadTwist(uint32_t frame, const VM_Call* call, SCNCutscene_ArmTwist* twist);
void CutsceneCalls_AddTwist(Context* c, const SCNCutscene_ArmTwist* twist);
bool CutsceneCalls_ReadHairSpeed(uint32_t frame, const VM_Call* call, SCNCutscene_HairSpeed* speed);
void CutsceneCalls_AddHairSpeed(Context* c, const SCNCutscene_HairSpeed* speed);
bool CutsceneCalls_ReadHairValue(uint32_t frame, const VM_Call* call, SCNCutscene_HairValue* value);
void CutsceneCalls_AddHairValue(Context* c, const SCNCutscene_HairValue* value);
bool CutsceneCalls_ReadText(const Context* c, uint32_t frame, const VM_Call* call, SCNCutscene_Text* text);
void CutsceneCalls_AddText(Context* c, const SCNCutscene_Text* text);
bool CutsceneCalls_ReadScreen(uint32_t frame, const VM_Call* call, SCNCutscene_Screen* screen);
void CutsceneCalls_StartMap(const Context* c, VM_Memory* memory);
bool CutsceneCalls_ReadSound(uint32_t frame, const VM_Call* call, SCNCutscene_Sound* sound);
void CutsceneCalls_AddSound(Context* c, const SCNCutscene_Sound* sound);
void CutsceneCalls_AddBank(Context* c, const SCNCutscene_Bank* bank);
// The sound commands of an AmbientControl that plays the ambient sound. Returns their number
uint32_t CutsceneCalls_AmbientSounds(uint32_t frame, const VM_Call* call, SCNCutscene_Sound sounds[2]);
// The state that an AmbientSource or an AmbientControl leaves a source in, previous the one it has (NULL if none).
// Returns false if the call doesn't change it
bool CutsceneCalls_ReadSource(uint32_t frame, const VM_Call* call, VM_Memory* memory, uint32_t source,
    const SCNCutscene_Source* previous, SCNCutscene_Source* out);
void CutsceneCalls_AddSource(Context* c, const SCNCutscene_Source* source);
uint32_t CutsceneCalls_ReadBanks(const Context* c, uint32_t frame, const VM_Call* call, SCNCutscene_Bank banks[SCNCUTSCENE_SOUND_SLOTS]);
bool CutsceneCalls_ReadHand(uint32_t frame, const VM_Call* call, VM_Memory* memory, SCNCutscene_Hand* out);
void CutsceneCalls_AddHand(Context* c, const SCNCutscene_Hand* hand);
// Two HandControl calls that do the same
bool CutsceneCalls_SameHandControl(const SCNCutscene_Hand* a, const SCNCutscene_Hand* b);
uint32_t CutsceneCalls_SplitHands(const SCNCutscene_Hand* call, SCNCutscene_Hand calls[2]);
void CutsceneCalls_AddSnapshotCharacters(Context* c, const VM_Snapshot* snapshot);
// The door that a thread of the path hides near Ryo (SCNCutscene.hiddenDoor)
void CutsceneCalls_FindHiddenDoor(Context* c, const VM_Snapshot* snapshot);
void CutsceneCalls_FindLoaders(Context* c);
// The callbacks of the emulation (VM_Environment)
bool CutsceneCalls_OnCapture(void* context, const VM_Call* call, const uint8_t* path);
void CutsceneCalls_Initialize(void* context, VM_Memory* memory);
void CutsceneCalls_OnCall(void* context, const VM_Call* call, bool yielded, uint8_t* path, VM_Memory* memory, VM_Answer* answer);
void CutsceneCalls_OnService(void* context, const VM_Call* call, VM_Memory* memory);
void CutsceneCalls_OnTimedCall(void* context, uint32_t frame, uint32_t thread, const VM_Call* call, VM_Memory* memory,
    VM_Answer* answer);
void CutsceneCalls_OnCallBefore(void* context, uint32_t before, const VM_Call* call, VM_Memory* memory, VM_Answer* answer);

// scnCutsceneCarry.c
void CutsceneCarry_Load(VM_Memory* memory, const VM_Snapshot* snapshot, Carry* carry);
// The list of names of ItemModel after a call to it, which can set it
uint32_t CutsceneCarry_ItemList(const VM_Call* call, VM_Memory* memory);
// Carry.door: sets it, and returns it leaving 0
void CutsceneCarry_SetDoor(VM_Memory* memory, uint32_t door);
uint32_t CutsceneCarry_TakeDoor(VM_Memory* memory);
// Carry.nearDoor
void CutsceneCarry_SetNearDoor(VM_Memory* memory, uint32_t door);
uint32_t CutsceneCarry_NearDoor(VM_Memory* memory);
// A call of the path (without time) that changes what is carried to the cutscene. Returns the frames that pass during
// it (a cutscene played before, run by the chain)
uint32_t CutsceneCarry_Call(Context* c, const VM_Call* call, VM_Memory* memory);
void CutsceneCarry_Add(Context* c, const Carry* carry, uint32_t skipFrom, uint32_t skipTo);
// After the run with time: the screen that the path leaves covered, until the first fade of the cutscene
void CutsceneCarry_CoverScreen(Context* c, const Carry* carry);
// The files in the slots (Context.slotFiles): those that the path leaves, and a load during the run with time
void CutsceneCarry_SlotFiles(Context* c, const Carry* carry);
void CutsceneCarry_LoadSlot(Context* c, uint32_t frame, const VM_Call* call);
// The only file that the program loads in a slot from the package of the cutscene, for a path that doesn't tell the one in it
// (from the function that plays the cutscene, without its loads): those of a package are loaded together. NULL if none or
// several
const SD_Reference* CutsceneCarry_PackageFile(const Context* c, uint32_t slot);
// The state of the map at the end of the cutscene of the same package in the nearest slot before that the program plays
// on a path from its entry point: for a cutscene found from a function whose path doesn't load the map (seqdata3.bin of
// M0W0 in scene/03/mend, played when Ryo has learnt the move, after loops that the emulation doesn't leave). Returns
// false if none
bool CutsceneCarry_PackageMap(const Context* c, SCNMap_State* state);

// scnCutscene.c
const Setter* Cutscene_SetterOf(Context* c, uint32_t character);

#endif
