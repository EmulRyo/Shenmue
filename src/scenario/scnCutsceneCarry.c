#include "core/text.h"
#include "scenario/scnCutsceneInternal.h"

// The chain of the cutscenes of a program (scnCutscene.h): the run of each one, done once, when a path plays it
#define CHAIN_NONE      0
#define CHAIN_RUNNING   1
#define CHAIN_DONE      2

#define PACKAGE_MAP_TRIES 4     // Cutscenes run by CutsceneCarry_PackageMap

struct SCNCutscene_Chain {
    const BC_Program*   program;
    const SCNMap_Setup* map;
    const uint32_t*     frames;
    const SD_Reference* const* files;
    uint32_t            slotCount;
    const SD_Reference* loads;      // SCNCutscene_ChainLoads
    const uint32_t*     loadFrames;
    uint32_t            loadCount;
    uint8_t*            states;     // CHAIN_*
    SCNCutscene*        cutscenes;
    bool                ok;
};

SCNCutscene_Chain* SCNCutscene_NewChain(const BC_Program* program, const SCNMap_Setup* map, const uint32_t* frames,
    const SD_Reference* const* files, uint32_t slotCount) {
    SCNCutscene_Chain* chain = calloc(1, sizeof(SCNCutscene_Chain));
    if (chain == NULL)
        return NULL;
    *chain = (SCNCutscene_Chain) { program, map, frames, files, slotCount, NULL, NULL, 0, calloc(slotCount + 1, 1),
        calloc(slotCount + 1, sizeof(SCNCutscene)), true };
    if (chain->states == NULL || chain->cutscenes == NULL) {
        SCNCutscene_FreeChain(chain);
        return NULL;
    }
    return chain;
}

void SCNCutscene_ChainLoads(SCNCutscene_Chain* chain, const SD_Reference* loads, const uint32_t* frames, uint32_t count) {
    chain->loads = loads;
    chain->loadFrames = frames;
    chain->loadCount = count;
}

void SCNCutscene_FreeChain(SCNCutscene_Chain* chain) {
    if (chain == NULL)
        return;
    for (uint32_t s = 0; chain->states != NULL && chain->cutscenes != NULL && s < chain->slotCount; s++) {
        if (chain->states[s] == CHAIN_DONE)
            SCNCutscene_Free(&chain->cutscenes[s]);
    }
    free(chain->states);
    free(chain->cutscenes);
    free(chain);
}

// The run of the cutscene of a slot played before, NULL if its frames aren't known, the program doesn't play it or it is
// being run (a path that plays it on the way to it)
static const SCNCutscene* ChainCutscene(SCNCutscene_Chain* chain, uint32_t slot) {
    if (slot >= chain->slotCount || chain->frames[slot] == 0 || chain->states[slot] == CHAIN_RUNNING)
        return NULL;
    SCNCutscene* cutscene = &chain->cutscenes[slot];
    if (chain->states[slot] == CHAIN_NONE) {
        chain->states[slot] = CHAIN_RUNNING;
        SCNCutscene_Scene scene = { 0 };
        scene.map = chain->map;
        scene.chain = chain;
        if (!SCNCutscene_Run(chain->program, slot, NULL, chain->frames[slot], &scene, cutscene)) {
            chain->ok = false;
            memset(cutscene, 0, sizeof(*cutscene));
        }
        chain->states[slot] = CHAIN_DONE;
    }
    return cutscene->found ? cutscene : NULL;
}

static void InitCarry(Carry* carry) {
    memset(carry, 0, sizeof(*carry));
    carry->marker = CARRY_MARKER;
    carry->previous = -1;
    for (int s = 0; s < CARRY_BANKS; s++)
        carry->banks[s] = -1;
    for (int h = 0; h < CARRY_HANDS; h++)
        carry->hands[h].on = carry->hands[h].last = carry->hands[h].turn = carry->hands[h].shape = -1;
    for (int a = 0; a < CARRY_ATTACHES; a++)
        carry->attaches[a] = -1;
    for (int p = 0; p < CARRY_PARTS; p++)
        carry->parts[p] = -1;
    for (int i = 0; i < CARRY_IMAGES; i++)
        carry->images[i] = -1;
    for (int i = 0; i < CARRY_SCALES; i++)
        carry->scales[i] = -1;
    for (int i = 0; i < CARRY_CLOTHS; i++)
        carry->cloths[i] = -1;
    for (int i = 0; i < CARRY_CLOTH_FLAGS; i++)
        carry->clothFlags[i] = -1;
    for (int i = 0; i < CARRY_CLOTH_RESETS; i++)
        carry->clothResets[i] = -1;
    for (int s = 0; s < SCNCUTSCENE_SOURCES; s++)
        carry->sources[s] = -1;
}

