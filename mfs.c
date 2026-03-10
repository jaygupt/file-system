#include <stdbool.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "mfs.h"
#include "mfsHelperFunctions.h"
#include "volumeControlBlock.h"
#include "directoryEntry.h"
#include "VCBandFAT.h"
#include "fsLow.h"
#include "allocateAndDeallocate.h"

char currentWorkingDirectory[CURRENT_WORKING_DIRECTORY_MAX_LENGTH] = "";
char tempCWD[CURRENT_WORKING_DIRECTORY_MAX_LENGTH] = "";

int fs_mkdir(const char * pathname, mode_t mode) {    
    struct volumeControlBlock * VCB = getVCBPointer();
    int * FAT = getFATPointer();
    int blockSize = VCB->sizeOfEachBlock;

    // steps:
    // 2. if I found a free slot, allocate memory for a 10-slot directory.
    // 3. allocate() blocks to store this 10-slot directory (and get the starting block number so I can put in
    // the . entry in the new directory)
    // VCB and FAT should have been changed by allocate() by this point
    // 3.5. add the new directory into the parent directory.
    // 4. initialize the DEs incl. the ./.. (note: ./.. should be marked as USED)
    // 5. write the new directory into the disk. Start from the starting block returned by allocate()
    // write it block by block until we reach a -1 (EOF)
    // 6. Write the changed parent directory to disk

    struct parsePathReturnValue parsePathResult = parsePath(pathname);
    struct directoryEntry * parentDirectory = parsePathResult.ptrNMinusOneDirectory;
    bool nDoesExist = parsePathResult.nExists;
    int indexOfNthElement = parsePathResult.indexOfNDirectoryEntry;
    bool parsedFullPath = parsePathResult.parsedFullPath;

    // check if parsePath was able to parse the full path
    if (!parsedFullPath) {
        printf("fs_mkdir: pathname is invalid (unable to parse the full path).\n");
        return (-1);
    }
    
    // fail if directory already exists
    if (nDoesExist) {
        printf("fs_mkdir: entity %s already exists.\n", pathname);
        return (-1);
    }

    // printDirectory(parentDirectory);

    // find the first free slot in the loaded directory
    int numberOfDirectoryEntriesInParentDirectory = parentDirectory[0].size / sizeof(struct directoryEntry);
    int newDirectoryIndex = 0;
    bool freeSlotFound = false;
    for (int i = 0; i < numberOfDirectoryEntriesInParentDirectory; i++) {
        if (parentDirectory[i].isFree == '1') {
            freeSlotFound = true;
            newDirectoryIndex = i;
            break;
        }
    }

    // TODO: extend directory in case of no more free slots (good to have)
    if (!freeSlotFound) {
        printf("fs_mkdir: no more free slots in parent directory.\n");
        return (-1);
    }

    int lengthOfPathname = strlen(pathname);

    // convert pathname to array in order to remove '/' character in last index (if it exists),
    // and to extract name of new directory
    // + 1 for null terminator
    char * pathnameAsArray = malloc((lengthOfPathname + 1) * sizeof(char));
    if (pathnameAsArray == NULL) {
        printf("Error with malloc for pathname array.\n");
        return (-1);
    }
    strncpy(pathnameAsArray, pathname, lengthOfPathname);
    pathnameAsArray[lengthOfPathname] = '\0';
    if (pathnameAsArray[lengthOfPathname - 1] == '/') {
        pathnameAsArray[lengthOfPathname - 1] = '\0';
    }

    // extract the last element of pathnameAsArray to use as the name for the new directory
    const char * newDirectoryName = strrchr(pathnameAsArray, '/');
    if (newDirectoryName == NULL) { // no '/' found in pathnameAsArray
        newDirectoryName = pathnameAsArray; // set name directly to the pathname
    } else {
        // + 1 to start pointer at the character after the last '/'
        newDirectoryName = newDirectoryName + 1;
    }

    int numberOfBlocksInParentDirectory = (parentDirectory[0].size + blockSize - 1) / blockSize;
    int locationOfParentDirectory = parentDirectory[0].location;
    int directoryEntrySize = sizeof(struct directoryEntry);
    int numberOfDirectoryEntriesInNewDirectory = DEFAULT_SLOTS_OF_NEW_DIR;
    int directorySize = directoryEntrySize * numberOfDirectoryEntriesInNewDirectory;
    int blocksRequired = (directorySize + (blockSize - 1)) / blockSize;
    int wastedSpace = (blocksRequired * blockSize) - directorySize;

    // see if we can fit more DEs in space allocated
    if (wastedSpace >= directoryEntrySize) {
        numberOfDirectoryEntriesInNewDirectory += wastedSpace / directoryEntrySize;
        directorySize = directoryEntrySize * numberOfDirectoryEntriesInNewDirectory;
    }

    // new directory is an array of directory entries
    struct directoryEntry * newDirectory = calloc(blocksRequired, blockSize);
    if (newDirectory == NULL) {
        printf("Error with malloc for newDirectory in mkdir.\n");
        return (-1);
    }

    // allocate() blocks to store the new directory
    // printf("fs_mkdir: allocate %d blocks for the new directory.\n", blocksRequired);
    // printf("fs_mkdir: initializing %d entries for new directory.\n", numberOfDirectoryEntriesInNewDirectory);
    int firstBlockOfNewDirectory = allocate(blocksRequired);
    if (firstBlockOfNewDirectory <= 0) { // no more free block in volume
        printf("fs_mkdir: Volume ran out of space!\n");
        return (-1);
    }
    
    // add the new directory's record to the parent directory
    time_t currentTime = time(NULL);

    // Step 4: Initialize the DEs (note: ./ and ../ should be marked as USED)
    
    // iterate through each directory entry in this new directory
    for (int i = 0; i < numberOfDirectoryEntriesInNewDirectory; i++) {
        if (i == 0 || i == 1) { // for . and ..
            if (i == 0) { // first DE (.)
                strcpy(newDirectory[i].name, ".");
                newDirectory[i].location = firstBlockOfNewDirectory;
                newDirectory[i].size = directorySize;
            } else if (i == 1) { // second DE (..)
                strcpy(newDirectory[i].name, "..");
                newDirectory[i].location = locationOfParentDirectory;
                newDirectory[i].size = parentDirectory[0].size;
            }

            // for debug purposes: if the user enters '1' as the mode
            // mark the filetype as 'f' so we're creating this directory as a
            // "fake file". This is for testing delete()

            // revert the if-else statement to this single line:
            // newDirectory[i].fileType = 'd';

            if (mode == 1) {
                newDirectory[i].fileType = FT_REGFILE;
            } else {
                newDirectory[i].fileType = FT_DIRECTORY;
            }
                      
            char author[memberSize(directoryEntry, author)] = "user";

            strncpy(newDirectory[i].author, author, sizeof(newDirectory[i].author) - 1);
            newDirectory[i].author[sizeof(newDirectory[i].author) - 1] = '\0';

            strncpy(newDirectory[i].owner, author, sizeof(newDirectory[i].owner) - 1);
            newDirectory[i].owner[sizeof(newDirectory[i].owner) - 1] = '\0';

            newDirectory[i].lastAccessedAt = currentTime;
            newDirectory[i].lastModifiedAt = currentTime;
            newDirectory[i].createdAt = currentTime;
            newDirectory[i].isFree = '0';
        } else {
            newDirectory[i].size = 0;
            newDirectory[i].isFree = '1';
        }
    }

    // set directory entry of this new directory in the parent directory
    int lengthOfNameSubtractOne = sizeof(parentDirectory[newDirectoryIndex].name) - 1;
    strncpy(parentDirectory[newDirectoryIndex].name, newDirectoryName, lengthOfNameSubtractOne);
    parentDirectory[newDirectoryIndex].name[lengthOfNameSubtractOne] = '\0'; // null terminate last index
    parentDirectory[newDirectoryIndex].location = firstBlockOfNewDirectory;
    parentDirectory[newDirectoryIndex].fileType = newDirectory[0].fileType;
    parentDirectory[newDirectoryIndex].size = newDirectory[0].size;

    char author[memberSize(directoryEntry, author)] = "user";
    int lengthOfAuthorSubtractOne = sizeof(parentDirectory[newDirectoryIndex].author) - 1;
    strncpy(parentDirectory[newDirectoryIndex].author, author, lengthOfAuthorSubtractOne);
    parentDirectory[newDirectoryIndex].author[lengthOfAuthorSubtractOne] = '\0';

    int lengthOfOwnerSubtractOne = sizeof(parentDirectory[newDirectoryIndex].owner) - 1;
    strncpy(parentDirectory[newDirectoryIndex].owner, author, lengthOfOwnerSubtractOne);
    parentDirectory[newDirectoryIndex].owner[lengthOfOwnerSubtractOne] = '\0';
    
    parentDirectory[newDirectoryIndex].lastAccessedAt = newDirectory[0].lastAccessedAt;
    parentDirectory[newDirectoryIndex].lastModifiedAt = newDirectory[0].lastModifiedAt;
    parentDirectory[newDirectoryIndex].createdAt = newDirectory[0].createdAt;
    parentDirectory[newDirectoryIndex].isFree = newDirectory[0].isFree;

    // Step 5. Write this new directory to disk
    char * newDirectoryBuffer = calloc(blocksRequired, blockSize);
    if (newDirectoryBuffer == NULL) {
        printf("calloc failed when creating newDirectoryBuffer.\n");
        return (-1);
    }
    memcpy(newDirectoryBuffer, newDirectory, blocksRequired * blockSize);

    int writeDirectoryReturnValue = writeDirectory(blocksRequired, firstBlockOfNewDirectory, newDirectoryBuffer);
    free(newDirectoryBuffer);
    newDirectoryBuffer = NULL;

    // Step 6. Write the changed parent directory to disk
    char * parentDirectoryBuffer = calloc(numberOfBlocksInParentDirectory, blockSize);
    if (parentDirectoryBuffer == NULL) {
        printf("calloc failed for parentDirectoryBuffer.\n");
        return (-1);
    }
    memcpy(parentDirectoryBuffer, parentDirectory, numberOfBlocksInParentDirectory * blockSize);
    writeDirectoryReturnValue = writeDirectory(numberOfBlocksInParentDirectory, locationOfParentDirectory, parentDirectoryBuffer);

    // debug prints
    // printDirectory(parentDirectory);
    // print_FAT_and_VCB(false);

    // clean-up
    free(pathnameAsArray);
    pathnameAsArray = NULL;

    free(parentDirectory);
    parentDirectory = NULL;

    free(parentDirectoryBuffer);
    parentDirectoryBuffer = NULL;

    free(newDirectory);
    newDirectory = NULL;

    return 0;
}

