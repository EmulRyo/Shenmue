#ifndef __SCN_GAME_H__
#define __SCN_GAME_H__

#include <stdint.h>

// The functions of the game called by the programs of the scenes that the emulation follows, by their ID (their names
// and handlers are in resources/Shenmue1GameFunctions.tsv). The arguments are given in the order of the call; & is the
// address of the values. The operations and the flags of each function are with the module that reads it

#define SCNGAME_START_THREAD        0x002   // (function, count, arguments...)
#define SCNGAME_KILL_THREAD         0x003   // (thread returned by StartThread, 0 for the current one)
#define SCNGAME_CREATE_CHARACTER    0x008   // (kind, image, character): creates a character, with the model of a DefImage of
                                            // the CHRT scripts (0 none)
#define SCNGAME_FLOAT_MATH          0x009   // (operation, ...)
#define SCNGAME_CAMERA              0x011   // (camera, character, character): shows a camera of the ECAM chunk
#define SCNGAME_SET_POSITION        0x018   // (character, flags, &position)
#define SCNGAME_GET_POSITION        0x019   // (character, node, &position, flags)
#define SCNGAME_DETACH              0x01B   // (character)
#define SCNGAME_GRIP                0x00C   // (object, 0, &position, &angles): the point of it that Attach puts on the bone (scnCutscene.h)
#define SCNGAME_GET_ANGLE           0x01C   // (character, &angles, flags)
#define SCNGAME_SET_ANGLE           0x01D   // (character, flags, &angles, value)
#define SCNGAME_CHARACTER_DISPLAY   0x01F   // (character, 1 shows, 2 hides; 0 reads)
#define SCNGAME_ARRIVAL_POINT       0x026   // (): the point of arrival in the map, the third argument of MapChange
#define SCNGAME_CLOTH_FLAGS         0x025   // (character, bits, 1 sets them, 0 clears them)
#define SCNGAME_CHARACTER_SCALE     0x027   // (character, &scale)
#define SCNGAME_CLOTH_RESET         0x132   // (character)
#define SCNGAME_CLOTH_TYPE          0x142   // (character, type)
#define SCNGAME_PLAY_MOTION         0x028   // (character, motion, float, float, float, speed, flags): a motion of the
                                            // MOTN banks (e.g. 0xEA05, the walk of the dog DOG_ of scene/03/dxms)
#define SCNGAME_MOTION_FRAME        0x02B   // (character): the frame (float) of the motion that the character plays
#define SCNGAME_LOOK_AT_START       0x02C   // (character, mode, &point, part): turns the head of a character to a point, or
                                            // back with a negative mode (scnCutscene.h)
#define SCNGAME_SCREEN_FADE         0x02E   // (frames, A, R, G, B, A, R, G, B), (-1) answers whether it is going
#define SCNGAME_MAP_CHANGE          0x030   // (kind, map, point): Ryo goes to the map (e.g. 'MFSY'), at the point of arrival
#define SCNGAME_FOG                 0x049   // (&values): near, far, density, color
#define SCNGAME_FOG_ENABLE          0x04B   // (0 / 1)
#define SCNGAME_LINE_WALK           0x04C   // (operation, character, ...): the paths that the characters follow
#define SCNGAME_BLEND_FRAMES        0x09C   // (character, frames): of the blend of its motions, 5 in all those of the cutscenes
#define SCNGAME_MOTION_FLAGS        0x040   // (character, 1 sets / 2 clears, bits): of its motions; 0x40 blends each one
                                            // with the pose before it (scnCutscene.h)
#define SCNGAME_MOTION_SPEED        0x04E   // (character, speed): of the motion that PlayMotion plays
#define SCNGAME_CUTSCENE            0x050   // (slot): plays a cutscene of the table; (-1): 1 while it plays
#define SCNGAME_FLAGS               0x051   // (11, flag) / (12, flag, value): reads / sets a flag; (15, byte) / (16,
                                            // byte, value)
#define SCNGAME_SET_DATE            0x058   // (address): sets the clock of the game to the 7 bytes there, as GetDate writes
                                            // them (the programs usually change only the hour and the minute)
