#ifndef __PICTURE_FILE_H__
#define __PICTURE_FILE_H__

#include <stdbool.h>

// Of raylib.h, which can't be included with windows.h
struct Image;
struct Texture;

// The files of the pictures of the home screen (app/thumbnails.h): DDS with a single level of DXT1 blocks, half a byte
// per pixel in the file and in the memory of the GPU instead of the 4 of RGBA, without transparency

// Compresses an image, of any uncompressed format, and saves it. The file is written aside then renamed: a process
// stopped while it writes leaves no half picture. Returns false on error
bool PictureFile_Save(const char* path, struct Image image);
// Saves the picture of a PNG file, then deletes that one. Returns false on error, and keeps it
bool PictureFile_Convert(const char* png, const char* path);
// Loads a picture to a texture, still compressed. Returns false if it isn't a DDS file of DXT1 blocks
bool PictureFile_Load(const char* path, struct Texture* texture);

#endif