int fs_rmdir(const char * pathname) {
    struct volumeControlBlock * VCB = getVCBPointer();
    int * FAT = getFATPointer();
    int blockSize = VCB->sizeOfEachBlock;

    struct parsePathReturnValue ppr = parsePath(pathname);
    bool parsedFullPath = ppr.parsedFullPath;
    int indexOfNthElement = ppr.indexOfNDirectoryEntry;

    // check if parsePath was able to parse the full path
    if (!parsedFullPath) {
        printf("fs_rmdir: Pathname is invalid! (Unable to parse the full path)\n");
        return (-1);
    }
    
    if (!ppr.nExists) {
        printf("Nth token doesn't exist.\n");
        return (-1);
    }

    // can't remove '.' and '..' entries
    if ((strcmp(ppr.ptrNMinusOneDirectory[indexOfNthElement].name, ".") == 0)
    || (strcmp(ppr.ptrNMinusOneDirectory[indexOfNthElement].name, "..") == 0)) {
        printf("Removing '%s' entry is not allowed.\n", ppr.ptrNMinusOneDirectory[indexOfNthElement].name);
        return (-1);
    }

    // 2. if directory entry of directory to be removed found, record its starting block
    int targetBlock = ppr.ptrNMinusOneDirectory[indexOfNthElement].location;
    
    // 2.5: check whether the target directory is empty (only ./ and ../ in there)
    int numberOfBlocksInTargetDirectory = (ppr.ptrNMinusOneDirectory[indexOfNthElement].size + blockSize - 1) / blockSize;
    char * targetDirectoryBuf = calloc(numberOfBlocksInTargetDirectory, blockSize);
    if (targetDirectoryBuf == NULL) {
        printf("Error with allocating memory to targetDirectory.\n");
        return (-1);
    }
    // read the target directory into memory
    int currentBlock = targetBlock;
    int blocksRead = 0;
	while (currentBlock != -1) {
		LBAread(targetDirectoryBuf + blockSize * blocksRead, 1, currentBlock);
		currentBlock = FAT[currentBlock];
		blocksRead += 1;
    }

    // cast from char buf -> DE array
    struct directoryEntry * targetDirectory = calloc(numberOfBlocksInTargetDirectory, blockSize);
    memcpy(targetDirectory, targetDirectoryBuf, numberOfBlocksInTargetDirectory * blockSize);

    int numberOfDirectoryEntriesInTargetDirectory = ppr.ptrNMinusOneDirectory[indexOfNthElement].size / sizeof(struct directoryEntry);
    bool targetDirectoryIsEmpty = true;
    // start from index 2 to ignore . and .. entries
    for (int i = 2; i < numberOfDirectoryEntriesInTargetDirectory; i++) {
        if (targetDirectory[i].isFree == '0') {
            targetDirectoryIsEmpty = false;
            break;
        }
    }

    free(targetDirectory);
    targetDirectory = NULL;

    free(targetDirectoryBuf);
    targetDirectoryBuf = NULL;

    // check if the target directory is empty
    if (!targetDirectoryIsEmpty) {
        printf("Target directory isn't empty.\n");
        return (-1);
    }

    // 3. deallocate the blocks of the target directory
    int deallocateResult = deallocate(targetBlock);

    // 4. remove target directory's DE in parent by setting it to free
    ppr.ptrNMinusOneDirectory[indexOfNthElement].isFree = '1';
    
    // 5. Write the changed parent directory to disk
    int numberOfBlocksInParentDirectory = (ppr.ptrNMinusOneDirectory[0].size + blockSize - 1) / blockSize;
    char * parentDirectoryBuffer = calloc(numberOfBlocksInParentDirectory, blockSize); // buffer in units of blockSize
    if (parentDirectoryBuffer == NULL) {
        printf("Error with calloc for parentDirectoryBuffer.\n");
        return (-1);
    }
    memcpy(parentDirectoryBuffer, ppr.ptrNMinusOneDirectory, ppr.ptrNMinusOneDirectory[0].size);
    int writeDirectoryReturnValue = writeDirectory(numberOfBlocksInParentDirectory, ppr.ptrNMinusOneDirectory[0].location, parentDirectoryBuffer);

    // debug prints
    // printDirectory(ppr.ptrNMinusOneDirectory);
    // print_FAT_and_VCB(false);
    
    // clean-up
    free(ppr.ptrNMinusOneDirectory);
    ppr.ptrNMinusOneDirectory = NULL;

    free(parentDirectoryBuffer);
    parentDirectoryBuffer = NULL;
     
    return 0;
}

