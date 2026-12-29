#include "fib_heap.h"

#include <assert.h>
#include <limits.h>
#include <stddef.h>

/* A degree-k subtree has at least F(k + 2) nodes. */
#define DEGREE_SLOTS (2 * sizeof(size_t) * CHAR_BIT + 1)

static bool precedes(const FibNode *a, const FibNode *b)
{
    return a->key < b->key || (a->key == b->key && a->id < b->id);
}

static void unlink_node(FibNode *node)
{
    node->left->right = node->right;
    node->right->left = node->left;
    node->left = node->right = node;
}

static void insert_after(FibNode *anchor, FibNode *node)
{
    node->left = anchor;
    node->right = anchor->right;
    anchor->right->left = node;
    anchor->right = node;
}

static void add_root(FibHeap *heap, FibNode *node)
{
    node->parent = NULL;
    node->marked = false;
    if (heap->min)
        insert_after(heap->min, node);
    if (!heap->min || precedes(node, heap->min))
        heap->min = node;
}

void fib_insert(FibHeap *heap, FibNode *node, int id, int key)
{
    *node = (FibNode){.left = node, .right = node, .key = key, .id = id};
    add_root(heap, node);
}

static void link_child(FibNode *parent, FibNode *child)
{
    child->parent = parent;
    child->marked = false;
    if (parent->child)
        insert_after(parent->child, child);
    else
        parent->child = child;
    ++parent->degree;
}

static void consolidate(FibHeap *heap)
{
    FibNode *by_degree[DEGREE_SLOTS] = {0};
    FibNode *roots = heap->min;
    heap->min = NULL;

    /* Detach each old root before merging so links cannot disturb traversal. */
    while (roots) {
        FibNode *node = roots;
        roots = node->right == node ? NULL : node->right;
        unlink_node(node);
        while (by_degree[node->degree]) {
            FibNode *other = by_degree[node->degree];
            by_degree[node->degree] = NULL;
            if (precedes(other, node)) {
                FibNode *swap = node;
                node = other;
                other = swap;
            }
            link_child(node, other);
            assert(node->degree < DEGREE_SLOTS);
        }
        by_degree[node->degree] = node;
    }
    for (size_t i = 0; i < DEGREE_SLOTS; ++i)
        if (by_degree[i])
            add_root(heap, by_degree[i]);
}

FibNode *fib_extract_min(FibHeap *heap)
{
    FibNode *node = heap->min;
    if (!node)
        return NULL;

    heap->min = node->right == node ? NULL : node->right;
    unlink_node(node);
    while (node->child) {
        FibNode *child = node->child;
        node->child = child->right == child ? NULL : child->right;
        unlink_node(child);
        add_root(heap, child);
    }
    node->degree = 0;
    if (heap->min)
        consolidate(heap);
    return node;
}

static void cut(FibHeap *heap, FibNode *node, FibNode *parent)
{
    if (parent->child == node)
        parent->child = node->right == node ? NULL : node->right;
    unlink_node(node);
    --parent->degree;
    add_root(heap, node);
}

static void cascading_cut(FibHeap *heap, FibNode *node)
{
    while (node->parent) {
        if (!node->marked) {
            node->marked = true;
            return;
        }
        FibNode *parent = node->parent;
        cut(heap, node, parent);
        node = parent;
    }
}

void fib_decrease_key(FibHeap *heap, FibNode *node, int key)
{
    assert(key <= node->key);
    node->key = key;
    FibNode *parent = node->parent;
    if (parent && precedes(node, parent)) {
        cut(heap, node, parent);
        cascading_cut(heap, parent);
    }
    if (precedes(node, heap->min))
        heap->min = node;
}
