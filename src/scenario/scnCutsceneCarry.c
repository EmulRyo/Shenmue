#include "core/text.h"
#include "scenario/scnCutsceneInternal.h"

// The chain of the cutscenes of a program (scnCutscene.h): the run of each one, done once, when a path plays it
#define CHAIN_NONE      0
#define CHAIN_RUNNING   1
#define CHAIN_DONE      2

#define PACKAGE_MAP_TRIES 4     // Cutscenes run by CutsceneCarry_PackageMap

// A cutscene played before others
typedef struct {
    uint8_t     state;      // CHAIN_*
    bool        partial;    // Its run, or one that it uses, found another one being run
    SCNCutscene cutscene;
} ChainRun;

struct SCNCutscene_Chain {
    const BC_Program*   program;
    const SCNMap_Setup* map;
    const uint32_t*     frames;
    const SD_Reference* const* files;
    uint32_t            slotCount;
    const SD_Reference* loads;      // SCNCutscene_ChainLoads
    const uint32_t*     loadFrames;
    uint32_t            loadCount;
    ChainRun*           runs;       // Of each slot, with its file of the chain
    ChainRun*           loadRuns;   // Of each load, for the paths that load it in a slot with another file of the chain
    bool                ok;
    bool                found;      // The run being done, or one that it uses, found another one being run
};

SCNCutscene_Chain* SCNCutscene_NewChain(const BC_Program* program, const SCNMap_Setup* map, const uint32_t* frames,
    const SD_Reference* const* files, uint32_t slotCount) {
    SCNCutscene_Chain* chain = calloc(1, sizeof(SCNCutscene_Chain));
    if (chain == NULL)
        return NULL;
    *chain = (SCNCutscene_Chain) { .program = program, .map = map, .frames = frames, .files = files, .slotCount = slotCount,
        .runs = calloc(slotCount + 1, sizeof(ChainRun)), .ok = true };
    if (chain->runs == NULL) {
        SCNCutscene_FreeChain(chain);
        return NULL;
    }
    return chain;
}

// Frees the runs, only those to do again unless all is given
static void FreeRuns(ChainRun* runs, uint32_t count, bool all) {
    for (uint32_t i = 0; runs != NULL && i < count; i++) {
        if (runs[i].state != CHAIN_DONE || (!all && !runs[i].partial))
            continue;
        SCNCutscene_Free(&runs[i].cutscene);
        runs[i].state = CHAIN_NONE;
        runs[i].partial = false;
    }
}

void SCNCutscene_ChainLoads(SCNCutscene_Chain* chain, const SD_Reference* loads, const uint32_t* frames, uint32_t count) {
    FreeRuns(chain->loadRuns, chain->loadCount, true);
    free(chain->loadRuns);
    chain->loadRuns = calloc(count + 1, sizeof(ChainRun));
    chain->ok &= chain->loadRuns != NULL;
    chain->loads = loads;
    chain->loadFrames = frames;
    chain->loadCount = count;
}

void SCNCutscene_RestartChain(SCNCutscene_Chain* chain) {
    // After a memory error, all of them
    FreeRuns(chain->runs, chain->slotCount, !chain->ok);
    FreeRuns(chain->loadRuns, chain->loadCount, !chain->ok);
    chain->ok = true;
    chain->found = false;
}

void SCNCutscene_FreeChain(SCNCutscene_Chain* chain) {
    if (chain == NULL)
        return;
    FreeRuns(chain->runs, chain->slotCount, true);
    FreeRuns(chain->loadRuns, chain->loadCount, true);
    free(chain->runs);
    free(chain->loadRuns);
    free(chain);
}

// The run of a cutscene played before in a slot, with the file of a load or that of the chain (NULL). NULL if the program
// doesn't play it or it is being run (a path that plays it on the way to it)
static const SCNCutscene* RunBefore(SCNCutscene_Chain* chain, ChainRun* run, uint32_t slot, const SD_Reference* load,
    uint32_t frames) {
    if (run->state == CHAIN_RUNNING) {
        chain->found = true;
        return NULL;
    }
    SCNCutscene* cutscene = &run->cutscene;
    if (run->state == CHAIN_NONE) {
        run->state = CHAIN_RUNNING;
        bool before = chain->found;
        chain->found = false;
        SCNCutscene_Scene scene = { 0 };
        scene.map = chain->map;
        // With the file of a load, without what other cutscenes carry to it: only its own calls are used, and in a map that
        // reuses its slots many times (scene/03/mfsy) each one would run all the others
        scene.chain = load == NULL ? chain : NULL;
        scene.folder = load != NULL ? load->folder : NULL;
        if (!SCNCutscene_Run(chain->program, slot, load != NULL ? load->name : NULL, frames, &scene, cutscene)) {
            chain->ok = false;
            memset(cutscene, 0, sizeof(*cutscene));
        }
        run->state = CHAIN_DONE;
        run->partial = chain->found;
        chain->found = before;
    }
    chain->found |= run->partial;
    return cutscene->found ? cutscene : NULL;
}

// The same of a slot with its file of the chain, NULL also if its frames aren't known
static const SCNCutscene* ChainCutscene(SCNCutscene_Chain* chain, uint32_t slot) {
    return slot < chain->slotCount && chain->frames[slot] != 0 ?
        RunBefore(chain, &chain->runs[slot], slot, NULL, chain->frames[slot]) : NULL;
}

// The same with the file of a load
static const SCNCutscene* LoadCutscene(SCNCutscene_Chain* chain, uint32_t load) {
    return load < chain->loadCount && chain->loadRuns != NULL && chain->loadFrames[load] != 0 ?
        RunBefore(chain, &chain->loadRuns[load], (uint32_t)chain->loads[load].number, &chain->loads[load],
            chain->loadFrames[load]) : NULL;
}

#define SET_NONE(indexes) memset((indexes), 0xFF, sizeof(indexes))   // -1 in each one

static void InitCarry(Carry* carry) {
    memset(carry, 0, sizeof(*carry));
    carry->marker = CARRY_MARKER;
    carry->previous = -1;
    for (int h = 0; h < CARRY_HANDS; h++)
        carry->hands[h].on = carry->hands[h].last = carry->hands[h].turn = carry->hands[h].shape = -1;
    SET_NONE(carry->handControls);
    SET_NONE(carry->banks);
    SET_NONE(carry->attaches);
    SET_NONE(carry->parts);
    SET_NONE(carry->images);
    SET_NONE(carry->scales);
    SET_NONE(carry->cloths);
    SET_NONE(carry->shadows);
    SET_NONE(carry->looks);
    SET_NONE(carry->necks);
    SET_NONE(carry->blends);
    SET_NONE(carry->hairSpeeds);
    SET_NONE(carry->grips);
    SET_NONE(carry->blurs);
    SET_NONE(carry->blurSizes);
    SET_NONE(carry->hairValues);
    SET_NONE(carry->clothFlags);
    SET_NONE(carry->clothResets);
    SET_NONE(carry->sources);
    carry->text = -1;
    carry->border = -1;
    carry->twist = -1;
    carry->lamp = -1;
}

void CutsceneCarry_Load(VM_Memory* memory, const VM_Snapshot* snapshot, Carry* carry) {
    uint32_t address = VM_GAME_BASE + CARRY_OFFSET;
    bool known = snapshot != NULL ? VM_LoadSnapshotGame(snapshot, address, sizeof(*carry), carry) :
        VM_LoadGame(memory, address, sizeof(*carry), carry);
    if (!known || carry->marker != CARRY_MARKER)
        InitCarry(carry);
}

static void StoreCarry(VM_Memory* memory, const Carry* carry) {
    VM_StoreGame(memory, VM_GAME_BASE + CARRY_OFFSET, sizeof(*carry), carry);
}

// Adds an element to a pool of the context. Evaluates to its index, -1 on a memory error
#define POOL(c, pool, count, element) \
    (GROWARRAY_PUSH((c)->pool, (c)->count, 32, element) ? (int32_t)(c)->count - 1 : ((c)->ok = false, -1))

// The start of the calls on a character, the same in all of them
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
} CallHead;