fdDir * fs_opendir(const char * pathname) {
    // copy this pathname to a temp path so we can mess with it
    char* tempPath = calloc(strlen(pathname) + 1, 1); // +1 for null terminator
    strncpy(tempPath, pathname, strlen(pathname));
    tempPath[strlen(pathname)] = '\0';

    // get rid of the trailing '/'s
    int idx = strlen(tempPath) - 1;
    while(tempPath[idx] == '/') {
        tempPath[strlen(tempPath) - 1] = '\0';
        idx--;
    }

    // copy tempPath to tempCWD
    strncpy(tempCWD, tempPath, strlen(tempPath));
    tempCWD[strlen(tempPath)] = '\0';

    free(tempPath);
    tempPath = NULL;
    
    struct parsePathReturnValue parsePathValue = parsePath(pathname);

    // if the last token doesn't exist or the last token isn't a directory, exit with an error
    if (!parsePathValue.nExists || 
    !parsePathValue.ptrNMinusOneDirectory[parsePathValue.indexOfNDirectoryEntry].fileType == FT_DIRECTORY) {
        return NULL;
    }

    fdDir * fd = malloc(sizeof(fdDir));
    if (fd == NULL) {
        printf("Error allocating memory during fdDir.");
        return NULL;
    }

    fd->d_reclen = sizeof(fdDir);
    fd->dirEntryPosition = 0; // at the first entry
    // starting block location of nth element
    fd->directoryStartLocation = parsePathValue.ptrNMinusOneDirectory[parsePathValue.indexOfNDirectoryEntry].location;
    fd->ptrToDirectory = createDirectoryArray(&(parsePathValue.ptrNMinusOneDirectory[parsePathValue.indexOfNDirectoryEntry]));

    free(parsePathValue.ptrNMinusOneDirectory);
    parsePathValue.ptrNMinusOneDirectory = NULL;

    return fd;
}

