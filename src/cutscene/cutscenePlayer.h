#ifndef __CUTSCENEPLAYER_H__
#define __CUTSCENEPLAYER_H__

// The playing of a cutscene: an AUTH file (its sequence), with the models of its characters posed by its motions, their
// faces and hands, and what the program of the map does while it plays (scnCutscene.h). Its files: cutsceneMotions.c,
// cutsceneModels.c, cutscenePose.c, cutsceneFaces.c, cutsceneHands.c and cutsceneProgram.c; the sounds and the music
// are played by cutsceneSounds.c and cutsceneMusic.c, and the subtitles drawn by cutsceneSubtitles.c

#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <raylib.h>
#include <raymath.h>
#include "app/gameDB.h"
#include "core/path.h"
#include "core/text.h"
#include "cutscene/cutsceneSounds.h"
#include "cutscene/cutsceneBorder.h"
#include "cutscene/cutscenePoem.h"
#include "cutscene/cutsceneSubtitles.h"
#include "formats/animation/auth.h"
#include "formats/animation/hmot.h"
#include "formats/animation/talk.h"
#include "formats/animation/motn.h"
#include "formats/archive/ipac.h"
#include "formats/archive/pkf.h"
#include "formats/archive/pks.h"
#include "formats/model/mt5.h"
#include "formats/model/mvs.h"
#include "render/shadowRender.h"
#include "formats/map/mapinfo.h"
#include "formats/model/ftbl.h"
#include "formats/model/hm.h"
#include "formats/script/chrt.h"
#include "game/mapFiles.h"
#include "game/mapProgram.h"
#include "game/mapScene.h"
#include "game/particles.h"
#include "render/clothSim.h"
#include "render/mt5Pose.h"
#include "render/mt5Render.h"
#include "render/scene3D.h"
#include "render/uploadQueue.h"
#include "scenario/scnCutscene.h"

#define CUTSCENEPLAYER_PATH_SIZE 1024

// A model file, loaded for each character that uses it: each one is in the pose of its motion
typedef struct {
    char            path[CUTSCENEPLAYER_PATH_SIZE];
    bool            loaded;
    float           lift;       // Height to raise the model of a person, whose origin is at the hips
    float           top;        // Highest height of the model, for the labels
    MT5Render_Model model;
    bool            body;       // The body of a character, that the motions can pose
    MT5Pose_Body    bodyNodes;
    Matrix*         pose;       // World matrices of the nodes
    bool            posed;      // In the pose of the motion of its character at the current frame
    bool            programPosed; // Nodes moved by the program of the map at the current frame
    bool            clothPosed; // Nodes moved by the hair and the clothes (pose: the pose of the file with them)
    uint32_t        motionType; // Of the character of the motion (MOTN_Motion.type), 0 if none
    float           handAngles[2][3]; // Around X, Y and Z (0x10000 = 360 degrees), of the nodes 0xFFBE and 0xFFBF: the game
                                // turns the hands by them after the motion, only to draw them (pose doesn't have it)
} CutscenePlayer_Model;

#define CUTSCENEPLAYER_CLOTH_INTERVAL 32  // Frames between the states of the hair and the clothes kept to go back

// The hair and the clothes of a character (ClothSim), simulated frame by frame from the start of the cutscene, as the game
// does; the states every CUTSCENEPLAYER_CLOTH_INTERVAL frames are kept, so that a seek gives what the playing gives
typedef struct {
    ClothSim*       sim;        // NULL if its model has none
    int32_t         frame;      // Of the state of sim, -1 before the first one
    uint32_t        checkpointCount;
    uint8_t**       checkpoints; // State after the frames 0, CUTSCENEPLAYER_CLOTH_INTERVAL... (NULL if not reached yet)
    uint8_t*        start;      // State before the frame 0, carried from the cutscene played before; NULL for a new one
} CutscenePlayer_Cloth;

typedef struct CutscenePlayer_Gaze CutscenePlayer_Gaze;
typedef struct CutscenePlayer_Arms CutscenePlayer_Arms;

// Where a call of EyesLook looks, when the program has read the point from a character
typedef struct {
    Vector3 point;
    bool    done;
    bool    known;
} CutscenePlayer_EyesPoint;

// The state of the hair and the clothes of a character at the end of a cutscene, carried into the next one
typedef struct {
    uint32_t        idValue;
    char            model[64];  // File name of its model
    size_t          size;
    uint8_t*        state;
} CutscenePlayer_CarriedCloth;

