#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>
#include <string.h>

#include "mfs.h"
#include "mfsHelperFunctions.h"
#include "directoryEntry.h"
#include "VCBandFAT.h"
#include "volumeControlBlock.h"
#include "fsLow.h"

// returns an array of DEs of the current loaded directory, given the first directory entry
struct directoryEntry * createDirectoryArray(struct directoryEntry * firstDEOfDirectory) {

    struct volumeControlBlock * VCB = getVCBPointer();
    int * FAT = getFATPointer();

    int blockSize = VCB->sizeOfEachBlock;
    int numberOfBlocksInCurrentLoadedDirectory = (firstDEOfDirectory->size + blockSize - 1) / blockSize;

    // buffer is in units of blockSize in order to read from disk
    char * buffer = calloc(numberOfBlocksInCurrentLoadedDirectory, blockSize);
	if (buffer == NULL) {
		printf("Error with calloc.\n");
		return NULL;
	}

    // read the directory from disk
	int currentBlock = firstDEOfDirectory->location;
	int blocksRead = 0;
    //printf("createDirectoryArray: currentblock = %d, blocksRead = %d\n", currentBlock, blocksRead);
	while (currentBlock != -1) {
		LBAread(buffer + blockSize * blocksRead, 1, currentBlock);
		currentBlock = FAT[currentBlock];
		blocksRead += 1;
        //printf("createDirectoryArray: currentblock = %d, blocksRead = %d\n", currentBlock, blocksRead);
    }


    // directoryArray will be in units of sizeof(directoryEntry)
    struct directoryEntry * directoryArray = malloc(firstDEOfDirectory->size);
    if (directoryArray == NULL) {
		printf("Error with calloc for directoryArray.\n");
		return NULL;
	}
    memcpy(directoryArray, buffer, firstDEOfDirectory->size);

    free(buffer);
    buffer = NULL;

	return directoryArray;
}

// takes a pathname and logical block address (LBA) of current working directory and
// returns an instance of parsePathReturnValue with the appropriate values
struct parsePathReturnValue parsePath(const char * pathname) {
    struct parsePathReturnValue returnValue = {NULL, false, -1, false};
    struct volumeControlBlock * VCB = getVCBPointer();
    int * FAT = getFATPointer();

	// if pathname is empty
	if (strlen(pathname) == 0) {
		// printf("Path is empty.\n");
		return returnValue;
	}


    // this is an array of directory entries in the current loaded directory
	struct directoryEntry * currentLoadedDirectory = NULL;
    struct directoryEntry * newLoadedDirectory = NULL; // placeholds while current gets freed

    int LBAOfFirstBlockOfCurrentLoadedDirectory;

	// check if the path given is absolute or relative
	if (pathname[0] == '/') {
        // path is absolute

        LBAOfFirstBlockOfCurrentLoadedDirectory = VCB->startingBlockOfRootDirectory;
	} else {
        // path is relative

        LBAOfFirstBlockOfCurrentLoadedDirectory = VCB->LBAOfFirstBlockOfCurrentWorkingDirectory;
	}

    int numberOfBlocksForOneDirectoryEntry = (sizeof(directoryEntry) + VCB->sizeOfEachBlock - 1) / VCB->sizeOfEachBlock;
    char * firstDirectoryEntryBuffer = calloc(numberOfBlocksForOneDirectoryEntry, VCB->sizeOfEachBlock);
    if (firstDirectoryEntryBuffer == NULL) {
        printf("Error with calloc for firstDirectoryEntryBuffer.\n");
        return returnValue;
    }

	struct directoryEntry * firstDEOfCurrentLoadedDirectory = malloc(sizeof(directoryEntry));
    if (firstDEOfCurrentLoadedDirectory == NULL) {
        printf("Error with malloc for firstDEOfCurrentLoadedDirectory.\n");
        return returnValue;
    }

    int currentBlock = LBAOfFirstBlockOfCurrentLoadedDirectory;
    for (int i = 0; i < numberOfBlocksForOneDirectoryEntry; i++) {
        LBAread(firstDirectoryEntryBuffer + i * VCB->sizeOfEachBlock, 1, currentBlock);
        currentBlock = FAT[currentBlock];
    }

    memcpy(firstDEOfCurrentLoadedDirectory, firstDirectoryEntryBuffer, sizeof(directoryEntry));

    free(firstDirectoryEntryBuffer);
    firstDirectoryEntryBuffer = NULL;

    // create array of directory entries for current loaded directory
	currentLoadedDirectory = createDirectoryArray(firstDEOfCurrentLoadedDirectory);
    if (currentLoadedDirectory == NULL) {
        printf("Error with creating directory array.\n");
        return returnValue;
    }

	int lengthOfPathname = strlen(pathname);
    // + 1 for null terminator
    // strtok_r needs pathname to be an array in order to modify it; string literal not modifiable
    char * pathnameAsArray = malloc(sizeof(char) * (lengthOfPathname + 1));
    if (pathnameAsArray == NULL) {
        printf("parsePath: error with malloc for pathnameAsArray.\n");
        return returnValue;
    }

    pathnameAsArray[lengthOfPathname] = '\0';
    strncpy(pathnameAsArray, pathname, lengthOfPathname);
    returnValue.ptrNMinusOneDirectory = currentLoadedDirectory;

    char * savePtr, * token, * nextToken;
    const char * delimiter = "/";
    token = strtok_r(pathnameAsArray, delimiter, &savePtr);
    pathnameAsArray = NULL;

    // edge case when pathname is "/"; there is no n, and its index is 0
    if (strcmp(pathname, "/") == 0) {
        returnValue.nExists = true;
        returnValue.indexOfNDirectoryEntry = 0;
        returnValue.parsedFullPath = true;
        return returnValue;
    }