struct fs_diriteminfo * fs_readdir(fdDir * dirp) {
    int numberOfDirectoryEntriesInNewDirectory = dirp->ptrToDirectory[0].size / sizeof(struct directoryEntry);
    
    for (int i = dirp->dirEntryPosition; i < numberOfDirectoryEntriesInNewDirectory; i++) {
        // if the directory entry is used
        if (dirp->ptrToDirectory[i].isFree == '0') {
            dirp->itemInfo.fileType = dirp->ptrToDirectory[i].fileType;
            
            strncpy(dirp->itemInfo.d_name, dirp->ptrToDirectory[i].name, sizeof(dirp->itemInfo.d_name) - 1);
            dirp->itemInfo.d_name[sizeof(dirp->itemInfo.d_name) - 1] = '\0'; // null terminate itemInfo.name
            dirp->dirEntryPosition = i + 1; // start from next directory entry on next call

            return &(dirp->itemInfo);
        }
    }

    return NULL;
}

// free structure malloced in opendir, along with directory
int fs_closedir(fdDir *dirp) {
    free(dirp->ptrToDirectory);
    dirp->ptrToDirectory = NULL;

    free(dirp);
    dirp = NULL;

    return 0;
}

char * fs_getcwd(char * pathname, size_t size) {
    int lengthOfCurrentWorkingDirectory = strlen(currentWorkingDirectory);

    // if current working directory's length + null terminator must not exceed size bytes
    if (lengthOfCurrentWorkingDirectory + 1 > size) {
        return NULL;
    }

    // if currentWorkingDirectory is empty, it is at root ("/")
    if (strcmp(currentWorkingDirectory, "") == 0) {
        strncpy(pathname, "/", size);
    } else {
        strncpy(pathname, currentWorkingDirectory, size);
    }

    // null terminate pathname and currentWorkingDirectory
    pathname[strlen(pathname)] = '\0';
    currentWorkingDirectory[strlen(currentWorkingDirectory)] = '\0';

    return pathname;
}