// The detailed face of a character (_F model of its Face command or of its body, in the model/face folder of the scene),
// which replaces the head of its body, with its skin (FTBL) and the set of poses of the TALK files that the skin uses
typedef struct {
    bool            loaded;
    char            name[32];   // File name of the model
    MT5Render_Model model;
    FTBL_Skin       skin;       // Empty if its FTBL file wasn't found
    const TALK_Set* set;        // In the talks of the player, NULL if none: the face isn't animated
    int32_t         head;       // Node of the body that the face replaces (0xFFBD)
    int32_t         neck;       // Node of the body whose mesh the negative vertex indices of the face use
    bool*           hidden;     // Nodes of the body hidden: the head
    Matrix*         pose;       // World matrices of the nodes of the face, then of the neck
    float*          offsets;    // Of the vertices of the face, from the skin
    int32_t         expression; // At the current frame
    int32_t         mouth;      // Pose of the mouth within the expression
    float           eyelids;    // 0 open, 1 closed
    bool            frozen;     // By FaceAnimation of the program of the map
    float*          eyelidFrames; // How closed the eyes are at each frame of the cutscene, NULL until simulated
    Vector2         eyes[2];    // Angles of the eyes 0x4D and 0x4E in degrees: down, to the left
    // Without a detailed face, the mouth of the body: the jaw of its head (node 0xFFBC), whose vertices go to those of a
    // closed or an open jaw (children of another node 0xFFBD of the body)
    uint32_t        jawCount;   // Vertices of the jaw, 0 if the body has no such jaws
    uint32_t        jaw;        // Node of the jaw on the head
    float*          jawShapes;  // Positions of the vertices: of the jaw, of the closed one and of the open one
    float*          jawNormals; // Of the jaw, kept by the game
    float*          jawPositions; // At the current frame
    float           jawOpen;    // How much the jaw goes to the open one at the current frame, for the properties
    uint32_t        replacedSize;
    MT5Mesh_Replaced* replaced; // Those of the cloth and the jaw
} CutscenePlayer_Face;

#define CUTSCENEPLAYER_HAND_SIDES 2   // Left (node 0xFFBE of the body, _TL model), right (0xFFBF, _TR)

// A detailed hand of a character, which replaces a hand of its body while the program of the map shows it
typedef struct {
    bool            loaded;
    MT5Render_Model model;
    int32_t         node;       // Node of the body that the hand replaces
    int32_t         arm;        // Node of the body whose mesh the negative vertex indices of the hand use
    uint32_t        vertexCount; // Of the mesh of the root of the model
    float*          positions;  // Of its vertices
    float*          offsets;    // Of its vertices, from the skin
    Matrix*         pose;       // World matrices of the nodes of the hand, then of the arm
    bool            shown;      // At the current frame
    bool            posed;      // By HandPose at the current frame
    const HMOT_Motion* motion;  // Played at the current frame, NULL for the rest (or a pose)
    float           motionFrame;
} CutscenePlayer_Hand;

// The detailed hands of a character (_TL and _TR models in the model/hand folder with the first three letters of its
// body), with their skin (HM file)
typedef struct {
    bool            loaded;
    char            name[4];
    HM_Skin         skin;
    CutscenePlayer_Hand   hands[CUTSCENEPLAYER_HAND_SIDES];
    bool*           hidden;     // Nodes of the body hidden at the current frame: of the face and of the hands shown
} CutscenePlayer_Hands;

// A motion played by the commands, decoded from the MOTN files
typedef struct {
    uint32_t        id;
    bool            valid;      // Found and decoded
    const char*     name;       // In its bank, NULL if not found
    MOTN_Motion     motion;
    bool            hasMirrored; // A command plays it mirrored, or the programs do (motion.mirrored)
    MOTN_Motion     mirrored;
} CutscenePlayer_Motion;

// The model of a character: the file of the Image of the character with its ID in the CHRT scripts of the folder of the
// cutscene, in its folder of the scene or in the characters of the map
typedef struct {
    int             model;      // Index in the models, -1 if none
    bool            human;      // Person, whose model is raised to stand at its position
    bool            refBoard;   // With its own light (the RefBoard command of its script)
    bool            displayed;  // Shown before the calls of the program (CharacterDisplay): the DISP flag of its script,
                                // or no Flags command
                                // (e.g. the lightning bolts THN1 to THN5 of the cutscene 24 of scene/01/op00, without it,
                                // shown by the program only while the thunder is heard)
    bool            mirrored;   // Reflected by the mirror of the map: without the NOTMIRRORED flag of its script
    bool            unshadowed; // The shadow volumes of the characters don't darken it
    bool            shadow;     // Without the ShadowOff command of its script
    uint8_t         shadowKind; // Of the Shadow command, 0 without it
    int             lamp;       // Index in the models of its tail lamp, if the program switches it on or off (cutsceneLamp.c),
                                // -1 if none
    int             blur;       // Index in the models of the first one of its trail, if the program switches it on
                                // (cutsceneBlur.c), -1 if none
    uint32_t        blurCount;  // As many equal models as poses drawn at once
    bool            lampLight;  // Its tail lamp also lights: its script is loaded by the program, after its LightGroup
    const char*     source;     // Script where the character was found, NULL if none
    char            image[SCNCUTSCENE_NAME_SIZE]; // Set by the program (CharacterImage), empty for that of its script
} CutscenePlayer_CharacterModel;