void CutsceneCarry_Load(VM_Memory* memory, const VM_Snapshot* snapshot, Carry* carry) {
    uint8_t* bytes = (uint8_t*)carry;
    bool known = true;
    for (uint32_t offset = 0; offset < sizeof(*carry) && known; offset += CARRY_CHUNK) {
        uint32_t size = sizeof(*carry) - offset < CARRY_CHUNK ? (uint32_t)(sizeof(*carry) - offset) : CARRY_CHUNK, bits = 0;
        uint32_t address = VM_GAME_BASE + CARRY_OFFSET + offset;
        known = (snapshot != NULL ? VM_ReadSnapshotGame(snapshot, address, size, bytes + offset, &bits) :
            VM_ReadMemory(memory, address, size, bytes + offset, &bits)) && bits == (size == 32 ? 0xFFFFFFFFu : (1u << size) - 1);
    }
    if (!known || carry->marker != CARRY_MARKER)
        InitCarry(carry);
}

static void StoreCarry(VM_Memory* memory, const Carry* carry) {
    const uint8_t* bytes = (const uint8_t*)carry;
    for (uint32_t offset = 0; offset < sizeof(*carry); offset += CARRY_CHUNK) {
        uint32_t size = sizeof(*carry) - offset < CARRY_CHUNK ? (uint32_t)(sizeof(*carry) - offset) : CARRY_CHUNK;
        VM_WriteMemory(memory, VM_GAME_BASE + CARRY_OFFSET + offset, size, bytes + offset,
            size == 32 ? 0xFFFFFFFFu : (1u << size) - 1);
    }
}

// Adds an element to a pool of the context. Evaluates to its index, -1 on a memory error
#define POOL(c, pool, count, element) \
    (GROWARRAY_PUSH((c)->pool, (c)->count, 32, element) ? (int32_t)(c)->count - 1 : ((c)->ok = false, -1))

// A call for a hand at a clock: the last one of the hand, the last HandMotion, and the angles of the wrist that the
// HandTurn calls leave (as a call that sets them)
static void CarryHandCall(Context* c, Carry* carry, const SCNCutscene_Hand* call, uint32_t clock) {
    SCNCutscene_Hand hand = *call;
    hand.before = clock;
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
    if (hand.function == SCNGAME_HAND_TURN || hand.function == SCNGAME_BODY_HAND) {
        *(hand.function == SCNGAME_HAND_TURN ? &entry->turn : &entry->shape) = index;
        return;
    }
    if (hand.function == SCNGAME_HAND)
        entry->on = index;
    entry->last = index;
}

// An Attach or a Detach: the character stays attached to the other one, or no longer is
static void CarryAttachCall(Context* c, Carry* carry, const SCNCutscene_Attach* call) {
    int found = -1, empty = -1;
    for (int a = 0; a < CARRY_ATTACHES; a++) {
        if (carry->attaches[a] < 0)
            empty = empty < 0 ? a : empty;
        else if (c->poolAttaches[carry->attaches[a]].character == call->character)
            found = a;
    }
    if (call->parent == 0) {
        if (found >= 0)
            carry->attaches[found] = -1;
        return;
    }
    int slot = found >= 0 ? found : empty;
    if (slot >= 0)
        carry->attaches[slot] = POOL(c, poolAttaches, poolAttachCount, *call);
}

