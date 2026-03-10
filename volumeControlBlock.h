#ifndef volumeControlBlockH
#define volumeControlBlockH

typedef struct volumeControlBlock {
    unsigned int volumeSize; // the raw size (in bytes) of the volume
    unsigned short int sizeOfEachBlock; // size of each individual block in bytes
    unsigned int numberOfBlocksInVolume; // how many blocks does the volume have
    unsigned int firstFATBlock; // first block of FAT region
    unsigned int numberOfFATBlocks; // the count of total FAT Blocks 
    unsigned int freeBlockCount; // number of blocks in the free section that can be used
    unsigned int firstFreeBlock; // which block is the head of the linked free blocks
    unsigned int freeFCBCount; // how many file control blocks are free
    unsigned int startingBlockOfRootDirectory; // tells us where root directory starts
    char volumeName[30]; // name of the volume
    short magicNumber; // unique identifier for the volume, tells if it’s our volume
    int LBAOfFirstBlockOfCurrentWorkingDirectory; // LBA of first block in current working directory
} volumeControlBlock;

#endif