// Another model of a character, which the program changes during the cutscene (CharacterImage, e.g. the hawk HAWK of
// scene/01/op02, KAKU for some frames), with what goes on its body. Exchanged with those of the character when the image
// of the current frame is this one (CutsceneModels_Update): it then keeps the ones they replace
typedef struct {
    uint32_t        character;  // Index in the characters of the AUTH file
    char            image[SCNCUTSCENE_NAME_SIZE]; // Empty for that of its script
    int             model;
    CutscenePlayer_Face face;
    CutscenePlayer_Hands hands;
    CutscenePlayer_Cloth cloth;
} CutscenePlayer_Look;

// A character that the AUTH file doesn't declare, placed by the program of the map before or while the cutscene plays
// (SetPosition and SetAngle, e.g. the phone books TBK1 and TBK2 of the cutscene of scene/01/d000/auth.pks, or the
// vending machine JIHN of scene/01/stream/vend.pkf of its cutscene 22) or attached to a character of the cutscene
// (Attach, e.g. the can CAN1 and the letter MALS in the hands of Ryo and YKHI in that cutscene), or whose nodes it moves
// (NodeTransform, e.g. the flaps of MALS): a character of the package that the program loads for it (CAN1 of
// scene/01/stream/sprt.pkf), of the map, of the package of the cutscene or of a package of the stream folder of the
// scene, drawn by the cutscene from the first call that places or attaches it (from the frame 0 if the program only
// moves its nodes) while the program doesn't hide it (CharacterDisplay; asleep, CharacterActive, it is still drawn). Also
// those that the program only shows (CharacterDisplay), at the position of their script, for those that the map doesn't
// draw (shownOnly)
typedef struct {
    uint32_t        idValue;
    char            id[5];
    int             model;      // Index in the models, -1 if none
    bool            human;
    bool            refBoard;   // With its own light (the RefBoard command of its script)
    bool            displayed;  // The DISP flag of its script (see CutscenePlayer_CharacterModel)
    bool            mirrored;   // Without the NOTMIRRORED flag of its script
    bool            unshadowed; // The shadow volumes of the characters don't darken it
    bool            shadow;     // Without the ShadowOff command of its script
    uint8_t         shadowKind; // Of the Shadow command, 0 without it
    bool            shownOnly;  // Not placed, attached nor moved by the program, only shown, where its script places it
    const char*     source;     // Script where it was found (allocated), NULL if none
    float           position[3]; // Of its script, which the calls change
    float           angle[3];   // Degrees
    IPAC_FileList   files;      // Of its PKF/PKS pair in stream/humans if it isn't extracted, or in stream
} CutscenePlayer_Placed;

// A shadow of a person at the current frame (cutsceneShadow.c)
typedef struct {
    uint32_t        character;
    uint32_t        lights;     // Bit l: the light l casts it
    bool            volume;     // A volume that darkens what is inside, else a silhouette on the ground
    float           opacity;
    Vector3         position;   // Of the character
    uint32_t        vertexCount;
    Vector3*        vertices;   // Of its triangles, in the map
} CutscenePlayer_Shadow;

typedef struct {
    bool            loaded;     // The two simple bodies, the first time that one is needed
    MVS_Volume      volume;     // Empty if not found
    bool            hasFlat;
    MT5_Model       flat;
    uint32_t        count;
    CutscenePlayer_Shadow* items; // Of the current frame
} CutscenePlayer_Shadows;

// The lights that cast the shadows (MapScene_ShadowLights), and the camera
typedef struct {
    bool            nearest;    // On the ground, only the two nearest ones
    SCNMap_LightState lights[SCNMAP_LIGHTS];
    Camera3D        camera;
    float           viewDistance; // Where the shadows on the ground end
} CutscenePlayer_ShadowLights;

// Who casts a shadow
typedef struct {
    uint32_t        idValue;
    bool            on;         // Of its script, before the program
    uint8_t         kind;
    const MT5Mesh*  mesh;
    const Matrix*   world;      // Of its nodes in their pose
    Matrix          transform;
    float           ground;     // Height of the floor under it
    float           opacity;    // Of the character, 1 without fade
} CutscenePlayer_ShadowBody;

