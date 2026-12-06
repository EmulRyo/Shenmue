#ifndef __FILEOPEN_H__
#define __FILEOPEN_H__

// Opens a file by its extension or, for the generic extensions (e.g. ".bin"), by its magic: shows it in its view, prints
// it or extracts it
void FileOpen_Open(const char* filepath);
// The format of a file by its name, without reading it: its name (e.g. "MT5"), "" if only its magic can tell (a generic
// extension, e.g. ".bin"), NULL if the file can't be opened
const char* FileOpen_FormatOfName(const char* filepath);
// Shows the open file dialog and opens the selected file
void FileOpen_Dialog(void);

#endif
