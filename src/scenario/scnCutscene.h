#ifndef __SCNCUTSCENE_H__
#define __SCNCUTSCENE_H__

#include <stdbool.h>
#include <stdint.h>
#include "formats/animation/auth.h"
#include "formats/animation/dyna.h"
#include "scenario/scnBytecode.h"
#include "scenario/scnData.h"
#include "scenario/scnDisplay.h"
#include "scenario/scnMap.h"
#include "scenario/scnVm.h"

// What a scene program does while one of the cutscenes of its table plays, found by the run with time of its bytecode
// (scnVm.h): the program is emulated up to its call that plays the slot of the cutscene (Cutscene, 0x050, with the slot;
// after the load of the AUTH file in the slot, LoadSequence 0x13E, when the file is given), and the function of that
// call runs again from its start, then frame after frame with the threads it starts, while Cutscene(-1) returns 1 (the
// frames of the cutscene, 30 per second). The emulation starts from the entry point, or else from the functions that
// give the slot to a call that plays it; then, as long as it still gets to the call, from the functions that call that
// one (or start it as a thread), up to SCNCUTSCENE_MAX_LEVELS levels up, so that what the program does before it plays
// the cutscene is run (e.g. the vending machine JIHN of scene/01/stream/vend.pkf placed at the machine VM_0 of the map
// by the event of the machine before the cutscene 22 of scene/01/d000). On the way, the emulation keeps what the program
// sets of its characters (positions, angles, display and active flags) and gives it back to GetPosition and GetAngle;
// Ryo's position is that of the start of the cutscene (the program decides with it, e.g. where the machines VM_0 and
// VM_1 are). Of its calls to the game:
//   NodeTransform (0x0C9): (character, node, &position, &rotation, mode) moves a node of the model of a character (the
//                 doors and the wheels of the bus of scene/01/d000): the node whose ID has node in its low 16 bits. Mode
//                 0 sets its position (3 floats) and its rotation (3 integers, 0x10000 = 360°), 1 adds them, 2 reads
//                 them, 3 sets its scale (3 floats at the position argument). A NULL address leaves the value
//   SoundCommand  (0x06C): (command, slot, value) a command to the sound driver, its operation in the low byte:
//                 0xA8 plays a music sequence and 0xA9 or 0xAB an effect sequence (the low 16 bits, e.g. 0x3FA8 or
//                 0x04A9, are the ID of the group of the sequence in the loaded banks, the high 16 bits its index in the
//                 group, as the sound IDs of the AUTH files: 0x1D04A9 is the effect 29 of a1_busno.snd); 0xA0 sets a
//                 value of the bank of a slot (bits 8 to 15: 0x04 its volume, 0 to 127; 0x0A fades it out in value
//                 frames, e.g. 0xAA0 (2, 30) at the end of a cutscene)
//   SoundBank     (0x16D): (0, slot, name, 0) loads a SND bank of the sound folder of the scene in a slot ("FREE" empties
//                 it, "SELECT" loads the music chosen by the game); SoundBanks (0x0F3): the banks of the 8 slots at
//                 once, a name per argument (0 keeps the slot). The music is usually in the slot 2, the ambient sounds
//                 (amb*.snd) in the slots 1 and 3
//   StreamMusic   (0x15C): (name, 0) plays a music clip streamed from the disc, by its name among the entries of the
//                 music AFS files of the stream folder of the scene (bgm01.afs to bgm03.afs, xWMA clips on PC): the
//                 prologue of scene/01/op00 plays OPEN1 before its first cutscene and OPEN2 before the cutscene 4. It is
//                 given as a bank (function 0x15C) of the slot SCNCUTSCENE_STREAM_SLOT, the clip in its name
//   DiscTrack     (0x1CA): (1, track, repeat) plays an audio track of the disc, on PC always the clip NOZOMIBIKE: the
//                 song of scene/03/nbik, from its cutscene 1 to the 22. Given as a StreamMusic with that name. Its stop
//                 (0), after the last cutscene, is ignored
//   SetPosition  (0x018) and SetAngle (0x01D): (character, flags, &vector) place a character of the map or of the
//                 package of the cutscene that the AUTH file doesn't declare (e.g. the phone books TBK1 and TBK2 of the
//                 cutscene of scene/01/d000/auth.pks). The flags 0x20000000, 0x10000000 and 0x08000000 select X, Y and Z,
//                 0x80000000 adds the vector. The angles are integers (0x10000 = 360°). The flag 0x40000000 transforms
//                 the vector by the character the character is attached to (the same values when it is attached to
//                 none). The calls before the cutscene that leave a known value are given at the frame 0
//   GetPosition   (0x019) and GetAngle (0x01C): the vector set by the program for the character, while it isn't
//                 attached (0x0E6) nor moved by the AUTH file during the cutscene; else unknown (e.g. the characters
//                 that follow Ryo and his shadow in the cutscene 51 of scenario/act01_jomo.scn). Of a node (argument 1
//                 other than -1): unknown before the cutscene; during it (0, 0, 0), and the node is noted, so a Reach
//                 (0x070) of the vector moved from it gives the move and the node (e.g. the hands of Ryo on the arm of
//                 Lan Di, from his hand, in the cutscene 7 of scene/01/op00)
//   CharacterDisplay (0x01F, 1 shows, 2 hides) and CharacterActive (0x0A8, 1 wakes, 0 puts to sleep): the characters
//                 drawn (e.g. VM_0 hidden and JIHN shown for the cutscene 22 of scene/01/d000) and those asleep, still
//                 drawn (JIHN at its frame 1600). The calls before the cutscene that leave a known flag are given at the
//                 frame 0
//   Attach        (0x0E6): (character, to character, node, &position, &angles) attaches a character to a node of another
//                 one (the node whose ID has node in its low 16 bits; the character itself if it has none), at a position
//                 (3 floats) and angles (3 integers, 0x10000 = 360°) relative to it: the can CAN1 in the hand (node 18)
//                 of Ryo, then of YKHI, and the letter MALS in the hand of Ryo in the cutscene 22 of scene/01/d000
//   Phone         (0x0F1): (operation, telephone, ...) puts the receiver of a telephone in the hand of a character (0),
//                 hangs it up (1), and gives its position (11) and its angles (12) in the hand (e.g. TEL_ and Ryo in the
//                 cutscene 44 of scene/01/jomo)
//   Detach        (0x01B): (character) detaches it: it stays where it was (while attached, the game writes each frame
//                 the position and the angles in the world into the character, 0x0C0BE4D6; Detach only stops it), so the
//                 SetPosition and SetAngle from the frame of the Detach move it from there (e.g. the letter FUTO put away
//                 from the hand of Ryo at the frame 1758 of seqdata4.bin of CHAIAUTH in scene/03/mend)
//   CharacterOpacity (0x13A): (character, opacity) the opacity of a character (a float, 1 opaque, 0 invisible: the float
//                 at 0x48 of the character): the characters of the map that fade out and those of the vision that fade
//                 in (the stars HOSI to 0.8, the constellations SEZ1 and SEZ2 to 0.3) in the cutscene of seqdata0.bin of
//                 scene/02/toki
//   MapModelDisplay (0x098): (slot, 1 / 0) shows or hides the MAP model of the slot (scnDisplay.h), and MapModelOpacity
//                 (0x1A3): (slot, opacity) its opacity (a float, at most 1, at 0x58 of the 0x60 bytes of the slot): the
//                 map of scene/02/toki fades out from the frame 1800 to 1900 of that cutscene, is hidden, and fades in
//                 from 2520 to 2580. The calls that don't change the value are not kept
//   LightGroup    (0x10F): (group) lights the map with the group of lights of that number, the inner LGHT chunk of
//                 the MAPINFO file; LightControl (0x066): (light, operation, value) changes a light of the group (0 its
//                 type, 4 a float of the light, e.g. faded out from 0.97 to 0); AmbientColor (0x064): (&values) the 4
//                 floats of the ambient color, as in the header of the LGHT chunks (0.3, then red, green and blue). In
//                 the cutscene of seqdata0.bin of scene/02/toki the group 1 lights the vision from the frame 1900, the
//                 ambient color goes from blue to the brown of the shop and the light 4 fades out from 2501 to 2530,
//                 and the group 0 is back at 2640. The calls that leave the same values are not kept
//   FaceAnimation (0x075), Eyelids (0x094), EyesLook (0x099) and FaceExpression (0x113): (character, three values)
//                 the face of a character (see the MAPINFO page of the wiki); EyesLook (character, 2, &point, frames)
//                 turns the eyes to a point (3 floats, in the space of the map) in a number of frames, (character, 0)
//                 back to the front
//   HandMotion (0x0DF), PlayHandMotion (0x0E7), HandPose (0x05E) and HandTurn (0x0EB): the detailed hands of a
//                 character, shown or not, the motions of the HMOT files played on them, the poses of their fingers
//                 and how they turn at the wrist (kept by the hand until another HandTurn, also in the next cutscenes).
//                 HandControl (0x0E9) sets (value 1) or clears the flags of the motion that plays (argument 2 at 0), or
//                 changes its speed (1), until another one plays, e.g. to stop it at a frame.
//                 BodyHand (0x081): the shape of the fingers of the hands of the body (kept by the model, also in the
//                 next cutscenes), one call per hand
//   ObjectMotion  (0x0EC): (character, motion, first, last, current, speed, flags) plays a sampled motion of a MOTN
//                 file on the nodes of the model of a character (handler 0x0C166D9A of 1ST_READ.BIN; e.g. the wings of
//                 the hawk HAWK of scene/01/op02, motions 0xE00n of M_TORI): a motion (not 0) starts from the frame 0
//                 to the last one at the speed of its header (0x0C182FDA), then the first, last and current frames
//                 are set if 0 or more, the speed if below 32767, and the flags are cleared (0) or or-ed (more than 0);
//                 every frame the current one moves by the speed, and past the first or the last frame goes on from
//                 the other end with the flag 4 or else stops there (0x0C183324)
//   CameraShake   (0x0D8): (x, y, damping) shakes the camera (0x0C09F544 of 1ST_READ.BIN): every frame the game moves
//                 the view by (x, y, 0) in the space of the camera, each one times a random factor from 0.75 to 1.25,
//                 then multiplies x by damping and y by -damping, and changes the sign of x at random (always when y is
//                 0), until both are below 0.003 (0x0C09F586); a damping of 0 or less stops it. The lightning of the
//                 cutscene 24 of scene/01/op00 shakes it 6 frames after a bolt, with the thunder, with random values from
//                 FloatMath (0x009) 16 (a random float from 0 to argument 1, from the random numbers of the game,
//                 answered by the run with the same generator)
//   ImageNumber   (0x08C): (object, number) chooses which of the images of an object with an animated Image is shown (byte 9 of
//                 its module IMGM, 0x0C0E3328 of 1ST_READ.BIN PAL), a frame of its model: the flames FIR1 to FIR4 of the
//                 candles of the dojo (bfa0101g.mt5, 6 images). A thread gives the four the same one every frame, from
//                 two counters in turns, each one growing by 1 each time: the flame jumps between two images
//   CameraZoom    (0x189): (2, angle, ticks) moves the camera back while its field of view closes (dolly zoom, 0x0C1C8B3C of
//                 1ST_READ.BIN PAL): in ticks / 2 frames the tangent of half the field of view goes in a line from that of the
//                 camera to that of half the angle (its low 16 bits), and every frame, after the camera of the cutscene is
//                 placed (0x0C1C8EC2), it is moved along its line to the target to where the target is seen as big as at the
//                 call, whose camera is still that of the frame before. (0) ends it. (1), never in the cutscenes, does the opposite: the field of view follows the distance.
//                 Only in the cutscene 0 of scene/02/arar (the same in scene/03), which passes the float 180 as the angle:
//                 its low 16 bits are 0, and the cutscene ends before the field of view closes
//   CharacterScale (0x027): (character, &scale) scales the model of a character by the 3 floats of the vector (words
//                 0x34 to 0x3C of the character, setter 0x0C0AB2D8 of 1ST_READ.BIN), kept until another call: the
//                 bolts of the cutscene 24 of scene/01/op00, all the same model, are each scaled to another size, and
//                 the planes SCRT and CVGF of the ending (scene/03/mend) to a half, once before its cutscenes
//   ClothType     (0x142): (character, type) chooses how the cloth panels of the body of a character move (byte 6 of the
//                 CLMD component, 0x0C0AE048 of 1ST_READ.BIN; 0 at first), kept until another call: 9 for Lan Di on the
//                 ship (YARN of scene/03/mend), whose robe takes all the speed of the ship and a light wind
//   ClothFlags    (0x025): (character, bits, on) sets or clears bits of the first byte of the same component (0x0C0AE08E
//                 of 1ST_READ.BIN), kept until another call or until the model of the character changes: 2 leaves the
//                 panels at rest, 4 as they are, 8 lets them go through the ground
//   OsageReset    (0x132): (character) its hair and sleeves follow the body for 8 frames, and its cloth panels hang again
//                 from their first row (0x0C131FEA of 1ST_READ.BIN): the programs call it when they move the character
//   OsageSpeed    (0x13F): (character, speed) how fast the time of its hair and its sleeves goes, for its slow motions: 1
//                 until the program calls it (0x0C132078 of 1ST_READ.BIN), e.g. 0.1 for Lan Di in the cutscene 14 of
//                 scene/01/op00
//   OsageValue    (0x164): (value, float) sets one of the values of the hair and the sleeves of all the characters
//                 (0x0C1320AA): 0 and 1 the length of each sleeve of Lan Di (KOK), instead of the one given by the turn of
//                 his hand; 10 and 11, 20 and 21, 30 and 31 their turns around X, Z and Y (degrees); 2 the wind in the
//                 hair of Shenhua (SIH, SIN, HGR, MGR, SIX and SIY); 3 the wind in that of Nozomi (NZM and HGN)
//   FadeKept      (0x1A1): (frames, mode, A, R, G, B, A, R, G, B) is Fade with a mode (0x0C16B728): with 1, the game keeps
//                 the second color, also in the next map, and with 2 it starts from the color kept instead of the first
//                 one. The cutscenes only use the mode 1: SAKR of scene/01/yd01 fades to white from its frame 1440
//   Fade          (0x02E): (frames, A, R, G, B, A, R, G, B) covers the screen with a color that goes from the first
//                 one to the second in the frames (0x0C1745B8 of 1ST_READ.BIN): every frame the game adds the step to
//                 the color and sets the second one at the last frame (0x0C17451C), and draws it over the screen while
//                 its alpha isn't 0; with 0 frames the first color stays. (-1) answers whether it is still going. The
//                 program of scene/01/op00 fades to black in 80 frames after the end of its cutscene 24, and its thread
//                 fades in from black in the first 80 frames of the cutscene 26. The run goes on after the end of the
//                 cutscene until the next cutscene is played, so the fades after it are kept. A screen that the path to
//                 the cutscene leaves covered stays so until the cutscene fades it in from that color (a call of 0
//                 frames at the frame 0, e.g. the first 15 frames of seqdata1.bin of DRAUTH in scene/01/d000). What is
//                 left of a fade to another color, and that color, is a call at the frame 0 too (e.g. the cutscene 2 of
//                 scene/01/jomo, whose program fades from white to the green of its dream just before it)
//   Poem          (0x152): (operation, ...) the poem of the letter in Japanese over the screen, at the end of the game
//                 (0x0C163E0C of 1ST_READ.BIN): (0) puts it at -256, 0 (0x0C17FBF4); (1) loads the 3 textures of
//                 sprite/ENDMOJI0.SPR and draws them every frame (0x0C17FD64); (2) frees them; (3, x, y) moves it.
//                 x is the right edge of the first texture (ED_C01, 512 x 512), the second one (ED_C02) is at its left
//                 and the third (ED_C03, 128 x 128) at the left of that, 42 pixels higher; y is their middle, in the
//                 640 x 480 pixels of the screen
//   Border        (0x156): (0, kind, frames) puts over the screen, and over the color of Fade, the border of the memories:
//                 a texture of sprite/MEMORIES.SPR at each corner, that appears in the frames (0x0C17F8A8, 0x0C17F9AC:
//                 256 / frames is added to its opacity every frame). (1, 0, frames) takes it away the same way, from the
//                 whole opacity (0x0C17F932). It stays through the next cutscenes, and showing it again while it is there
//                 does nothing. The kind 5, the black corners, is that of the memories: SAKR of scene/01/yd01, HIHY of
//                 scene/01/jhd0 and the cutscene 2 of scene/01/jomo
//   TailLamp      (0x16A): (0, character, on) switches the tail lamp of a motorbike (the command TailLamp of its script)
//                 on or off, from the next frame and through the next cutscenes (0x0C166082): BIKE of scene/03/nbik and
//                 of the package BIKE of scene/03/tery. While it is on, the game leaves every frame a copy of
//                 model/object/tals500g.mt5 that fades out in 14 frames (0x0C0F54E8, cutsceneLamp.c). (1, character,
//                 brightness), 0x80 by default, is never called in the cutscenes
//   Grip          (0x00C): (object, 0, &position, &angles) where an object is held: that point of it, and not its origin, is
//                 what Attach puts on the bone (0x0C0BE9C6 of 1ST_READ.BIN PAL, 0x0C0BE4D6), until it is detached. Only the
//                 pipe PIPE of scene/03/mfbt. With argument 1 not 0, never in the cutscenes, a node of its model
//   Blur          (0x0C8): (character, part) leaves behind a part of the body, 1 to 8, the poses of its last frames, drawn
//                 with the translucent model of the command Blur of its script (the component FIGP of 1ST_READ.BIN PAL,
//                 0x0C09BD36, cutsceneBlur.c). 0 switches it off. Without that command it does nothing
//   BlurCopies    (0x110): (character, copies, steps) how many of the last frames are drawn, up to 8, and how many poses
//                 more between each two, up to 4
//   Shadow        (0x091): (character, on) draws the shadow of a character or not; that of its script is on without
//                 ShadowOff
//   ShadowLights  (0x118): (character, operation, value) chooses the lights that cast it, by their bits: 0 takes the
//                 light value away, 1 adds it, 2 leaves the first value ones (0: no shadow). 3 changes how far a lamp casts
//                 it (0x0C1650A0). The operations 4 to 6, of all the shadows, are never called in the cutscenes
//   ShadowKind    (0x121): (character, kind) how it is drawn: 4 and 5 as the volume that the body leaves dark on
//                 everything behind it, 0 as a silhouette on the ground (cutsceneShadow.c). (character, 101, on, height)
//                 fixes the height of that ground, instead of the floor under the character
//   LookAtStart   (0x02C): (character, mode, &point, part) turns the head of a character to a point of the map, little by
//                 little, from where it is; a negative mode turns it back to where its motion looks. LookAt (0x16C) is the
//                 same, but only changes the point when the character already looks. The mode chooses the speed (three of
//                 them). The point is often the head of another character (GetPosition of its node 5), given then as
//                 that of Reach. The part, always 0 in the cutscenes, would turn the torso too. E.g. Ryo to KISY in KSBT
//                 of scene/02/jd00, he and TMRA to MARK in MARU of scene/03/mfsy, or YKHI to the letter in the hand of
//                 Ryo in DJHN_03 of scene/01/d000. How the head moves: cutsceneLookAt.c
//   Neck          (0x09D): (character, reach) how far the head of a character turns, also in its motions: -1 as far as they
//                 say, 0 to 3 up to a limit. It has the widest one (2) until the program calls it, and most programs call
//                 it with -1 for their characters before a cutscene. LookAt limits the neck again (cutsceneLookAt.c)
//   MotionFlags   (0x040): (character, 1 or 2, bits) sets (1) or clears (2) bits of how a character plays its motions.
//                 With 0x40, set until the program clears it, each motion that starts is blended with the last pose of
//                 the one before (cutscenePose.c). Most programs clear it for some of their characters before a
//                 cutscene. The other bits (0x80 mirrored, 0x20 backwards, 4 looped) change nothing in the cutscenes
//   ArmTwist      (0x14F): (share) how much of the twist that the motions give to the arms their upper half leaves out, at
//                 the shoulder, so that the sleeve doesn't wring (cutsceneArms.c). It is of all the characters, and 0.5
//                 until the program calls it: with 0 the arms are as the motions say
//   Text          (0x096): (text) puts a text at the bottom of the screen, as the subtitles of the voices, until another one
//                 replaces it or TextHide (0x097) takes it away, also through the next cutscenes: the lines of the song
//                 of scene/03/nbik, from its cutscene 3 to the 21
// The state of the map (scnMap.h), when the scene gives what the map loads at its start: the MAP models of the slots
// (the packages loaded and freed by the program before the cutscene take and free them), the sky, the colors of the
// background and the fog, as the path of the program to the call that plays the cutscene leaves them (from the start of
// the map), then changed by the calls during the cutscene. Of the other threads of the program before the cutscene, only
// those that the function calling the one of the call started run during it, from their start (e.g. the one of
// scene/03/mend that puts the emitter of the smoke over a funnel of the ship then over the other, every frame). The
// variables of the program are 0 at the start of the map, as the game clears its area (e.g. var_4 of scene/01/op00,
// the lighting set last, which func_2F29 tests before it sets the fog, the colors of the background and
// the lights of the snowy morning of the cutscene 0)
// The packages of the characters: a function of the program that loads a package (0x13C (0, 0, folder, name)) named by
// one of its parameters until the character named by another one exists (0x166 (1, character)), called with the values
// of two variables of the program (e.g. func(var_118, var_11C) of scenario/act01_d000.scn, the can CAN1 of the drink
// chosen at the vending machine), loads that package for that character: the one of the values that the variables have
// at the start of the cutscene (SPRT, the drink set by the program before the choice of the player)
// The cutscenes played before (with a chain, SCNCutscene_NewChain): the programs play cutscenes one after the other
// (e.g. the intro of scene/01/op00: 0 to 3 with the streamed music OPEN1 started before the 0, 4, 18, 19, 5 to 17, 20,
// 21 and 24 with OPEN2 started before the 4, then 26, 27 and 25 with the music of
// bgm049.snd started before the 26, then 28 to 46 with tsm006.snd started before the 30), and what the earlier ones
// leave goes on in the next ones: the detailed hands (the right hand of SORY shown at the frame 65 of the 19 is still
// shown in the 5), the music that plays, the volume of the slots, the banks loaded, the MAP models, the sky and the
// characters shown, hidden or placed. When the path of the program to the call that plays the cutscene plays another
// one before (Cutscene with its slot), the calls of that one (run for the frames of its AUTH file, as the game plays
// it) change the state there, and its frames pass; the calls of the path change it too. The hands, sounds and banks
// that the state has at the call are given at the frame 0, before the calls of the cutscene, marked as carried, with
// the frames that have passed since their call (before): a hand motion or a music sequence goes on from there. So are
// the characters attached to another one (the bag that Ryo carries on his back in scene/03/dxms). The waits
// of the path between the cutscenes aren't counted, nor what the threads started by the earlier cutscenes do after them