typedef struct CutscenePlayer {
    bool            open;       // Loaded by CutscenePlayer_Open
    bool            loaded;     // CutscenePlayer_Load
    UploadQueue     uploads;    // Of its models, loaded in a thread
    bool            ran;        // The program of the map ran with the cutscene
    char            path[1024];  // Of the open file
    AUTH_Sequence   sequence;
    uint32_t        bankCount;
    MOTN_Bank*      banks;      // MOTN files of the folder, for the names of the motions
    uint32_t        motionCount;
    CutscenePlayer_Motion* motions;   // Of the motion commands
    float           time;       // Seconds
    char            sceneFolder[CUTSCENEPLAYER_PATH_SIZE]; // Folder of the scene of the file (e.g. .../scene/01), empty if none
    char            mapinfoPath[CUTSCENEPLAYER_PATH_SIZE]; // mapinfo.bin of the map of the cutscene: of the parent folder of
                                                     // an AUTH file, or the open file for a cutscene of a mapinfo.bin
    bool            hasMapinfo; // mapinfoPath exists
    int             cutscene;   // TRCK chunk of the SCEX chunk of the open mapinfo.bin, -1 for an AUTH file
    MapFiles        mapFiles;   // For a cutscene of a mapinfo.bin: the CHRT, model, MOTN and HMOT (.bin) files of its map
    char            motionBank[CUTSCENEPLAYER_PATH_SIZE]; // Motion file that the program of the map loads for the cutscene,
                                                    // empty if none (it has its motions)
    MT5Render       render;
    uint32_t        modelCount;
    CutscenePlayer_Model* models;
    CutscenePlayer_CharacterModel* characterModels;
    CutscenePlayer_Face*  faces;      // Of each character
    // talk_n00.bin and talk_kc.bin of the face folder, loaded when a face uses them, else NULL. The faces point into them
    TALK_File*      talks[2];
    bool            eyelidsSimulated; // The eyelids of the faces at every frame (simulated the first time they are posed)
    CutscenePlayer_Hands* hands;      // Of each character
    CutscenePlayer_Cloth* cloth;      // Of each character
    bool            clothBusy;  // Simulating the frames of a character (its poses at other times)
    CutscenePlayer_EyesPoint* eyesPoints; // Of each call of program.faces, NULL until one is needed
    CutscenePlayer_Gaze* gazes; // Of each character, NULL until one is posed (cutsceneLookAt.c)
    CutscenePlayer_Shadows shadows; // Of the current frame
    bool            gazeBusy;   // Posing a character without the turn of its head
    CutscenePlayer_Arms* arms;  // Of each character, NULL until one is posed (cutsceneArms.c)
    bool            armsBusy;   // Posing a character without the turn of its arms
    uint32_t        handMotionCount;
    HMOT_File*      handMotions; // The HMOT files of the map and of its packages
    bool            handMotionsLoaded;
    uint32_t        lookCount;
    CutscenePlayer_Look*  looks;      // The models that the program changes, but the ones of the current frame
    IPAC_FileList*  humanFiles; // Of each character: the files of its PKF/PKS pair in stream/humans if it isn't extracted
    uint32_t        blurCount;  // Models of the trails of all the characters, at most
    MT5Render_Instance* instances; // Of the characters drawn with their model, filled before drawing them
    SCNCutscene     program;    // What the program of the map does with the cutscene (a cutscene of the table of a map)
    char            nextFile[SD_NAME_SIZE];     // The file of the cutscene played next (program.nextFile), empty if not
    char            nextFolder[SD_NAME_SIZE];   // known or if the map has it, and its folder
    SCNMap_Setup    mapSetup;   // What the map loads at its start, whose state the run of the program follows
    bool            hasMapSetup;
    uint32_t        freedPackages[SCNMAP_PACKAGE_WORDS]; // Those that the program frees by name (SCNMap_FindUnloaded)
    uint32_t        placedCount;
    CutscenePlayer_Placed* placed;    // Characters placed by the program that the AUTH file doesn't declare
    // Of each attach call of the program: where it left the character when it was detached (the pose of its parent at
    // that frame, kept as posing it again would simulate the cloth of the parent back and forth at every frame)
    Matrix*         detached;
    bool*           detachedKnown;
    CutsceneSubtitles subtitles; // The last one drawn
    CutscenePoem    poem;       // The textures of the poem of the ending
    CutsceneBorder  border;     // And those of the border of the memories
    // The particles of the emitters of the program (ParticleSpray, 0x114), moved from the frame 0 to their frame with the
    // state of the map at each frame (CutscenePlayer_Particles)
    Particles       particles;
    SCNMap_State    particleState;  // At the frame of the particles
    uint32_t        particleCall;   // The next call of the program (mapCalls) to apply to it
    bool            particlesReady;
    // Set by the user of the player: the character is already in its pose at the time (the view poses those it draws),
    // NULL if none is
    bool            (*characterDrawn)(void* context, uint32_t character);
    void*           drawnContext;
} CutscenePlayer;

// The frame of the time of the player
static inline uint32_t CutscenePlayer_Frame(const CutscenePlayer* player) {
    return (uint32_t)(player->time * AUTH_FRAME_RATE + 0.001f);
}

