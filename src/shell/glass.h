#ifndef __GLASS_H__
#define __GLASS_H__

#include <stdbool.h>

// The scene drawn in the window, blurred for the glass panels over it (dual filter: the image is halved several times and
// enlarged back, so that a wide blur reads few pixels). The textures have their first row at the bottom of the window

#ifdef __cplusplus
extern "C" {
#endif

// Copies and blurs what the window shows now, width x height pixels, after the batch of rlgl is drawn. The textures
// change, but not their names unless the size of the window does. Returns false if the framebuffers can't be created
bool            Glass_Capture(int width, int height);
// OpenGL name of the blurred scene, 0 before the first capture. Created at the size of the window if it changed
unsigned int    Glass_Texture(int width, int height);
// Keeps a part of the last capture around its center, with the aspect ratio of width / height, as the cover of the open map
bool            Glass_SaveCover(int width, int height);
// OpenGL name of the cover, 0 if none
unsigned int    Glass_Cover(void);
void            Glass_Unload(void);

#ifdef __cplusplus
}
#endif

#endif