#define SCNGAME_GET_DATE            0x059   // (address): writes year - 1900, month, day, day of the week, hour, minute,
                                            // second
#define SCNGAME_HAND_POSE           0x05E   // (character, side, &angles, frames): a pose of the fingers
#define SCNGAME_LIGHTS_RESET        0x062   // (mode): the lights of the map off; with 1, only the light of the sun on
#define SCNGAME_LIGHT_RESET         0x063   // (light): off, with its default values
#define SCNGAME_AMBIENT             0x064   // (&values)
#define SCNGAME_LIGHT_ENABLE        0x065   // (light, 1 / 0)
#define SCNGAME_LIGHT               0x066   // (light, operation, value)
#define SCNGAME_DIRECTIONAL_LIGHT   0x068   // (light, &direction): the light reset, then of that type and on
#define SCNGAME_POINT_LIGHT         0x069   // (light, &position)
#define SCNGAME_SPOT_LIGHT          0x06A   // (light, &position, &direction)
#define SCNGAME_SOUND               0x06C   // (command, slot, value)
#define SCNGAME_BACK_COLORS         0x06F   // (0, &colors), (2, clear color), (4, flag)
#define SCNGAME_REACH               0x070   // (character, bone, &position, flags): where a bone of the skeleton goes
#define SCNGAME_SKY_SHOWN           0x073   // (0 / 1)
#define SCNGAME_FACE                0x075   // (character, 1 / 0, expression, frames): animates or freezes the face
#define SCNGAME_BODY_HAND           0x081   // (character, hands: 0 0xFFBF, 1 0xFFBE, 2 both, shape, frames): the
                                            // fingers of the hands of the body
#define SCNGAME_MOTION_BANK         0x084   // (NN, folder ID, file): loads a motion file of scene/NN/<folder> (e.g.
                                            // "M_01SKI.BIN")
#define SCNGAME_PATH                0x08A   // (object, frame, &position, &rotation, name): writes the place of an object at a
                                            // frame, from the DYNA chunks of the package ("DAT0")
#define SCNGAME_IMAGE_NUMBER        0x08C   // (object, number): the image shown of an animated one (scnCutscene.h)
#define SCNGAME_CHARACTER_IMAGE     0x08F   // (character, image, frames): the model, a DefImage of the CHRT scripts (0
                                            // none)
#define SCNGAME_EYELIDS             0x094   // (character, mode, frames, lock)
#define SCNGAME_TEXT                0x096   // (text): puts a text on the screen, as the subtitles
#define SCNGAME_TEXT_HIDE           0x097   // (): takes it away
#define SCNGAME_MAP_DISPLAY         0x098   // (slot, 1 / 0): shows or hides a MAP model
#define SCNGAME_EYES                0x099   // (character, mode, &point or frames, frames)
#define SCNGAME_ARRAY_ACCESS        0x09A   // (array, operation, index[, value])
#define SCNGAME_PART_MOTION         0x0A1   // (character, motion, first frame, bone ID, mirrored): a motion of the MOTN
                                            // banks on the bones from a bone of the skeleton over the motion of the body
                                            // (e.g. 13, the arm of the +Z side: the hand of Ryo on the strap of his bag
                                            // in scene/03/dxms)
#define SCNGAME_PART_MOTION_STOP    0x0A2   // (character)
#define SCNGAME_ACTIVE              0x0A8   // (character, 1 wakes, 0 puts to sleep)
#define SCNGAME_MAP_POSITION        0x0AE   // (slot, &position, angle): moves and turns a MAP model
#define SCNGAME_SCROLL              0x0B4   // (0, folder, file), (1, folder, file, slot), (2, free, slot), (3, free,
                                            // slot, frames)
#define SCNGAME_BODY_HAND_POSE      0x0C4   // (character, hands: as BodyHand, &angles, frames): BodyHand with a shape of the
                                            // program, 10 integers (0x10000 = 360 degrees)
#define SCNGAME_NODE                0x0C9   // (character, node, &position, &rotation, mode)
#define SCNGAME_SHAKE               0x0D8   // (x, y, damping)
#define SCNGAME_HAND                0x0DF   // (character, on, side, motion): the detailed hand (on 1) or the hand of
                                            // the body
