#ifndef FIB_HEAP_H
#define FIB_HEAP_H

#include <stdbool.h>

typedef struct FibNode {
    struct FibNode *left, *right, *parent, *child;
    unsigned degree;
    bool marked;
    int key;
    int id;
} FibNode;

typedef struct {
    FibNode *min;
} FibHeap;

/* Nodes belong to the caller and must stay at a stable address while in the heap. */
void fib_insert(FibHeap *heap, FibNode *node, int id, int key);
FibNode *fib_extract_min(FibHeap *heap);
void fib_decrease_key(FibHeap *heap, FibNode *node, int key);

#endif