#define SCNCUTSCENE_SOUND_SLOTS 8
#define SCNCUTSCENE_DISC_CLIP   "NOZOMIBIKE"    // The clip of the PC version for the tracks of the disc (DiscTrack)
#define SCNCUTSCENE_STREAM_SLOT SCNCUTSCENE_SOUND_SLOTS // The slot of the streamed music among the banks
#define SCNCUTSCENE_SOUND_MUSIC 0xA8    // Low byte of a command that plays a music sequence
#define SCNCUTSCENE_SOUND_SLOT  0xA0    // Low byte of a command that sets a value of a slot
#define SCNCUTSCENE_SOUND_SHOT  0xA6    // Command (channel, intensity) of a continuous sound (a shot of a SND bank)
#define SCNCUTSCENE_SLOT_VOLUME 0x04    // Bits 8 to 15 of a command of a slot: its volume
#define SCNCUTSCENE_SLOT_FADE   0x0A    // Fade out
#define SCNCUTSCENE_REACH_WORLD 0x40000000 // Flag of Reach: the position is in the space of the map
#define SCNCUTSCENE_LIGHT_INTENSITY 4   // Operation of LightControl: the intensity of the light (its float at 0x18)
#define SCNCUTSCENE_EYELIDS_AUTO    0   // Modes of Eyelids: the game blinks by itself
#define SCNCUTSCENE_EYELIDS_CLOSE   1   // Closes the eyes in the frames, and keeps them closed
#define SCNCUTSCENE_EYELIDS_OPEN    2   // Opens them, and keeps them open
#define SCNCUTSCENE_EYELIDS_CLOSED  3   // Closes them (unused by the programs)
#define SCNCUTSCENE_POSE_JOINTS 19      // Joints of the skeleton of the hands posed by HandPose
#define SCNCUTSCENE_BODY_SHAPES 15      // Shapes of BodyHand
#define SCNCUTSCENE_SHAPE_VALUES 10     // Of a shape: the angles of the hand around X, Y and Z, then those of its fingers
#define SCNCUTSCENE_TURN_SET    0x15    // Flags of HandTurn: bit 2 * axis sets the angle around the axis, the next one
                                        // adds to it