#define HAS_CALL_HEAD(type) \
    _Static_assert(offsetof(type, character) == offsetof(CallHead, character), #type " starts as CallHead")
HAS_CALL_HEAD(SCNCutscene_Attach);
HAS_CALL_HEAD(SCNCutscene_PartMotion);
HAS_CALL_HEAD(SCNCutscene_Image);
HAS_CALL_HEAD(SCNCutscene_Scale);
HAS_CALL_HEAD(SCNCutscene_ClothType);
HAS_CALL_HEAD(SCNCutscene_ClothReset);
HAS_CALL_HEAD(SCNCutscene_LookAt);
HAS_CALL_HEAD(SCNCutscene_Neck);
HAS_CALL_HEAD(SCNCutscene_MotionBlend);
HAS_CALL_HEAD(SCNCutscene_HairSpeed);
HAS_CALL_HEAD(SCNCutscene_Blur);
HAS_CALL_HEAD(SCNCutscene_Grip);
HAS_CALL_HEAD(SCNCutscene_Shadow);

// The entry of a character in a list of the carried state, whose entries are the indexes of its calls in a pool (elements
// of size bytes): the one that it has, else the first free one. -1 if there is none. found: it has one
static int FindEntry(const int32_t* entries, int count, const void* pool, size_t size, uint32_t character, bool* found) {
    int empty = -1;
    for (int i = 0; i < count; i++) {
        if (entries[i] < 0) {
            empty = empty < 0 ? i : empty;
            continue;
        }
        uint32_t other;
        memcpy(&other, (const uint8_t*)pool + entries[i] * size + offsetof(CallHead, character), sizeof(other));
        if (other == character) {
            *found = true;
            return i;
        }
    }
    *found = false;
    return empty;
}

#define FIND_ENTRY(entries, pool, character, found) \
    FindEntry((entries), (int)(sizeof(entries) / sizeof((entries)[0])), (pool), sizeof(*(pool)), (character), (found))

// A HandControl stays until another motion plays on its hand (HandMotion, PlayHandMotion)
static void CarryHandControls(Context* c, Carry* carry, const SCNCutscene_Hand* call) {
    bool control = call->function == SCNGAME_HAND_CONTROL;
    int32_t* controls = carry->handControls;
    int count = 0, last = -1;
    for (int i = 0; i < CARRY_HAND_CONTROLS && controls[i] >= 0; i++) {
        const SCNCutscene_Hand* other = &c->poolHands[controls[i]];
        bool same = other->character == call->character && other->side == call->side;
        if (same && !control)
            continue;
        if (same)
            last = count;
        controls[count++] = controls[i];
    }
    for (int i = count; i < CARRY_HAND_CONTROLS; i++)
        controls[i] = -1;
    if (control && count < CARRY_HAND_CONTROLS &&
        (last < 0 || !CutsceneCalls_SameHandControl(&c->poolHands[controls[last]], call)))
        controls[count] = POOL(c, poolHands, poolHandCount, *call);
}

// A call for a hand at a clock: the last one of the hand, the last HandMotion, and the angles of the wrist that the
// HandTurn calls leave (as a call that sets them)
static void CarryHandCall(Context* c, Carry* carry, const SCNCutscene_Hand* call, uint32_t clock) {
    SCNCutscene_Hand hand = *call;
    hand.before = clock;
    if (hand.function == SCNGAME_HAND || hand.function == SCNGAME_HAND_MOTION || hand.function == SCNGAME_HAND_CONTROL)
        CarryHandControls(c, carry, &hand);
    if (hand.function == SCNGAME_HAND_CONTROL)
        return;
    CarryHand* entry = NULL;
    for (int h = 0; h < CARRY_HANDS; h++) {
        CarryHand* candidate = &carry->hands[h];
        if (candidate->character == hand.character && candidate->side == hand.side) {
            entry = candidate;
            break;
        }
        if (candidate->character == 0 && entry == NULL)
            entry = candidate;
    }
    if (entry == NULL)
        return;
    if (hand.function == SCNGAME_HAND_TURN) {
        const SCNCutscene_Hand* previous = entry->turn >= 0 ? &c->poolHands[entry->turn] : NULL;
        for (int a = 0; a < 3; a++) {
            uint32_t flags = hand.flags >> (a * 2);
            int32_t angle = previous != NULL ? previous->pose[0][a] : 0;
            hand.pose[0][a] = ((flags & 1) ? hand.pose[0][a] : angle) + ((flags & 2) ? hand.pose[0][a] : 0);
        }
        hand.flags = SCNCUTSCENE_TURN_SET;
    }
    int32_t index = POOL(c, poolHands, poolHandCount, hand);
    if (index < 0)
        return;
    entry->character = hand.character;
    entry->side = hand.side;
    if (hand.function == SCNGAME_HAND_TURN || hand.function == SCNGAME_BODY_HAND || hand.function == SCNGAME_BODY_HAND_POSE) {
        *(hand.function == SCNGAME_HAND_TURN ? &entry->turn : &entry->shape) = index;
        return;
    }
    if (hand.function == SCNGAME_HAND)
        entry->on = index;
    entry->last = index;
}

// An Attach or a Detach: the character stays attached to the other one, or no longer is
static void CarryAttachCall(Context* c, Carry* carry, const SCNCutscene_Attach* call) {
    bool found;
    int entry = FIND_ENTRY(carry->attaches, c->poolAttaches, call->character, &found);
    if (call->parent == 0) {
        if (found)
            carry->attaches[entry] = -1;
    } else if (entry >= 0)
        carry->attaches[entry] = POOL(c, poolAttaches, poolAttachCount, *call);
}

// A Grip stays until the object is detached
static void CarryGripCall(Context* c, Carry* carry, const SCNCutscene_Grip* call) {
    bool found;
    int entry = FIND_ENTRY(carry->grips, c->poolGrips, call->character, &found);
    if (entry < 0 || (!call->held && !found))
        return;
    // The same element for a call that is repeated, as ClothFlagsIndex
    for (uint32_t i = 0; i < c->poolGripCount && call->held; i++) {
        const SCNCutscene_Grip* old = &c->poolGrips[i];
        if (old->character == call->character && old->address == call->address &&
            memcmp(old->position, call->position, sizeof(old->position)) == 0 && memcmp(old->angles, call->angles, sizeof(old->angles)) == 0) {
            carry->grips[entry] = (int32_t)i;
            return;
        }
    }
    carry->grips[entry] = call->held ? POOL(c, poolGrips, poolGripCount, *call) : -1;
}

// A PartMotion or a PartMotionStop at a clock: the motion goes on, or no longer plays. The game doesn't play again the
// motion that already plays there (0x0C10D700)
static void CarryPartCall(Context* c, Carry* carry, const SCNCutscene_PartMotion* call, uint32_t clock) {
    bool found;
    int entry = FIND_ENTRY(carry->parts, c->poolParts, call->character, &found);
    if (call->motion == 0) {
        if (found)
            carry->parts[entry] = -1;
        return;
    }
    if (entry < 0 || (found && CutsceneCalls_SamePartMotion(&c->poolParts[carry->parts[entry]], call)))
        return;
    SCNCutscene_PartMotion part = *call;
    part.before = clock;
    carry->parts[entry] = POOL(c, poolParts, poolPartCount, part);
}

void CutsceneCarry_SetDoor(VM_Memory* memory, uint32_t door) {
    Carry carry;
    CutsceneCarry_Load(memory, NULL, &carry);
    if (carry.door == door)
        return;
    carry.door = door;
    StoreCarry(memory, &carry);
}

uint32_t CutsceneCarry_TakeDoor(VM_Memory* memory) {
    Carry carry;
    CutsceneCarry_Load(memory, NULL, &carry);
    CutsceneCarry_SetDoor(memory, 0);
    return carry.door;
}

void CutsceneCarry_SetNearDoor(VM_Memory* memory, uint32_t door) {
    Carry carry;
    CutsceneCarry_Load(memory, NULL, &carry);
    carry.nearDoor = door;
    StoreCarry(memory, &carry);
}

uint32_t CutsceneCarry_NearDoor(VM_Memory* memory) {
    Carry carry;
    CutsceneCarry_Load(memory, NULL, &carry);
    return carry.nearDoor;
}

uint32_t CutsceneCarry_ItemList(const VM_Call* call, VM_Memory* memory) {
    Carry carry;
    CutsceneCarry_Load(memory, NULL, &carry);
    if (call->count >= 2 && VM_Known(call, 0) && call->values[0] == 0) {
        carry.itemList = VM_Known(call, 1) ? call->values[1] : 0;
        StoreCarry(memory, &carry);
    }
    return carry.itemList;
}

// A CharacterImage or an ItemModel: the character keeps the model
static void CarryImageCall(Context* c, Carry* carry, const SCNCutscene_Image* call) {
    bool found;
    int entry = FIND_ENTRY(carry->images, c->poolImages, call->character, &found);
    if (entry >= 0)
        carry->images[entry] = POOL(c, poolImages, poolImageCount, *call);
    // The panels of the new model start again with its flags (0x0C0AE1DC)
    for (int i = 0; i < CARRY_CLOTH_FLAGS; i++) {
        if (carry->clothFlags[i] >= 0 && c->poolClothFlags[carry->clothFlags[i]].character == call->character)
            carry->clothFlags[i] = -1;
    }
    // And the time of its hair (0x0C131DC2)
    for (int i = 0; i < CARRY_HAIR_SPEEDS; i++) {
        if (carry->hairSpeeds[i] >= 0 && c->poolHairSpeeds[carry->hairSpeeds[i]].character == call->character)
            carry->hairSpeeds[i] = -1;
    }
}

// A CharacterScale: the character keeps the scale
static void CarryScaleCall(Context* c, Carry* carry, const SCNCutscene_Scale* call) {
    bool found;
    int entry = FIND_ENTRY(carry->scales, c->poolScales, call->character, &found);
    if (entry >= 0)
        carry->scales[entry] = POOL(c, poolScales, poolScaleCount, *call);
}

// A ClothType: the character keeps the type
static void CarryClothCall(Context* c, Carry* carry, const SCNCutscene_ClothType* call) {
    bool found;
    int entry = FIND_ENTRY(carry->cloths, c->poolClothTypes, call->character, &found);
    if (entry >= 0)
        carry->cloths[entry] = POOL(c, poolClothTypes, poolClothTypeCount, *call);
}

// The calls of the cloth that the programs repeat take the same element of the pool: the carried state is then the same, and
// the search of the paths recognizes the states of the memory already seen
static int32_t ClothFlagsIndex(Context* c, const SCNCutscene_ClothFlags* call) {
    for (uint32_t i = 0; i < c->poolClothFlagCount; i++) {
        const SCNCutscene_ClothFlags* old = &c->poolClothFlags[i];
        if (old->character == call->character && old->address == call->address && old->bits == call->bits && old->on == call->on)
            return (int32_t)i;
    }
    return POOL(c, poolClothFlags, poolClothFlagCount, *call);
}

static int32_t ClothResetIndex(Context* c, const SCNCutscene_ClothReset* call) {
    for (uint32_t i = 0; i < c->poolClothResetCount; i++) {
        if (c->poolClothResets[i].character == call->character && c->poolClothResets[i].address == call->address)
            return (int32_t)i;
    }
    return POOL(c, poolClothResets, poolClothResetCount, *call);
}

// A ClothFlags: the character keeps the bits
static void CarryClothFlagsCall(Context* c, Carry* carry, const SCNCutscene_ClothFlags* call) {
    int slot = -1;
    for (int i = 0; i < CARRY_CLOTH_FLAGS; i++) {
        const SCNCutscene_ClothFlags* last = carry->clothFlags[i] >= 0 ? &c->poolClothFlags[carry->clothFlags[i]] : NULL;
        if (last != NULL && last->character == call->character && last->bits == call->bits) {
            slot = i;
            break;
        }
        if (last == NULL && slot < 0)
            slot = i;
    }
    if (slot >= 0)
        carry->clothFlags[slot] = ClothFlagsIndex(c, call);
}

// An OsageReset: the hair and the cloth of the character start again in the next cutscene
static void CarryClothResetCall(Context* c, Carry* carry, const SCNCutscene_ClothReset* call) {
    bool found;
    int entry = FIND_ENTRY(carry->clothResets, c->poolClothResets, call->character, &found);
    if (entry >= 0)
        carry->clothResets[entry] = ClothResetIndex(c, call);
}

// A music command or a command of the value of a slot, at a clock
static void CarrySoundCall(Context* c, Carry* carry, const SCNCutscene_Sound* call, uint32_t clock) {
    uint32_t operation = call->command & 0xFF;
    if (operation != SCNCUTSCENE_SOUND_MUSIC && operation != SCNCUTSCENE_SOUND_SLOT)
        return;
    SCNCutscene_Sound sound = *call;
    sound.before = clock;
    int32_t index = POOL(c, poolSounds, poolSoundCount, sound);
    if (index < 0)
        return;
    if (carry->soundCount == CARRY_SOUNDS) {
        memmove(carry->sounds, carry->sounds + 1, (CARRY_SOUNDS - 1) * sizeof(int32_t));
        carry->soundCount--;
    }
    carry->sounds[carry->soundCount++] = index;
}

static void CarryBankCall(Context* c, Carry* carry, const SCNCutscene_Bank* call, uint32_t clock) {
    SCNCutscene_Bank bank = *call;
    bank.before = clock;
    int32_t index = POOL(c, poolBanks, poolBankCount, bank);
    if (index >= 0 && bank.slot < CARRY_BANKS)
        carry->banks[bank.slot] = index;
}

static void CarrySourceCall(Context* c, Carry* carry, const SCNCutscene_Source* call) {
    carry->sources[call->source - 1] = POOL(c, poolSources, poolSourceCount, *call);
}

// The first Border shown stays until it is taken away
static void CarryBorderCall(Context* c, Carry* carry, const SCNCutscene_Border* call, uint32_t clock) {
    SCNCutscene_Border border = *call;
    border.before = clock;
    if (!call->shown)
        carry->border = -1;
    else if (carry->border < 0)
        carry->border = POOL(c, poolBorders, poolBorderCount, border);
}

static void CarryNeckCall(Context* c, Carry* carry, const SCNCutscene_Neck* call) {
    bool found;
    int entry = FIND_ENTRY(carry->necks, c->poolNecks, call->character, &found);
    if (entry < 0)
        return;
    // The same element for a call that is repeated, as ClothFlagsIndex
    for (uint32_t i = 0; i < c->poolNeckCount; i++) {
        const SCNCutscene_Neck* old = &c->poolNecks[i];
        if (old->character == call->character && old->address == call->address && old->value == call->value) {
            carry->necks[entry] = (int32_t)i;
            return;
        }
    }
    carry->necks[entry] = POOL(c, poolNecks, poolNeckCount, *call);
}

static void CarryBlendCall(Context* c, Carry* carry, const SCNCutscene_MotionBlend* call) {
    bool found;
    int entry = FIND_ENTRY(carry->blends, c->poolBlends, call->character, &found);
    if (entry < 0)
        return;
    // The same element for a call that is repeated, as ClothFlagsIndex
    for (uint32_t i = 0; i < c->poolBlendCount; i++) {
        const SCNCutscene_MotionBlend* old = &c->poolBlends[i];
        if (old->character == call->character && old->address == call->address && old->on == call->on) {
            carry->blends[entry] = (int32_t)i;
            return;
        }
    }
    carry->blends[entry] = POOL(c, poolBlends, poolBlendCount, *call);
}

static void CarryHairSpeedCall(Context* c, Carry* carry, const SCNCutscene_HairSpeed* call) {
    bool found;
    int entry = FIND_ENTRY(carry->hairSpeeds, c->poolHairSpeeds, call->character, &found);
    if (entry < 0)
        return;
    // The same element for a call that is repeated, as ClothFlagsIndex
    for (uint32_t i = 0; i < c->poolHairSpeedCount; i++) {
        const SCNCutscene_HairSpeed* old = &c->poolHairSpeeds[i];
        if (old->character == call->character && old->address == call->address && old->speed == call->speed) {
            carry->hairSpeeds[entry] = (int32_t)i;
            return;
        }
    }
    carry->hairSpeeds[entry] = POOL(c, poolHairSpeeds, poolHairSpeedCount, *call);
}

static void CarryHairValueCall(Context* c, Carry* carry, const SCNCutscene_HairValue* call) {
    int slot = -1;
    for (int i = 0; i < CARRY_HAIR_VALUES; i++) {
        int32_t last = carry->hairValues[i];
        if (last >= 0 && c->poolHairValues[last].kind == call->kind) {
            slot = i;
            break;
        }
        if (last < 0 && slot < 0)
            slot = i;
    }
    if (slot < 0)
        return;
    // The same element for a call that is repeated, as ClothFlagsIndex
    for (uint32_t i = 0; i < c->poolHairValueCount; i++) {
        const SCNCutscene_HairValue* old = &c->poolHairValues[i];
        if (old->kind == call->kind && old->address == call->address && old->value == call->value) {
            carry->hairValues[slot] = (int32_t)i;
            return;
        }
    }
    carry->hairValues[slot] = POOL(c, poolHairValues, poolHairValueCount, *call);
}

static void CarryTwistCall(Context* c, Carry* carry, const SCNCutscene_ArmTwist* call) {
    // The same element for a call that is repeated, as ClothFlagsIndex
    for (uint32_t i = 0; i < c->poolTwistCount; i++) {
        if (c->poolTwists[i].address == call->address && c->poolTwists[i].share == call->share) {
            carry->twist = (int32_t)i;
            return;
        }
    }
    carry->twist = POOL(c, poolTwists, poolTwistCount, *call);
}

// A LookAt limits again a neck that was free
static void CarryNeckOfLook(Context* c, Carry* carry, const SCNCutscene_LookAt* look) {
    bool found = false;
    int entry = FIND_ENTRY(carry->necks, c->poolNecks, look->character, &found);
    if (entry < 0 || !found || c->poolNecks[carry->necks[entry]].value != SCNCUTSCENE_NECK_FREE)
        return;
    SCNCutscene_Neck neck = { .address = look->address, .character = look->character, .value = SCNCUTSCENE_NECK_WIDEST };
    CarryNeckCall(c, carry, &neck);
}

// A LookAt: the character keeps looking there until it is told to stop. known: the point is
static void CarryLookCall(Context* c, Carry* carry, const SCNCutscene_LookAt* call, bool known) {
    if (call->mode >= 0)
        CarryNeckOfLook(c, carry, call);
    bool found;
    int entry = FIND_ENTRY(carry->looks, c->poolLooks, call->character, &found);
    if (entry < 0)
        return;
    if (call->mode < 0 || !known) {
        carry->looks[entry] = -1;
        return;
    }
    // The same element for a call that is repeated, as ClothFlagsIndex
    SCNCutscene_LookAt look = *call;
    look.frame = 0;
    for (uint32_t i = 0; i < c->poolLookCount; i++) {
        const SCNCutscene_LookAt* old = &c->poolLooks[i];
        if (old->character == look.character && old->address == look.address && old->mode == look.mode &&
            old->source == look.source && old->sourceNode == look.sourceNode &&
            memcmp(old->point, look.point, sizeof(look.point)) == 0) {
            carry->looks[entry] = (int32_t)i;
            return;
        }
    }
    carry->looks[entry] = POOL(c, poolLooks, poolLookCount, look);
}

// A call of the shadow of a character: the state that it leaves
static void CarryShadowCall(Context* c, Carry* carry, const SCNCutscene_Shadow* call) {
    bool found;
    int entry = FIND_ENTRY(carry->shadows, c->poolShadows, call->character, &found);
    if (entry < 0)
        return;
    SCNCutscene_ShadowState state = { .lights = SCNCUTSCENE_SHADOW_LIGHTS, .reach = SCNCUTSCENE_SHADOW_REACH };
    if (found)
        state = c->poolShadows[carry->shadows[entry]].state;
    SCNCutscene_ApplyShadow(&state, call);
    // The same element for a call that is repeated, as ClothFlagsIndex
    for (uint32_t i = 0; i < c->poolShadowCount; i++) {
        const SCNCutscene_Shadow* old = &c->poolShadows[i];
        if (old->character == call->character && old->address == call->address && old->state.set == state.set &&
            old->state.on == state.on && old->state.kind == state.kind && old->state.fixed == state.fixed &&
            old->state.ground == state.ground && old->state.lights == state.lights && old->state.reach == state.reach) {
            carry->shadows[entry] = (int32_t)i;
            return;
        }
    }
    SCNCutscene_Shadow shadow = { .address = call->address, .character = call->character,
        .operation = SCNCUTSCENE_SHADOW_STATE_OP, .state = state };
    carry->shadows[entry] = POOL(c, poolShadows, poolShadowCount, shadow);
}

static void CarryLampCall(Context* c, Carry* carry, const SCNCutscene_Lamp* call) {
    carry->lamp = POOL(c, poolLamps, poolLampCount, *call);
}

// The trail stays on until it is switched off, with its last size
static void CarryBlurCall(Context* c, Carry* carry, const SCNCutscene_Blur* call) {
    int32_t* entries = call->sized ? carry->blurSizes : carry->blurs;
    bool found;
    int entry = FindEntry(entries, CARRY_BLURS, c->poolBlurs, sizeof(*c->poolBlurs), call->character, &found);
    bool on = call->sized || call->part != 0;
    if (entry < 0 || (!on && !found))
        return;
    // The same element for a call that is repeated, as ClothFlagsIndex
    for (uint32_t i = 0; i < c->poolBlurCount && on; i++) {
        const SCNCutscene_Blur* old = &c->poolBlurs[i];
        if (old->character == call->character && old->address == call->address && old->sized == call->sized &&
            old->part == call->part && old->copies == call->copies && old->steps == call->steps) {
            entries[entry] = (int32_t)i;
            return;
        }
    }
    entries[entry] = on ? POOL(c, poolBlurs, poolBlurCount, *call) : -1;
}

static void CarryTextCall(Context* c, Carry* carry, const SCNCutscene_Text* call) {
    carry->text = call->shown ? POOL(c, poolTexts, poolTextCount, *call) : -1;
}

// A Fade: its last color stays over the screen (the first one with 0 frames)
static void CarryScreenCall(Carry* carry, const SCNCutscene_Screen* call, uint32_t clock) {
    carry->screenCall = *call;
    carry->screenClock = clock;
    carry->screenEnded = 0;
    const uint8_t* color = call->frames == 0 ? call->from : call->to;
    carry->screen = (SCNCutscene_Screen) { .address = call->address, .function = call->function };
    memcpy(carry->screen.from, color, sizeof(carry->screen.from));
    memcpy(carry->screen.to, color, sizeof(carry->screen.to));
}

// The map: the calls of a cutscene played before at their frames before its end
static void ApplyPlayedMap(const Context* c, const SCNCutscene* played, uint32_t frames, VM_Memory* memory) {
    if (c->map == NULL || !played->mapFollowed || played->mapCallCount == 0)
        return;
    SCNMap_State state;
    CutsceneCalls_StartMap(c, memory);
    SCNMap_Load(c->map, memory, &state);
    for (uint32_t i = 0; i < played->mapCallCount; i++) {
        SCNMap_Call call = played->mapCalls[i];
        call.frame = (int32_t)call.frame - (int32_t)frames;
        SCNMap_Apply(c->map, &state, &call);
    }
    SCNMap_Advance(&state, 0);
    SCNMap_Store(memory, &state);
}

// The characters: placed, shown or hidden, woken or put to sleep, attached
static void ApplyPlayedCharacters(const SCNCutscene* played, VM_Memory* memory) {
    const uint32_t selected[3] = { SCNCUTSCENE_PLACE_X, SCNCUTSCENE_PLACE_Y, SCNCUTSCENE_PLACE_Z };
    for (uint32_t i = 0; i < played->placeCount; i++) {
        const SCNCutscene_Place* place = &played->places[i];
        uint32_t entry = CutsceneCalls_CharacterEntry(memory, place->character, true);
        if (entry == 0)
            continue;
        uint32_t field = entry + (place->angle ? CHARACTER_ANGLE : CHARACTER_POSITION);
        for (int v = 0; v < 3; v++) {
            if (!(place->flags & selected[v]))
                continue;
            uint32_t value = place->values[v];
            bool known = (place->known >> v) & 1;
            if (place->flags & SCNCUTSCENE_PLACE_ADD) {
                bool currentKnown;
                uint32_t current = CutsceneCalls_ReadWord(memory, field + v * 4, &currentKnown);
                known &= currentKnown;
                if (place->angle)
                    value += current;
                else {
                    float a, b;
                    memcpy(&a, &current, 4);
                    memcpy(&b, &value, 4);
                    a += b;
                    memcpy(&value, &a, 4);
                }
            }
            CutsceneCalls_WriteWord(memory, field + v * 4, value, known);
        }
        CutsceneCalls_WriteWord(memory, entry + (place->angle ? CHARACTER_ANGLE_CALL : CHARACTER_POSITION_CALL), place->address, true);
    }
    for (uint32_t i = 0; i < played->displayCount; i++) {
        const SCNCutscene_Display* display = &played->displays[i];
        uint32_t entry = CutsceneCalls_CharacterEntry(memory, display->character, true);
        if (entry == 0)
            continue;
        uint8_t byte = display->on ? 1 : 0;
        VM_WriteMemory(memory, entry + (display->active ? CHARACTER_ACTIVE : CHARACTER_DISPLAY), 1, &byte, 1);
        CutsceneCalls_WriteWord(memory, entry + (display->active ? CHARACTER_ACTIVE_CALL : CHARACTER_DISPLAY_CALL), display->address, true);
    }
    for (uint32_t i = 0; i < played->attachCount; i++) {
        if (played->attaches[i].parent != 0)
            CutsceneCalls_Attaches(memory, &(VM_Call) { .id = SCNGAME_ATTACH, .count = 1, .known = 1,
                .values = { played->attaches[i].character } });
    }
}

// The calls of a cutscene played before that change the carried state
static void CarryPlayedCalls(Context* c, Carry* carry, const SCNCutscene* played) {
    // Those carried to it are already in the state
#define OWN_CALLS(calls, count) for (uint32_t i = 0; i < played->count; i++) if (!played->calls[i].carried)
    OWN_CALLS(hands, handCount)
        CarryHandCall(c, carry, &played->hands[i], carry->clock + played->hands[i].frame);
    OWN_CALLS(sounds, soundCount)
        CarrySoundCall(c, carry, &played->sounds[i], carry->clock + played->sounds[i].frame);
    OWN_CALLS(banks, bankCount)
        CarryBankCall(c, carry, &played->banks[i], carry->clock + played->banks[i].frame);
    OWN_CALLS(attaches, attachCount)
        CarryAttachCall(c, carry, &played->attaches[i]);
    OWN_CALLS(partMotions, partMotionCount)
        CarryPartCall(c, carry, &played->partMotions[i], carry->clock + played->partMotions[i].frame);
    OWN_CALLS(images, imageCount)
        CarryImageCall(c, carry, &played->images[i]);
    OWN_CALLS(scales, scaleCount)
        CarryScaleCall(c, carry, &played->scales[i]);
    OWN_CALLS(borders, borderCount)
        CarryBorderCall(c, carry, &played->borders[i], carry->clock + played->borders[i].frame);
    OWN_CALLS(lamps, lampCount)
        CarryLampCall(c, carry, &played->lamps[i]);
    OWN_CALLS(grips, gripCount)
        CarryGripCall(c, carry, &played->grips[i]);
    OWN_CALLS(blurs, blurCount)
        CarryBlurCall(c, carry, &played->blurs[i]);
    OWN_CALLS(shadows, shadowCount)
        CarryShadowCall(c, carry, &played->shadows[i]);
    OWN_CALLS(necks, neckCount)
        CarryNeckCall(c, carry, &played->necks[i]);
    OWN_CALLS(hairSpeeds, hairSpeedCount)
        CarryHairSpeedCall(c, carry, &played->hairSpeeds[i]);
    OWN_CALLS(hairValues, hairValueCount)
        CarryHairValueCall(c, carry, &played->hairValues[i]);
    OWN_CALLS(twists, twistCount)
        CarryTwistCall(c, carry, &played->twists[i]);
    OWN_CALLS(blends, blendCount)
        CarryBlendCall(c, carry, &played->blends[i]);
    OWN_CALLS(looks, lookCount)
        CarryLookCall(c, carry, &played->looks[i], true);
    OWN_CALLS(texts, textCount)
        CarryTextCall(c, carry, &played->texts[i]);
    OWN_CALLS(clothTypes, clothTypeCount)
        CarryClothCall(c, carry, &played->clothTypes[i]);
    OWN_CALLS(clothFlags, clothFlagCount) {
        const SCNCutscene_ClothFlags* flags = &played->clothFlags[i];
        const SCNCutscene_Image* image = SCNCutscene_ImageAt(played, flags->character, UINT32_MAX);
        if (image == NULL || image->carried || flags->frame >= image->frame + SCNCUTSCENE_CLOTH_SETUP)
            CarryClothFlagsCall(c, carry, flags);
    }
#undef OWN_CALLS
    // Those carried to it are the same as here
    for (uint32_t i = 0; i < played->sourceCount; i++)
        CarrySourceCall(c, carry, &played->sources[i]);
    if (played->screenCount > 0) {
        const SCNCutscene_Screen* last = &played->screens[played->screenCount - 1];
        CarryScreenCall(carry, last, carry->clock + last->frame);
    }
}

// What a cutscene played before leaves: its calls change the carried state, the state of the map and the characters,
// and its frames pass. Returns them
static uint32_t PlayedBefore(Context* c, uint32_t slot, VM_Memory* memory) {
    Carry carry;
    CutsceneCarry_Load(memory, NULL, &carry);
    // The slot has another file on this path: what the chain knows of the slot is of another cutscene
    bool other = slot < CARRY_SLOTS && (carry.otherFiles[slot / 32] & (1u << (slot % 32)));
    const SCNCutscene* played = other ? NULL : ChainCutscene(c->scene->chain, slot);
    carry.previous = (int32_t)slot;
    if (slot < CARRY_SLOTS)
        carry.played[slot / 32] |= 1u << (slot % 32);
    uint32_t frames = !other && slot < c->scene->chain->slotCount ? c->scene->chain->frames[slot] : 0;
    for (int i = 0; other && i < CARRY_OTHERS; i++) {
        if (carry.others[i].slot == slot + 1) {
            frames = carry.others[i].frames;
            played = LoadCutscene(c->scene->chain, carry.others[i].load);
        }
    }
    if (played != NULL) {
        ApplyPlayedMap(c, played, frames, memory);
        ApplyPlayedCharacters(played, memory);
        CarryPlayedCalls(c, &carry, played);
    }
    // Its hair and its cloth have already started again in the cutscene
    SET_NONE(carry.clothResets);
    carry.clock += frames;
    StoreCarry(memory, &carry);
    return frames;
}

// The load of the chain (index) that a call makes in a slot, with its frames known, -1 if none
static int32_t ChainLoad(const Context* c, const VM_Call* call, uint32_t slot) {
    const SCNCutscene_Chain* chain = c->scene->chain;
    for (uint32_t i = 0; i < chain->loadCount; i++) {
        const SD_Reference* load = &chain->loads[i];
        if (load->kind == SD_SEQUENCE && load->number == (int32_t)slot && chain->loadFrames[i] != 0 &&
            CutsceneCalls_LoadsFile(c->program, call, load->name, load->folder))
            return (int32_t)i;
    }
    return -1;
}

const SD_Reference* CutsceneCarry_PackageFile(const Context* c, uint32_t slot) {
    const SCNCutscene_Chain* chain = c->scene != NULL ? c->scene->chain : NULL;
    const SD_Reference* found = NULL;
    for (uint32_t i = 0; chain != NULL && c->folder != NULL && i < chain->loadCount; i++) {
        const SD_Reference* load = &chain->loads[i];
        if (load->kind != SD_SEQUENCE || load->number != (int32_t)slot || !Text_EqualsIgnoreCase(load->folder, c->folder))
            continue;
        if (found != NULL && !Text_EqualsIgnoreCase(found->name, load->name))
            return NULL;
        found = load;
    }
    return found;
}

bool CutsceneCarry_PackageMap(const Context* c, SCNMap_State* state) {
    const SCNCutscene_Chain* chain = c->scene->chain;
    if (chain == NULL || c->folder == NULL)
        return false;
    uint32_t tried = 0;
    for (uint32_t slot = c->slot; slot-- > 0 && tried < PACKAGE_MAP_TRIES;) {
        const SD_Reference* file = CutsceneCarry_PackageFile(c, slot);
        if (file == NULL)
            continue;
        uint32_t frames = chain->loadFrames[file - chain->loads];
        if (frames == 0)
            continue;
        tried++;
        // Without the state of the start of the map: that of its path, from the entry point
        SCNCutscene_Scene scene = { .map = c->map, .time = c->scene->time, .folder = c->folder };
        SCNCutscene before;
        if (!SCNCutscene_Run(c->program, slot, file->name, frames, &scene, &before))
            return false;
        bool entry = before.found && before.start == c->program->scn->header.entry &&
            SCNCutscene_MapAt(&before, c->map, frames, state);
        SCNCutscene_Free(&before);
        if (entry)
            return true;
    }
    return false;
}

void CutsceneCarry_SlotFiles(Context* c, const Carry* carry) {
    const SCNCutscene_Chain* chain = c->scene->chain;
    c->reloaded = c->left = false;
    memcpy(c->played, carry->played, sizeof(c->played));
    for (uint32_t s = 0; s < CARRY_SLOTS; s++)
        c->slotFiles[s] = s < chain->slotCount && chain->files != NULL && !(carry->otherFiles[s / 32] & (1u << (s % 32))) ?
            chain->files[s] : NULL;
    for (int i = 0; i < CARRY_OTHERS; i++) {
        if (carry->others[i].slot != 0)
            c->slotFiles[carry->others[i].slot - 1] = &chain->loads[carry->others[i].load];
    }
}

void CutsceneCarry_LoadSlot(Context* c, uint32_t frame, const VM_Call* call) {
    if (c->scene == NULL || c->scene->chain == NULL || !VM_Known(call, 0) || call->values[0] != 0 || !VM_Known(call, 1) ||
        call->values[1] >= CARRY_SLOTS)
        return;
    uint32_t slot = call->values[1];
    int32_t load = ChainLoad(c, call, slot);
    const SD_Reference* file = load >= 0 ? &c->scene->chain->loads[load] : NULL;
    // Another file in the slot: it hasn't been played
    const SD_Reference* last = c->slotFiles[slot];
    if (file == NULL || last == NULL || strcmp(file->name, last->name) != 0 || strcmp(file->folder, last->folder) != 0)
        c->played[slot / 32] &= ~(1u << (slot % 32));
    c->slotFiles[slot] = file;
    // A cutscene of the SCEX chunk is in its slot until it starts
    if (slot == c->slot)
        c->reloaded = c->file != NULL ? !CutsceneCalls_LoadsFile(c->program, call, c->file, c->folder) : frame > 0;
}

// The calls of the path (without time) other than Cutscene that change what is carried to the cutscene, by kind. They
// return false if they don't tell enough to change it
typedef bool (*CarryFunction)(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory);

// The file loaded in a slot
static bool CarrySequence(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    (void)memory;
    const SCNCutscene_Chain* chain = c->scene->chain;
    if (chain->files == NULL || !VM_Known(call, 0) || call->values[0] != 0 || !VM_Known(call, 1) ||
        call->values[1] >= chain->slotCount || call->values[1] >= CARRY_SLOTS)
        return false;
    uint32_t slot = call->values[1], bit = 1u << (slot % 32);
    const SD_Reference* file = chain->files[slot];
    bool same = file != NULL && CutsceneCalls_LoadsFile(c->program, call, file->name, file->folder);
    bool wasOther = (carry->otherFiles[slot / 32] & bit) != 0;
    carry->otherFiles[slot / 32] = same ? carry->otherFiles[slot / 32] & ~bit : carry->otherFiles[slot / 32] | bit;
    int32_t load = same ? -1 : ChainLoad(c, call, slot);
    CarryOther* other = NULL;
    for (int i = 0; i < CARRY_OTHERS && other == NULL; i++) {
        if (carry->others[i].slot == slot + 1)
            other = &carry->others[i];
    }
    for (int i = 0; i < CARRY_OTHERS && other == NULL && load >= 0; i++) {
        if (carry->others[i].slot == 0)
            other = &carry->others[i];
    }
    // Another file than the one that was in the slot: it hasn't been played
    if (same ? wasOther : !wasOther || load < 0 || other == NULL || other->slot == 0 || other->load != (uint32_t)load)
        carry->played[slot / 32] &= ~bit;
    if (other != NULL)
        *other = load >= 0 ? (CarryOther) { slot + 1, chain->loadFrames[load], (uint32_t)load } : (CarryOther) { 0 };
    return true;
}

static bool CarryHands(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    SCNCutscene_Hand hand, calls[2];
    if (!CutsceneCalls_ReadHand(0, call, memory, &hand))
        return false;
    uint32_t count = CutsceneCalls_SplitHands(&hand, calls);
    for (uint32_t i = 0; i < count; i++)
        CarryHandCall(c, carry, &calls[i], carry->clock);
    return true;
}

static bool CarrySound(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    (void)memory;
    SCNCutscene_Sound sound;
    if (!CutsceneCalls_ReadSound(0, call, &sound))
        return false;
    CarrySoundCall(c, carry, &sound, carry->clock);
    return true;
}

static bool CarryBanks(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    (void)memory;
    SCNCutscene_Bank banks[SCNCUTSCENE_SOUND_SLOTS];
    uint32_t count = CutsceneCalls_ReadBanks(c, 0, call, banks);
    for (uint32_t i = 0; i < count; i++)
        CarryBankCall(c, carry, &banks[i], carry->clock);
    return count > 0;
}

static bool CarryAmbient(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    SCNCutscene_Sound sounds[2];
    uint32_t count = CutsceneCalls_AmbientSounds(0, call, sounds);
    for (uint32_t i = 0; i < count; i++)
        CarrySoundCall(c, carry, &sounds[i], carry->clock);
    for (uint32_t s = 1; s <= SCNCUTSCENE_SOURCES; s++) {
        int32_t index = carry->sources[s - 1];
        SCNCutscene_Source source;
        if (CutsceneCalls_ReadSource(0, call, memory, s, index >= 0 ? &c->poolSources[index] : NULL, &source))
            CarrySourceCall(c, carry, &source);
    }
    return true;
}

static bool CarryAttach(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    SCNCutscene_Attach attach;
    if (!CutsceneCalls_ReadAttach(0, call, memory, &attach))
        return false;
    CarryAttachCall(c, carry, &attach);
    SCNCutscene_Grip grip;
    if (call->id == SCNGAME_DETACH && CutsceneCalls_ReadGrip(0, call, memory, &grip))
        CarryGripCall(c, carry, &grip);
    return true;
}

static bool CarryPartMotion(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    (void)memory;
    SCNCutscene_PartMotion part;
    if (!CutsceneCalls_ReadPartMotion(0, call, &part))
        return false;
    CarryPartCall(c, carry, &part, carry->clock);
    return true;
}

static bool CarryImage(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    SCNCutscene_Image image;
    SCNCutscene_Scale scale;
    if (!CutsceneCalls_ReadModel(c, 0, call, memory, &image, &scale))
        return false;
    // The reading of the model has changed the state in the memory (the list of the items, the door)
    CutsceneCarry_Load(memory, NULL, carry);
    CarryImageCall(c, carry, &image);
    if (scale.character != 0)
        CarryScaleCall(c, carry, &scale);
    return true;
}

static bool CarryScale(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    SCNCutscene_Scale scale;
    if (!CutsceneCalls_ReadScale(0, call, memory, &scale))
        return false;
    CarryScaleCall(c, carry, &scale);
    return true;
}

static bool CarryClothType(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    (void)memory;
    SCNCutscene_ClothType cloth;
    if (!CutsceneCalls_ReadClothType(0, call, &cloth))
        return false;
    CarryClothCall(c, carry, &cloth);
    return true;
}

static bool CarryClothFlags(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    (void)memory;
    SCNCutscene_ClothFlags cloth;
    if (!CutsceneCalls_ReadClothFlags(0, call, &cloth))
        return false;
    CarryClothFlagsCall(c, carry, &cloth);
    return true;
}

static bool CarryClothReset(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    (void)memory;
    SCNCutscene_ClothReset reset;
    if (!CutsceneCalls_ReadClothReset(0, call, &reset))
        return false;
    CarryClothResetCall(c, carry, &reset);
    return true;
}

static bool CarryBorder(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    (void)memory;
    SCNCutscene_Border border;
    if (!CutsceneCalls_ReadBorder(0, call, &border))
        return false;
    CarryBorderCall(c, carry, &border, carry->clock);
    return true;
}

static bool CarryLook(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    SCNCutscene_LookAt look;
    bool known;
    if (!CutsceneCalls_ReadLookAt(c, 0, call, memory, &look, &known))
        return false;
    CarryLookCall(c, carry, &look, known);
    return true;
}

static bool CarryNeck(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    (void)memory;
    SCNCutscene_Neck neck;
    if (!CutsceneCalls_ReadNeck(0, call, &neck))
        return false;
    CarryNeckCall(c, carry, &neck);
    return true;
}

static bool CarryBlend(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    (void)memory;
    SCNCutscene_MotionBlend blend;
    if (!CutsceneCalls_ReadBlend(0, call, &blend))
        return false;
    CarryBlendCall(c, carry, &blend);
    return true;
}

static bool CarryGrip(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    SCNCutscene_Grip grip;
    if (!CutsceneCalls_ReadGrip(0, call, memory, &grip))
        return false;
    CarryGripCall(c, carry, &grip);
    return true;
}

static bool CarryBlur(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    (void)memory;
    SCNCutscene_Blur blur;
    if (!CutsceneCalls_ReadBlur(0, call, &blur))
        return false;
    CarryBlurCall(c, carry, &blur);
    return true;
}

static bool CarryHairSpeed(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    (void)memory;
    SCNCutscene_HairSpeed speed;
    if (!CutsceneCalls_ReadHairSpeed(0, call, &speed))
        return false;
    CarryHairSpeedCall(c, carry, &speed);
    return true;
}

static bool CarryHairValue(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    (void)memory;
    SCNCutscene_HairValue value;
    if (!CutsceneCalls_ReadHairValue(0, call, &value))
        return false;
    CarryHairValueCall(c, carry, &value);
    return true;
}

static bool CarryTwist(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    (void)memory;
    SCNCutscene_ArmTwist twist;
    if (!CutsceneCalls_ReadTwist(0, call, &twist))
        return false;
    CarryTwistCall(c, carry, &twist);
    return true;
}

static bool CarryShadow(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    (void)memory;
    SCNCutscene_Shadow shadow;
    if (!CutsceneCalls_ReadShadow(0, call, &shadow))
        return false;
    CarryShadowCall(c, carry, &shadow);
    return true;
}

static bool CarryLamp(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    (void)memory;
    SCNCutscene_Lamp lamp;
    if (!CutsceneCalls_ReadLamp(0, call, &lamp))
        return false;
    CarryLampCall(c, carry, &lamp);
    return true;
}

static bool CarryText(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    (void)memory;
    SCNCutscene_Text text;
    if (!CutsceneCalls_ReadText(c, 0, call, &text))
        return false;
    CarryTextCall(c, carry, &text);
    return true;
}

static bool CarryScreen(Context* c, Carry* carry, const VM_Call* call, VM_Memory* memory) {
    (void)c;
    (void)memory;
    if (VM_Known(call, 0) && call->values[0] == 0xFFFFFFFF) {
        carry->screenEnded = 1;
        return true;
    }
    SCNCutscene_Screen screen;
    if (!CutsceneCalls_ReadScreen(0, call, &screen))
        return false;
    CarryScreenCall(carry, &screen, carry->clock);
    return true;
}

// NULL for the calls that carry nothing
static CarryFunction CarryFunctionOf(int32_t id) {
    switch (id) {
    case SCNGAME_SEQUENCE:
        return CarrySequence;
    case SCNGAME_HAND:
    case SCNGAME_HAND_MOTION:
    case SCNGAME_HAND_POSE:
    case SCNGAME_HAND_CONTROL:
    case SCNGAME_HAND_TURN:
    case SCNGAME_BODY_HAND:
    case SCNGAME_BODY_HAND_POSE:
        return CarryHands;
    case SCNGAME_SOUND:
        return CarrySound;
    case SCNGAME_SOUND_BANK:
    case SCNGAME_SOUND_BANKS:
    case SCNGAME_STREAM:
    case SCNGAME_DISC_TRACK:
        return CarryBanks;
    case SCNGAME_AMBIENT_CONTROL:
    case SCNGAME_AMBIENT_SOURCE:
        return CarryAmbient;
    case SCNGAME_ATTACH:
    case SCNGAME_DETACH:
        return CarryAttach;
    case SCNGAME_PART_MOTION:
    case SCNGAME_PART_MOTION_STOP:
        return CarryPartMotion;
    case SCNGAME_CHARACTER_IMAGE:
    case SCNGAME_CREATE_CHARACTER:
    case SCNGAME_ITEM_MODEL:
        return CarryImage;
    case SCNGAME_CHARACTER_SCALE:
        return CarryScale;
    case SCNGAME_CLOTH_TYPE:
        return CarryClothType;
    case SCNGAME_CLOTH_FLAGS:
        return CarryClothFlags;
    case SCNGAME_CLOTH_RESET:
        return CarryClothReset;
    case SCNGAME_BORDER:
        return CarryBorder;
    case SCNGAME_TAIL_LAMP:
        return CarryLamp;
    case SCNGAME_SHADOW:
    case SCNGAME_SHADOW_LIGHTS:
    case SCNGAME_SHADOW_KIND:
        return CarryShadow;
    case SCNGAME_LOOK_AT:
    case SCNGAME_LOOK_AT_START:
        return CarryLook;
    case SCNGAME_NECK:
        return CarryNeck;
    case SCNGAME_GRIP:
        return CarryGrip;
    case SCNGAME_BLUR:
    case SCNGAME_BLUR_COPIES:
        return CarryBlur;
    case SCNGAME_MOTION_FLAGS:
        return CarryBlend;
    case SCNGAME_OSAGE_SPEED:
        return CarryHairSpeed;
    case SCNGAME_OSAGE_VALUE:
        return CarryHairValue;
    case SCNGAME_ARM_TWIST:
        return CarryTwist;
    case SCNGAME_TEXT:
    case SCNGAME_TEXT_HIDE:
        return CarryText;
    case SCNGAME_SCREEN_FADE:
    case SCNGAME_SCREEN_FADE_KEPT:
        return CarryScreen;
    default:
        return NULL;
    }
}

static void CarryCall(Context* c, const VM_Call* call, VM_Memory* memory) {
    CarryFunction function = CarryFunctionOf(call->id);
    if (function == NULL)
        return;
    Carry carry;
    CutsceneCarry_Load(memory, NULL, &carry);
    if (function(c, &carry, call, memory))
        StoreCarry(memory, &carry);
}

uint32_t CutsceneCarry_Call(Context* c, const VM_Call* call, VM_Memory* memory) {
    if (c->scene == NULL || c->scene->chain == NULL)
        return 0;
    if (call->id != SCNGAME_CUTSCENE) {
        CarryCall(c, call, memory);
        return 0;
    }
    if (VM_Known(call, 0) && call->values[0] != c->slot && call->values[0] < c->scene->chain->slotCount)
        return PlayedBefore(c, call->values[0], memory);
    return 0;
}

// Adds to the cutscene the call at an index of a pool (-1 for none), at the frame 0, unless its address is one of those
// skipped. set: what else changes in it (call)
#define ADD_CARRIED(type, pool, index, add, set) do { \
        int32_t at = (index); \
        if (at >= 0 && !(c->pool[at].address >= skipFrom && c->pool[at].address < skipTo)) { \
            type call = c->pool[at]; \
            call.frame = 0; \
            set; \
            add(c, &call); \
        } \
    } while (0)
