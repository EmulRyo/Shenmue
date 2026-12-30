#ifndef __MT5RENDER_H__
#define __MT5RENDER_H__

#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>
#include "formats/archive/ipac.h"
#include "render/fog.h"
#include "render/mt5Mesh.h"
#include "render/textureCache.h"

// Drawing of MT5/CHRM models with their textures, for the views that show models. The textures of CHRM files are
// searched in the folder of the model, where the PKF of the scene is extracted (tex_<index>_<texture ID>.pvr files),
// or in the files of the PKF loaded in memory

#define MT5RENDER_LIGHTS    128 // Lights that light an instance at most (the game bakes up to 123 lamps in a map): the nearest
                                // ones that reach it. LIGHTS of the shader

// Shader and material shared by the models
typedef struct {
    Shader      shader;
    int         lightDirLoc;
    int         modeLoc;
    int         opacityLoc;
    int         litLoc;
    int         prelitLoc;
    int         ambientLoc;
    int         lightCountLoc;
    int         lightPositionLoc;
    int         lightColorLoc;
    int         lightRangeLoc;
    int         lightConeLoc;
    int         sunDirectionLoc;
    int         sunColorLoc;
    int         characterDirectionLoc;
    int         characterColorLoc;
    int         fogLoc;
    int         fogColorLoc;
    Material    material;
} MT5Render;

// A point light of the scene (the lights of the LGHT chunks of the maps): it lights fully up to fullRange from its
// position, then as (fullRange / distance)^8 up to range, where it ends. A spot light also has a cone: all the light in its
// axis, less and less with the cosine of the angle to it, none from its border
typedef struct {
    float       position[3];
    float       color[3];
    float       intensity;  // Multiplies the color
    float       fullRange;
    float       range;
    bool        spot;
    float       direction[3];   // Of a spot light: where it lights (normalized)
    float       cone;           // The cosine of the angle from its axis to its border
} MT5Render_Light;

// The lights that light some instances: an ambient color and point lights
typedef struct {
    float                   ambient[3];
    uint32_t                lightCount;
    const MT5Render_Light*  lights;
    float                   sunDirection[3];    // A directional light: where it goes (normalized)
    float                   sunColor[3];        // Its color times its intensity, 0 for none
    // The light that the game gives to each character (the light 31, game/characterLight.h): whether they have it in the
    // scene, and for the instances of a character, another directional light (its color, 0 for none) or a point light
    bool                    characterLights;
    float                   characterDirection[3];
    float                   characterColor[3];
    bool                    hasPoint;
    MT5Render_Light         point;
} MT5Render_Lighting;

typedef struct {
    uint32_t    nodeCount;
    uint32_t    textureCount;
    uint32_t    loadedTextures;
    TextureCache_Entry** textures; // Shared with other models (MT5Render_Texture), NULL those that couldn't be loaded
    MT5Mesh     mesh;
    bool        sorted;   // The translucent triangles are sorted for the camera at sortedEye, sortedTarget (model space)
    Vector3     sortedEye;
    Vector3     sortedTarget;
} MT5Render_Model;

// A model placed in a scene
typedef struct {
    MT5Render_Model*    model;
    Matrix              transform;
    Vector3             center;   // Of the bounding sphere of the model in the scene, to sort the instances
    uint32_t            frame;    // Animation frame
    float               fade;     // 0 opaque, up to 1 invisible: the whole model is blended with an opacity of 1 - fade
    const MT5Render_Lighting* lighting; // Lit by these lights (the nearest ones that reach it), NULL: from the camera
    bool                unshadowed; // The volumes of the shadows of the characters don't darken it (shadowRender.h)
} MT5Render_Instance;

void MT5Render_Init(MT5Render* render);
void MT5Render_Free(MT5Render* render);

// A texture of a model, NULL if it has none with that index or it couldn't be loaded. Its id is 0 until it is uploaded
const Texture* MT5Render_Texture(const MT5Render_Model* model, uint32_t index);

