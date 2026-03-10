#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>			// for malloc
#include <string.h>			// for memcpy
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include "b_io.h"

#include "directoryEntry.h"
#include "VCBandFAT.h"
#include "mfsHelperFunctions.h"
#include "mfs.h"
#include "fsLow.h"
#include "allocateAndDeallocate.h"
#include "time.h"

#include "fsLow.h"

#define MAXFCBS 20
#define B_CHUNK_SIZE 512

#define DEFAULT_BLOCKS_FOR_FILE 10

typedef struct b_fcb
	{
	char * buf;		//holds the open file buffer
	int index;		//holds the current position in the buffer
	int buflen;		//holds how many valid bytes are in the buffer

	int flags;

	// not sure if we need these
	int blocksRead;
	int blocksWritten;


	struct directoryEntry* parentDir; // parent dir of the processing file, similar to fileInfo* fi in asgmt 5.
	int indexInParentDirectory;

	int currentBlock;
	int readWriteAbsolutePointer;

	int blocksAllocatedToFile;

	} b_fcb;
	
b_fcb fcbArray[MAXFCBS];

int startup = 0;	//Indicates that this has not been initialized

//Method to initialize our file system
void b_init ()
	{
	//init fcbArray to all free
	for (int i = 0; i < MAXFCBS; i++)
		{
		fcbArray[i].buf = NULL; //indicates a free fcbArray
		}
		
	startup = 1;
	}

int getNumberOfBlocksUsedByFile(int fileSize, int blockSize) {
	return (fileSize + blockSize - 1) / blockSize;
}

//Method to get a free FCB element
b_io_fd b_getFCB ()
	{
	for (int i = 0; i < MAXFCBS; i++)
		{
		if (fcbArray[i].buf == NULL)
			{
			return i;		//Not thread safe (But do not worry about it for this assignment)
			}
		}
	return (-1);  //all in use
	}
	
// Interface to open a buffered file
// Modification of interface for this assignment, flags match the Linux flags for open
// O_RDONLY, O_WRONLY, or O_RDWR

