#ifndef __MT5RENDER_H__
#define __MT5RENDER_H__

#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>
#include "formats/archive/ipac.h"
#include "render/mt5Mesh.h"

// Drawing of MT5/CHRM models with their textures, for the views that show models. The textures of CHRM files are
// searched in the folder of the model, where the PKF of the scene is extracted (tex_<index>_<texture ID>.pvr files),
// or in the files of the PKF loaded in memory

#define MT5RENDER_LIGHTS    8   // Lights that light an instance at most: the nearest ones that reach it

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
    int         sunDirectionLoc;
    int         sunColorLoc;
    int         eyeLoc;
    int         forwardLoc;
    int         fogLoc;
    int         fogColorLoc;
    Material    material;
    Shader      restoreShader;  // Writes back the depth saved before drawing a faded instance
    int         originLoc;
    Material    restoreMaterial;
    unsigned int savedDepth;    // Texture of the depth of the viewport, 0 if none
    int         savedWidth;
    int         savedHeight;
    int         savedOrigin[2];
} MT5Render;

// Fog over the models drawn: linear with the logarithm of the depth from nearDistance to farDistance, times density, at
// most 1 (the fog table of the PowerVR filled by the game, indexed by the logarithm of the depth)
typedef struct {
    bool        on;
    float       nearDistance;
    float       farDistance;
    float       density;
    float       color[3];
} MT5Render_Fog;

// A point light of the scene (the lights of the LGHT chunks of the maps): it lights fully up to fullRange from its
// position, then as (fullRange / distance)^8 up to range, where it ends
typedef struct {
    float       position[3];
    float       color[3];
    float       intensity;  // Multiplies the color
    float       fullRange;
    float       range;
} MT5Render_Light;

// The lights that light some instances: an ambient color and point lights
typedef struct {
    float                   ambient[3];
    uint32_t                lightCount;
    const MT5Render_Light*  lights;
    float                   sunDirection[3];    // A directional light: where it goes (normalized)
    float                   sunColor[3];        // Its color times its intensity, 0 for none
    bool                    fromCamera;         // The directional light goes from the camera to the center of each
                                                // instance instead of sunDirection: the light that the game gives to
                                                // each character (the light 31 of the LGHT chunks)
} MT5Render_Lighting;

typedef struct {
    uint32_t    nodeCount;
    uint32_t    textureCount;
    uint32_t    loadedTextures;
    Texture*    textures; // id 0 if the texture couldn't be loaded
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
} MT5Render_Instance;

void MT5Render_Init(MT5Render* render);
void MT5Render_Free(MT5Render* render);

// Loads a model file with its textures and uploads its meshes. Returns false if the file is not a valid model
bool MT5Render_LoadModel(const char* filepath, MT5Render_Model* model);
// Same with a file of a PKF/PKS file loaded in memory, whose textures are searched in the files of that PKF
bool MT5Render_LoadPackedModel(const IPAC_File* file, const IPAC_FileList* files, MT5Render_Model* model);
// Loads a part (a face or a hand) to attach to a body: the negative vertex indices of its root point to the mesh of a node
// of the body (external, see MT5Mesh_BuildPart)
bool MT5Render_LoadPart(const char* filepath, const MT5_Node* external, MT5Render_Model* model);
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

// Lights the next models from the camera, and gives it to the fog
void MT5Render_SetCamera(MT5Render* render, Camera3D camera);
// The fog of the next models, NULL for none
void MT5Render_SetFog(MT5Render* render, const MT5Render_Fog* fog);
// Opaque and punch-through triangles, and the opaque pixels of the translucent ones. The frame is the animation frame
// of animated models
void MT5Render_DrawOpaque(MT5Render* render, const MT5Render_Model* model, Matrix transform, uint32_t frame);
// The rest of the pixels of the translucent triangles, from back to front and without writing the depth. It has to be
// called after drawing the opaque part of all the models, from the farthest model to the nearest one
void MT5Render_DrawTranslucent(MT5Render* render, MT5Render_Model* model, Matrix transform, uint32_t frame, Camera3D camera);
// Lights the instances from the camera and draws the opaque part of all of them, then the translucent part from the
// farthest instance to the nearest one, with the faded instances among them (without writing the depth)
void MT5Render_DrawInstances(MT5Render* render, const MT5Render_Instance* instances, uint32_t count, Camera3D camera);
// The same for instances whose transforms reflect them (a mirror), whose polygons turn the other way
void MT5Render_DrawReflected(MT5Render* render, const MT5Render_Instance* instances, uint32_t count, Camera3D camera);
// Whether the bounding sphere of a model placed by transform reaches the view of the current 3D mode (false: none of
// its triangles would be drawn). For the models in their rest pose: an animation can take them out of their sphere
bool MT5Render_InView(const MT5Render_Model* model, Matrix transform);

#endif
