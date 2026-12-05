#ifndef __FREECAMERA_H__
#define __FREECAMERA_H__

#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>

// Free camera of the 3D views, with two modes. It orbits around a target, moved with the mouse: left drag rotates,
// right/middle drag pans, the wheel zooms. Or it flies: a drag looks around from the position, W/A/S/D move, Q/E move
// down and up, Shift moves faster and the wheel changes the speed. Those keys are reserved for it in all the views (see
// Toolbar), so that they do the same while it flies or not

typedef struct {
    Vector3     target;
    float       yaw, pitch, distance;
    float       fovy;
    Vector3     center;     // Of the scene, for the clipping planes
    float       radius;
    bool        fly;
    float       speed;      // Of the flight, units per second
    int         dragButton; // -1 if the mouse isn't dragging
} FreeCamera;

// Looks at the scene, a sphere at center, from the direction front at the distance that shows it. Ends the flight
void        FreeCamera_Reset(FreeCamera* camera, Vector3 center, Vector3 front, float radius, float fovy);
// Moves the target in the plane of the screen and sets the distance so that the points fill the width or the height of
// a view with the given aspect ratio (width / height), seen from the current direction. While flying, it then keeps
// flying from the fitted position
void        FreeCamera_Fit(FreeCamera* camera, const Vector3* points, uint32_t count, float aspect);
// The same in the part room of the view (e.g. between the panels over it), from the center of the view
void        FreeCamera_FitIn(FreeCamera* camera, const Vector3* points, uint32_t count, Rectangle view, Rectangle room);
Vector3     FreeCamera_Position(const FreeCamera* camera);
Camera3D    FreeCamera_Camera3D(const FreeCamera* camera);
// Orbits around the target of view from its position, e.g. to fly from a camera of the scene
void        FreeCamera_LookFrom(FreeCamera* camera, Camera3D view);
// Starts flying from the current position, or orbits again around a point in front of it
void        FreeCamera_SetFly(FreeCamera* camera, bool fly);
// Starts or ends the flight if the camera isn't already so: a reset ends it, and the option of the view stays
void        FreeCamera_KeepFly(FreeCamera* camera, bool fly);
// Handles the mouse inside area, and the keys while it flies. The zoom doesn't get nearer than minDistance
void        FreeCamera_Update(FreeCamera* camera, Rectangle area, float minDistance);
// Controls of the current mode, with the speed of the flight, for the help of the views. Valid until the next call
const char* FreeCamera_Help(const FreeCamera* camera);
// Draws only inside area, given in pixels of the screen
void        FreeCamera_Viewport(Rectangle area);
// Begins drawing in 3D from another camera only inside area, with its aspect ratio and the given clipping planes
void        FreeCamera_BeginCamera3D(Camera3D camera, Rectangle area, double nearPlane, double farPlane);
// Begins drawing in 3D only inside area, with its aspect ratio and clipping planes around the scene. Returns the camera
Camera3D    FreeCamera_Begin3D(const FreeCamera* camera, Rectangle area);
void        FreeCamera_End3D(void);

#endif