#define SCNCUTSCENE_HAND_LOOP   1       // Flags of the hand motions: loop
#define SCNCUTSCENE_HAND_BACK   2       // Backwards
#define SCNCUTSCENE_HAND_PAUSE  4       // Stopped where it is
#define SCNCUTSCENE_EYES_FRONT  0       // Modes of EyesLook: to the front, in 16 frames
#define SCNCUTSCENE_EYES_GAME   1       // To a point chosen by the game
#define SCNCUTSCENE_EYES_POINT  2       // To the point of the call
#define SCNCUTSCENE_RANDOM      16      // Operation of FloatMath: (16, maximum) a random float from 0 to maximum
#define SCNCUTSCENE_FOLDER_SIZE 48
#define SCNCUTSCENE_NAME_SIZE   16
#define SCNCUTSCENE_RYO         0x52494B41  // 'AKIR'
#define SCNCUTSCENE_MAX_LEVELS  6       // Functions up from the one that gets to the call that plays the slot
#define SCNCUTSCENE_PLACE_SPACE 0x40000000
#define SCNCUTSCENE_PLACE_X     0x20000000
#define SCNCUTSCENE_PLACE_Y     0x10000000
#define SCNCUTSCENE_PLACE_Z     0x08000000
#define SCNCUTSCENE_PLACE_ADD   0x80000000
#define SCNCUTSCENE_NODE_SET    0
#define SCNCUTSCENE_NODE_ADD    1
#define SCNCUTSCENE_NODE_READ   2
#define SCNCUTSCENE_NODE_SCALE  3

typedef enum {
    SCNCUTSCENE_ROTATION,   // Integers, 0x10000 = 360°
    SCNCUTSCENE_POSITION,   // Floats, relative to the parent node
    SCNCUTSCENE_SCALE,      // Floats
} SCNCutscene_Field;

// A call that sets or adds a value of a node
typedef struct {
    uint32_t    frame;
    uint32_t    address;    // Of the call, in the bytecode
    uint32_t    character;  // ID (e.g. 'BUS_' = 0x5F535542)
    uint16_t    node;       // Low 16 bits of the ID of the node
    uint8_t     field;      // SCNCutscene_Field
    bool        add;        // Added to the value, else set
    uint32_t    values[3];  // X, Y, Z: integers for the rotation, bits of floats for the others
    uint8_t     known;      // Bit i: values[i] is known (an unknown value leaves the value of the node)
} SCNCutscene_Node;

// A call that changes where an object is held (Grip), or that forgets it (Detach)
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    bool        carried;    // Made before the cutscene
    bool        held;       // false: Detach
    float       position[3]; // In the object
    int32_t     angles[3];  // 0x10000 = 360°
} SCNCutscene_Grip;

// A call that sets or adds the position or the angles of a character
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    bool        angle;      // SetAngle, else SetPosition
    uint32_t    flags;      // Argument 1
    uint32_t    values[3];  // Bits of the floats
    uint8_t     known;      // Bit i: values[i] is known and selected by the flags
} SCNCutscene_Place;

// A call that shows, hides, wakes or puts to sleep a character
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    bool        active;     // CharacterActive, else CharacterDisplay
    bool        on;         // Shown or woken
} SCNCutscene_Display;

// A call that attaches a character to another one or detaches it
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    uint32_t    parent;     // ID of the character it is attached to, 0 for Detach
    uint16_t    node;       // Low 16 bits of the ID of the node of the parent
    uint32_t    position[3]; // Bits of the floats
    int32_t     angles[3];  // 0x10000 = 360°
    uint8_t     known;      // Bit i: position[i] is known, bit 3 + i: angles[i] (an unknown value is 0)
    bool        carried;    // Attached before the cutscene, at the frame 0
} SCNCutscene_Attach;