// input: filename (should be treated the same as a path)
b_io_fd b_open (char * filename, int flags)
	{
	b_io_fd returnFd;
	if (startup == 0) b_init();  // Initialize our system
	
	returnFd = b_getFCB();			// get our own file descriptor
	if (returnFd == -1) {
		printf("b_open: No more file control numberOfBlocksUsedByFile available.\n");
		return (-1);
	}	// check for error - all used FCB's

	struct parsePathReturnValue ppr = parsePath(filename);

    bool parsedFullPath = ppr.parsedFullPath;
	if (!parsedFullPath) {
		printf("b_open: invalid path.\n");
		return (-1);
	} //if not parse full path return (-1)

	bool nDoesExist = ppr.nExists;
	if (nDoesExist && ppr.ptrNMinusOneDirectory[ppr.indexOfNDirectoryEntry].fileType != 'f') {
		printf("b_open: Target is a directory, not a file\n");
		return (-1);
	}

	int fileLocation;
	int fileIndexInParent;

	if (!nDoesExist) {
		// make a new file and init a new DE if the target file does not exist and O_CREAT is set
		if ((flags & O_CREAT) > 0) {
			int numberOfDirectoryEntriesInParentDirectory = ppr.ptrNMinusOneDirectory[0].size / sizeof(struct directoryEntry);
			// printf("b_open: parent dir slots: %d\n", numberOfDirectoryEntriesInParentDirectory);

    		int newDirectoryIndex = 0;
    		bool freeSlotFound = false;
    		for (int i = 0; i < numberOfDirectoryEntriesInParentDirectory; i++) {
        		if (ppr.ptrNMinusOneDirectory[i].isFree == '1') {
            		freeSlotFound = true;
            		newDirectoryIndex = i;
            		break;
        		}
   			}

			if (!freeSlotFound) {
				printf("b_open: no more free slots in parent directory.\n");
				return (-1);
			}

			// to be used for populating the FCB
			fileIndexInParent = newDirectoryIndex;	
			
			// allocate initial space for new file and init a DE for it
			struct volumeControlBlock * vcbptr = getVCBPointer();
			int * fatptr = getFATPointer();
			int newFileLocation = allocate(DEFAULT_BLOCKS_FOR_FILE);

			int lengthOfPath = strlen(filename);
			char * pathNameToArray = malloc((lengthOfPath + 1) * sizeof(char));
			if (pathNameToArray == NULL) {
				printf("b_open: failed to acquire memory for handling pathname.\n");
				return (-1);
			}
			strncpy(pathNameToArray, filename, lengthOfPath);
			pathNameToArray[lengthOfPath] = '\0';
			if (pathNameToArray[lengthOfPath - 1] == '/') {
				pathNameToArray[lengthOfPath - 1] = '\0';
			}

			// extract the last element of pathNameToArray for the name of the new file
			const char * newFileName = strrchr(pathNameToArray, '/');
			if (newFileName == NULL) {
				newFileName = pathNameToArray;
			} else {
				newFileName = newFileName + 1;
			}

			// set the name of the new file
			int lengthOfNameSubtractOne = sizeof(ppr.ptrNMinusOneDirectory[newDirectoryIndex].name) - 1;
			strncpy(ppr.ptrNMinusOneDirectory[newDirectoryIndex].name, newFileName, lengthOfNameSubtractOne);

    		ppr.ptrNMinusOneDirectory[newDirectoryIndex].name[lengthOfNameSubtractOne] = '\0'; // null terminate last index
    		ppr.ptrNMinusOneDirectory[newDirectoryIndex].location = newFileLocation;
			fileLocation = newFileLocation;
    		ppr.ptrNMinusOneDirectory[newDirectoryIndex].fileType = 'f';
    		ppr.ptrNMinusOneDirectory[newDirectoryIndex].size = 0;

    		char author[memberSize(directoryEntry, author)] = "user";
    		int lengthOfAuthorSubtractOne = sizeof(ppr.ptrNMinusOneDirectory[newDirectoryIndex].author) - 1;
    		strncpy(ppr.ptrNMinusOneDirectory[newDirectoryIndex].author, author, lengthOfAuthorSubtractOne);
   			ppr.ptrNMinusOneDirectory[newDirectoryIndex].author[lengthOfAuthorSubtractOne] = '\0';

    		int lengthOfOwnerSubtractOne = sizeof(ppr.ptrNMinusOneDirectory[newDirectoryIndex].owner) - 1;
    		strncpy(ppr.ptrNMinusOneDirectory[newDirectoryIndex].owner, author, lengthOfOwnerSubtractOne);
    		ppr.ptrNMinusOneDirectory[newDirectoryIndex].owner[lengthOfOwnerSubtractOne] = '\0';
    
			time_t currentTime = time(NULL);

    		ppr.ptrNMinusOneDirectory[newDirectoryIndex].lastAccessedAt = currentTime;
    		ppr.ptrNMinusOneDirectory[newDirectoryIndex].lastModifiedAt = currentTime;
    		ppr.ptrNMinusOneDirectory[newDirectoryIndex].createdAt = currentTime;
    		ppr.ptrNMinusOneDirectory[newDirectoryIndex].isFree = '0';

			free(pathNameToArray);
			pathNameToArray == NULL;
		} else { 
			// if O_CREAT is not set, simply complain
			printf("b_open: Target file does not exist.\n");
			return (-1);
		}
	} else {
		// use the reference to the loaded parent dir and the index
		// to populate the FCB
		fileLocation = ppr.ptrNMinusOneDirectory[ppr.indexOfNDirectoryEntry].location;
		fileIndexInParent = ppr.indexOfNDirectoryEntry;
	}

	// init fcb fields
	fcbArray[returnFd].buf = malloc(B_CHUNK_SIZE);
	if (fcbArray[returnFd].buf == NULL) {
		printf("b_open: buffer is NULL.\n");
		return (-1);
	}
	fcbArray[returnFd].index = 0;
	fcbArray[returnFd].buflen = 0;
	fcbArray[returnFd].flags = flags;
	fcbArray[returnFd].currentBlock = fileLocation;
	fcbArray[returnFd].parentDir = ppr.ptrNMinusOneDirectory;
	fcbArray[returnFd].indexInParentDirectory = fileIndexInParent;
	fcbArray[returnFd].readWriteAbsolutePointer = 0;

	// if truncate flag set and access mode allows writing, truncate file to length 0
	if (((flags & O_RDWR) > 0 || (flags & O_WRONLY) > 0) && (flags & O_TRUNC) > 0) {
		ppr.ptrNMinusOneDirectory[fileIndexInParent].size = 0;
	}

	// do a little probing in the FAT to get the number of numberOfBlocksUsedByFile allocated to the file
	// since size does not reflect this for new files created by touch()
	// start traversing from the head of this file
	int * FAT = getFATPointer();
	int currentBlock = fileLocation;
	int blocksCount = 1;
	while (FAT[currentBlock] != -1) {
		currentBlock = FAT[currentBlock];
		blocksCount++;
	}

	fcbArray[returnFd].blocksAllocatedToFile = blocksCount;

	// printDirectory(ppr.ptrNMinusOneDirectory);
	
	return returnFd;
}

