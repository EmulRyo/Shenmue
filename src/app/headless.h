#ifndef __HEADLESS_H__
#define __HEADLESS_H__

#include <stdbool.h>

// Headless mode: the window is hidden and commands drive the application, so it can be tested in the background. The
// commands come from a script, a command per line run in order between the frames (blank lines and lines starting with
// # are ignored), then from a named pipe if there is one: there each command is answered when it ends (see
// ControlPipe), and no frame is drawn while no command runs.
// The coordinates are pixels of the screenshots, from the top left corner of the window contents, and the animations
// advance 1/60 s per frame, whatever the time taken to draw it:
//
//   open <file>                    Opens the file, as if it was dropped on the window
//   home <kind>                    Closes the open file and shows a kind of items of the home screen: maps, characters,
//                                  cutscenes, sounds or files
//   mapkind <kind>                 Shows the maps of a kind in the home screen: playable (the default), cutscene, event,
//                                  beta, test, duplicate, unknown or all
//   cutscenekind <kind>            Shows the cutscenes of a kind in the home screen: used (the default), unused or all
//   select <text>                 Selects the first item of the home screen whose title or detail (e.g. the ID of a map)
//                                  is the text, or else that contains it
//   entry <text>                   Selects the first entry of the selected archive (voices) whose name contains the text
//   open                           Opens the item (or the entry) selected in the home screen, after a frame that shows
//                                  "Loading..."; a cutscene opens its map and plays
//   cutscenes                      Lists the cutscenes of the open map
//   program                        Lists the references of the calls of the program of the open map (kind, game ID,
//                                  calling function, address, number, value, name, folder): the packages, cutscenes, characters, flags...
//   cutscene <n | name [folder]>   Opens a cutscene of the open map paused at its first frame
//   seek <frame>, play, pause      Moves, plays or pauses the open cutscene
//   frames <n>                   Draws n frames before the next command
//   shot <png>                     Draws a frame and saves it to the image
//   thumb <width> <height> <file>  Draws a frame of the open view alone, in the whole window, and saves its middle at
//                                  the proportions of the size, scaled down to it, as DXT1 if the file is a .dds (app/pictureFile.h).
//                                  Skipped if a command failed since the last thumbnail
//   close                          Closes the open file
//   thumbs <kind> <n>              Makes the pictures of the first n items of a kind of the home screen (maps, characters,
//                                  cutscenes) that don't have one, and waits for them
//   character <id> <scene>         Opens the model of a character as the cutscenes load it (scene: e.g. .../scene/01)
//   portrait                       Frames the head and the shoulders of the open model
//   mapcamera <n>                  Moves the free camera of the open map to its camera n (in the order of the file)
//   date <yyyy-mm-dd> <hh:mm>      Shows the open map at a date and an hour (of those of the view), and waits for its
//                                  program; "date off" without date, "date default" at the date of the start
//   layer <on|off> <name>          Shows or hides a layer of the map view, by its name in the tree (e.g. Characters)
//   status                         Prints the fields of the status bar
//   memory                         Prints the memory used by the application, and by the pictures of the home screen
//   move <x> <y>                   Moves the mouse (draw some frames after it to see a tooltip)
//   click <x> <y> [right|middle]   Clicks a button of the mouse (left by default)
//   drag <x1> <y1> <x2> <y2> [right|middle]
//                                  Drags with a button of the mouse pressed, in 8 frames
//   wheel <x> <y> <ticks>          Turns the mouse wheel over the point: down if ticks > 0, up if < 0
//   key <keys>                     Presses and releases a key with its modifiers, e.g. "ctrl+s", "left", "f"
//   hold <keys> <n>                Holds a key down during n frames (e.g. "w" to fly forwards)
//   type <text>                    Types the text, a character per frame, in the text box being edited
//   camera <x> <y> <z> <tx> <ty> <tz>
//                                  Orbits the free camera of the open view (the map) around the target from the
//                                  position
//   resize <width> <height> <n> [png]
//                                  Resizes the window contents as when the user drags a border of the window, and draws n
//                                  frames before its end. The image is of the first one
//   dialog <answer>               Queues the answer of the next file dialog: a path, several separated by | to open
//                                  several files, or "cancel". A dialog without answer is cancelled
//   quit                           Ends the application (also after the last command of a script without pipe)

// Loads the script and opens the pipe \\.\pipe\<pipeName> (either can be NULL), takes the input of the window, which
// must exist, and mutes the sound. Returns false if the script can't be read or the pipe can't be created
bool Headless_Start(const char* scriptPath, const char* pipeName);
// Saves the frame being drawn if a shot asked for it. Called after the frame is drawn, before EndDrawing
void Headless_Capture(void);
// The frame being drawn is a thumbnail: the open view alone, without the interface
bool Headless_Bare(void);
// Runs the commands due before the next frame. Called after EndDrawing, which read the input of the previous frame.
// Returns false when the application must end: at the end of the script without pipe, or with quit
bool Headless_Update(void);
// The application runs in the headless mode
bool Headless_IsActive(void);
// Closes the pipe
void Headless_End(void);
// Number of commands that failed
int Headless_Errors(void);

#endif