// Operations of Phone
#define SCNCUTSCENE_PHONE_TAKE      0   // (telephone, character, hand)
#define SCNCUTSCENE_PHONE_HANG      1   // (telephone)
#define SCNCUTSCENE_PHONE_POSITION  11  // (telephone, &position): of the receiver from its place in the hand
#define SCNCUTSCENE_PHONE_ANGLES    12  // (telephone, &angles)

#define SCNCUTSCENE_PHONE_LEFT      3   // The hand 0xFFBE; the others, 0xFFBF

// A call that puts the receiver of a telephone in the hand of a character, moves it there or hangs it up
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    phone;      // Its character
    uint32_t    operation;  // SCNCUTSCENE_PHONE_*
    uint32_t    holder;     // Of PHONE_TAKE
    uint32_t    side;
    uint32_t    values[3];  // Bits of the floats of the position, or the angles (0x10000 = 360°)
    uint8_t     known;      // Bit i: values[i] is known
} SCNCutscene_Phone;

// A telephone at a frame
typedef struct {
    uint32_t    holder;     // 0: hung up
    uint32_t    side;
    float       position[3];
    int32_t     angles[3];
    float       lift;       // Of the switch under the receiver (meters)
} SCNCutscene_PhoneState;

// A Reach with SCNCUTSCENE_REACH_WORLD: the bone of the skeleton of the character (11 the hand of the −Z side, 17 the
// one of the +Z side) goes to a position of the map, from where the game places the bone again
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    uint32_t    bone;
    float       position[3];
    uint32_t    source;     // The position is that of a node of this character (0 if none) moved by position
    uint32_t    sourceNode; // The node of GetPosition
} SCNCutscene_Reach;

// A call that sets the opacity of a character or of a MAP model, or shows or hides a MAP model
typedef enum {
    SCNCUTSCENE_FADE_CHARACTER,     // CharacterOpacity: target is the ID of the character
    SCNCUTSCENE_FADE_MAP_MODEL,     // MapModelOpacity: target is the slot
    SCNCUTSCENE_SHOW_MAP_MODEL,     // MapModelDisplay: value 1 shows it, 0 hides it
} SCNCutscene_FadeKind;

typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint8_t     kind;       // SCNCutscene_FadeKind
    uint32_t    target;
    float       value;      // Opacity, from 0 to 1
} SCNCutscene_Fade;

// A call that changes the lights: LightGroup, LightsReset, LightControl, AmbientColor or those that switch or set a light, or
// the light of the characters
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    function;   // SCNGAME_LIGHT_GROUP, SCNGAME_LIGHTS_RESET, SCNGAME_LIGHT, SCNGAME_AMBIENT,
                            // SCNGAME_CHARACTER_LIGHTS, SCNGAME_CHARACTER_LIGHT_COLOR, SCNGAME_OWN_LIGHT,
                            // SCNGAME_OWN_LIGHT_COLOR, SCNGAME_OWN_LIGHT_MODE, SCNGAME_BAKE_LIGHTS,
                            // SCNGAME_LIGHT_RESET, SCNGAME_LIGHT_ENABLE, SCNGAME_DIRECTIONAL_LIGHT, SCNGAME_POINT_LIGHT,
                            // SCNGAME_SPOT_LIGHT, SCNGAME_LIGHT_SETUP
    uint32_t    light;      // Group, mode of LightsReset, light of the group, character, or slot of the lamps baked
    uint32_t    operation;  // Of LightControl, whether a light is switched on, the type of LightSetup, whether the lamps are baked (1) or not, whether the light of the characters is on, or its mode
    float       values[4];  // Values of LightControl, the ambient color, the color of the light of the characters, the
                            // direction or the position of a light
    uint8_t     known;      // Bit i: values[i] is known
} SCNCutscene_Light;

// How many values a call has
int SCNCutscene_LightValues(const SCNCutscene_Light* light);

// A call that changes the face of a character: FaceAnimation, Eyelids, EyesLook or FaceExpression
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    function;   // SCNGAME_FACE, SCNGAME_EYELIDS, SCNGAME_EYES or SCNGAME_EXPRESSION
    uint32_t    character;
    uint32_t    values[3];  // Arguments 1 to 3
    float       point[3];   // The point of EyesLook (mode 2): of the map, or from the position of source
    uint8_t     known;      // Bit i: values[i] is known; bit 3: point is known
    uint32_t    source;     // The character whose position the program read for the point, 0 if none
    uint32_t    sourceNode; // Bone of the skeleton of the game, 0xFFFFFFFF the character itself
    uint32_t    sourceFrame; // When it read it
    uint8_t     fixed;      // Bit i: point[i] is of the map, although the point has a source
} SCNCutscene_Face;

// A call that changes a hand of a character: HandMotion (0x0DF) shows its detailed hand or the hand of its body and
// loops a motion of the HMOT files on it, PlayHandMotion (0x0E7) plays a motion between two frames, HandPose (0x05E)
// bends its fingers, HandControl (0x0E9) changes how the motion goes on and HandTurn (0x0EB) turns it at the wrist; BodyHand (0x081) shapes the fingers of a hand of the
// body (motion: the shape, frames: the frames to reach it), and BodyHandPose (0x0C4) with the angles of the program
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    function;   // SCNGAME_HAND, SCNGAME_HAND_MOTION or SCNGAME_HAND_POSE
    uint32_t    character;
    int32_t     on;         // SCNGAME_HAND: 1 the detailed hand, 0 the hand of the body; SCNGAME_HAND_CONTROL: 1 sets the
                            // flags, 0 clears them
    uint32_t    side;       // 0 left (node 0xFFBE of the body), 1 right (0xFFBF)
    uint32_t    motion;     // ID in the HMOT files
    int32_t     first;      // Frames of the motion plus 1, 0 for its first frame
    int32_t     last;       // 0 for its last frame
    int32_t     current;    // Where it starts, 0 for the first frame (the last one backwards)
    uint32_t    flags;      // SCNCUTSCENE_HAND_*, 0 for the speed of SCNGAME_HAND_CONTROL; those of HandTurn
    float       speed;      // Half the frames of the motion per frame
    int32_t     frames;     // To reach the pose of SCNGAME_HAND_POSE, or the first one of the motion of
                            // SCNGAME_HAND_MOTION (twice the frames it takes)
    uint32_t    before;     // Carried from before the cutscene: the frames since the call (0 for the calls of the cutscene)
    bool        carried;
    int32_t     pose[SCNCUTSCENE_POSE_JOINTS][3]; // Its angles around X, Y and Z (0x10000 = 360 degrees), read from the
                                                  // memory; HandTurn: those of the wrist in pose[0]; BodyHandPose:
                                                  // its SCNCUTSCENE_SHAPE_VALUES values, one after the other
} SCNCutscene_Hand;

// A package that the program loads for a character, with the values of its variables at the start of the cutscene
typedef struct {
    uint32_t    character;
    uint32_t    address;    // Of the call to the function that loads it
    char        folder[SCNCUTSCENE_FOLDER_SIZE]; // e.g. "/scene/01/stream/"
    char        name[SCNCUTSCENE_NAME_SIZE];     // e.g. "SPRT"
} SCNCutscene_Package;

// A sound command
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    command;
    uint32_t    slot;       // Arguments 1 and 2
    uint32_t    value;
    uint8_t     known;      // Bit 0: slot is known, bit 1: value
    bool        ambient;    // Given by AmbientControl (0x18A) instead of SoundCommand: its channels follow the sources
    bool        carried;    // From before the cutscene (music, volume and fades of the slots), at the frame 0
    uint32_t    before;     // Then the frames since the call
    int32_t     shot;       // Of SCNCUTSCENE_SOUND_SHOT: the shot of its channel (bank << 8 | index, see Shot), -1 if none
} SCNCutscene_Sound;

// A sound bank loaded in a slot
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    function;   // SCNGAME_SOUND_BANK, SCNGAME_SOUND_BANKS, SCNGAME_STREAM or SCNGAME_DISC_TRACK
    uint32_t    slot;       // SCNCUTSCENE_STREAM_SLOT for a streamed music clip
    char        name[SCNCUTSCENE_NAME_SIZE];    // e.g. "bgm013.snd", "FREE" or "SELECT", or the clip ("OPEN1")
    bool        carried;    // Loaded before the cutscene, at the frame 0
    uint32_t    before;     // Then the frames since the call
} SCNCutscene_Bank;

// A source of the ambient sound (AmbientSource, 0x18B), as a call leaves it. The ambient sound (amb021.snd in all the
// maps that use it) is a music sequence with a sound in each channel (the birds, the insects, the traffic, the rain...)
// and their volume at 0: the game (0x0C17BFF8) sets every frame the volume and the pan of the channel source - 1, by
// the distance and the direction of its place from the camera, the hour and the weather
#define SCNCUTSCENE_SOURCES         16
#define SCNCUTSCENE_SOURCE_HOURS    34      // Factors of the volume, one per half hour from 7:00; the last one at night
#define SCNCUTSCENE_SOURCE_CLOUDS   1       // Weather of a source: quieter with clouds
#define SCNCUTSCENE_SOURCE_DRY      2       // Quieter with clouds, and more with rain or snow
#define SCNCUTSCENE_SOURCE_RAIN     3       // Louder with the rain

typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    source;     // 1 to SCNCUTSCENE_SOURCES
    bool        active;     // It sounds (false after a stop)
    bool        centered;   // Not panned, if its volume is 1
    float       position[3];
    float       fullDistance; // Full volume up to this distance, then down to 0 at fullDistance + range
    float       range;
    float       volume;     // Below 1, the sound is panned (and muffled behind the camera, not done here)
    uint32_t    weather;    // SCNCUTSCENE_SOURCE_CLOUDS..., 0 for none
    float       hours[SCNCUTSCENE_SOURCE_HOURS];
} SCNCutscene_Source;

// What the ambient sound is heard from: the camera (its position and the direction it looks to, in x and z), the hour
// and the levels of the weather (0 to 1)
typedef struct {
    float       position[3];
    float       forward[3];
    int         hour;
    int         minute;
    float       clouds;
    float       rain;
    float       snow;
} SCNCutscene_Listener;

// A call that shakes the camera, with its arguments known
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    float       x;          // Moves of the view in the space of the camera, at the first frame
    float       y;
    float       damping;    // Factor applied to them every frame (0 or less: stops the shake)
} SCNCutscene_Shake;

// The image of an object from a frame (ImageNumber): the last call of the frame
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    uint32_t    number;
} SCNCutscene_ImageNumber;

// A call that starts or ends a dolly zoom of the camera (CameraZoom)
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    bool        on;
    float       tangent;    // Of half the field of view (horizontal, of the 4:3 screen) at the last frame
    uint32_t    frames;
} SCNCutscene_Zoom;

// A call of the poem of the ending (Poem), with its arguments known
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    operation;  // 0 to 3
    float       x;          // Of the operation 3
    float       y;
} SCNCutscene_Poem;

// A call that puts the border of the memories over the screen (Border), or takes it away
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    bool        carried;    // Made before the cutscene
    uint32_t    before;     // The frames since then
    bool        shown;
    uint32_t    kind;       // Of the shown one
    uint32_t    frames;
} SCNCutscene_Border;

// A call that switches the tail lamp of a motorbike on or off (TailLamp)
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    bool        carried;    // Made before the cutscene
    uint32_t    character;
    bool        on;
} SCNCutscene_Lamp;

// A call that changes the trail of a character (Blur, or BlurCopies if sized)
#define SCNCUTSCENE_BLUR_PARTS  8
#define SCNCUTSCENE_BLUR_COPIES 8
#define SCNCUTSCENE_BLUR_STEPS  4
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    bool        carried;    // Made before the cutscene
    bool        sized;
    uint8_t     part;       // Of Blur, 0: off
    uint8_t     copies;     // Of BlurCopies
    uint8_t     steps;
} SCNCutscene_Blur;

// The shadow of a character
#define SCNCUTSCENE_SHADOW_ON       0x01    // Of set: what the program has changed of that of the script of the character
#define SCNCUTSCENE_SHADOW_KIND     0x02
#define SCNCUTSCENE_SHADOW_GROUND   0x04
#define SCNCUTSCENE_SHADOW_LIGHTS   0x7u    // The lights that cast it at the start, 0 to 2 (0x0C2265FC)
#define SCNCUTSCENE_SHADOW_REACH    10.0f   // How far a lamp casts it at the start (0x0C226600)
typedef struct {
    uint8_t     set;
    bool        on;
    uint8_t     kind;       // 0 to 11
    bool        fixed;      // At the height ground, instead of the floor
    float       ground;
    uint32_t    lights;     // Bit l: the light l casts it
    float       reach;      // Meters
} SCNCutscene_ShadowState;

typedef enum {
    SCNCUTSCENE_SHADOW_REMOVE_OP,   // The operations of ShadowLights
    SCNCUTSCENE_SHADOW_ADD_OP,
    SCNCUTSCENE_SHADOW_FIRST_OP,
    SCNCUTSCENE_SHADOW_REACH_OP,
    SCNCUTSCENE_SHADOW_ON_OP,       // Shadow
    SCNCUTSCENE_SHADOW_KIND_OP,     // ShadowKind
    SCNCUTSCENE_SHADOW_GROUND_OP,
    SCNCUTSCENE_SHADOW_STATE_OP,    // The one that the calls made before the cutscene leave
} SCNCutscene_ShadowOperation;

// A call that changes the shadow of a character (Shadow, ShadowLights, ShadowKind)
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    bool        carried;    // Made before the cutscene
    uint8_t     operation;  // SCNCutscene_ShadowOperation
    uint32_t    value;      // A light, a number of lights, a kind, 0 or 1, or the bits of a float
    float       ground;     // Of the operation of the ground
    SCNCutscene_ShadowState state; // Of the operation of the state
} SCNCutscene_Shadow;

// A call that turns the head of a character to a point (LookAtStart, LookAt), or back to its motion
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    bool        carried;    // Made before the cutscene
    bool        restart;    // LookAtStart: the turn starts again, also if the character already looks
    int32_t     mode;       // Negative: back to the motion
    float       point[3];   // Of the map, or from the node of source
    uint32_t    source;     // 0 if none
    uint32_t    sourceNode; // Bone of the skeleton of the game, 0xFFFFFFFF the character itself
} SCNCutscene_LookAt;

#define SCNCUTSCENE_NECK_FREE   (-1)    // Values of Neck: the head turns as the motion says
#define SCNCUTSCENE_NECK_WIDEST 2       // The one of a character until the program changes it

// A call that changes how far the head of a character turns (Neck)
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    bool        carried;    // Made before the cutscene
    int32_t     value;      // SCNCUTSCENE_NECK_FREE, or 0 to 3
} SCNCutscene_Neck;

#define SCNCUTSCENE_MOTION_BLEND    0x40    // Bit of MotionFlags
#define SCNCUTSCENE_BLEND_FRAMES    5       // From the pose before a motion to the motion (MOTM + 0x7C)

// A call that changes whether the motions of a character are blended with the pose before them (MotionFlags)
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    bool        carried;    // Made before the cutscene
    bool        on;
} SCNCutscene_MotionBlend;

// A call that changes the speed of the time of the hair of a character (OsageSpeed)
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    bool        carried;    // Made before the cutscene
    float       speed;
} SCNCutscene_HairSpeed;

// The values of OsageValue
#define SCNCUTSCENE_HAIR_SLEEVES    0   // 0 and 1: their lengths
#define SCNCUTSCENE_HAIR_WIND       2
#define SCNCUTSCENE_HAIR_WIND_NZM   3
#define SCNCUTSCENE_HAIR_ANGLES     10  // 10, 20 and 30 for the first sleeve, 11, 21 and 31 for the second one

// A call that sets one of them (OsageValue)
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    kind;       // SCNCUTSCENE_HAIR_*
    bool        carried;    // Made before the cutscene
    float       value;
} SCNCutscene_HairValue;

#define SCNCUTSCENE_ARM_TWIST       0.5f    // Of the game before any call

// A call that sets how much of the twist of the arms their upper half leaves out (ArmTwist)
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    bool        carried;    // Made before the cutscene
    float       share;
} SCNCutscene_ArmTwist;

#define SCNCUTSCENE_TEXT_SIZE   128

// A call that puts a text on the screen (Text), or takes it away (TextHide)
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    bool        carried;    // Made before the cutscene
    bool        shown;      // Text
    bool        blue;       // Of the border: blue, as that of the subtitles of Ryo, or brown
    char        text[SCNCUTSCENE_TEXT_SIZE]; // In EUC-JP, as the subtitles (A1F5 for the line breaks), without its color
} SCNCutscene_Text;

// A call that fades the screen (Fade), with its arguments known
typedef struct {
    uint32_t    frame;      // Can be after the end of the cutscene, before the next one is played
    uint32_t    address;
    uint32_t    function;   // SCNGAME_SCREEN_FADE or SCNGAME_SCREEN_FADE_KEPT
    uint32_t    frames;     // 0: the first color stays
    uint8_t     from[4];    // Alpha, red, green, blue
    uint8_t     to[4];
} SCNCutscene_Screen;

// A call that scales a character, with its vector known
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    float       scale[3];
    bool        carried;    // Called on the path to the cutscene, before the function that plays it
} SCNCutscene_Scale;

// A call that chooses how the cloth panels of a character move (ClothSim_SetType)
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    int32_t     type;
    bool        carried;    // Called on the path to the cutscene, before the function that plays it
} SCNCutscene_ClothType;

// A call that sets or clears flags of the cloth panels of a character (ClothSim_SetFlags)
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    uint8_t     bits;       // SCNCUTSCENE_CLOTH_*
    bool        on;         // Sets them, else clears them
    bool        carried;    // Called on the path to the cutscene, before the function that plays it
} SCNCutscene_ClothFlags;

// A call that starts again the hair and the cloth of a character (ClothSim_Reset)
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    bool        carried;    // Called on the path to the cutscene, after the last one played
} SCNCutscene_ClothReset;

// Frames that the panels take to start again after a change of model (0x0C0ADD88), which loses the calls before it
#define SCNCUTSCENE_CLOTH_SETUP     2
#define SCNCUTSCENE_CLOTH_REST      0x02        // The panels stay at rest, as in the model
#define SCNCUTSCENE_CLOTH_STILL     0x04        // They keep their last shape
#define SCNCUTSCENE_CLOTH_NO_GROUND 0x08        // The ground doesn't stop them

#define SCNCUTSCENE_OBJECT_LOOP     4           // Flag of the object motions: loop
#define SCNCUTSCENE_OBJECT_SPEED    32767.0f    // A speed of a call from it up doesn't change it

// A call that plays a motion of the MOTN banks on a character through its motion module (PlayMotion), or that changes
// the speed of the motion that plays (MotionSpeed, motion 0)
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    uint32_t    motion;     // 0: only the speed changes
    float       speed;      // Frames of the motion per frame of the cutscene
} SCNCutscene_PlayMotion;

