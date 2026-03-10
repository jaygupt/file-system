#ifndef directoryEntryH
#define directoryEntryH

#include <time.h>

typedef struct directoryEntry {
    char name[256]; // the file’s (or the directory’s) name
    int location; // the first block of the file/the directory
    int size; // file/directory size
    unsigned char fileType; // d = directory, f = file
	char isFree; // 1 if free, 0 if not free
    char author[50]; // name of author
    char owner[50]; // name of owner
    // times recorded using Unix time in seconds
    time_t lastAccessedAt; // last time when file was accessed
    time_t lastModifiedAt; // last time to modified file
    time_t createdAt; // time of file created
} directoryEntry;

#endif