// A PartMotion or a PartMotionStop at a clock: the motion goes on, or no longer plays. The game doesn't play again the
// motion that already plays there (0x0C10D700)
static void CarryPartCall(Context* c, Carry* carry, const SCNCutscene_PartMotion* call, uint32_t clock) {
    int found = -1, empty = -1;
    for (int p = 0; p < CARRY_PARTS; p++) {
        if (carry->parts[p] < 0)
            empty = empty < 0 ? p : empty;
        else if (c->poolParts[carry->parts[p]].character == call->character)
            found = p;
    }
    if (call->motion == 0) {
        if (found >= 0)
            carry->parts[found] = -1;
        return;
    }
    if (found >= 0) {
        const SCNCutscene_PartMotion* playing = &c->poolParts[carry->parts[found]];
        if (playing->motion == call->motion && playing->bone == call->bone && playing->first == call->first &&
            playing->mirrored == call->mirrored)
            return;
    }
    int slot = found >= 0 ? found : empty;
    SCNCutscene_PartMotion part = *call;
    part.before = clock;
    if (slot >= 0)
        carry->parts[slot] = POOL(c, poolParts, poolPartCount, part);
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
    int slot = -1;
    for (int i = 0; i < CARRY_IMAGES; i++) {
        if (carry->images[i] >= 0 && c->poolImages[carry->images[i]].character == call->character) {
            slot = i;
            break;
        }
        if (carry->images[i] < 0 && slot < 0)
            slot = i;
    }
    if (slot >= 0)
        carry->images[slot] = POOL(c, poolImages, poolImageCount, *call);
    // The panels of the new model start again with its flags (0x0C0AE1DC)
    for (int i = 0; i < CARRY_CLOTH_FLAGS; i++) {
        if (carry->clothFlags[i] >= 0 && c->poolClothFlags[carry->clothFlags[i]].character == call->character)
            carry->clothFlags[i] = -1;
    }
}

// A CharacterScale: the character keeps the scale
static void CarryScaleCall(Context* c, Carry* carry, const SCNCutscene_Scale* call) {
    int slot = -1;
    for (int i = 0; i < CARRY_SCALES; i++) {
        if (carry->scales[i] >= 0 && c->poolScales[carry->scales[i]].character == call->character) {
            slot = i;
            break;
        }
        if (carry->scales[i] < 0 && slot < 0)
            slot = i;
    }
    if (slot >= 0)
        carry->scales[slot] = POOL(c, poolScales, poolScaleCount, *call);
}