    while (token != NULL) {
        // printf("In parsePath\n");
        // printDirectory(currentLoadedDirectory);

        // find token in current directory
        int numberOfDirectoryEntriesInNewDirectory = firstDEOfCurrentLoadedDirectory->size / sizeof(directoryEntry);
        int iterator = 0;
        bool foundToken = false;
        while (iterator < numberOfDirectoryEntriesInNewDirectory) {
            // check if the directory entry is used and the token are equivalent
            if (currentLoadedDirectory[iterator].isFree == '0' && 
            strcmp(currentLoadedDirectory[iterator].name, token) == 0) {
                foundToken = true;
                break;
            }

            iterator += 1;
        }

        nextToken = strtok_r(pathnameAsArray, delimiter, &savePtr);

        // nextToken is NULL if at the ending token
        if (nextToken == NULL) {
            // indicate that the parser parsed the full path
            returnValue.parsedFullPath = true;

            // current token is the nth element; if found it, indicate it
            if (foundToken) {
                returnValue.nExists = true;
            }

            returnValue.indexOfNDirectoryEntry = iterator;
            return returnValue;
        }
        
        // token not found
        if (!foundToken) {
            return returnValue;
        }

        // ------nextToken is not NULL------

        // nextToken being not NULL means that current token must be a directory file type
        if (currentLoadedDirectory[iterator].fileType != FT_DIRECTORY) {
            return returnValue;
        }

        // load in new directory
        firstDEOfCurrentLoadedDirectory = &(currentLoadedDirectory[iterator]);
        newLoadedDirectory = createDirectoryArray(firstDEOfCurrentLoadedDirectory);
        free(currentLoadedDirectory);
        currentLoadedDirectory = newLoadedDirectory;
        returnValue.ptrNMinusOneDirectory = currentLoadedDirectory;

        token = nextToken;
    }

    return returnValue;
}

// return 1 if file, 0 if directory
int fs_typeHelper(char * name) {
    struct parsePathReturnValue ppr = parsePath(name);
    int indexOfNthElement = ppr.indexOfNDirectoryEntry;
    int returnValue = -1;
    
    // check if last token exists
    if (!ppr.nExists) {
        return (-1);
    }

    // workaround: make it compatible with these #defines and our original scheme of using char
    char fileType = ppr.ptrNMinusOneDirectory[indexOfNthElement].fileType;
    if (fileType == FT_REGFILE || fileType == 'f') {
        returnValue = 1;
    } else if (fileType == FT_DIRECTORY || fileType != 'f') {
        returnValue = 0;
    } else {
        returnValue = -1;
        printf("Error determining type\n");
    }

    free(ppr.ptrNMinusOneDirectory);
    ppr.ptrNMinusOneDirectory = NULL;

    return returnValue;
}

// routine for writing a directory into the disk
int writeDirectory(int blocksToWrite, int startingBlock, char * buffer) {
    int * FAT = getFATPointer();
    struct volumeControlBlock * VCB = getVCBPointer();
    
    int blocksWritten = 0;
    int currentWritingBlock = startingBlock;
    while (currentWritingBlock != -1) {
        int LBAwriteResult = LBAwrite(buffer + VCB->sizeOfEachBlock * blocksWritten, 1, currentWritingBlock);
        // printf("writeDirectory: wrote to block #%d, ", currentWritingBlock);
        currentWritingBlock = FAT[currentWritingBlock];
        blocksWritten += LBAwriteResult;
        // printf("written %d blocks\n", blocksWritten);
    }

    // verify the number of blocksWritten matches expectations
    if (blocksWritten == blocksToWrite) {
        return 0;
    } else { // the count is off
        return (-1);
    }
}

// for debugging purposes
void printDirectory(struct directoryEntry * directory) {
    int i = 0;
    printf("ID - NAME - TYPE - FREE - LOCATION - SIZE - AUTHOR - OWNER - TIME\n");

    while (directory[i].isFree != '\0') {
        printf("%02d - %-10s - %1c - %c - %d - %d - %s - %s - (%ld, %ld)\n", i, 
        directory[i].name,
        directory[i].fileType,
        directory[i].isFree,
        directory[i].location,
        directory[i].size,
        directory[i].author,
        directory[i].owner,
        directory[i].lastAccessedAt,
        directory[i].createdAt);

        i++;
    }
}

void print_FAT_and_VCB(bool enableFAT) {
    struct volumeControlBlock* VCB_local = getVCBPointer();
    int * FAT_local = getFATPointer();

    printf("---VCB STATUS---\n");
    printf("Vol size: %d (%d blocks, %d bytes each)\n", VCB_local->volumeSize,
														VCB_local->numberOfBlocksInVolume,
														VCB_local->sizeOfEachBlock);
 	printf("FAT regions starts from blk %d to %d (%d blocks)\n", VCB_local->firstFATBlock, 
                                                                 VCB_local->firstFATBlock + VCB_local->numberOfFATBlocks - 1,
                                                                 VCB_local->numberOfFATBlocks);
	printf("First free blk is #%d\n", VCB_local->firstFreeBlock);
 	printf("Free blocks: %d\n", VCB_local->freeBlockCount);
 	printf("Vol name is %s\n", VCB_local->volumeName);
 	printf("Magic number is %d\n", VCB_local->magicNumber);

    printf("---FAT STATUS---");

    if (!enableFAT) {
        printf("FAT print was disabled.\n");
    } else {
        for(int i = 0; i < VCB_local->numberOfBlocksInVolume / 5; i++) {
		    if (i % 8 == 0) {
             	printf("\n");
     	    }
    	    if (i % 128 == 0) {
            	printf("\n");
    	    }
		    printf("%5d ", FAT_local[i]);
 	    }
 	    printf("\n");
    }
}