// A call that plays a motion on the bones from a bone of the skeleton, over the motion of the body (PartMotion), or that
// stops it (PartMotionStop, motion 0)
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    uint32_t    motion;     // 0: stopped
    uint32_t    bone;       // ID of the bone of the skeleton of the game (e.g. 13, the shoulder of the +Z side)
    float       first;      // First frame of the motion
    bool        mirrored;   // Left and right swapped (or not, if the attributes of the motion already swap them)
    uint32_t    before;     // Carried: the frames from the call to the start of the cutscene
    bool        carried;    // Played before the cutscene, at the frame 0
} SCNCutscene_PartMotion;

// A call that changes the model of a character (CharacterImage), e.g. ETC1 of scene/03/dxms, the image ETCS (Santa Claus)
// instead of its ETC1 on the days of Christmas
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    char        name[SCNCUTSCENE_NAME_SIZE]; // DefImage of the CHRT scripts
    bool        item;       // The program creates the character (ItemModel): name is a file, its first character the folder
                            // ('$' of the map, '#' model/item of the scene, '@' model/chara of the scene, '%' model/item,
                            // none model/chara), e.g. MAIL of scene/01/jomo, "$MALS501G.MT5"
    bool        carried;    // Changed before the cutscene, at the frame 0
    bool        door;       // The model of the door of a record of the door table (MAPINFO_DoorTable), given to one of the
                            // characters dor0 to dor9 that the code of the doors creates for the doors near Ryo, e.g. dor0
                            // in the cutscene 35 of scene/01/jomo
    uint32_t    record;     // Of the door
    bool        created;    // The program creates the character with the image (CreateCharacter), and no script declares it,
                            // e.g. HAKO of scene/03/mfsy, the image GORO_HAKO
} SCNCutscene_Image;

// A call that plays a sampled motion on a character (ObjectMotion), with its arguments known
typedef struct {
    uint32_t    frame;
    uint32_t    address;
    uint32_t    character;
    uint32_t    motion;     // 0: the motion that plays goes on
    float       first;      // Frames, not changed if below 0
    float       last;
    float       current;
    float       speed;      // Not changed from SCNCUTSCENE_OBJECT_SPEED up
    int32_t     flags;      // Below 0 not changed, 0 cleared, else or-ed
} SCNCutscene_ObjectMotion;

// The sampled motion that the calls play on a character at a frame
typedef struct {
    uint32_t    motion;
    float       first;
    float       last;       // Can be past the end of the motion
    float       current;    // At the frame of the last call, before it is kept between the first and the last frames
    float       speed;      // Frames of the motion per frame of the cutscene (1 at the start: that of the header of
                            // the MOTN files, always 1)
    uint32_t    flags;      // SCNCUTSCENE_OBJECT_LOOP
    uint32_t    frame;      // Of the last call
} SCNCutscene_ObjectState;

typedef struct {
    bool                found;      // The program plays the slot
    uint32_t            function;   // Start of the function that plays it, in the bytecode
    uint32_t            address;    // Of the call that plays it
    VM_TimedResult      run;
    uint32_t            nodeCount;
    SCNCutscene_Node*   nodes;      // In the order of the calls (the frames grow)
    uint32_t            soundCount;
    SCNCutscene_Sound*  sounds;
    uint32_t            bankCount;
    SCNCutscene_Bank*   banks;      // In the order of the calls
    uint32_t            placeCount;
    SCNCutscene_Place*  places;     // In the order of the calls
    uint32_t            displayCount;
    SCNCutscene_Display* displays;  // In the order of the calls
    uint32_t            attachCount;
    SCNCutscene_Attach* attaches;   // In the order of the calls
    uint32_t            phoneCount;
    SCNCutscene_Phone*  phones;     // In the order of the calls
    uint32_t            reachCount;
    SCNCutscene_Reach*  reaches;    // In the order of the calls
    uint32_t            packageCount;
    SCNCutscene_Package* packages;
    uint32_t            fadeCount;
    SCNCutscene_Fade*   fades;      // In the order of the calls
    uint32_t            lightCount;
    SCNCutscene_Light*  lights;     // In the order of the calls
    uint32_t            faceCount;
    SCNCutscene_Face*   faces;      // In the order of the calls
    uint32_t            handCount;
    SCNCutscene_Hand*   hands;      // In the order of the calls, those with all their arguments known
    uint32_t            shakeCount;
    SCNCutscene_Shake*  shakes;     // In the order of the calls
    uint32_t            imageNumberCount;
    SCNCutscene_ImageNumber* imageNumbers; // In the order of the calls
    uint32_t            zoomCount;
    SCNCutscene_Zoom*   zooms;      // In the order of the calls
    uint32_t            poemCount;
    SCNCutscene_Poem*   poems;      // In the order of the calls (of the cutscene)
    uint32_t            borderCount;
    SCNCutscene_Border* borders;    // In the order of the calls (of the cutscene)
    uint32_t            lampCount;
    SCNCutscene_Lamp*   lamps;      // In the order of the calls
    uint32_t            gripCount;
    SCNCutscene_Grip*   grips;      // In the order of the calls
    uint32_t            blurCount;
    SCNCutscene_Blur*   blurs;      // In the order of the calls
    uint32_t            shadowCount;
    SCNCutscene_Shadow* shadows;    // In the order of the calls
    uint32_t            lookCount;
    SCNCutscene_LookAt* looks;      // In the order of the calls, those with their point known
    uint32_t            neckCount;
    SCNCutscene_Neck*   necks;      // In the order of the calls
    uint32_t            blendCount;
    SCNCutscene_MotionBlend* blends; // In the order of the calls
    uint32_t            twistCount;
    SCNCutscene_ArmTwist* twists;   // In the order of the calls
    uint32_t            hairSpeedCount;
    SCNCutscene_HairSpeed* hairSpeeds; // In the order of the calls
    uint32_t            hairValueCount;
    SCNCutscene_HairValue* hairValues; // In the order of the calls
    uint32_t            textCount;
    SCNCutscene_Text*   texts;      // In the order of the calls (of the cutscene)
    uint32_t            scaleCount;
    SCNCutscene_Scale*  scales;     // In the order of the calls
    uint32_t            clothTypeCount;
    SCNCutscene_ClothType* clothTypes; // In the order of the calls
    uint32_t            clothFlagCount;
    SCNCutscene_ClothFlags* clothFlags; // In the order of the calls
    uint32_t            clothResetCount;
    SCNCutscene_ClothReset* clothResets; // In the order of the calls
    uint32_t            objectMotionCount;
    SCNCutscene_ObjectMotion* objectMotions; // In the order of the calls
    uint32_t            playMotionCount;
    SCNCutscene_PlayMotion* playMotions; // In the order of the calls
    uint32_t            partMotionCount;
    SCNCutscene_PartMotion* partMotions; // In the order of the calls
    uint32_t            imageCount;
    SCNCutscene_Image*  images;     // In the order of the calls
    uint32_t            sourceCount;
    SCNCutscene_Source* sources;    // In the order of the calls (those before the cutscene at the frame 0)
    uint32_t            screenCount;
    SCNCutscene_Screen* screens;    // In the order of the calls
    uint32_t            propCount;  // SCNCutscene_ReadProps
    uint32_t*           props;      // Character IDs
    uint32_t            furnitureCount; // SCNCutscene_ReadFurniture
    uint32_t*           furniture;  // Character IDs
    uint32_t            hiddenDoor; // Record of the door of the door table that a thread of the program hides while the
                                    // cutscene plays, plus 1, 0 if none (e.g. the door of the travel agency of
                                    // scene/02/d000 in seqdata3.bin of CTERMO1, whose leaves are the characters DOR1 and
                                    // DOR2)
    uint32_t            levels;     // Functions run before the function of the call that plays the slot
    uint32_t            start;      // Function from which the emulation got to the call
    int                 hour;       // The clock of the game at the call (minutes since midnight): the hour that the path
                                    // sets (SetDate) or SCNCutscene_Scene.arrivalHour, -1 if neither
    int                 month;      // Of the date of the scene (SCNCutscene_Scene.time), 0 if not known
    int                 day;
    bool                asksDate;   // The path asks for the date (GetDate) before the call: the hour can decide it
    bool                mapFollowed; // The state of the map is followed (the scene gave the setup of the map)
    SCNMap_State        mapStart;   // At the call that plays the cutscene
    bool                mapFreed;   // The program has freed all the models with which the map starts (e.g. the package MPK00 of
                                    // the house of the jomo maps, before the dreams)
    uint32_t            mapCallCount;
    SCNMap_Call*        mapCalls;   // That change it during the cutscene (the frames grow)
    int32_t             previous;   // With a chain: the last cutscene played by the path before the call, -1 if none
    uint32_t            carriedFrames; // The frames of the cutscenes played by the path before the call
    int32_t             next;       // With a scene that asks for it: the cutscene that the program plays after it, at
                                    // most SCNCUTSCENE_NEXT_FRAMES after its end, -1 if none
    const SD_Reference* nextFile;   // With a chain: the load of its file in that slot (of SCNCutscene_ChainLoads or of the
                                    // files of the chain, valid as long as them), NULL if not known or if the map has it
} SCNCutscene;

// The frame of the cutscene drawn when the program has run its frame 0: the game runs the program, then counts up the
// frame of the cutscene, runs its commands and poses its characters (0x0C155598 of 1ST_READ.BIN). E.g. the frame 920 of
// the program of the cutscene 5 of scene/03/dxms, which shows a hand, is the frame 921 of its camera, that of the cut
#define SCNCUTSCENE_PROGRAM_DELAY 1

