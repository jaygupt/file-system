#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "fsLow.h"
#include "mfs.h"
#include "allocateAndDeallocate.h"
#include "volumeControlBlock.h"
#include "directoryEntry.h"
#include "VCBandFAT.h"

// line from Stack Overflow:
// https://stackoverflow.com/questions/3553296/sizeof-single-struct-member-in-c
#define memberSize(type, member) sizeof(((type *)0)->member)

// our magic number
const int MAGICNUMBER = 100;

int initializeFreeSpace(struct volumeControlBlock * VCB);
int initializeRootDirectory(int numberOfDirectoryEntriesInRootDirectory,
struct volumeControlBlock * VCB, int * FAT);

int initFileSystem (uint64_t numberOfBlocks, uint64_t blockSize) {
	int VCBSetResult = setVCBPointer(blockSize);
	if (VCBSetResult == 1) {
		printf("Issue with setting VCB pointer.\n");
		return (-1);
	}

	struct volumeControlBlock * VCB = getVCBPointer();

	// determine if volume needs to be initialized
	// printf("Magic number in VCB = %d\n", VCB->magicNumber);

	// see if magic number stored in VCB matches our signature
	if (VCB->magicNumber == MAGICNUMBER) {
		printf("Magic number matches. No initialization necessary.\n");
		int setFATResult = setFATPointer(); // read in FAT from disk
		if (setFATResult != 0) {
			printf("Error with reading FAT from disk.\n");
			return (-1);
		}

		// on startup, current working directory is at root
		VCB->LBAOfFirstBlockOfCurrentWorkingDirectory = VCB->startingBlockOfRootDirectory;

		return 0;
	}

	// initialize volume
	printf("Magic number didn't match! Initializing volume.\n");
	printf("Initializing File System with %ld blocks with a block size of %ld\n",
	numberOfBlocks, blockSize);

	VCB->magicNumber = MAGICNUMBER;
	VCB->volumeSize = numberOfBlocks * blockSize;
	VCB->sizeOfEachBlock = blockSize;
	VCB->numberOfBlocksInVolume = numberOfBlocks;
	char volName[sizeof(VCB->volumeName)] = "TheWalkingDeadlock";
	strncpy(VCB->volumeName, volName, strlen(volName));

	// initializeFreeSpace sets the FAT pointer and returns the first free block
	VCB->firstFreeBlock = initializeFreeSpace(VCB);

	int * FAT = getFATPointer();

	// initialize the root directory
	int numberOfDirectoryEntriesInRootDirectory = DEFAULT_SLOTS_OF_NEW_DIR;
	int startingBlockOfRootDirectory = initializeRootDirectory(
		numberOfDirectoryEntriesInRootDirectory, VCB, FAT);
	if (startingBlockOfRootDirectory == -1) {
		printf("Initialization of Root Directory wasn't successful.\n");
		return (-1);
	}
	VCB->startingBlockOfRootDirectory = startingBlockOfRootDirectory;

	VCB->LBAOfFirstBlockOfCurrentWorkingDirectory = startingBlockOfRootDirectory;

	return 0;
}

int initializeFreeSpace(struct volumeControlBlock * VCB) {
	int blockSize = VCB->sizeOfEachBlock;
	int numberOfBlocksInVolume = VCB->numberOfBlocksInVolume;

	VCB->firstFATBlock = 1; // FAT starts at block next to VCB
	// each block in volume represented as int in FAT; round up the number of blocks when dividing
	VCB->numberOfFATBlocks = (numberOfBlocksInVolume * sizeof(int) + (blockSize - 1)) / blockSize;
	// printf("# of FAT blocks: %d\n", VCB->numberOfFATBlocks);

	// +1 for VCB (ex: 3 FAT blocks -> first free block = block #4)
	int firstFreeBlock = VCB->numberOfFATBlocks + 1;

	VCB->freeBlockCount = numberOfBlocksInVolume - 1 - VCB->numberOfFATBlocks; // -1 for the VCB
	VCB->freeFCBCount = VCB->freeBlockCount; // TBD
	
	int FATInitialize = initializeFAT();
	if (FATInitialize == 1) {
		printf("Couldn't successfully initialize FAT table.\n");
		return (-1);
	}

	return firstFreeBlock;
}