// Loads a model file with its textures and uploads its meshes. Returns false if the file is not a valid model
bool MT5Render_LoadModel(const char* filepath, MT5Render_Model* model);
// Same with a file of a PKF/PKS file loaded in memory, whose textures are searched in the files of that PKF
bool MT5Render_LoadPackedModel(const IPAC_File* file, const IPAC_FileList* files, MT5Render_Model* model);
// Loads a part (a face or a hand) to attach to a body: the negative vertex indices of its root point to the mesh of a node
// of the body (external, see MT5Mesh_BuildPart)
bool MT5Render_LoadPart(const char* filepath, const MT5_Node* external, MT5Render_Model* model);
// Loads a model file, or a packed one if packed isn't NULL, with copies of a node and of its mesh (MT5_RepeatNode)
bool MT5Render_LoadRepeating(const char* filepath, const IPAC_File* packed, const IPAC_FileList* files, uint32_t node, uint32_t copies,
    MT5Render_Model* model);
void MT5Render_FreeModel(MT5Render_Model* model);
// Moves the model to the pose given by the world matrix of each node (see MT5Mesh_Pose), NULL for the pose of the file
void MT5Render_Pose(MT5Render_Model* model, const Matrix* world);
// Same with changes to the meshes (MT5Mesh_PoseWith)
void MT5Render_PoseWith(MT5Render_Model* model, const Matrix* world, const MT5Mesh_PoseOptions* options);
// Copies the vertices of the triangles of the model, placed with transform, to points (mesh.triangleCount * 3 of them).
// Returns the number of vertices
uint32_t MT5Render_Vertices(const MT5Render_Model* model, Matrix transform, Vector3* points);
// Lowest height of the vertices of the model, in model space. 0 if it has none
float MT5Render_Bottom(const MT5Render_Model* model);
// Highest height of the vertices of the model, in model space. 0 if it has none
float MT5Render_Top(const MT5Render_Model* model);
// The vertices of the triangles of the instances, in a new array with room for extra more points. Returns NULL on
// memory error
Vector3* MT5Render_InstanceVertices(const MT5Render_Instance* instances, uint32_t count, uint32_t extra, uint32_t* vertexCount);

// Lights the next models from the camera
void MT5Render_SetCamera(MT5Render* render, Camera3D camera);
// The fog of the next models (render/fog.h), NULL for none
void MT5Render_SetFog(MT5Render* render, const Fog_Settings* fog);
// Opaque and punch-through triangles, and the opaque pixels of the translucent ones. The frame is the animation frame
// of animated models
void MT5Render_DrawOpaque(MT5Render* render, const MT5Render_Model* model, Matrix transform, uint32_t frame);
// The rest of the pixels of the translucent triangles, from back to front and without writing the depth. It has to be
// called after drawing the opaque part of all the models, from the farthest model to the nearest one
void MT5Render_DrawTranslucent(MT5Render* render, MT5Render_Model* model, Matrix transform, uint32_t frame, Camera3D camera);
// Lights the instances from the camera and draws the opaque part of all of them, then the translucent part from the
// farthest instance to the nearest one, with the faded instances among them (without writing the depth)
void MT5Render_DrawInstances(MT5Render* render, const MT5Render_Instance* instances, uint32_t count, Camera3D camera);
// The same, calling a function between the opaque part and the translucent one (e.g. to draw the shadows on what is opaque)
void MT5Render_DrawInstancesWith(MT5Render* render, const MT5Render_Instance* instances, uint32_t count, Camera3D camera,
    void (*between)(void* context), void* context);
// The same for instances whose transforms reflect them (a mirror), whose polygons turn the other way
void MT5Render_DrawReflected(MT5Render* render, const MT5Render_Instance* instances, uint32_t count, Camera3D camera);
// Whether the bounding sphere of a model placed by transform reaches the view of the current 3D mode (false: none of
// its triangles would be drawn). For the models in their rest pose: an animation can take them out of their sphere
bool MT5Render_InView(const MT5Render_Model* model, Matrix transform);

#endif
