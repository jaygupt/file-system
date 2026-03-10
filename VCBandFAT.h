#ifndef VCBAndFAT_H
#define VCBAndFAT_H
#include "volumeControlBlock.h"

int setVCBPointer(int blockSize);
int setFATPointer();
struct volumeControlBlock * getVCBPointer();
int * getFATPointer();
int deallocateVCB();
int deallocateFAT();
int initializeFAT();

#endif