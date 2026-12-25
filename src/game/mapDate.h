#ifndef __MAPDATE_H__
#define __MAPDATE_H__

#include <stdbool.h>
#include <stdint.h>
#include "formats/map/mapinfo.h"
#include "formats/map/weather.h"
#include "game/mapProgram.h"
#include "scenario/scnDisplay.h"

// The date and the hour of the game at which the view of a map shows it: the events of the day come from the weather
// of the game (WEATHER.BIN of misc/coldinit, or of misc/cold_s or sprite), and what the program of the map shows then
// (its MAP models and the packages of its variants) from the emulation of its bytecode (scnDisplay.h), run in a thread
// when the date changes. One map at a time

// Takes the program of a map and loads the weather of its content folder. The session must outlive the module
// (MapDate_Close). Returns false if the map has no bytecode: the date can't be applied
bool MapDate_Open(const MapSession* session);
// Waits for the emulation running, if any
void MapDate_Close(void);
bool MapDate_HasProgram(void);
// The weather, NULL if no WEATHER.BIN was found
const WEATHER_File* MapDate_Weather(void);
// The bytecode of the program, NULL if none
const BC_Program* MapDate_Program(void);
// What the map loads at its start (scnMap.h), whose state the emulation follows: NULL if not loaded
const SCNMap_Setup* MapDate_Map(void);
// The events of a day (WEATHER_EVENT_*), 0 without weather or if the day has none
uint8_t MapDate_Events(const WEATHER_Date* date);
// Asks for the display at a date: the emulation starts if it isn't the one computed or being computed
void MapDate_Request(const WEATHER_Date* date);
// The display at the date of the last request, or at the previous one while it is computed (see MapDate_Current). NULL
// before the first one or if it failed. Call it every frame: it collects the result of the thread and starts the next
// request
const SCNDisplay* MapDate_Display(void);
// The same at the date of the last request, waiting for the emulation if it is being computed
const SCNDisplay* MapDate_WaitDisplay(void);
// Computes the display at another date than that of the last request (its hour, events and arrival, MapDate_TimeOf), in the
// calling thread, which can be any one while the map is open. Returns false if it fails
SCNDisplay_Time MapDate_TimeOf(const WEATHER_Date* date);
bool MapDate_Compute(const SCNDisplay_Time* time, SCNDisplay* display);
// Keeps a display computed by MapDate_Compute: the next request of its date takes it
void MapDate_Keep(const SCNDisplay* display);
// The display is the one of the last request
bool MapDate_Current(void);
bool MapDate_Busy(void);

#endif
