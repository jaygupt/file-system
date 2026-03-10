#include <stdbool.h>
#include "mfs.h"
#include "directoryEntry.h"
#include "VCBandFAT.h"
#include "volumeControlBlock.h"
#include "fsLow.h"

#ifndef mfsHelperFunctionsH
#define mfsHelperFunctionsH

#define memberSize(type, member) sizeof(((type *)0)->member)
#define CURRENT_WORKING_DIRECTORY_MAX_LENGTH 4096

typedef struct parsePathReturnValue {
	struct directoryEntry * ptrNMinusOneDirectory;
	bool nExists;
	int indexOfNDirectoryEntry;
    bool parsedFullPath;
} parsePathReturnValue;

struct parsePathReturnValue parsePath(const char * pathname);
int fs_typeHelper(char * name);
struct directoryEntry * createDirectoryArray(struct directoryEntry * firstDEOfDirectory);
int writeDirectory(int blocksToWrite, int startingBlock, char* buffer);

// for debugging
void printDirectory(struct directoryEntry* directory);
void print_FAT_and_VCB(bool enableFAT);

#endif