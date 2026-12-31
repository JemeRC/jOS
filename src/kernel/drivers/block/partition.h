#ifndef JOS_PARTITION_H
#define JOS_PARTITION_H

#include <drivers/block/block.h>

#define PARTITION_LIMIT 16U
typedef enum { PART_NONE, PART_MBR, PART_GPT, PART_GPT_RECOVERED } PartitionScheme;
typedef struct {
    UINT64 first, count;
    UINT32 number;
    int scratch;
    int root;      // Explicit system volume, distinct from scratch and home
    int home;      // Exact opt-in name on the validated FAT32 fixture
    int fat_test;  // Private writable FAT32 fixture, never a raw device grant
} Partition;
typedef struct {
    PartitionScheme scheme;
    UINT32 used;
    Partition entries[PARTITION_LIMIT];
} PartitionTable;

// Nonzero result invalidates the entire table. This parser never writes.
int partition_scan(const BlockDevice* disk, PartitionTable* out);
#endif
