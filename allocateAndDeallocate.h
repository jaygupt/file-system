#ifndef _ALLOCATE_H
#define _ALLOCATE_H

#include <stdlib.h>
#include <stdio.h>

#include "volumeControlBlock.h"
#include "fsLow.h"


int allocate(int numberOfBlocksRequested);
int deallocate(int headOfTarget);
int extend(int headOfTarget, int numberOfBlocksRequested);
int b_truncate(int lastBlockOfUsedSpace);
#endif