#define SCNGAME_ATTACH              0x0E6   // (character, to character, node, &position, &angles)
#define SCNGAME_HAND_MOTION         0x0E7   // (character, side, motion, first, last, current, flags, speed, blend)
#define SCNGAME_HAND_CONTROL        0x0E9   // (character, side, 0, set, flags) or (character, side, 1, speed): of the
                                            // motion that plays on the hand
#define SCNGAME_HAND_TURN           0x0EB   // (character, side, flags, &angles): turns the detailed hand at the wrist
#define SCNGAME_OBJECT_MOTION       0x0EC   // (character, motion, first, last, current, speed, flags): a sampled
                                            // motion on the nodes of the model
#define SCNGAME_PHONE               0x0F1   // (operation, telephone, ...): the receiver in the hand of a character
#define SCNGAME_SOUND_BANKS         0x0F3   // (8 names): the sound banks of the 8 slots
#define SCNGAME_SMOKE               0x100   // (operation, ...): the emitters of puffs of smoke (scnMap.h)
#define SCNGAME_SHADOW              0x091   // (character, 1 / 0): its shadow on or off
#define SCNGAME_NECK                0x09D   // (character, -1 / 0 to 3): how far its neck turns (scnCutscene.h)
#define SCNGAME_CHARACTER_LIGHTS    0x105   // (0 / 1): the light of the characters (SCNMap_CharacterLight), all of them
#define SCNGAME_CHARACTER_LIGHT_COLOR 0x10B // (&color): of those without their own (luminance, red, green, blue)
#define SCNGAME_MIRROR              0x10E   // (&plane, &angles): the characters drawn again reflected in the plane
                                            // (point and normal, 6 floats), turned around the point (3 angles of
                                            // 0x10000 per turn, NULL for none); NULL plane: none (code at 0x0C0F4AC6)
#define SCNGAME_LIGHT_GROUP         0x10F   // (group)
#define SCNGAME_LIGHT_SETUP         0x112   // (light, type, &values): the light reset, then with those values and on
#define SCNGAME_EXPRESSION          0x113   // (character, expression, mouth (pose within the expression, -1 rest),
                                            // frames)
#define SCNGAME_PARTICLE_SPRAY      0x114   // (operation, ...): the emitters of particles (scnMap.h)
#define SCNGAME_LIGHT_POSITION      0x119   // (light, &position): writes there the position of the light
#define SCNGAME_FOG_SET             0x128   // (set): applies a set of the FOG chunk (scnSky.h)
#define SCNGAME_CHARACTER_OPACITY   0x13A   // (character, opacity)
#define SCNGAME_CAMERA_FADE         0x15F   // (character, on): it fades out far from the camera or around it
#define SCNGAME_CAMERA_ZOOM         0x189   // (operation, angle, ticks): dolly zoom (scnCutscene.h)
#define SCNGAME_PACKAGE             0x13C   // (0, 0, folder, name): loads a package; (0, 8, AFS, entry, entry): one of
                                            // an AFS; (0, 6, name); (1, 0, ?, AFS)
#define SCNGAME_SHADOW_LIGHTS       0x118   // (character, operation, value): the lights that cast its shadow (scnCutscene.h)
#define SCNGAME_SHADOW_KIND         0x121   // (character, kind, ...): how its shadow is drawn
#define SCNGAME_SEQUENCE            0x13E   // (0, slot, file, package): loads an AUTH file in a slot of the table of
                                            // cutscenes