// The frame and the time in frames of the program of the map at the time of the player, to read its calls
static inline uint32_t CutscenePlayer_ProgramFrame(const CutscenePlayer* player) {
    return SCNCutscene_ProgramFrame(CutscenePlayer_Frame(player));
}
// The camera of the cutscene at a time, with what its program does to it (CameraShake, CameraZoom)
Camera3D CutscenePlayer_CameraAt(const CutscenePlayer* player, float time);

static inline float CutscenePlayer_ProgramTime(const CutscenePlayer* player) {
    return SCNCutscene_ProgramTime(player->time * AUTH_FRAME_RATE + 0.001f);
}

static inline uint32_t Arg(const AUTH_Command* command, uint32_t arg) {
    return arg < command->argCount ? command->args[arg] : 0;
}

// The four characters of an ID value, or its hexadecimal value if they aren't printable
static inline const char* IDText(uint32_t id) {
    char text[5];
    memcpy(text, &id, 4);
    text[4] = '\0';
    for (int i = 0; i < 4; i++) {
        if (text[i] < 0x20 || text[i] > 0x7E)
            return Text_Format("0x%08X", id);
    }
    return Text_Format("%s", text);
}

// The point of three curves (X, Y and Z) at a time
static inline Vector3 CurvePoint(const AUTH_Curve* curves, float time) {
    return (Vector3) { AUTH_CurveValue(&curves[0], time, 0.0f), AUTH_CurveValue(&curves[1], time, 0.0f),
        AUTH_CurveValue(&curves[2], time, 0.0f) };
}

static inline bool HasMovement(const AUTH_Character* character) {
    return character->curves[AUTH_CHARACTER_X].count > 0 || character->curves[AUTH_CHARACTER_Z].count > 0;
}

// cutscenePlayer.c: opens the cutscene of a sequence (owned by the player, freed with it) loaded from filepath (an AUTH
// file, or a mapinfo.bin with its number in the table of cutscenes of the map, else -1): its motions (with the MOTN files
// of package, the PKS of the cutscene or a scene folder, NULL for the folder of the file, and those of motionBank, the
// file that the program of the map loads for it, NULL if none), the models of its characters, and the run of the
// program of the map (file: the load, SD_SEQUENCE, of a cutscene that the program loads, NULL for one of the SCEX chunk) at the
// date of map (NULL if none). ran: the program ran. Returns false on memory error, with the player closed
bool CutscenePlayer_Open(CutscenePlayer* player, const AUTH_Sequence* sequence, const char* filepath, int cutscene,
    const char* package, const SD_Reference* file, const char* motionBank, MapScene* map, bool* ran);
// The same in steps, which return false on memory error, with the player closed. CutscenePlayer_Prepare runs the program of
// the map (player->ran), with the map as it is at display (at another date than that of map, NULL for that one), and
// CutscenePlayer_Load loads the motions and the models: both can run on another thread (no drawing nor audio).
// CutscenePlayer_Upload uploads the models to the graphics card for some seconds, and returns true once all are; and
// CutscenePlayer_Finish does what is left of the last two: both on the thread of the window
bool CutscenePlayer_Prepare(CutscenePlayer* player, const AUTH_Sequence* sequence, const char* filepath, int cutscene,
    const SD_Reference* file, const char* motionBank, MapScene* map, const SCNDisplay* display);
bool CutscenePlayer_Load(CutscenePlayer* player, const char* package);
bool CutscenePlayer_Upload(CutscenePlayer* player, double seconds);
bool CutscenePlayer_Finish(CutscenePlayer* player, const char* package);
void CutscenePlayer_Close(CutscenePlayer* player);
// Loads the first count textures of a file of the sprite folder of the game (e.g. "memories.spr"), those found
void CutscenePlayer_LoadSprite(const CutscenePlayer* player, const char* name, Texture* textures, uint32_t count);
// The particles of the emitters of the program at the frame of the player, and the state of the map that they were moved
// with up to it (its emitters say which are drawn); NULL if the program creates none. Moved from where they were, or from
// the frame 0 again for an earlier frame (the particles of the emitters shown before the cutscene aren't there)
const Particles* CutscenePlayer_Particles(CutscenePlayer* player, const SCNMap_State** state);
// The surfaces of water of a state of the map that the program puts every frame where a character of the cutscene is, and
// turns as it (SCNMap_Water.follows): at its place at the frame of the player, at their own height
void CutscenePlayer_PlaceWaters(CutscenePlayer* player, SCNMap_State* state);
// The sequence of a cutscene of the SCEX chunk of a mapinfo.bin, and of one that the program of the map loads (with the
// package that the player takes its motions from). Return false if it can't be loaded
bool CutscenePlayer_LoadMapCutscene(const char* filepath, uint32_t cutscene, AUTH_Sequence* sequence);
bool CutscenePlayer_LoadMapSequence(const char* filepath, const SD_Reference* reference, AUTH_Sequence* sequence,
    char package[SD_NAME_SIZE]);