int fs_setcwd(char * pathname) {
    // pass in path to parsePath: pointer to directory array of n - 1, if n exists, index of n in n - 1 directory
    struct parsePathReturnValue parsePathValue = parsePath(pathname);

    struct volumeControlBlock * VCB = getVCBPointer();

    // look in structure returned by parsePath: does n exist?
    if (!parsePathValue.nExists) {
        return (-1);
    }

    // check if last element is directory by using directory array with index
    if (parsePathValue.ptrNMinusOneDirectory[parsePathValue.indexOfNDirectoryEntry].fileType != FT_DIRECTORY) {
        printf("%s is not a directory.\n", pathname);
        return (-1);
    }

    // check if pathname is greater than the capacity of currentWorkingDirectory
    if (strlen(pathname) >= sizeof(currentWorkingDirectory)) {
        printf("Pathname is too long.\n");
        return (-1);
    }

    // this variable is used in parsePath to assist in relative paths
    VCB->LBAOfFirstBlockOfCurrentWorkingDirectory = parsePathValue.ptrNMinusOneDirectory[parsePathValue.indexOfNDirectoryEntry].location;

    if (strcmp(pathname, "/") == 0) { // current working directory should be empty when at root
        currentWorkingDirectory[0] = '\0';
    } else if (pathname[0] == '/') {
        // absolute path; directly copy the pathname to current working directory

        // null terminate last character if it is a '/'
        if (pathname[strlen(pathname) - 1] == '/') {
            pathname[strlen(pathname) - 1] = '\0';
        }

        strncpy(currentWorkingDirectory, pathname, sizeof(currentWorkingDirectory) - 1);
        currentWorkingDirectory[strlen(currentWorkingDirectory)] = '\0';
    } else {
        // relative path; need to tokenize path and append/remove from current
        // working directory accordingly

        char * savePtr, * token;
        const char * delimiter = "/";
        token = strtok_r(pathname, delimiter, &savePtr);
        pathname = NULL;

        while (token != NULL) {
            if (strcmp(token, "..") == 0) {
                // null terminate at / just after parent directory name in current working directory
                char * ptrToLastSlash = strrchr(currentWorkingDirectory, '/');
                if (ptrToLastSlash != NULL) { // '/' found in currentWorkingDirectory
                    *ptrToLastSlash = '\0'; // string to right of '/' is forgotten
                }
            } else if (strcmp(token, ".") != 0) { // "." is the same directory; ignore it
                // - 1 to account for the null terminator
                int numberOfEmptyBytesLeftInCWD = sizeof(currentWorkingDirectory) - strlen(currentWorkingDirectory) - 1;

                // + 1 for the / that will be placed before the token
                if (numberOfEmptyBytesLeftInCWD < strlen(token) + 1) {
                    printf("Not enough bytes in current working directory array.\n");
                    return (-1);
                }

                // concatenate '/' and token to currentWorkingDirectory, and place null terminator at end
                strcat(currentWorkingDirectory, "/");
                strcat(currentWorkingDirectory, token);
                currentWorkingDirectory[strlen(currentWorkingDirectory)] = '\0';
            }
            token = strtok_r(pathname, delimiter, &savePtr);
        }
    }

    free(parsePathValue.ptrNMinusOneDirectory);
    parsePathValue.ptrNMinusOneDirectory = NULL;

    return 0;
}

// return 1 if file, 0 otherwise
int fs_isFile(char * filename) {
    int type = fs_typeHelper(filename);

    if (type == 1) {
        return 1;
    } else {
        return 0;
    }
}

// return 1 if directory, 0 otherwise
int fs_isDir(char * pathname) {
    int type = fs_typeHelper(pathname);

    if (type == 0) {
        return 1;
    } else {
        return 0;
    }
}

// removes a file
int fs_delete(char* filename) {
    // get VCB and FAT in place
    struct volumeControlBlock * VCB = getVCBPointer();
    int * FAT = getFATPointer();
    int blockSize = VCB->sizeOfEachBlock;

    // step 0. load necessary stuff with parsePath()
    struct parsePathReturnValue parsePathResult = parsePath(filename);
    struct directoryEntry * parentDirectory = parsePathResult.ptrNMinusOneDirectory;
    bool nDoesExist = parsePathResult.nExists;
    int indexOfNthElement = parsePathResult.indexOfNDirectoryEntry;
    bool parsedFullPath = parsePathResult.parsedFullPath;

    // check if parsePath was able to parse the full path
    if (!parsedFullPath) {
        printf("fs_delete: Pathname is invalid! (Unable to parse the full path)\n");
        return (-1);
    }
    
    if (!nDoesExist) {
        // quit if the target file does not exist
        printf("fs_delete: Target file does not exist!\n");
        return (-1);
    }

    // step 1. record the target's starting block
    int targetBlock = parentDirectory[indexOfNthElement].location;

    // step 2. deallocate the blocks of the target
    int deallocateResult = deallocate(targetBlock);

    // step 3. remove target's DE by setting it to free
    parentDirectory[indexOfNthElement].isFree = '1';

    // step 4. write the changed parent directory to disk
    int numberOfBlocksInParentDirectory = (parentDirectory[0].size + blockSize - 1) / blockSize;
    char * parentDirectoryBuffer = calloc(numberOfBlocksInParentDirectory, blockSize);
    if (parentDirectoryBuffer == NULL) {
        printf("fs_delete: cant allocate memory for temp buffer\n");
    }
    memcpy(parentDirectoryBuffer, parentDirectory, parentDirectory[0].size);

    int writeDirectoryReturnValue = writeDirectory(numberOfBlocksInParentDirectory, parentDirectory[0].location, parentDirectoryBuffer);

    // debug prints
    // printDirectory(parentDirectory);
    // print_FAT_and_VCB(false);

    // clean-up
    free(parentDirectoryBuffer);
    parentDirectoryBuffer = NULL;

    free(parentDirectory);
    parentDirectory = NULL;

    return 0;
}

