#ifndef __RECENTFILES_H__
#define __RECENTFILES_H__

#include <stdint.h>

// The last files opened, kept in the settings (settings.h)

#define RECENTFILES_MAX 10

// The file goes to the first place
void RecentFiles_Add(const char* path);
uint32_t RecentFiles_Count(void);
// NULL if there aren't so many. Valid until the settings change
const char* RecentFiles_Get(uint32_t index);

#endif