// The only place where the delay is applied: the calls, and the functions that read them at a frame, are in frames of
// the program, and what is drawn or heard in frames of the cutscene. The game never draws the frame 0 of the cutscene:
// it takes the calls of the frame 0 of the program, as the frame 1 does

// The frame that the program has run when a frame of the cutscene is drawn
static inline uint32_t SCNCutscene_ProgramFrame(uint32_t frame) {
    return frame > SCNCUTSCENE_PROGRAM_DELAY ? frame - SCNCUTSCENE_PROGRAM_DELAY : 0;
}

// The same with a time in frames
static inline float SCNCutscene_ProgramTime(float frame) {
    return frame > (float)SCNCUTSCENE_PROGRAM_DELAY ? frame - (float)SCNCUTSCENE_PROGRAM_DELAY : 0.0f;
}

// The first frame of the cutscene drawn with the calls of a frame of the program
static inline uint32_t SCNCutscene_DrawnFrame(uint32_t frame) {
    return frame > 0 ? frame + SCNCUTSCENE_PROGRAM_DELAY : 0;
}

#define SCNCUTSCENE_NEXT_FRAMES 600 // Run after the end of a cutscene to find the next one

// The cutscenes of a program played one after the other (an opaque cache of their runs)
typedef struct SCNCutscene_Chain SCNCutscene_Chain;

// The calls of a program on the way to the one that plays a slot with a file (opaque): the same for all the runs of a
// cutscene, whatever the date
typedef struct SCNCutscene_Way SCNCutscene_Way;

// A motion command of the AUTH file, with its arguments
typedef struct {
    uint32_t    frame;
    uint32_t    character;
    uint32_t    first;      // Frames of the motion, counted from 1
    uint32_t    last;
} SCNCutscene_MotionCommand;

// What the cutscene tells of the game when the program plays it
typedef struct {
    bool            ryo;            // Ryo (AKIR) is in the cutscene, at ryoPosition
    float           ryoPosition[3]; // At the frame 0
    float           ryoAngle[3];    // Degrees
    uint32_t        characterCount; // Characters of the AUTH file, moved by it during the cutscene
    const uint32_t* characters;
    const AUTH_Sequence* sequence;  // The AUTH file, with the characters in the same order: where the program finds them when
                                    // it reads their position (GetPosition, GetAngle), NULL if not known
    const SCNMap_Setup* map;        // What the map loads at its start, NULL if not known (the state of the map isn't
                                    // followed)
    const SCNMap_State* mapStart;   // The state of the map at the first frame of its program (at the date of the game),
                                    // from which the program goes on when the emulation gets to the cutscene from one of
                                    // its functions instead of its entry point (e.g. the cutscene 16 of scene/01/d000,
                                    // with the ground of map0 or map1 loaded at the start by the snow); NULL: as the map
                                    // loads it, without the packages that the program loads at its start
    const SCNMap_State* mapLoaded;  // The same with what the program loads after its first frame while the screen is
                                    // covered (SCNDisplay.loadedMap, e.g. the ground MAPN of scene/01/jd00), for the
                                    // paths from one of its functions that don't load packages. NULL: mapStart
    const SCNDisplay_Time* time;    // The date and the hour of the game, which the program asks for (GetDate, the events
                                    // of the day of Weather) to load the variants of the map (e.g. the ground of map0 or
                                    // map1 of scene/01/d000 in its cutscene 2); NULL if not known
    bool                hasArrivalHour; // The hour at which Ryo arrives in the map is known: the one that the maps that
    int                 arrivalHour; // go there set before (minutes since midnight, e.g. 22:00 for scene/03/mfbt, set by
                                    // mfsy), which the program has until it sets another one
    bool                knownOperands; // The conditions joined with & are false by one of them (VM_Environment.knownOperands),
                                    // to compare the ways of the program at several hours (with the hour, the paths of
                                    // a condition on it and on other values follow only one way)
    SCNCutscene_Chain*  chain;   // The cutscenes played before carry their state into it, NULL for none
    bool                next;       // Find the cutscene played after it (SCNCutscene.next)
    uint32_t            motionCount; // The motion commands of the AUTH file, in order: the program asks for the frame of
                                    // the motions (MotionFrame, e.g. to turn the pedals of the bicycles with the feet)
    const SCNCutscene_MotionCommand* motions;
    const char*         folder;     // With the file of the cutscene: the folder that the program gives with it, usually its
                                    // package (two files of a slot can have the same name, e.g. seqdata0.bin of CHAIAUTH
                                    // and of NZOM in scene/03/mend), NULL if not known
    const DYNA_List*    paths;      // Of the objects that the program moves (Path, 0x08A): those of the package of the
                                    // cutscene, then those of the map. NULL if not known: the objects aren't moved
    const SCNCutscene_Way* way;     // Of the same slot, file and folder (SCNCutscene_FindWay), NULL to find it
} SCNCutscene_Scene;

// The transform of a node: the values of its MT5 node
typedef struct {
    int32_t     rotation[3];
    float       position[3];
    float       scale[3];
} SCNCutscene_Transform;

// Finds the way to the cutscene of a slot, to run it several times (SCNCutscene_Scene.way). file, folder: as for
// SCNCutscene_Run. It can be read by several threads. NULL on memory error
SCNCutscene_Way* SCNCutscene_FindWay(const BC_Program* program, uint32_t slot, const char* file, const char* folder);
void SCNCutscene_FreeWay(SCNCutscene_Way* way);
// Runs the program for the cutscene of a slot of the table, of frames frames. file: the AUTH file loaded in the slot
// (e.g. "seqdata2.bin"), NULL if not known or not loaded by the program (a cutscene of the SCEX chunk). scene: NULL if
// not known. Returns false on memory error (found is false if the program doesn't play the slot)
bool SCNCutscene_Run(const BC_Program* program, uint32_t slot, const char* file, uint32_t frames,
    const SCNCutscene_Scene* scene, SCNCutscene* cutscene);
void SCNCutscene_Free(SCNCutscene* cutscene);
// Called with each call to the game that the program makes during a cutscene (the ones carried into it are run too, each
// with its own cutscene), whether the run follows its function or not, e.g. to list those that it ignores. NULL for none
// (at first). Set while no cutscene is run
typedef void (*SCNCutscene_Observer)(void* context, const SCNCutscene* cutscene, uint32_t frame, const VM_Call* call);
void SCNCutscene_SetObserver(SCNCutscene_Observer observer, void* context);
// Finds the props of the scenes of the map (SCNCutscene.props): the characters that the program both shows and hides one
// by one, by their ID in the call (CharacterDisplay), and whose ID isn't in its data. A character whose CHRT script
// has Flags without DISP is hidden until the program shows it: the furniture is shown by the lists of IDs of each room
// in the data, when Ryo is in it, but a prop only by the scenes that use it (e.g. in scene/01/jomo the quilt FUT1, where
// Ryo wakes up, and not FUT2, the one of the made bed). Returns false on memory error
bool SCNCutscene_ReadProps(const BC_Program* program, SCNCutscene* cutscene);
bool SCNCutscene_IsProp(const SCNCutscene* cutscene, uint32_t character);
// Adds a character to the furniture (SCNCutscene.furniture) if its ID is in the data of the program, as in its lists for
// each room. The path to a cutscene doesn't always go through them (e.g. the telephone TEL_ of the cutscene 14 of
// scene/03/jomo). Returns false on memory error
bool SCNCutscene_ReadFurniture(const BC_Program* program, SCNCutscene* cutscene, uint32_t character);
// It is furniture that the program neither shows nor hides, one by one, in the path to the cutscene nor in it: shown, though
// its script hides it
bool SCNCutscene_IsShownFurniture(const SCNCutscene* cutscene, uint32_t character);
// A chain of the cutscenes of a program: frames[slot] the frames of the AUTH file of each slot of the table (0 if not
// known: the cutscene isn't carried), files[slot] its load (SD_SEQUENCE) if the program loads it there, NULL if the map has
// it (its SCEX chunk); files can be NULL. After the path loads another file in a slot, the cutscene carried is that of the load
// (SCNCutscene_ChainLoads), none if it isn't known (e.g. the fight of scene/03/MEND loads 11 of M0W0 in the slots of the
// ending, whose slot 5 moves the map: the music of the fight starts in the one of the slot 0). map as
// SCNCutscene_Scene.map. The program, the map, frames and files are used until it is freed. The earlier
// cutscenes are run once, when a path plays them, without what their AUTH file tells of the game (Ryo's position, its
// characters). NULL on memory error
SCNCutscene_Chain* SCNCutscene_NewChain(const BC_Program* program, const SCNMap_Setup* map, const uint32_t* frames,
    const SD_Reference* const* files, uint32_t slotCount);
// The loads of AUTH files of the program (SD_SEQUENCE, of all its slots) and their frames (0 if not known), for
// the cutscenes played after the path loads in their slot another file than the one of the chain (e.g. the ending of
// scene/03/MEND, whose slots 0 to 4 have the files of the fight before), and for SCNCutscene.nextFile. Used until the
// chain is freed
void SCNCutscene_ChainLoads(SCNCutscene_Chain* chain, const SD_Reference* loads, const uint32_t* frames, uint32_t count);
// Before the chain is used for another cutscene: forgets the runs that found another one being run on the way to it, whose
// result depends on which was asked first; the others are the same whatever the cutscene
void SCNCutscene_RestartChain(SCNCutscene_Chain* chain);
void SCNCutscene_FreeChain(SCNCutscene_Chain* chain);
// The program moves nodes of the character
bool SCNCutscene_MovesCharacter(const SCNCutscene* cutscene, uint32_t character);
// The program places the character (SetPosition or SetAngle)
bool SCNCutscene_PlacesCharacter(const SCNCutscene* cutscene, uint32_t character);
// Applies to the position and the angles (in degrees) of a character the calls that place it up to a frame (included).
// Returns false if none places it
bool SCNCutscene_PlaceAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame, float position[3], float angle[3]);
// The same for the calls from a frame (included) up to another one. Returns what they place: SCNCUTSCENE_PLACED_POSITION,
// SCNCUTSCENE_PLACED_ANGLE, or 0 if none places it
#define SCNCUTSCENE_PLACED_POSITION 1
#define SCNCUTSCENE_PLACED_ANGLE    2
int SCNCutscene_PlaceFrom(const SCNCutscene* cutscene, uint32_t character, uint32_t first, uint32_t frame, float position[3],
    float angle[3]);
