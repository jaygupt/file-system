#include <stdlib.h>
#include <stdio.h>
#include "VCBandFAT.h"
#include "volumeControlBlock.h"
#include "fsLow.h"

struct volumeControlBlock * VCB = NULL;
int * FAT = NULL;

int setVCBPointer(int blockSize) {
    // allocate space for VCB
	VCB = malloc(blockSize);
	if (VCB == NULL) {
		printf("\nIssue with malloc.\n");
		return (-1);
	}

    // read 1 block from disk into VCB; verify read success
	int readVCBResult = LBAread(VCB, 1, 0);
	if (readVCBResult != 1) {
		printf("Number of blocks read is not 1.\n");
		return (-1);
	}

    return 0;
}

int initializeFAT() {
    int blockSize = VCB->sizeOfEachBlock;
	int numberOfBlocksInVolume = VCB->numberOfBlocksInVolume;
	int numberOfFATBlocks = VCB->numberOfFATBlocks;

	printf("FAT will take %d blocks.\n", numberOfFATBlocks);

	// prevent garbage values by using calloc
	FAT = calloc(numberOfFATBlocks, blockSize);
	if (FAT == NULL) {
		printf("Calloc failed in createFAT.\n");
		return (-1);
	}

	// ex) 3 FAT Blocks: Block 0 is VCB, Blocks 1 through 3 is FAT;
	// therefore, end block of FAT is equivalent to number of FAT blocks
    int endBlockOfFAT = numberOfFATBlocks;
    // printf("FAT region ends at block: %d \n", endBlockOfFAT);

    FAT[0] = -2; // indicate VCB at block 0

    for (int i = 1; i <= endBlockOfFAT; i++) { // mark FAT regions
        FAT[i] = -3;
    }

    for (int i = endBlockOfFAT + 1; i < numberOfBlocksInVolume; i++) { // mark free regions
        FAT[i] = i + 1; // initally, free block points to free block to the right of it
    }

    FAT[numberOfBlocksInVolume - 1] = -1; // mark end of free region;

    return 0;
}

int setFATPointer() {
    // allocate space for FAT
	FAT = calloc(VCB->numberOfFATBlocks, VCB->sizeOfEachBlock);
	if (FAT == NULL) {
		printf("\nIssue with calloc in setFATPointer.\n");
		return (-1);
	}

    int numberOfBlocksRead = LBAread(FAT, VCB->numberOfFATBlocks, VCB->firstFATBlock);
    if (numberOfBlocksRead != VCB->numberOfFATBlocks) {
		printf("FAT wasn't read successfully.\n");
		return (-1);
    }

    return 0;
}

struct volumeControlBlock * getVCBPointer() {
    return VCB;
}

int * getFATPointer() {
    return FAT;
}

int deallocateVCB() {
    // VCB must be initialized
    if (VCB == NULL) {
        return 0;
    }

    // write VCB to the disk
	int resultOfVCBWrite = LBAwrite(VCB, 1, 0);
	if (resultOfVCBWrite != 1) {
		printf("Error with writing VCB to disk.\n");
		return (-1);
	}

    free(VCB);
    VCB = NULL;

    return 0;
}

int deallocateFAT() {
    // FAT must be initialized
    if (FAT == NULL) {
        return 0;
    }

    // write FAT to the disk
	int resultOfFATWrite = LBAwrite(FAT, VCB->numberOfFATBlocks, VCB->firstFATBlock);
	if (resultOfFATWrite != VCB->numberOfFATBlocks) {
		printf("Error with writing FAT to disk.\n");
		return (-1);
	}
	
	free(FAT);
	FAT = NULL;

    return 0;
}