// cutsceneMotions.c: the MOTN banks and the motions that the commands play
void CutsceneMotions_LoadBanks(CutscenePlayer* player, const char* filepath, const char* package);
bool CutsceneMotions_Load(CutscenePlayer* player);    // Returns false on memory error
// A motion as the programs play it, mirrored if its attributes say so. NULL if it wasn't found or decoded
const MOTN_Motion* CutsceneMotions_Find(CutscenePlayer* player, uint32_t id);
// The motion of a part of the body, mirrored if either the call or its attributes ask for it, not both. NULL if it wasn't
// found or decoded
const MOTN_Motion* CutsceneMotions_FindOfPart(CutscenePlayer* player, const SCNCutscene_PartMotion* part);
// The motion of a motion command, mirrored only if the command asks for it. NULL if it wasn't found or decoded
const MOTN_Motion* CutsceneMotions_FindOfCommand(CutscenePlayer* player, const AUTH_Command* command);

// cutsceneModels.c: the models of the characters of the cutscene, and of the characters placed by the program. Return false
// on memory error
bool CutsceneModels_LoadCharacters(CutscenePlayer* player);
bool CutsceneModels_LoadPlaced(CutscenePlayer* player);
// Gives the characters the models that the program sets them at the current frame (CharacterImage). To be called when the
// time changes, before posing them
void CutsceneModels_Update(CutscenePlayer* player);
void CutsceneModels_FreeLooks(CutscenePlayer* player);
// The model of a character of the scene folder (e.g. .../scene/01) as the cutscenes find it: in the script of its PKF/PKS
// pair (stream/humans/FUKU.pkf, or the same files of stream/humans.afs), whose files are loaded into files (to be freed
// with IPAC_FreeFiles), or in the models of the scene. packed is the file if it is one of files, NULL if path is a file.
// Returns false if it has no model
bool CutsceneModels_Human(const char* sceneFolder, const char* id, IPAC_FileList* files, char* path, size_t size, const IPAC_File** packed);

// cutsceneFaces.c: the detailed faces of the characters, posed with the expression, the voice and blinking. Load is called
// after the model of the body of the character is loaded (body: its file, packed: the file if it is packed) with the
// model of the Face command of its script (empty if none). Returns false if the character has no face; then the jaws of
// its body are loaded if it has them
bool CutsceneFaces_Load(CutscenePlayer* player, uint32_t character, const char* face, const char* body, const IPAC_File* packed);
void CutsceneFaces_Free(CutscenePlayer* player, uint32_t character);
const bool* CutsceneFaces_HiddenNodes(CutscenePlayer* player, uint32_t character); // The nodes of the body that the face replaces, NULL if no face
// Puts the face in the pose of the current frame on the body in a pose (world matrices of its nodes), placed in the map
// with transform. Returns the face model to draw with the body, NULL if none
MT5Render_Model* CutsceneFaces_Pose(CutscenePlayer* player, uint32_t character, const Matrix* body, Matrix transform);
// Adds the jaw of the body of a character without a detailed face at the current frame to the vertices of the body
// replaced (count of them in *replaced, e.g. by the cloth), if it is moved. Returns the new count, and *replaced points
// to them
uint32_t CutsceneFaces_Jaw(CutscenePlayer* player, uint32_t character, const MT5Mesh_Replaced** replaced, uint32_t count);

// cutsceneHands.c: the detailed hands of the characters, shown and posed by the calls of the program of the map. Load is
// called after the model of the body of the character is loaded (body: its file, packed: the file if it is packed) with
// the model of the Hand command of its script (empty if none), used if there are no hands with the name of the body.
// Returns false if the character has no detailed hands
bool CutsceneHands_Load(CutscenePlayer* player, uint32_t character, const char* hand, const char* body, const IPAC_File* packed);
void CutsceneHands_Free(CutscenePlayer* player, uint32_t character);
void CutsceneHands_FreeMotions(CutscenePlayer* player);
// The nodes of the body hidden at the current frame: those of the face (faceHidden, NULL if none) and the hands that the
// detailed hands replace. Returns faceHidden if no hand is shown
const bool* CutsceneHands_HiddenNodes(CutscenePlayer* player, uint32_t character, const bool* faceHidden);
// Puts the hands shown at the current frame (after CutsceneHands_HiddenNodes) on the body in a pose (world matrices of its
// nodes). Returns the number of hand models to draw with the body, in models
uint32_t CutsceneHands_Pose(CutscenePlayer* player, uint32_t character, const Matrix* body, MT5Render_Model* models[CUTSCENEPLAYER_HAND_SIDES]);