// The program shows, hides, wakes or puts to sleep the character
bool SCNCutscene_DisplaysCharacter(const SCNCutscene* cutscene, uint32_t character);
// Whether the character is drawn at a frame (included) by the calls up to it: shown by the last CharacterDisplay. Asleep
// (CharacterActive) it is still drawn: the game only stops its task, and the awake bit is read only by the searches of
// the characters near another one (e.g. JIHN, put to sleep at the frame 1600 of the cutscene 22 of scene/01/d000, stays
// behind Ryo and YKHI). shown: in, whether the character is shown before the calls (the DISP flag of its CHRT script).
// Returns false if no CharacterDisplay call is made up to it (shown is then left)
bool SCNCutscene_ShownAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame, bool* shown);
// The opacity of a character at a frame (CharacterOpacity), returns false if the program doesn't set it up to the frame
bool SCNCutscene_OpacityAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame, float* opacity);
// The move of the view by the shake of the camera at a frame (included), in the space of the camera (x, y). Returns
// false if the camera doesn't shake at that frame
bool SCNCutscene_ShakeAt(const SCNCutscene* cutscene, uint32_t frame, float offset[2]);
// The number of the image of an object at a frame (included), 0 if the program doesn't choose it
uint32_t SCNCutscene_ImageNumberAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame);
// The dolly zoom of the camera at a frame (included), NULL if none
const SCNCutscene_Zoom* SCNCutscene_ZoomAt(const SCNCutscene* cutscene, uint32_t frame);
// The place of the poem of the ending at a frame (included): the right edge of its first texture and the middle of the
// textures, in the pixels of the screen. Returns false if it isn't drawn (not loaded, or freed)
bool SCNCutscene_PoemAt(const SCNCutscene* cutscene, uint32_t frame, float place[2]);
// The kind and the opacity (1 to 255) of the border of the memories at a frame (included). Returns false if none
bool SCNCutscene_BorderAt(const SCNCutscene* cutscene, uint32_t frame, uint32_t* kind, uint8_t* opacity);
// The shadow of a character at a frame (included): changes *state, the one of its script
void SCNCutscene_ShadowAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame, SCNCutscene_ShadowState* state);
void SCNCutscene_ApplyShadow(SCNCutscene_ShadowState* state, const SCNCutscene_Shadow* call);
// The tail lamp of a character is on at a frame (included)
bool SCNCutscene_LampAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame);
// Where an object is held at a frame (included), NULL if by its origin
const SCNCutscene_Grip* SCNCutscene_GripAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame);
// The trail of a character at a frame (included): its part, its copies and its steps. Returns false if it is off
bool SCNCutscene_BlurAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame, SCNCutscene_Blur* blur);
// The text that the program keeps on the screen at a frame (included), NULL if none
const SCNCutscene_Text* SCNCutscene_TextAt(const SCNCutscene* cutscene, uint32_t frame);
// The frames since the program started the streamed music clip that plays at a frame (included), from before the
// cutscene (StreamMusic, carried), and its name (e.g. "END"). -1 if none plays
int32_t SCNCutscene_StreamAt(const SCNCutscene* cutscene, uint32_t frame, const char** name);
// The color over the screen at a frame (included) by the fades of the screen up to it (alpha, red, green, blue), also
// after the end of the cutscene. Returns false if it is clear (no fade, or an alpha of 0)
bool SCNCutscene_ScreenAt(const SCNCutscene* cutscene, uint32_t frame, uint8_t color[4]);
// The frame after the last one of the fades of the screen (the end of a fade that starts at or after the end of the
// cutscene), 0 if none
uint32_t SCNCutscene_ScreenEnd(const SCNCutscene* cutscene);
// The scale of a character at a frame (CharacterScale), returns false if the program doesn't set it up to the frame
bool SCNCutscene_ScaleAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame, float scale[3]);
// The type of the cloth panels of a character at a frame (ClothType), -1 if the program doesn't choose it up to the frame
int32_t SCNCutscene_ClothTypeAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame);
// The flags of the cloth panels of a character that the program has set and cleared up to a frame (ClothFlags); those in
// neither keep the value of its model
void SCNCutscene_ClothFlagsAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame, uint8_t* set, uint8_t* cleared);
// Whether the program starts again the hair and the cloth of a character at a frame (OsageReset)
bool SCNCutscene_ClothResetAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame);
// The sampled motion that the program plays on a character up to a frame (ObjectMotion), with the state of its last
// call (the current frame of the motion moved by the speed up to it). Returns false if none
bool SCNCutscene_ObjectMotionAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame,
    SCNCutscene_ObjectState* state);
// The frame of that motion at a time in frames (from that of its last call), kept between its first and its last frames
// as the game does every frame (0x0C183328): past one of them, from the other end in a loop, else stopped at it. The
// first and the last frames are both shown in a loop, frames being the count of the motion
float SCNCutscene_ObjectFrame(const SCNCutscene_ObjectState* state, float time, float frames);
// The motion that the program plays on a character at a time in frames (PlayMotion): its ID, the frame of the call that
// played it and its frame at that time (moved by the speeds since that call, not kept within the motion). Returns false
// if none
bool SCNCutscene_PlayMotionAt(const SCNCutscene* cutscene, uint32_t character, float time, uint32_t* motion,
    uint32_t* start, float* current);
// The volume (0 to 127) and the pan (-40 left to 40 right, in 64ths of 90 degrees) that the game gives to the channel of
// each source of the ambient sound at a frame, heard from listener
void SCNCutscene_SourcesAt(const SCNCutscene* cutscene, float time, const SCNCutscene_Listener* listener,
    int volumes[SCNCUTSCENE_SOURCES], int pans[SCNCUTSCENE_SOURCES]);
// Frames in which the motion of a part of the body takes the place of that of the body, or leaves it (MOTM + 0x62, set at
// 0x0C10D7F6 of 1ST_READ.BIN)
#define SCNCUTSCENE_PART_BLEND 5

// The motion that the program plays on a part of the body of a character at a time in frames (PartMotion), NULL if none.
// A stopped one goes on while it leaves its place to the motion of the body, and another one called meanwhile starts when
// it ends. current: its frame at that time (one per frame from its start, not kept within the motion). weight: how much of
// it is in the pose, up to 1
const SCNCutscene_PartMotion* SCNCutscene_PartMotionAt(const SCNCutscene* cutscene, uint32_t character, float time,
    float* current, float* weight);
// Whether a motion of the character that starts at a frame of the program is blended with the pose before it (MotionFlags)
bool SCNCutscene_BlendsMotionsAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame);
// How fast the time of the hair of a character goes at a frame of the program (OsageSpeed)
float SCNCutscene_HairSpeedAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame);
// One of the values of the hair at a frame of the program (OsageValue), 0 if it hasn't set it
float SCNCutscene_HairValueAt(const SCNCutscene* cutscene, uint32_t kind, uint32_t frame);
// How much of the twist of the arms their upper half leaves out at a frame of the program (ArmTwist)
float SCNCutscene_ArmTwistAt(const SCNCutscene* cutscene, uint32_t frame);
// The last call that changes the model of the character up to a frame (included), NULL if none
const SCNCutscene_Image* SCNCutscene_ImageAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame);
// The state of the map at a frame (included), with the setup given to the run. Returns false if it isn't followed
bool SCNCutscene_MapAt(const SCNCutscene* cutscene, const SCNMap_Setup* setup, uint32_t frame, SCNMap_State* state);
// Whether the program shows the MAP model of a slot at a frame, and its opacity: returns false if it doesn't change
// them up to the frame (the values not changed are left)
bool SCNCutscene_MapModelAt(const SCNCutscene* cutscene, uint32_t slot, uint32_t frame, bool* shown, float* opacity);
// The program attaches the character to another one
bool SCNCutscene_AttachesCharacter(const SCNCutscene* cutscene, uint32_t character);
// The last call that attaches or detaches the character up to a frame (included), NULL if none
const SCNCutscene_Attach* SCNCutscene_AttachAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame);
// The state of a telephone at a frame (included). Returns false if the program never puts it in a hand
bool SCNCutscene_PhoneAt(const SCNCutscene* cutscene, uint32_t phone, uint32_t frame, SCNCutscene_PhoneState* state);
// The last Reach of a bone of the character up to a frame (included), NULL if none
const SCNCutscene_Reach* SCNCutscene_ReachAt(const SCNCutscene* cutscene, uint32_t character, uint32_t bone, uint32_t frame);
// The package that the program loads for the character, NULL if none
const SCNCutscene_Package* SCNCutscene_PackageOf(const SCNCutscene* cutscene, uint32_t character);
// Applies to a transform (the one of the node in the model) the calls for the node of the character up to a frame
// (included). Returns false if none moves it
bool SCNCutscene_NodeAt(const SCNCutscene* cutscene, uint32_t character, uint16_t node, uint32_t frame,
    SCNCutscene_Transform* transform);

#endif