// A ClothType: the character keeps the type
static void CarryClothCall(Context* c, Carry* carry, const SCNCutscene_ClothType* call) {
    int slot = -1;
    for (int i = 0; i < CARRY_CLOTHS; i++) {
        if (carry->cloths[i] >= 0 && c->poolClothTypes[carry->cloths[i]].character == call->character) {
            slot = i;
            break;
        }
        if (carry->cloths[i] < 0 && slot < 0)
            slot = i;
    }
    if (slot >= 0)
        carry->cloths[slot] = POOL(c, poolClothTypes, poolClothTypeCount, *call);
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
    int slot = -1;
    for (int i = 0; i < CARRY_CLOTH_RESETS; i++) {
        if (carry->clothResets[i] >= 0 && c->poolClothResets[carry->clothResets[i]].character == call->character) {
            slot = i;
            break;
        }
        if (carry->clothResets[i] < 0 && slot < 0)
            slot = i;
    }
    if (slot >= 0)
        carry->clothResets[slot] = ClothResetIndex(c, call);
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
    // Of another file, only its frames pass (what its program does isn't known)
    for (int i = 0; other && i < CARRY_OTHERS; i++) {
        if (carry.others[i].slot == slot + 1)
            frames = carry.others[i].frames;
    }
    for (uint32_t i = 0; played != NULL && i < played->handCount; i++) {
        if (!played->hands[i].carried)
            CarryHandCall(c, &carry, &played->hands[i], carry.clock + played->hands[i].frame);
    }
    for (uint32_t i = 0; played != NULL && i < played->soundCount; i++) {
        if (!played->sounds[i].carried)
            CarrySoundCall(c, &carry, &played->sounds[i], carry.clock + played->sounds[i].frame);
    }
    for (uint32_t i = 0; played != NULL && i < played->bankCount; i++) {
        if (!played->banks[i].carried)
            CarryBankCall(c, &carry, &played->banks[i], carry.clock + played->banks[i].frame);
    }
    // The map: its calls at their frames before the end of the cutscene
    if (played != NULL && c->map != NULL && played->mapFollowed && played->mapCallCount > 0) {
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
    // The characters: shown or hidden, woken or put to sleep, placed, attached
    const uint32_t selected[3] = { SCNCUTSCENE_PLACE_X, SCNCUTSCENE_PLACE_Y, SCNCUTSCENE_PLACE_Z };
    for (uint32_t i = 0; played != NULL && i < played->placeCount; i++) {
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
    for (uint32_t i = 0; played != NULL && i < played->displayCount; i++) {
        const SCNCutscene_Display* display = &played->displays[i];
        uint32_t entry = CutsceneCalls_CharacterEntry(memory, display->character, true);
        if (entry == 0)
            continue;
        uint8_t byte = display->on ? 1 : 0;
        VM_WriteMemory(memory, entry + (display->active ? CHARACTER_ACTIVE : CHARACTER_DISPLAY), 1, &byte, 1);
        CutsceneCalls_WriteWord(memory, entry + (display->active ? CHARACTER_ACTIVE_CALL : CHARACTER_DISPLAY_CALL), display->address, true);
    }
    for (uint32_t i = 0; played != NULL && i < played->attachCount; i++) {
        if (played->attaches[i].parent != 0)
            CutsceneCalls_Attaches(memory, &(VM_Call) { .id = SCNGAME_ATTACH, .count = 1, .known = 1,
                .values = { played->attaches[i].character } });
        if (!played->attaches[i].carried)
            CarryAttachCall(c, &carry, &played->attaches[i]);
    }
    for (uint32_t i = 0; played != NULL && i < played->partMotionCount; i++) {
        if (!played->partMotions[i].carried)
            CarryPartCall(c, &carry, &played->partMotions[i], carry.clock + played->partMotions[i].frame);
    }
    for (uint32_t i = 0; played != NULL && i < played->imageCount; i++) {
        if (!played->images[i].carried)
            CarryImageCall(c, &carry, &played->images[i]);
    }
    for (uint32_t i = 0; played != NULL && i < played->scaleCount; i++) {
        if (!played->scales[i].carried)
            CarryScaleCall(c, &carry, &played->scales[i]);
    }
    for (uint32_t i = 0; played != NULL && i < played->clothTypeCount; i++) {
        if (!played->clothTypes[i].carried)
            CarryClothCall(c, &carry, &played->clothTypes[i]);
    }
    for (uint32_t i = 0; played != NULL && i < played->clothFlagCount; i++) {
        const SCNCutscene_ClothFlags* flags = &played->clothFlags[i];
        const SCNCutscene_Image* image = SCNCutscene_ImageAt(played, flags->character, UINT32_MAX);
        if (!flags->carried && (image == NULL || image->carried || flags->frame >= image->frame + SCNCUTSCENE_CLOTH_SETUP))
            CarryClothFlagsCall(c, &carry, flags);
    }
    // Its hair and its cloth have already started again in the cutscene
    for (int i = 0; i < CARRY_CLOTH_RESETS; i++)
        carry.clothResets[i] = -1;
    // Those carried to it are the same as here
    for (uint32_t i = 0; played != NULL && i < played->sourceCount; i++)
        CarrySourceCall(c, &carry, &played->sources[i]);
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

// A call of the path (without time) other than Cutscene that changes what is carried to the cutscene
static void CarryCall(Context* c, const VM_Call* call, VM_Memory* memory) {
    switch (call->id) {
    case SCNGAME_SEQUENCE: {
        // The file loaded in a slot
        const SCNCutscene_Chain* chain = c->scene->chain;
        if (chain->files == NULL || !VM_Known(call, 0) || call->values[0] != 0 || !VM_Known(call, 1) ||
            call->values[1] >= chain->slotCount || call->values[1] >= CARRY_SLOTS)
            return;
        uint32_t slot = call->values[1], bit = 1u << (slot % 32);
        const SD_Reference* file = chain->files[slot];
        bool same = file != NULL && CutsceneCalls_LoadsFile(c->program, call, file->name, file->folder);
        Carry carry;
        CutsceneCarry_Load(memory, NULL, &carry);
        bool wasOther = (carry.otherFiles[slot / 32] & bit) != 0;
        carry.otherFiles[slot / 32] = same ? carry.otherFiles[slot / 32] & ~bit : carry.otherFiles[slot / 32] | bit;
        int32_t load = same ? -1 : ChainLoad(c, call, slot);
        CarryOther* other = NULL;
        for (int i = 0; i < CARRY_OTHERS && other == NULL; i++) {
            if (carry.others[i].slot == slot + 1)
                other = &carry.others[i];
        }
        for (int i = 0; i < CARRY_OTHERS && other == NULL && load >= 0; i++) {
            if (carry.others[i].slot == 0)
                other = &carry.others[i];
        }
        // Another file than the one that was in the slot: it hasn't been played
        if (same ? wasOther : !wasOther || load < 0 || other == NULL || other->slot == 0 || other->load != (uint32_t)load)
            carry.played[slot / 32] &= ~bit;
        if (other != NULL)
            *other = load >= 0 ? (CarryOther) { slot + 1, chain->loadFrames[load], (uint32_t)load } : (CarryOther) { 0 };
        StoreCarry(memory, &carry);
        return;
    }
    case SCNGAME_HAND:
    case SCNGAME_HAND_MOTION:
    case SCNGAME_HAND_POSE:
    case SCNGAME_HAND_TURN:
    case SCNGAME_BODY_HAND: {
        SCNCutscene_Hand hand, calls[2];
        if (!CutsceneCalls_ReadHand(0, call, memory, &hand))
            return;
        Carry carry;
        CutsceneCarry_Load(memory, NULL, &carry);
        for (uint32_t i = 0; i < CutsceneCalls_SplitHands(&hand, calls); i++)
            CarryHandCall(c, &carry, &calls[i], carry.clock);
        StoreCarry(memory, &carry);
        return;
    }
    case SCNGAME_SOUND: {
        if (!VM_Known(call, 0))
            return;
        SCNCutscene_Sound sound = { 0, call->address, call->values[0], call->values[1], call->values[2],
            (uint8_t)((VM_Known(call, 1) ? 1 : 0) | (VM_Known(call, 2) ? 2 : 0)) };
        Carry carry;
        CutsceneCarry_Load(memory, NULL, &carry);
        CarrySoundCall(c, &carry, &sound, carry.clock);
        StoreCarry(memory, &carry);
        return;
    }
    case SCNGAME_ATTACH:
    case SCNGAME_DETACH: {
        SCNCutscene_Attach attach;
        if (!CutsceneCalls_ReadAttach(0, call, memory, &attach))
            return;
        Carry carry;
        CutsceneCarry_Load(memory, NULL, &carry);
        CarryAttachCall(c, &carry, &attach);
        StoreCarry(memory, &carry);
        return;
    }
    case SCNGAME_PART_MOTION:
    case SCNGAME_PART_MOTION_STOP: {
        SCNCutscene_PartMotion part;
        if (!CutsceneCalls_ReadPartMotion(0, call, &part))
            return;
        Carry carry;
        CutsceneCarry_Load(memory, NULL, &carry);
        CarryPartCall(c, &carry, &part, carry.clock);
        StoreCarry(memory, &carry);
        return;
    }
    case SCNGAME_CHARACTER_IMAGE:
    case SCNGAME_ITEM_MODEL: {
        SCNCutscene_Image image;
        SCNCutscene_Scale scale = { 0 };
        if (call->id == SCNGAME_ITEM_MODEL ? !CutsceneCalls_ReadItem(c, 0, call, CutsceneCarry_ItemList(call, memory), &image) :
            !CutsceneCalls_ReadImage(c, 0, call, &image) && !CutsceneCalls_ReadDoorImage(c, 0, call, memory, &image, &scale))
            return;
        Carry carry;
        CutsceneCarry_Load(memory, NULL, &carry);
        CarryImageCall(c, &carry, &image);
        if (scale.character != 0)
            CarryScaleCall(c, &carry, &scale);
        StoreCarry(memory, &carry);
        return;
    }
    case SCNGAME_CHARACTER_SCALE: {
        SCNCutscene_Scale scale;
        if (!CutsceneCalls_ReadScale(0, call, memory, &scale))
            return;
        Carry carry;
        CutsceneCarry_Load(memory, NULL, &carry);
        CarryScaleCall(c, &carry, &scale);
        StoreCarry(memory, &carry);
        return;
    }
    case SCNGAME_CLOTH_TYPE: {
        SCNCutscene_ClothType cloth;
        if (!CutsceneCalls_ReadClothType(0, call, &cloth))
            return;
        Carry carry;
        CutsceneCarry_Load(memory, NULL, &carry);
        CarryClothCall(c, &carry, &cloth);
        StoreCarry(memory, &carry);
        return;
    }
    case SCNGAME_CLOTH_FLAGS: {
        SCNCutscene_ClothFlags cloth;
        if (!CutsceneCalls_ReadClothFlags(0, call, &cloth))
            return;
        Carry carry;
        CutsceneCarry_Load(memory, NULL, &carry);
        CarryClothFlagsCall(c, &carry, &cloth);
        StoreCarry(memory, &carry);
        return;
    }
    case SCNGAME_CLOTH_RESET: {
        SCNCutscene_ClothReset reset;
        if (!CutsceneCalls_ReadClothReset(0, call, &reset))
            return;
        Carry carry;
        CutsceneCarry_Load(memory, NULL, &carry);
        CarryClothResetCall(c, &carry, &reset);
        StoreCarry(memory, &carry);
        return;
    }
    case SCNGAME_SOUND_BANK:
    case SCNGAME_SOUND_BANKS:
    case SCNGAME_STREAM: {
        SCNCutscene_Bank banks[SCNCUTSCENE_SOUND_SLOTS];
        uint32_t count = CutsceneCalls_ReadBanks(c, 0, call, banks);
        if (count == 0)
            return;
        Carry carry;
        CutsceneCarry_Load(memory, NULL, &carry);
        for (uint32_t i = 0; i < count; i++)
            CarryBankCall(c, &carry, &banks[i], carry.clock);
        StoreCarry(memory, &carry);
        return;
    }
    case SCNGAME_AMBIENT_CONTROL:
    case SCNGAME_AMBIENT_SOURCE: {
        Carry carry;
        CutsceneCarry_Load(memory, NULL, &carry);
        SCNCutscene_Sound sounds[2];
        uint32_t count = CutsceneCalls_AmbientSounds(0, call, sounds);
        for (uint32_t i = 0; i < count; i++)
            CarrySoundCall(c, &carry, &sounds[i], carry.clock);
        for (uint32_t s = 1; s <= SCNCUTSCENE_SOURCES; s++) {
            int32_t index = carry.sources[s - 1];
            SCNCutscene_Source source;
            if (CutsceneCalls_ReadSource(0, call, memory, s, index >= 0 ? &c->poolSources[index] : NULL, &source))
                CarrySourceCall(c, &carry, &source);
        }
        StoreCarry(memory, &carry);
        return;
    }
    default:
        return;
    }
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

// The carried state at the call, at the frame 0 before the calls of the cutscene. skipFrom to skipTo: the calls of the
// path that the run with time runs again (the start of the function of the call), not carried
void CutsceneCarry_Add(Context* c, const Carry* carry, uint32_t skipFrom, uint32_t skipTo) {
    SCNCutscene* cutscene = c->cutscene;
    cutscene->previous = carry->previous;
    cutscene->carriedFrames = carry->clock;
    for (int s = 0; s < CARRY_BANKS; s++) {
        if (carry->banks[s] < 0)
            continue;
        SCNCutscene_Bank bank = c->poolBanks[carry->banks[s]];
        if (bank.address >= skipFrom && bank.address < skipTo)
            continue;
        bank.before = carry->clock - bank.before;
        bank.frame = 0;
        bank.carried = true;
        CutsceneCalls_AddBank(c, &bank);
    }
    for (uint32_t i = 0; i < carry->soundCount; i++) {
        SCNCutscene_Sound sound = c->poolSounds[carry->sounds[i]];
        if (sound.address >= skipFrom && sound.address < skipTo)
            continue;
        sound.before = carry->clock - sound.before;
        sound.frame = 0;
        sound.carried = true;
        CutsceneCalls_AddSound(c, &sound);
    }
    for (int h = 0; h < CARRY_HANDS; h++) {
        const CarryHand* entry = &carry->hands[h];
        int32_t calls[4] = { entry->on, entry->last != entry->on ? entry->last : -1, entry->turn, entry->shape };
        for (int k = 0; k < 4; k++) {
            if (entry->character == 0 || calls[k] < 0)
                continue;
            SCNCutscene_Hand hand = c->poolHands[calls[k]];
            if (hand.address >= skipFrom && hand.address < skipTo)
                continue;
            hand.before = carry->clock - hand.before;
            hand.frame = 0;
            hand.carried = true;
            CutsceneCalls_AddHand(c, &hand);
        }
    }
    for (int a = 0; a < CARRY_ATTACHES; a++) {
        if (carry->attaches[a] < 0)
            continue;
        SCNCutscene_Attach attach = c->poolAttaches[carry->attaches[a]];
        if (attach.address >= skipFrom && attach.address < skipTo)
            continue;
        attach.frame = 0;
        attach.carried = true;
        CutsceneCalls_AddAttach(c, &attach);
    }
    for (int p = 0; p < CARRY_PARTS; p++) {
        if (carry->parts[p] < 0)
            continue;
        SCNCutscene_PartMotion part = c->poolParts[carry->parts[p]];
        if (part.address >= skipFrom && part.address < skipTo)
            continue;
        part.before = carry->clock - part.before;
        part.frame = 0;
        part.carried = true;
        CutsceneCalls_AddPartMotion(c, &part);
    }
    for (int i = 0; i < CARRY_IMAGES; i++) {
        if (carry->images[i] < 0)
            continue;
        SCNCutscene_Image image = c->poolImages[carry->images[i]];
        if (image.address >= skipFrom && image.address < skipTo)
            continue;
        image.frame = 0;
        image.carried = true;
        CutsceneCalls_AddImage(c, &image);
    }
    for (int i = 0; i < CARRY_SCALES; i++) {
        if (carry->scales[i] < 0)
            continue;
        SCNCutscene_Scale scale = c->poolScales[carry->scales[i]];
        if (scale.address >= skipFrom && scale.address < skipTo)
            continue;
        scale.frame = 0;
        scale.carried = true;
        CutsceneCalls_AddScale(c, &scale);
    }
    for (int i = 0; i < CARRY_CLOTHS; i++) {
        if (carry->cloths[i] < 0)
            continue;
        SCNCutscene_ClothType cloth = c->poolClothTypes[carry->cloths[i]];
        if (cloth.address >= skipFrom && cloth.address < skipTo)
            continue;
        cloth.frame = 0;
        cloth.carried = true;
        CutsceneCalls_AddClothType(c, &cloth);
    }
    for (int i = 0; i < CARRY_CLOTH_FLAGS; i++) {
        if (carry->clothFlags[i] < 0)
            continue;
        SCNCutscene_ClothFlags cloth = c->poolClothFlags[carry->clothFlags[i]];
        if (cloth.address >= skipFrom && cloth.address < skipTo)
            continue;
        cloth.frame = 0;
        cloth.carried = true;
        CutsceneCalls_AddClothFlags(c, &cloth);
    }
    for (int i = 0; i < CARRY_CLOTH_RESETS; i++) {
        if (carry->clothResets[i] < 0)
            continue;
        SCNCutscene_ClothReset reset = c->poolClothResets[carry->clothResets[i]];
        if (reset.address >= skipFrom && reset.address < skipTo)
            continue;
        reset.frame = 0;
        reset.carried = true;
        CutsceneCalls_AddClothReset(c, &reset);
    }
    for (int s = 0; s < SCNCUTSCENE_SOURCES; s++) {
        if (carry->sources[s] < 0)
            continue;
        SCNCutscene_Source source = c->poolSources[carry->sources[s]];
        if (source.address >= skipFrom && source.address < skipTo)
            continue;
        source.frame = 0;
        CutsceneCalls_AddSource(c, &source);
    }
}
