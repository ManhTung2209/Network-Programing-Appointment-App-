#ifndef BST_GENERIC_H
#define BST_GENERIC_H

#include <stdlib.h>
#include <string.h>
#include <stdio.h> 
#include "data_structures.h" 

#ifdef __cplusplus
extern "C" {
#endif

// --- Cấu trúc BST Tổng quát ---
 
struct tnode {
    char key[MAX_USERNAME_LEN]; 
    void *value; 
    struct tnode *left, *right, *top;
};

struct tree {
    struct tnode *root; 
    long size;         
};


struct tnode *tnode(const char *key, void *value);

struct tree *tree();

struct tnode *tput(struct tree *t, const char *key, void *value);

struct tnode *tsearch(struct tree *t, const char *key);

struct tnode *left_most(struct tnode *n);

struct tnode *next(struct tnode *n);

int tdel(struct tree *t, const char *key);

void tfree_node(struct tnode *node);

void tree_free(struct tree *t);

// Alias for compatibility
#define tree_destroy tree_free

#ifdef __cplusplus
}
#endif

#endif // BST_GENERIC_H