int initializeRootDirectory(int numberOfDirectoryEntriesInRootDirectory,
struct volumeControlBlock * VCB, int * FAT) {
	// calculate how many blocks are needed based on number of directory entries
	int blockSize = VCB->sizeOfEachBlock;
	int sizeOfDirectoryEntry = sizeof(struct directoryEntry);
	int sizeOfDirectory = sizeOfDirectoryEntry * numberOfDirectoryEntriesInRootDirectory;
	int numberOfBlocksRequested = (sizeOfDirectory + (blockSize - 1)) / blockSize;
	int wastedSpace = (numberOfBlocksRequested * blockSize) - sizeOfDirectory;

	// ensure that the maximum number of directory entries is being fit into the blocks
	if (wastedSpace / sizeOfDirectoryEntry >= 1) {
		numberOfDirectoryEntriesInRootDirectory += wastedSpace / sizeOfDirectoryEntry;
		sizeOfDirectory = sizeOfDirectoryEntry * numberOfDirectoryEntriesInRootDirectory;
		wastedSpace = (numberOfBlocksRequested * blockSize) - sizeOfDirectory;
	}

	struct directoryEntry * arrayOfDirectoryEntries = malloc(sizeOfDirectory);
	if (arrayOfDirectoryEntries == NULL) {
		printf("Malloc failed when creating array of directory entries.\n");
		return (-1);
	}

	// allocate from free space system numberOfBlocksRequested blocks
	int currentBlock = allocate(numberOfBlocksRequested);
	if (currentBlock == -1) {
		printf("Error allocating blocks from free space.\n");
		return (-1);
	}
	int startingBlockOfRootDirectory = currentBlock;

	time_t seconds = time(NULL);
	// populate array with root directory entries
	for (int i = 0; i < numberOfDirectoryEntriesInRootDirectory; i++) {
		if (i == 0 || i == 1) {
			if (i == 0) {
				// first directory entry
				strcpy(arrayOfDirectoryEntries[i].name, ".");
			} else if (i == 1) {
				// second directory entry
				strcpy(arrayOfDirectoryEntries[i].name, "..");
			}
			arrayOfDirectoryEntries[i].isFree = '0';
			arrayOfDirectoryEntries[i].size = sizeOfDirectory;
			arrayOfDirectoryEntries[i].location = startingBlockOfRootDirectory;
			arrayOfDirectoryEntries[i].fileType = FT_DIRECTORY; // 'd' for directory

			char author[memberSize(directoryEntry, author)] = "root";
			int lengthOfAuthorSubtractOne = memberSize(directoryEntry, author) - 1;
			strncpy(arrayOfDirectoryEntries[i].author, author, lengthOfAuthorSubtractOne);
			arrayOfDirectoryEntries[i].author[lengthOfAuthorSubtractOne] = '\0';

			char owner[memberSize(directoryEntry, owner)] = "root";
			int lengthOfOwnerSubtractOne = memberSize(directoryEntry, owner) - 1;
			strncpy(arrayOfDirectoryEntries[i].owner, owner, lengthOfOwnerSubtractOne);
			arrayOfDirectoryEntries[i].owner[lengthOfOwnerSubtractOne] = '\0';
			
			arrayOfDirectoryEntries[i].lastAccessedAt = seconds;
			arrayOfDirectoryEntries[i].lastModifiedAt = seconds;
			arrayOfDirectoryEntries[i].createdAt = seconds;
		} else {
			arrayOfDirectoryEntries[i].isFree = '1'; // '1' means free state for directory entry
		}
	}

	// printf("fsInit.c, printing directory\n");
	// printDirectory(arrayOfDirectoryEntries);

	// buffer will contain directory entries and is in units of block size
	char * buffer = calloc(numberOfBlocksRequested, blockSize);
	if (buffer == NULL) {
		printf("Error with calloc.\n");
		return (-1);
	}
	memcpy(buffer, arrayOfDirectoryEntries, sizeOfDirectory);

	// write buffer (which has directory entries) to disk by traversing through allocated blocks
	for (int i = 0; i < numberOfBlocksRequested; i++) {
		int numberOfBlocksWritten = LBAwrite(buffer + blockSize * i, 1, currentBlock);
		if (numberOfBlocksWritten != 1) {
			printf("Error with LBAwrite, didn't write 1 block.\n");
			return (-1);
		}
		currentBlock = FAT[currentBlock];
	}

	// free allocated memory
	free(buffer);
	buffer = NULL;

	free(arrayOfDirectoryEntries);
	arrayOfDirectoryEntries = NULL;

	return startingBlockOfRootDirectory;
}
	
void exitFileSystem () {
	deallocateFAT();
	deallocateVCB();
	printf("System exiting\n");
}