// Interface to seek function	
int b_seek (b_io_fd fd, off_t offset, int whence)
	{
	if (startup == 0) b_init();  //Initialize our system

	// check that fd is between 0 and (MAXFCBS-1)
	if ((fd < 0) || (fd >= MAXFCBS))
		{
		return (-1); 					//invalid file descriptor
		}
	int fileSize = fcbArray[fd].parentDir[fcbArray[fd].indexInParentDirectory].size;

	int targetOffset = offset;
	// printf("b_seek: request = seek to position %d\n", targetOffset);

	int indexOfFileDEInParentDir = fcbArray[fd].indexInParentDirectory;

	// it's basically modifying the FCB's currentBlock and index (in the file's buffer) and the buffer content
	// read/write should not know anything about seek
	
	// idea on how to test it: modify the cat command to let it trigger b_seek
	
	// whence: it's like flags specifying which mode should this function do
	// from linux man page:

	   /* SEEK_SET
        The file offset is set to offset bytes. */
		
		if (whence == SEEK_SET) {
			targetOffset = offset;
		}

    	/* SEEK_CUR
        The file offset is set to its current location plus offset bytes.
		(thought: use readWriteAbsolutePointer for our current location (bytes) in the file) */

		else if (whence == SEEK_CUR) {
			targetOffset = fcbArray[fd].readWriteAbsolutePointer + offset;
		}

        /* SEEK_END
        The file offset is set to the size of the file plus offset bytes.
		(what about just the size of the file? linux man says seek should not extend the file's size)  */

		else if (whence = SEEK_END) {
			targetOffset = fcbArray[fd].parentDir[indexOfFileDEInParentDir].size;
		}
		

		////We traverse from the beginning of the file.
		/* steps:
		0. take in the FAT and VCB (with getFATPointer() and getFCBPointer()), read the blockSize from VCB */
		   
		struct volumeControlBlock * VCB = getVCBPointer();
    	int * FAT = getFATPointer();
    	int blockSize = VCB->sizeOfEachBlock;

		/* 1. get the raw file size from the FCB (fcbArray[fd].parentDir[fcbArray[fd].indexInParent]->size)
		   if offset > raw file size, return an error + quit */
		   
		int rawFileSize = fcbArray[fd].parentDir[indexOfFileDEInParentDir].size;
		if (targetOffset > rawFileSize) {
			printf("b_seek: offset (%d) is out of bounds! (file size: %d)\n", targetOffset, rawFileSize);
			return (-1);		
		}
		
		/* 2. convert target offset -> which block in the file + offset within block
		   example: block size: 512, file size: 1124 (2 full 512B numberOfBlocksUsedByFile + 1 block with 100B)
		   target_offset: 1000 -> block #2 of file (1000/512 = 1, traverse 1 block), offset 488 (1000%512)
		   consider the FAT:
		   idx | 0  1  2 3 4  5 6 7 8
		   ent | -2 -3 3 4 -1 6 7 8 -1
		   that brings the caller to block 4 and set the file buffer's offset to 488
		   conclusion: traverse (offset / blockSize) numberOfBlocksUsedByFile, offset = (offset % blockSize) */

		/* 3. start traversing from the head of this file. */
		fcbArray[fd].readWriteAbsolutePointer = targetOffset;
		int blockToTraverse = targetOffset / blockSize;
		int currentBlock = fcbArray[fd].parentDir[indexOfFileDEInParentDir].location;
		for (int i = 0; i < blockToTraverse; i++) {
			currentBlock = FAT[currentBlock];
		}
		int offsetInBuffer = targetOffset % blockSize;
		
		/* 4. modify the FCB */
		fcbArray[fd].currentBlock = currentBlock;
		fcbArray[fd].index = offsetInBuffer;
		fcbArray[fd].buflen = B_CHUNK_SIZE - offsetInBuffer;
		// LBARead() currentBlock into file's buffer
		LBAread(fcbArray[fd].buf, 1, fcbArray[fd].currentBlock);

		/* 5. return offset */	
		return targetOffset;
	}