int fs_stat(const char *path, struct fs_stat *buf) {
    // combine the full paths and pass it to parsePath
    char * tempPath = calloc(strlen(tempCWD) + strlen(path) + 1, 1);
    strncpy(tempPath, tempCWD, strlen(tempCWD));
    strncpy(tempPath + strlen(tempCWD), "/", 1);
    strncpy(tempPath + strlen(tempCWD) + 1, path, strlen(path));
    tempPath[strlen(tempCWD) + strlen(path) + 1] = '\0';
    //printf("full path = %s\n", tempPath);
    
    struct parsePathReturnValue parsePathValue = parsePath(tempPath);
    struct volumeControlBlock * VCB = getVCBPointer();

    // check if last token in path exists
    if (!parsePathValue.nExists) {
        return (-1);
    }
 
    struct directoryEntry DEInfo = parsePathValue.ptrNMinusOneDirectory[parsePathValue.indexOfNDirectoryEntry];

    buf-> st_size = DEInfo.size;
    buf-> st_blksize = VCB->sizeOfEachBlock;
    buf-> st_blocks = (DEInfo.size + VCB->sizeOfEachBlock - 1) / VCB->sizeOfEachBlock;
    buf-> st_accesstime = DEInfo.lastAccessedAt;
    buf-> st_modtime = DEInfo.lastModifiedAt;
    buf-> st_createtime = DEInfo.createdAt;

    strncpy(buf->owner, DEInfo.owner, sizeof(DEInfo.owner) - 1);
    buf->owner[sizeof(DEInfo.owner) - 1] = '\0';

    strncpy(buf->author, DEInfo.author, sizeof(DEInfo.author) - 1);
    buf->author[sizeof(DEInfo.author) - 1] = '\0';

    free(parsePathValue.ptrNMinusOneDirectory);
    parsePathValue.ptrNMinusOneDirectory = NULL;

    free(tempPath);
    tempPath = NULL;
    
    return 0;
}