// cutsceneCloth.c: the hair and the clothes of the characters. Load is called after the model of the body of the character
// is loaded (body: its file, packed: the file if it is packed; cloth: the Cloth command of its script)
void CutsceneCloth_Load(CutscenePlayer* player, uint32_t character, const char* body, const IPAC_File* packed, int32_t cloth);
void CutsceneCloth_Free(CutscenePlayer* player, uint32_t character);
// Simulates them up to the current frame and puts them on the body in its pose at the current time (CutscenePose_ComputeBody).
// Returns the number of meshes of the body whose vertices they move, in replaced
uint32_t CutsceneCloth_Pose(CutscenePlayer* player, uint32_t character, const MT5Mesh_Replaced** replaced);
// Their states at the current frame, to carry them into the next cutscene (count of them; NULL if none), and their use by
// the next one, before it is posed
CutscenePlayer_CarriedCloth* CutsceneCloth_Save(CutscenePlayer* player, uint32_t* count);
void CutsceneCloth_Carry(CutscenePlayer* player, const CutscenePlayer_CarriedCloth* carried, uint32_t count);
void CutsceneCloth_FreeCarried(CutscenePlayer_CarriedCloth* carried, uint32_t count);

// cutsceneLookAt.c: the head of a character turned by the program (LookAt), or kept in the reach of its neck (Neck).
// Direction gives where the face looks at the current time, in the space of the torso; false if it is where the motion says
bool CutsceneLookAt_Direction(CutscenePlayer* player, uint32_t character, Vector3* direction);
// The point in the map of a call of EyesLook; false if it isn't known
bool CutsceneLookAt_EyesPoint(CutscenePlayer* player, const SCNCutscene_Face* call, Vector3* point);
// How many degrees a value of Neck lets the motions turn a head to each side, 0 for no limit
float CutsceneLookAt_NeckSide(int32_t value);
void CutsceneLookAt_Free(CutscenePlayer* player);

// cutsceneArms.c: how much the upper halves of the arms of a character turn back at the current time (radians, by side), as
// the program says (ArmTwist). False if they don't
bool CutsceneArms_Twist(CutscenePlayer* player, uint32_t character, float angles[2]);
void CutsceneArms_Free(CutscenePlayer* player);

// cutsceneShadow.c: the shadows of the persons on the map, by the lights that the program chooses. Cleared at every frame, then
// added for each one drawn
void CutsceneShadow_Clear(CutscenePlayer* player);
void CutsceneShadow_Add(CutscenePlayer* player, const CutscenePlayer_ShadowLights* lights, const CutscenePlayer_ShadowBody* body);
// Draws them, after the opaque models and before the translucent ones
void CutsceneShadow_Draw(const CutscenePlayer* player, Camera3D camera, const Fog_Settings* fog);
void CutsceneShadow_Free(CutscenePlayer* player);

// cutscenePose.c: the poses and the transforms of the characters at the current frame
int CutscenePose_BoneNode(const CutscenePlayer_Model* model, uint16_t bone); // The node of a bone of the skeleton of the game
void CutscenePose_ComputeBody(CutscenePlayer* player, uint32_t index); // The pose of the body only, not drawn
void CutscenePose_PoseCharacter(CutscenePlayer* player, uint32_t index);
const Matrix* CutscenePose_BodyWorld(CutscenePlayer* player, uint32_t index); // World matrices of the nodes of the model of a character in its pose
Matrix CutscenePose_CharacterTransform(CutscenePlayer* player, uint32_t index);
Vector3 CutscenePose_CurvePosition(CutscenePlayer* player, uint32_t index, uint32_t frame); // Of its curves at a frame
// Where a call attaches a character on its bone at a frame of the cutscene: the point where it is held (Grip) at the position and
// with the angles of the call
Matrix CutscenePose_AttachedPlace(const CutscenePlayer* player, const SCNCutscene_Attach* attach, uint32_t frame);
float CutscenePose_CharacterHeight(CutscenePlayer* player, uint32_t index);
// The program hides a character of the map at the current frame: by its calls, or a prop of another scene that its script
// hides and that the program hasn't shown (SCNCutscene_ReadProps)
bool CutscenePose_MapCharacterHidden(const CutscenePlayer* player, const CHRT_Character* character);
bool CutscenePose_PlacedDrawn(CutscenePlayer* player, const CutscenePlayer_Placed* placed, uint32_t frame);
bool CutscenePose_ProgramTransform(CutscenePlayer* player, const CutscenePlayer_Placed* placed, Matrix* transform);
void CutscenePose_PosePlaced(CutscenePlayer* player, const CutscenePlayer_Placed* placed);

