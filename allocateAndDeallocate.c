#include <stdlib.h>
#include <stdio.h>

#include "VCBandFAT.h"
#include "volumeControlBlock.h"
#include "fsLow.h"

int allocate(int numberOfBlocksRequested) {
    struct volumeControlBlock * VCB = getVCBPointer();
    int * FAT = getFATPointer();

	// return an error if the caller asked for more free blocks than are available
	if (numberOfBlocksRequested > VCB->freeBlockCount) {
		printf("Not enough free blocks in the volume to satisfy requested number of blocks.\n");
		return (-1);
	}

    // change number of free blocks based on numberOfBlocksRequested being allocated
    VCB->freeBlockCount = VCB->freeBlockCount - numberOfBlocksRequested;

    // head of allocated space will be the curent head of free space
    int headOfAllocatedSpace = VCB->firstFreeBlock;
    int traverser = headOfAllocatedSpace;

    // traverse FAT
    int count = 1;

    // traverser ends while loop on last allocated block
    while (count < numberOfBlocksRequested) {
		// value of FAT[traverser] is the next block
		traverser = FAT[traverser];
		count++;
    }

    // set the new head of the free block list
    VCB->firstFreeBlock = FAT[traverser];

    // set next block of last block in allocated space to -1 to mark end of list
    FAT[traverser] = -1;

    // return head of newly allocated free blocks
    return headOfAllocatedSpace;
}

// can be used for deallocating unused blocks by changing the headOfTarget
// as it deallocates blocks from headOfTarget to last block of the file.
int deallocate(int headOfTarget) {
    struct volumeControlBlock * VCB = getVCBPointer();
    int * FAT = getFATPointer();

    // rough steps:
    // 0. store the current head of free blocks
    int currentHeadOfFreeBlks = VCB->firstFreeBlock;

    // 1. store the head of the file to be deleted
    int currentBlock = headOfTarget;

    // 2. traverse from the head of the file to its last block, 
    //    count how many block will be freed, locate the last block of the file
    int blocksFreed = 1;
    while(FAT[currentBlock] != -1) {
        currentBlock = FAT[currentBlock];
        blocksFreed++;
    }

    // 3. change the -1 in the last block of the file to the current head of free blocks [in FAT]
    FAT[currentBlock] = currentHeadOfFreeBlks;

    // 4. change the current head of free blocks to the head of the file to be deleted [in VCB]
    VCB->firstFreeBlock = headOfTarget;

    // 5. update number of free blocks (add no. of blocks freed) [in VCB]
    VCB->freeBlockCount += blocksFreed;

    // P.S.: The caller has to write the dirtied FAT and VCB to the disk.

    // example:
    // idx | 0  1  2 3 4 5 6  7 8 9
    // ent | -2 -3 3 4 5 6 -1 8 9 -1
    // current head of free space: 7

    // head of file to be deleted: 2
    // set idx 6 (tail of file to be deleted) to 7
    // set new head of free space to 2

    // idx | 0  1  2 3 4 5 6  7 8 9
    // ent | -2 -3 3 4 5 6 7  8 9 -1
    // current head of free space: 2

    // blocks freed: 5 (blks #2, 3, 4, 5, 6) 

    return blocksFreed; // caller can use this info to update the DE of the file/dir extended
}

int extend(int headOfTarget, int numberOfBlocksRequested) {
    struct volumeControlBlock * VCB = getVCBPointer();
    int * FAT = getFATPointer();

    // idea: allocate() new space first, then link the ending block of the extending file to the newly
    // allocated space
    
    // example:
    // idx | 0  1  2 3 4  5 6  7 8 9
    // ent | -2 -3 3 4 -1 6 7  8 9 -1
    // extend 4 blocks for file A that starts at block 2
    // printf("extend: request - extend %d blocks for file/dir starting at block #%d\n", 
    //         numberOfBlocksRequested, headOfTarget);
    
    // allocate 4 blocks first
    // idx | 0  1  2 3 4  5 6  7 8  9
    // ent | -2 -3 3 4 -1 6 7  8 -1 -1
    // allocated blocks #5 ~ #8
    // head of allocated space: block #5
    int headOfAllocatedSpace = allocate(numberOfBlocksRequested);

    // traverse from head of the file (headOfTarget) to the ending block of it
    // replace the -1 with the head of the newly allocate()d space
    // idx | 0  1  2 3 4 5 6  7 8  9
    // ent | -2 -3 3 4 5 6 7  8 -1 -1
    int currentBlock = headOfTarget;
    while(FAT[currentBlock] != -1) {
        currentBlock = FAT[currentBlock];
    }
    FAT[currentBlock] = headOfAllocatedSpace;

    return numberOfBlocksRequested; // caller can use this info to update the DE of the file/dir extended
}

int b_truncate(int lastBlockOfUsedSpace) {
    struct volumeControlBlock * VCB = getVCBPointer();
    int * FAT = getFATPointer();
    // we still need this method since deallocate doesn't mark the new ending block of the file as -1

    // example:
    // idx | 0  1  2 3 4 5 6  7 8 9
    // ent | -2 -3 3 4 5 6 7 -1 9 -1
    // suppose the actual span of the file are blocks 2~4, but now blocks 2~7 are allocated to it
    // we want to truncate() from block #4

    // 1. deallocate from the next block of block #4, which is block #5
    // after deallocating, block #5~7 would be released
    // idx | 0  1  2 3 4 5 6 7 8 9
    // ent | -2 -3 3 4 5 6 7 8 9 -1

    // 2. mark block #4 (the actual ending block of the file) as -1
    // idx | 0  1  2 3 4  5 6  7 8 9
    // ent | -2 -3 3 4 -1 6 7  8 9 -1

    // step 1: deallocate from the next block of lastBlockOfUsedSpace
    int lastBlock = FAT[lastBlockOfUsedSpace];
    int blocksDeallocated = deallocate(lastBlock);

    // step 2: mark the lastBlockOfUsedSpace as -1
    FAT[lastBlockOfUsedSpace] = -1;

    return blocksDeallocated; // caller can use this info to update the DE of the file/dir truncated
}