int fs_move(char* sourcePath, char* destPath) {

    // printf("fs_move: request - move %s to %s\n", sourcePath, destPath);

    // get VCB and FAT in place
    struct volumeControlBlock * VCB = getVCBPointer();
    int * FAT = getFATPointer();
    int blockSize = VCB->sizeOfEachBlock;

	// general idea:
	// load source's parent dir and destination's parent dir with parsepath
    struct parsePathReturnValue source = parsePath(sourcePath);
    struct directoryEntry* sourceParentDir = source.ptrNMinusOneDirectory;
    bool sourceExists = source.nExists;
    int indexOfSource = source.indexOfNDirectoryEntry;
    bool sourcePathIsValid = source.parsedFullPath;

    struct parsePathReturnValue destination = parsePath(destPath);
    struct directoryEntry* destParentDir = destination.ptrNMinusOneDirectory;
    bool destExists = destination.nExists;
    int indexOFDest = destination.indexOfNDirectoryEntry;
    bool destPathIsValid = destination.parsedFullPath;

    // record the source and destination's parent locations. we need these for a flag to indicate if we're doing a
    // in-place operation or not
    int srcParentLoc = sourceParentDir[0].location;
    int dstParentLoc = destParentDir[0].location;
    bool inPlaceOperation = (srcParentLoc == dstParentLoc);

    // abort when: either source or destination's dir/file does not exist
    // destination can be non-existent.
    if (!sourceExists) {
        printf("fs_move: source does not exist.\n");

        // somehow i feel that i need to do some clean up since i loaded the directories?
        free(sourceParentDir);
        free(destParentDir);
        sourceParentDir == NULL;
        destParentDir == NULL;

        return (-1);
    }

    // abort when: source of destination's path is invalid
    if (!sourcePathIsValid || !destPathIsValid) {

        // special case for the case when destination is root
           
        printf("fs_move: source or destination path is invalid.\n");

        free(sourceParentDir);
        free(destParentDir);
        sourceParentDir == NULL;
        destParentDir == NULL;

        return (-1);
    }

    // hold the source's DE
    struct directoryEntry sourceDE = sourceParentDir[indexOfSource];
    
    // free the source's DE
    sourceParentDir[indexOfSource].isFree = '1';

    // free the destination's DE if it's the same as the sources
    if (inPlaceOperation) {
        // printf("fs_move: Special care for in-place operation\n");
        destParentDir[indexOfSource].isFree = '1';
    }

    // extract the destination file/dir name from the provided destination path
    // took from many places in this project
    int lengthOfPathname = strlen(destPath);
    char * pathnameAsArray = malloc((lengthOfPathname + 1) * sizeof(char));
    if (pathnameAsArray == NULL) {
        printf("Error with malloc for pathname array.\n");
        return (-1);
    }
    strncpy(pathnameAsArray, destPath, lengthOfPathname);
    pathnameAsArray[lengthOfPathname] = '\0';
    if (pathnameAsArray[lengthOfPathname - 1] == '/') {
        pathnameAsArray[lengthOfPathname - 1] = '\0';
    }
    // extract the last element of pathnameAsArray to use as the name for the new directory
    const char * newDirectoryName = strrchr(pathnameAsArray, '/');
    if (newDirectoryName == NULL) { // no '/' found in pathnameAsArray
        newDirectoryName = pathnameAsArray; // set name directly to the pathname
    } else {
        // + 1 to start pointer at the character after the last '/'
        newDirectoryName = newDirectoryName + 1;
    }

    // printf("fs_move: new name of file or dir: %s\n", newDirectoryName);
    
    // if destination does not exist in it's parent, try to add the source's DE to it's parent
    // usually used for changing name of a file/dir - so keep the destination's name?
    if (!destExists) {
        // printf("fs_move: destination file or dir does not exist in parent. Trying to add\n");
        // look for a free slot in the parent
        int numOfDEsInParent = destParentDir[0].size / sizeof(struct directoryEntry);
        int newDEIndex = 0;
        bool freeSlotFound = false;
        for (int i = 0; i < numOfDEsInParent; i++) {
            if (destParentDir[i].isFree == '1') {
                freeSlotFound = true;
                newDEIndex = i;
                break;
            }
        }

        // abort if we didn't find a free slot
        if (!freeSlotFound) {
            printf("fs_move: free slot not found in destination's parent dir. Aborting.\n");

            free(sourceParentDir);
            free(destParentDir);
            sourceParentDir == NULL;
            destParentDir == NULL;

            return (-1);
        }
        
        // add the source DE's info the the new free slot we just found
        // printf("fs_move: Adding info at index %d in destination's parent dir\n", newDEIndex);

        strncpy(destParentDir[newDEIndex].author, sourceDE.author, sizeof(destParentDir[newDEIndex].author) - 1);
        destParentDir[newDEIndex].author[sizeof(destParentDir[newDEIndex].author) - 1] = '\0';

        destParentDir[newDEIndex].createdAt = sourceDE.createdAt;
        destParentDir[newDEIndex].fileType = sourceDE.fileType;
        destParentDir[newDEIndex].isFree = '0';
        destParentDir[newDEIndex].lastAccessedAt = sourceDE.lastAccessedAt;
        destParentDir[newDEIndex].lastModifiedAt = sourceDE.lastModifiedAt;
        destParentDir[newDEIndex].location = sourceDE.location;

        strncpy(destParentDir[newDEIndex].name, newDirectoryName, sizeof(destParentDir[newDEIndex].name) - 1);
        destParentDir[newDEIndex].name[sizeof(destParentDir[newDEIndex].name) - 1] = '\0';

        strncpy(destParentDir[newDEIndex].owner, sourceDE.owner, sizeof(destParentDir[newDEIndex].owner) - 1);
        destParentDir[newDEIndex].owner[sizeof(destParentDir[newDEIndex].owner) - 1] = '\0';

        destParentDir[newDEIndex].size = sourceDE.size;

        // printf("[%d, %d]\n", destParentDir[newDEIndex].size, sourceDE.size);

    } else { // if the destination exists in it's parent:
        // if it's a file - abort, we can't move stuff into a file
        // (disallows overwriting stuff as well for the sake of simplicity)
        if (destParentDir[indexOFDest].fileType == 'f') {
            printf("fs_move: We can't move into a file! Aborting.\n");
            free(sourceParentDir);
            free(destParentDir);
            sourceParentDir == NULL;
            destParentDir == NULL;
            return (-1);
        } else {
            // if it's a directory - move into that directory
            // printf("fs_move: Destination is a directory! We're moving into that.\n");
            
            // load it in
            int locationOfDestDir = destParentDir[indexOFDest].location;
            // printf("location of destination dir: %d\n", locationOfDestDir);
            int rawSizeOfDestDir = destParentDir[indexOFDest].size;
            int blocksOfDestDir = (rawSizeOfDestDir + blockSize - 1) / blockSize;

            char * destDirBuf = calloc(blocksOfDestDir, blockSize);
            if (destDirBuf == NULL) {
                printf("Error with calloc.\n");
                return (-1);
            }
            int currentBlock = locationOfDestDir;
            int blocksRead = 0;
            while (currentBlock != -1) {
                LBAread(destDirBuf + blocksRead * blockSize, 1, currentBlock);
                currentBlock = FAT[currentBlock];
                blocksRead++;
            }
            struct directoryEntry* destDir = calloc(blocksOfDestDir, blockSize);
            if (destDir == NULL) {
                printf("Error with calloc.\n");
                return (-1);
            }
            memcpy(destDir, destDirBuf, blocksOfDestDir * blockSize);

            // printDirectory(destDir);

            // try to find a free slot in it
            int numOfDEsInDest = destDir[0].size / sizeof(struct directoryEntry);
            int newDEIndexInDest = 0;
            bool freeSlotFoundInDest = false;
            for (int i = 0; i < numOfDEsInDest; i++) {
                if (destDir[i].isFree == '1') {
                    freeSlotFoundInDest = true;
                    newDEIndexInDest = i;
                    break;
                }
            }

            // abort if we don't find one
            if (!freeSlotFoundInDest) {
                printf("fs_move: No free slot found in destination dir! Aborting.\n");
                
                free(destDirBuf);
                destDirBuf = NULL;
                free(destDir);
                destDir = NULL;
                
                free(sourceParentDir);
                free(destParentDir);
                sourceParentDir == NULL;
                destParentDir == NULL;
                return (-1);
            }

            // look for if there's anything with the same name in this dir...
            for (int j = 0; j < numOfDEsInDest; j++) {
                
                if (strcmp(destDir[j].name, sourceDE.name) == 0 && destDir[j].isFree == '0') {
                    printf("fs_move: Sorry but we don't support overwriting!. Aborting.\n");

                    free(sourceParentDir);
                    free(destParentDir);
                    sourceParentDir == NULL;
                    destParentDir == NULL;

                    free(destDir);
                    destDir = NULL;
                    free(destDirBuf);
                    destDirBuf = NULL;

                    return (-1);
                }
            }
            
            // change the free slot's DE
            strncpy(destDir[newDEIndexInDest].author, sourceDE.author, sizeof(destDir[newDEIndexInDest].author) - 1);
            destDir[newDEIndexInDest].author[sizeof(destDir[newDEIndexInDest].author) - 1] = '\0';

            destDir[newDEIndexInDest].createdAt = sourceDE.createdAt;
            destDir[newDEIndexInDest].fileType = sourceDE.fileType;
            destDir[newDEIndexInDest].isFree = '0';
            destDir[newDEIndexInDest].lastAccessedAt = sourceDE.lastAccessedAt;
            destDir[newDEIndexInDest].lastModifiedAt = sourceDE.lastModifiedAt; //sourceDE.lastModifiedAt;
            // printf("destDir[newDEIndexInDest].lastModifiedAt: %ld\n", destDir[newDEIndexInDest].lastModifiedAt);
            destDir[newDEIndexInDest].location = sourceDE.location;

            strncpy(destDir[newDEIndexInDest].name, sourceDE.name, sizeof(destDir[newDEIndexInDest].name) - 1);
            destDir[newDEIndexInDest].name[sizeof(destDir[newDEIndexInDest].name) - 1] = '\0';

            strncpy(destDir[newDEIndexInDest].owner, sourceDE.owner, sizeof(destDir[newDEIndexInDest].owner) - 1);
            destDir[newDEIndexInDest].owner[sizeof(destDir[newDEIndexInDest].owner) - 1] = '\0';

            destDir[newDEIndexInDest].size = sourceDE.size;

            // printf("[%d, %d]\n", destDir[newDEIndexInDest].size, sourceDE.size);

            // write the changed dest dir to disk
            // printf("fs_move: Writing destination dir back to disk\n");
            memcpy(destDirBuf, destDir, blocksOfDestDir * blockSize);
            writeDirectory(blocksOfDestDir, locationOfDestDir, destDirBuf);

            // cleanup
            free(destDirBuf);
            destDirBuf = NULL;
            free(destDir);
            destDir = NULL;
        }
        
    }
    
    // special care for in-place operation - only write the source if it's not an in-place operation
    if (!inPlaceOperation) {
        // write back the source and destination's parent dirs to the disk
        // gather information: location of dir, raw size of dir, blocks of dir
        // printf("fs_move: Writing source's parent back to disk\n");
        int locationOfSourceParent = sourceParentDir[0].location;
        int rawSizeOfSourceParent = sourceParentDir[0].size;
        int blocksOfSourceParent = (rawSizeOfSourceParent + blockSize - 1) / blockSize;

        // open bytes buffer
        char* sourceParentBuf = calloc(blocksOfSourceParent, blockSize);
        if (sourceParentBuf == NULL) {
            printf("Error with calloc.\n");
            return (-1);
        }
        // cast source to bytes buffer
        memcpy(sourceParentBuf, sourceParentDir, rawSizeOfSourceParent);
        // call writeDirectory
        writeDirectory(blocksOfSourceParent, locationOfSourceParent, sourceParentBuf);

        free(sourceParentBuf);
        sourceParentBuf = NULL;
        free(sourceParentDir);
        sourceParentDir == NULL;
    }
    
    // destination
    // handles the edge case when the destination is root
    if (inPlaceOperation || dstParentLoc != VCB->startingBlockOfRootDirectory) {
        // printf("fs_move: Writing destination's parent back to disk\n");
        int locationOfDestParent = destParentDir[0].location;
        int rawSizeOfDestParent = destParentDir[0].size;
        int blockOfDestParent = (rawSizeOfDestParent + blockSize - 1) / blockSize;

        char * destParentBuf = calloc(blockOfDestParent, blockSize);
        if (destParentBuf == NULL) {
            printf("Error with calloc.\n");
            return (-1);
        }
        memcpy(destParentBuf, destParentDir, rawSizeOfDestParent);
        writeDirectory(blockOfDestParent, locationOfDestParent, destParentBuf);

        free(destParentDir);
        destParentDir == NULL;
        free(destParentBuf);
        destParentBuf = NULL;
    }
    

    free(pathnameAsArray);
    pathnameAsArray == NULL;

    // printf("fs_move: Move complete!\n");
    return 0;
}