#define SET_CARRIED call.carried = true
#define SET_CARRIED_BEFORE call.carried = true, call.before = carry->clock - call.before

// The carried state at the call, at the frame 0 before the calls of the cutscene. skipFrom to skipTo: the calls of the
// path that the run with time runs again (the start of the function of the call), not carried
void CutsceneCarry_Add(Context* c, const Carry* carry, uint32_t skipFrom, uint32_t skipTo) {
    c->cutscene->previous = carry->previous;
    c->cutscene->carriedFrames = carry->clock;
    for (int s = 0; s < CARRY_BANKS; s++)
        ADD_CARRIED(SCNCutscene_Bank, poolBanks, carry->banks[s], CutsceneCalls_AddBank, SET_CARRIED_BEFORE);
    for (uint32_t i = 0; i < carry->soundCount; i++)
        ADD_CARRIED(SCNCutscene_Sound, poolSounds, carry->sounds[i], CutsceneCalls_AddSound, SET_CARRIED_BEFORE);
    for (int h = 0; h < CARRY_HANDS; h++) {
        const CarryHand* entry = &carry->hands[h];
        int32_t calls[4] = { entry->on, entry->last != entry->on ? entry->last : -1, entry->turn, entry->shape };
        for (int k = 0; k < 4 && entry->character != 0; k++)
            ADD_CARRIED(SCNCutscene_Hand, poolHands, calls[k], CutsceneCalls_AddHand, SET_CARRIED_BEFORE);
    }
    for (int i = 0; i < CARRY_HAND_CONTROLS; i++)
        ADD_CARRIED(SCNCutscene_Hand, poolHands, carry->handControls[i], CutsceneCalls_AddHand, SET_CARRIED_BEFORE);
    for (int i = 0; i < CARRY_ATTACHES; i++)
        ADD_CARRIED(SCNCutscene_Attach, poolAttaches, carry->attaches[i], CutsceneCalls_AddAttach, SET_CARRIED);
    for (int i = 0; i < CARRY_PARTS; i++)
        ADD_CARRIED(SCNCutscene_PartMotion, poolParts, carry->parts[i], CutsceneCalls_AddPartMotion, SET_CARRIED_BEFORE);
    for (int i = 0; i < CARRY_IMAGES; i++)
        ADD_CARRIED(SCNCutscene_Image, poolImages, carry->images[i], CutsceneCalls_AddImage, SET_CARRIED);
    for (int i = 0; i < CARRY_SCALES; i++)
        ADD_CARRIED(SCNCutscene_Scale, poolScales, carry->scales[i], CutsceneCalls_AddScale, SET_CARRIED);
    for (int i = 0; i < CARRY_CLOTHS; i++)
        ADD_CARRIED(SCNCutscene_ClothType, poolClothTypes, carry->cloths[i], CutsceneCalls_AddClothType, SET_CARRIED);
    for (int i = 0; i < CARRY_CLOTH_FLAGS; i++)
        ADD_CARRIED(SCNCutscene_ClothFlags, poolClothFlags, carry->clothFlags[i], CutsceneCalls_AddClothFlags, SET_CARRIED);
    for (int i = 0; i < CARRY_CLOTH_RESETS; i++)
        ADD_CARRIED(SCNCutscene_ClothReset, poolClothResets, carry->clothResets[i], CutsceneCalls_AddClothReset, SET_CARRIED);
    ADD_CARRIED(SCNCutscene_Border, poolBorders, carry->border, CutsceneCalls_AddBorder, SET_CARRIED_BEFORE);
    ADD_CARRIED(SCNCutscene_Lamp, poolLamps, carry->lamp, CutsceneCalls_AddLamp, SET_CARRIED);
    for (int i = 0; i < CARRY_GRIPS; i++)
        ADD_CARRIED(SCNCutscene_Grip, poolGrips, carry->grips[i], CutsceneCalls_AddGrip, SET_CARRIED);
    for (int i = 0; i < CARRY_BLURS; i++) {
        ADD_CARRIED(SCNCutscene_Blur, poolBlurs, carry->blurs[i], CutsceneCalls_AddBlur, SET_CARRIED);
        ADD_CARRIED(SCNCutscene_Blur, poolBlurs, carry->blurSizes[i], CutsceneCalls_AddBlur, SET_CARRIED);
    }
    for (int i = 0; i < CARRY_SHADOWS; i++)
        ADD_CARRIED(SCNCutscene_Shadow, poolShadows, carry->shadows[i], CutsceneCalls_AddShadow, SET_CARRIED);
    for (int i = 0; i < CARRY_NECKS; i++)
        ADD_CARRIED(SCNCutscene_Neck, poolNecks, carry->necks[i], CutsceneCalls_AddNeck, SET_CARRIED);
    for (int i = 0; i < CARRY_HAIR_SPEEDS; i++)
        ADD_CARRIED(SCNCutscene_HairSpeed, poolHairSpeeds, carry->hairSpeeds[i], CutsceneCalls_AddHairSpeed, SET_CARRIED);
    for (int i = 0; i < CARRY_HAIR_VALUES; i++)
        ADD_CARRIED(SCNCutscene_HairValue, poolHairValues, carry->hairValues[i], CutsceneCalls_AddHairValue, SET_CARRIED);
    ADD_CARRIED(SCNCutscene_ArmTwist, poolTwists, carry->twist, CutsceneCalls_AddTwist, SET_CARRIED);
    for (int i = 0; i < CARRY_BLENDS; i++)
        ADD_CARRIED(SCNCutscene_MotionBlend, poolBlends, carry->blends[i], CutsceneCalls_AddBlend, SET_CARRIED);
    for (int i = 0; i < CARRY_LOOKS; i++)
        ADD_CARRIED(SCNCutscene_LookAt, poolLooks, carry->looks[i], CutsceneCalls_AddLookAt, SET_CARRIED);
    ADD_CARRIED(SCNCutscene_Text, poolTexts, carry->text, CutsceneCalls_AddText, SET_CARRIED);
    // The state of the sources doesn't tell that it is carried
    for (int s = 0; s < SCNCUTSCENE_SOURCES; s++)
        ADD_CARRIED(SCNCutscene_Source, poolSources, carry->sources[s], CutsceneCalls_AddSource, (void)0);
}