// cutscenePhone.c: the telephones that the program puts in the hand of a character. Their model is loaded with all the
// links of the cord (packed: NULL if path is a file), and posed at the current frame, with the telephone at a transform.
// Returns false if the character isn't one of them
bool CutscenePhone_LoadModel(const char* path, const IPAC_File* packed, const IPAC_FileList* textures, MT5Render_Model* model);
bool CutscenePhone_Pose(CutscenePlayer* player, uint32_t character, Matrix transform, CutscenePlayer_Model* model);

// cutsceneLamp.c: the tail lamp of a motorbike, as the program switches it on (TailLamp). Every frame leaves a copy of its
// model, which fades out in the next ones where the screen was: kept in the space of the camera of its frame
#define CUTSCENEPLAYER_LAMP_COPIES  14
typedef struct {
    float           time;       // When it was left, for the camera
    Matrix          place;      // In the world, at that time
    float           opacity;
} CutscenePlayer_LampCopy;
// The copies seen at the current frame, the newest first. Returns their number, 0 if the character has no lamp or it is off.
// Those left before the start of the cutscene aren't there
uint32_t CutsceneLamp_Copies(CutscenePlayer* player, uint32_t character, CutscenePlayer_LampCopy copies[CUTSCENEPLAYER_LAMP_COPIES]);
// Its red light at the current frame. Returns false if it is off or gives none
bool CutsceneLamp_Light(CutscenePlayer* player, uint32_t character, MT5Render_Light* light);

// cutsceneBlur.c: the trail that a part of the body of a character leaves, while the program switches it on (Blur)
#define CUTSCENEPLAYER_BLUR_MODELS  ((SCNCUTSCENE_BLUR_COPIES + 1) * (SCNCUTSCENE_BLUR_STEPS + 1) - 1)
// The most poses drawn at once for a character in the cutscene, 0 if its trail is never on
uint32_t CutsceneBlur_Most(const SCNCutscene* program, uint32_t idValue);
// Poses the models of the trail at the current frame, the newest first: the models[blur + i] of the character, each at
// places[i]. Returns their number, 0 if it is off or the character has no model for it
uint32_t CutsceneBlur_Pose(CutscenePlayer* player, uint32_t character, Matrix places[CUTSCENEPLAYER_BLUR_MODELS]);

// cutsceneProgram.c: runs the program of the map for the cutscene of its table (player->cutscene), loaded from file (NULL
// for a cutscene of the SCEX chunk), after those that the program plays before it, with the state of the map at the date
// of map (NULL if none), or that of display if it isn't NULL. ran: false if there is no program (no map, or the cutscene
// isn't of its table). Returns false on memory error
bool CutsceneProgram_Run(CutscenePlayer* player, int cutscene, const SD_Reference* file, MapScene* map,
    const SCNDisplay* display, bool* ran);
// The AUTH file that the program of a map loads in a slot of the table of cutscenes (SD_SEQUENCE of data) when it loads
// only that one there (e.g. seqdata3.bin of BIKE in the slot 1 of scene/03/TERY), NULL if none or several. The slots of
// the SCEX chunk play its cutscenes, the others this file
const SD_Reference* CutsceneProgram_SlotSequence(const SD_Data* data, uint32_t slot);
// A cutscene that the program plays after another one
typedef struct {
    int32_t     slot;   // Of the table of cutscenes, -1 if none, or if its file isn't known
    int32_t     load;   // Index of the load of its file (SD_SEQUENCE) in the data of the program, -1 for the SCEX chunk
} CutsceneProgram_Next;

// The cutscene played after one whose program plays next the slot slot (SCNCutscene.next) with the file nextFile and
// nextFolder (SCNCutscene.nextFile, empty if not known). inMap: the SCEX chunk has a cutscene in that slot
CutsceneProgram_Next CutsceneProgram_FindNext(const SD_Data* data, int32_t slot, const char* nextFile, const char* nextFolder,
    bool inMap);
// The cutscenes that the program of a map plays after each one, as CutsceneProgram_Run finds them without a date: those
// of the SCEX chunk (*count of them), then those of the references of its program (MapProgram_Read, in their order; none
// for the references that aren't a SD_SEQUENCE). Returns NULL on memory error. Freed with free.
// And the hour at which it plays each one, in *hours (freed with free; minutes since midnight, CUTSCENEPROGRAM_ANY_HOUR
// if the hour doesn't decide it): the one that the path to it sets (SetDate), else arrivalHour (the hour at which Ryo
// arrives in the map, set by the maps that go there; -1 if not known), else, when the path asks for the date, the first
// hour of the view of the maps (MapSceneDate_HourMinutes) at which the program gets to it as far up as at any other one
// (e.g. 19:30 for those of NIGHT of scene/02/mksg, played from 19:00 on)
#define CUTSCENEPROGRAM_ANY_HOUR (-1)
CutsceneProgram_Next* CutsceneProgram_NextCutscenes(const char* mapinfoPath, int arrivalHour, int** hours, uint32_t* count);

#endif