// Interface to write function
int b_write (b_io_fd fd, char * buffer, int count)
	{
	if (startup == 0) b_init();  //Initialize our system

	// check that fd is between 0 and (MAXFCBS-1)
	if ((fd < 0) || (fd >= MAXFCBS))
		{
		return (-1); 					//invalid file descriptor
		}

	// check if write flags are present (O_WRONLY, or O_RDWR); if not, error
	if ((fcbArray[fd].flags & O_WRONLY) == 0 && (fcbArray[fd].flags & O_RDWR) == 0) {
		printf("b_write: error with writing when write only or read-write flag not set.\n");
		return (-1);
	}
	
	// get VCB & FAT
	struct volumeControlBlock * VCB = getVCBPointer();
    int * FAT = getFATPointer();
	
	// get block size from VCB
	int blockSize = VCB->sizeOfEachBlock;

	// check if file needs to be extended more numberOfBlocksUsedByFile
	int fileSize = fcbArray[fd].parentDir[fcbArray[fd].indexInParentDirectory].size;
	int totalCapacity = fcbArray[fd].blocksAllocatedToFile * blockSize;
	int currentNumberOfBlocksUsedByFile = (fileSize + blockSize - 1) / blockSize;

	// if the read/write pointer + the count is greater than capacity, extend the file to accomodate
	if (fcbArray[fd].readWriteAbsolutePointer + count > totalCapacity) {
		// calculate number of bytes overflowed on current capacity
		int spaceInBytesNeeded = count - (totalCapacity - fcbArray[fd].readWriteAbsolutePointer);

		int numberOfBlocksNeeded = (spaceInBytesNeeded + blockSize - 1) / blockSize;

		int numberOfBlocksExtended = extend(fcbArray[fd].parentDir[fcbArray[fd].indexInParentDirectory].location,
		numberOfBlocksNeeded);

		fcbArray[fd].blocksAllocatedToFile += numberOfBlocksNeeded;
	}

	// update fileSize only if there is an overflow over current size
	if ((fcbArray[fd].readWriteAbsolutePointer + count) > fcbArray[fd].parentDir[fcbArray[fd].indexInParentDirectory].size) {
		fcbArray[fd].parentDir[fcbArray[fd].indexInParentDirectory].size += 
		count - (fcbArray[fd].parentDir[fcbArray[fd].indexInParentDirectory].size - fcbArray[fd].readWriteAbsolutePointer);
	}

	// tracks client's buffer index
	int clientBufferPosition = 0;
	
	// part 1
	int numberOfPartOneBytesToWrite = 0;
	if (fcbArray[fd].index == 0) {
		// at start of buffer
		if (count >= blockSize) {
			// ensure direct copy occurs
			numberOfPartOneBytesToWrite = 0;
		} else {
			// the whole request can be written into the current block
			numberOfPartOneBytesToWrite = count;
		}
	} else {
		// index is somewhere in the buffer
		int numberOfUnusedBytesInCurrentBlock = blockSize - fcbArray[fd].index;
		if (count <= numberOfUnusedBytesInCurrentBlock) {
			// the whole request can be written into the current block
			numberOfPartOneBytesToWrite = count;
		} else {
			// whole request can't be satisfied by just the current block;
			// write in what space is left
			numberOfPartOneBytesToWrite = numberOfUnusedBytesInCurrentBlock;
		}
	}

	// part 2: number of numberOfBlocksUsedByFile to directly write to
	int numberOfBlocksForDirectWrite = (count - numberOfPartOneBytesToWrite) / blockSize;
	// part 3: number of bytes to write to a new block
	int numberOfBytesToWriteInNewBlock = (count - numberOfPartOneBytesToWrite) % blockSize;

	// Part 1: write to the current block if there is space and direct copy isn't immediately possible
	if (numberOfPartOneBytesToWrite > 0) { 
		// load the current block into memory
		char * currentBlockBuffer = calloc(1, blockSize);
		if (currentBlockBuffer == NULL) {
			printf("b_write: error with calloc for currentBlockBuffer.\n");
			return (-1);
		}

		LBAread(currentBlockBuffer, 1, fcbArray[fd].currentBlock);

		memcpy(currentBlockBuffer + fcbArray[fd].index, buffer + clientBufferPosition, numberOfPartOneBytesToWrite);

		// write this updated buffer to current block
		LBAwrite(currentBlockBuffer, 1, fcbArray[fd].currentBlock);

		// update index in block buffer and client buffer position
		fcbArray[fd].index += numberOfPartOneBytesToWrite;
		clientBufferPosition += numberOfPartOneBytesToWrite;

		free(currentBlockBuffer);
		currentBlockBuffer = NULL;
	}

	// Part 2: without the use of a buffer, directly write the text to the volume's blocks
	if (numberOfBlocksForDirectWrite > 0) {
		// if index is at the end of a block, reset it to the 0th index
		// and go to the next block
		if (fcbArray[fd].index == blockSize) {
			fcbArray[fd].index = 0;
			fcbArray[fd].currentBlock = FAT[fcbArray[fd].currentBlock];
		}

		for (int i = 0; i < numberOfBlocksForDirectWrite; i++) {
			LBAwrite(buffer + clientBufferPosition, 1, fcbArray[fd].currentBlock);
			fcbArray[fd].currentBlock = FAT[fcbArray[fd].currentBlock];
			clientBufferPosition += blockSize;
		}
	}

	// Part 3: write into a new block
	if (numberOfBytesToWriteInNewBlock > 0) {
		// load the current block into memory
		char * currentBlockBuffer = calloc(1, blockSize);
		if (currentBlockBuffer == NULL) {
			printf("b_write: error with calloc for currentBlockBuffer.\n");
			return (-1);
		}

		// go to next block if index is at the end
		if (fcbArray[fd].index == blockSize) {
			fcbArray[fd].index = 0;
			fcbArray[fd].currentBlock = FAT[fcbArray[fd].currentBlock];
		}

		LBAread(currentBlockBuffer, 1, fcbArray[fd].currentBlock);

		memcpy(currentBlockBuffer, buffer + clientBufferPosition, numberOfBytesToWriteInNewBlock);
		clientBufferPosition += numberOfBytesToWriteInNewBlock;
		fcbArray[fd].index = numberOfBytesToWriteInNewBlock;

		LBAwrite(currentBlockBuffer, 1, fcbArray[fd].currentBlock);

		free(currentBlockBuffer);
		currentBlockBuffer = NULL;
	}

	fcbArray[fd].readWriteAbsolutePointer += count;

	// update last modified at in DE
	time_t currentTime = time(NULL);
	fcbArray[fd].parentDir[fcbArray[fd].indexInParentDirectory].lastModifiedAt = currentTime;

	return count;
}