// What the last fade leaves at the frame 0, if it doesn't cover the screen: its last frames, or its last color. Returns
// false if it leaves the screen clear or covered
static bool LeftScreen(const Carry* carry, SCNCutscene_Screen* left) {
    *left = carry->screen;
    const SCNCutscene_Screen* call = &carry->screenCall;
    uint32_t before = carry->clock > carry->screenClock ? carry->clock - carry->screenClock : 0;
    if (!carry->screenEnded && before < call->frames) {
        for (int i = 0; i < 4; i++)
            left->from[i] = (uint8_t)(call->from[i] + ((int32_t)call->to[i] - call->from[i]) * (int32_t)before / (int32_t)call->frames);
        left->frames = call->frames - before;
    }
    return left->to[0] != 255 && (left->from[0] != 0 || left->to[0] != 0);
}

static void AddFirstScreen(Context* c, const SCNCutscene_Screen* screen) {
    SCNCutscene* cutscene = c->cutscene;
    if (!GROWARRAY_PUSH(cutscene->screens, cutscene->screenCount, 8, *screen)) {
        c->ok = false;
        return;
    }
    memmove(&cutscene->screens[1], &cutscene->screens[0], (cutscene->screenCount - 1) * sizeof(*cutscene->screens));
    cutscene->screens[0] = *screen;
}

// A covered screen, only if the first fade of the cutscene starts later from that same opaque color: e.g. the program of scene/01/d000 fades
// to black before the cutscene of seqdata1.bin of DRAUTH, and its thread waits 15 frames before it fades in. Without such
// a fade, what shows the screen again isn't known
void CutsceneCarry_CoverScreen(Context* c, const Carry* carry) {
    SCNCutscene* cutscene = c->cutscene;
    SCNCutscene_Screen left;
    if (LeftScreen(carry, &left)) {
        // Unless the cutscene starts with a fade
        if (cutscene->screenCount == 0 || cutscene->screens[0].frame > 0)
            AddFirstScreen(c, &left);
        return;
    }
    if (carry->screen.from[0] != 255 || cutscene->screenCount == 0)
        return;
    const SCNCutscene_Screen first = cutscene->screens[0];
    if (first.frame == 0 || first.frame >= c->frames || memcmp(first.from, carry->screen.from, sizeof(first.from)) != 0)
        return;
    AddFirstScreen(c, &carry->screen);
}