#define SCNGAME_OSAGE_SPEED         0x13F   // (character, speed): how fast the time of its hair and sleeves goes
#define SCNGAME_OSAGE_VALUE         0x164   // (value, float): the sleeves of Lan Di and the wind in the hair (scnCutscene.h)
#define SCNGAME_ARM_TWIST           0x14F   // (share): how much of the twist of the arms their upper half leaves out
#define SCNGAME_POEM                0x152   // (operation, ...): the poem of the ending over the screen (scnCutscene.h)
#define SCNGAME_BORDER              0x156   // (0, kind, frames), (1, 0, frames): the shadows of the corners of the screen
#define SCNGAME_OWN_LIGHT_COLOR     0x15B   // (character, &color)
#define SCNGAME_STREAM              0x15C   // (name, 0): plays a streamed music clip
#define SCNGAME_WATER               0x163   // (operation, ...): the surfaces of water
#define SCNGAME_EXISTS              0x166   // (1, character): the character exists
#define SCNGAME_TAIL_LAMP           0x16A   // (0, character, 1 / 0): the tail lamp of a motorbike on or off (scnCutscene.h)
#define SCNGAME_BLUR                0x0C8   // (character, part of the body 0 to 8): the trail that it leaves (scnCutscene.h)
#define SCNGAME_BLUR_COPIES         0x110   // (character, copies, steps between them): of that trail
#define SCNGAME_LOOK_AT             0x16C   // As LookAtStart, only changing the point if the character already looks
#define SCNGAME_OWN_LIGHT           0x16B   // (character, 1 / 0)
#define SCNGAME_SOUND_BANK          0x16D   // (0, slot, name, 0): loads a sound bank in a slot
#define SCNGAME_AMBIENT_CONTROL     0x18A   // (0, command): plays the ambient sound, its channels following the sources
                                            // of 0x18B; (1, command): the one of the crowd; (2 / 3, source): stops a
                                            // source (over 16: all) or sounds it again
#define SCNGAME_AMBIENT_SOURCE      0x18B   // (source, centered, &position, near, range, volume, weather, &hours): a
                                            // source of the ambient sound, in a place of the map
#define SCNGAME_BAKE_LIGHTS         0x170   // (slot or -1, 1 / 0): the lamps that are on, added once to the vertices of the
                                            // MAP models (0x0C131394), or the lights of every frame again
#define SCNGAME_WEATHER_ENABLE      0x174   // (1, 1 / 0)
#define SCNGAME_SKY_WEATHER         0x175   // (operation, value): the sky and the light of the weather (scnSky.h)
#define SCNGAME_WEATHER             0x176   // (1, 0 / 1): follow the date or not; (12, n): the events; (13, kind, back,
                                            // frames, value)
#define SCNGAME_WEATHER_AREA        0x178   // (1, n), (6, x, y, z, width, height, depth), (7, object), (8, n), (9),
                                            // (10), (11)
#define SCNGAME_RAIN_SNOW           0x179   // (operation, ...)
#define SCNGAME_ITEM_MODEL          0x19D   // (0, &names): the list of models, (1 / 5, character, index): creates a
                                            // character with a model of the list, (2, character): removes it
#define SCNGAME_OWN_LIGHT_MODE      0x1A0   // (character, mode, &angle): 0 for the one of those without their own
#define SCNGAME_MAP_OPACITY         0x1A3   // (slot, opacity)
#define SCNGAME_SCREEN_FADE_KEPT    0x1A1   // (frames, mode, A, R, G, B, A, R, G, B): ScreenFade whose second color is kept
                                            // (mode 1) for the first one of a later one (2)
#define SCNGAME_SLOT_SUN            0x1AD   // (slot, 1 / 0): the light of the sun for a MAP slot, whatever the group
#define SCNGAME_SHOT                0x1B8   // (1, bank << 8 | shot): takes a channel for a continuous sound and returns it,
                                            // (0, channel): frees it
#define SCNGAME_DISC_TRACK          0x1CA   // (1, volume << 16 | track, repeat): plays an audio track of the disc; 0 stops it
#define SCNGAME_CHARACTER_SUN       0x1C9   // (0 the player / 1 the others, 1 / 0): the light of the sun for the
                                            // characters, whatever the group, turned to their nearest lamp

// The random numbers of the game (0x0C1CFE80 of 1ST_READ.BIN PAL), shared by all the characters: 15 bits
static inline uint32_t SCNGame_Random(uint32_t* state) {
    *state = *state * 1103515245u + 12345u;
    return (*state >> 16) & 0x7FFF;
}

// A random float from 0 to 1 (0x0C1CFEA0)
static inline float SCNGame_RandomFloat(uint32_t* state) {
    return (float)SCNGame_Random(state) * (1.0f / 32768.0f);
}

#endif