// Interface to read a buffer

// Filling the callers request is broken into three parts
// Part 1 is what can be filled from the current buffer, which may or may not be enough
// Part 2 is after using what was left in our buffer there is still 1 or more block
//        size chunks needed to fill the callers request.  This represents the number of
//        bytes in multiples of the blocksize.
// Part 3 is a value less than blocksize which is what remains to copy to the callers buffer
//        after fulfilling part 1 and part 2.  This would always be filled from a refill 
//        of our buffer.
//  +-------------+------------------------------------------------+--------+
//  |             |                                                |        |
//  | filled from |  filled direct in multiples of the block size  | filled |
//  | existing    |                                                | from   |
//  | buffer      |                                                |refilled|
//  |             |                                                | buffer |
//  |             |                                                |        |
//  | Part1       |  Part 2                                        | Part3  |
//  +-------------+------------------------------------------------+--------+
int b_read (b_io_fd fd, char * buffer, int count)
	{

	if (startup == 0) b_init();  //Initialize our system

	// check that fd is between 0 and (MAXFCBS-1)
	if ((fd < 0) || (fd >= MAXFCBS))
		{
		return (-1); 					//invalid file descriptor
		}

	struct volumeControlBlock * VCB = getVCBPointer();
	int * FAT = getFATPointer();
	int blockSize = VCB->sizeOfEachBlock;

	// check if flags are appropriately set
	if (fcbArray[fd].flags != 0) {
		if ((fcbArray[fd].flags & O_RDWR) == 0) { // if it's not an RDWR flag
			printf("b_read: flags is not O_RDONLY || O_RDWR\n");
			return (-1);
		}
	}

	int fileSize = fcbArray[fd].parentDir[fcbArray[fd].indexInParentDirectory].size;
	int readWriteAbsolutePointer = fcbArray[fd].readWriteAbsolutePointer;

	// modify count if it is too large for the file to accomodate given size of file
	if (readWriteAbsolutePointer + count > fileSize) {
		count = fileSize - readWriteAbsolutePointer;
	}

	int numberOfPartOneBytesToRead = 0;
	if (fcbArray[fd].index == 0) {
		// at start of buffer

		if (count >= blockSize) {
			// do direct copy first

			numberOfPartOneBytesToRead = 0;
		} else {
			numberOfPartOneBytesToRead = count;
		}
	} else {
		// somewhere in buffer

		// determine number of bytes in current block
		int numberOfBytesInCurrentBlock = 0;
		if (FAT[fcbArray[fd].currentBlock] == -1) {
			// at last block

			int numberOfBlocksInLastBlock = (fileSize + blockSize - 1) / blockSize;
			numberOfBytesInCurrentBlock = fileSize - (numberOfBlocksInLastBlock - 1) * blockSize;
		} else {
			// not at last block; current block has blockSize bytes

			numberOfBytesInCurrentBlock = blockSize;
		}

		int numberOfUnreadBytesInBlock = numberOfBytesInCurrentBlock - fcbArray[fd].index;

		if (count <= numberOfUnreadBytesInBlock) {
			numberOfPartOneBytesToRead = count;
		} else {
			numberOfPartOneBytesToRead = numberOfUnreadBytesInBlock;
		}
	}
	int numberOfBlocksForDirectRead = (count - numberOfPartOneBytesToRead) / blockSize;
	int numberOfBytesToReadFromNewBlock = (count - numberOfPartOneBytesToRead) % blockSize;

	int clientBufferPosition = 0;

	// Part 1
	if (numberOfPartOneBytesToRead > 0) {
		LBAread(fcbArray[fd].buf, 1, fcbArray[fd].currentBlock);
		memcpy(buffer + clientBufferPosition,
		fcbArray[fd].buf + fcbArray[fd].index, numberOfPartOneBytesToRead);
		clientBufferPosition += numberOfPartOneBytesToRead;
		fcbArray[fd].index += numberOfPartOneBytesToRead;
	}

	// Part 2
	if (numberOfBlocksForDirectRead > 0) {
		// if index at end of block, go to next block and reset index
		if (fcbArray[fd].index == blockSize) {
			fcbArray[fd].currentBlock = FAT[fcbArray[fd].currentBlock];
			fcbArray[fd].index = 0;
		}

		for (int i = 0; i < numberOfBlocksForDirectRead; i++) {
			LBAread(buffer + clientBufferPosition, 1, fcbArray[fd].currentBlock);
			fcbArray[fd].currentBlock = FAT[fcbArray[fd].currentBlock];
			clientBufferPosition += blockSize;
		}
	}

	// Part 3
	if (numberOfBytesToReadFromNewBlock > 0) {
		if (fcbArray[fd].index == blockSize) {
			fcbArray[fd].currentBlock = FAT[fcbArray[fd].currentBlock];
			fcbArray[fd].index = 0;
		}

		LBAread(fcbArray[fd].buf, 1, fcbArray[fd].currentBlock);

		memcpy(buffer + clientBufferPosition, fcbArray[fd].buf + fcbArray[fd].index,
		numberOfBytesToReadFromNewBlock);
		clientBufferPosition += numberOfBytesToReadFromNewBlock;
		fcbArray[fd].index += numberOfBytesToReadFromNewBlock;
	}

	fcbArray[fd].readWriteAbsolutePointer += count;

	// add 1 to account for the null terminator added
	return count;
}
	
// Interface to Close the file	
int b_close (b_io_fd fd) {
	time_t currentTime = time(NULL);
	fcbArray[fd].parentDir[fcbArray[fd].indexInParentDirectory].lastAccessedAt = currentTime;
	if (fcbArray[fd].flags && O_WRONLY > 0 || fcbArray[fd].flags && O_RDWR > 0) {
		fcbArray[fd].parentDir[fcbArray[fd].indexInParentDirectory].lastModifiedAt = currentTime;
	}

	// writing changed parent dir back to the disk
	int rawParentDirSize = fcbArray[fd].parentDir[0].size;

	struct volumeControlBlock * VCB = getVCBPointer();
	int blockSize = VCB->sizeOfEachBlock;

	int blocksTakenByParentDir = (rawParentDirSize + (blockSize - 1)) / blockSize;
	// printf("b_close: parent dir takes %d blocks\n", blocksTakenByParentDir);

	char * tempBuffer = calloc(blocksTakenByParentDir, blockSize);
	if (tempBuffer == NULL) {
		printf("b_close: error with calloc");
		return -1;
	}
	memcpy(tempBuffer, fcbArray[fd].parentDir, blocksTakenByParentDir * blockSize);

	writeDirectory(blocksTakenByParentDir, fcbArray[fd].parentDir[0].location, tempBuffer);
	free(tempBuffer);
	tempBuffer = NULL;

	// printf("IN CLOSE\n");
	// printDirectory(fcbArray[fd].parentDir);

	free(fcbArray[fd].parentDir);
	fcbArray[fd].parentDir = NULL;

	free(fcbArray[fd].buf);
	fcbArray[fd].buf = NULL;

	return 0;
}
