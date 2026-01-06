// bst_generic.c

#include "bst_generic.h"
#include <stdio.h>

// -----------------------------------------------------------
// 1. Hàm Khởi tạo Nút (tnode)
// -----------------------------------------------------------
struct tnode *tnode(const char *key, void *value) {
    struct tnode *nn = (struct tnode*)malloc(sizeof(struct tnode));
    if (nn == NULL) {
        perror("Error: tnode malloc failed");
        return NULL;
    }
    
    // Sao chép khóa chuỗi
    strncpy(nn->key, key, MAX_USERNAME_LEN - 1);
    nn->key[MAX_USERNAME_LEN - 1] = '\0'; 
    
    nn->value = value; // Lưu con trỏ void*
    nn->left = nn->right = nn->top = NULL;
    
    return nn;
}

// -----------------------------------------------------------
// 2. Hàm Khởi tạo Cây (tree)
// -----------------------------------------------------------
struct tree *tree() {
    struct tree *t = (struct tree*)malloc(sizeof (struct tree));
    if (t == NULL) {
        perror("Error: tree malloc failed");
        return NULL;
    }
    t->root = NULL;
    t->size = 0;
    return t;
}

// -----------------------------------------------------------
// 3. Hàm Chèn/Cập nhật (tput)
// -----------------------------------------------------------
struct tnode *tput(struct tree *t, const char *key, void *value) {
    struct tnode *top = NULL, *n = t->root;
    int order = 0;
    
    while (n) {
        order = strcmp(key, n->key);
        if (order == 0) {
            // Nút đã tồn tại
            return n;
        }
        top = n;
        n = order < 0 ? n->left : n->right;
    }
    
    // Tạo nút mới
    n = tnode(key, value);
    if (n == NULL) return NULL; 

    n->top = top;
    ++t->size;
    
    if (top == NULL) {
        t->root = n;
    } else if (order < 0) {
        top->left = n;
    } else {
        top->right = n;
    }
    
    return n; // Chèn mới thành công (Trả về node để báo hiệu OK)
}

// -----------------------------------------------------------
// 4. Hàm Tìm kiếm (tsearch)
// -----------------------------------------------------------
struct tnode *tsearch(struct tree *t, const char *key) {
    struct tnode *n = t->root;
    while (n) {
        int o = strcmp(key, n->key);
        if (o == 0) {
            return n;
        }
        n = o < 0 ? n->left : n->right;
    }
    return NULL;
}
 
// -----------------------------------------------------------
// 5. Hàm Tìm Nút Trái nhất (left_most)
// -----------------------------------------------------------
struct tnode *left_most(struct tnode *n) {
    struct tnode *top = NULL;
    while (n) {
        top = n;
        n = n->left;
    }
    return top;
}

// -----------------------------------------------------------
// 6. Hàm Tìm Nút Kế tiếp (next)
// -----------------------------------------------------------
struct tnode *next(struct tnode *n) {
    if (n->right) {
        return left_most(n->right);
    }
    while (n->top) {
        if (n->top->left == n) {
            return n->top;
        }
        n = n->top;
    }
    return NULL;
}

// -----------------------------------------------------------
// 7. Hàm Xóa Nút (tdel)
// Đã sửa lỗi logic và thêm giải phóng dữ liệu (free(n->value))
// -----------------------------------------------------------
int tdel(struct tree *t, const char *key) {
    struct tnode *n = tsearch(t, key);
    if (!n) {
        return 0;
    }
    
    struct tnode *top = n->top;
    
    // --- Case 1: Nút lá (Không có con) ---
    if (n->left == NULL && n->right == NULL) {
        if (top) {
            if (n == top->left) {
                top->left = NULL;
            } else {
                top->right = NULL;
            }
        } else {
            t->root = NULL; // Xóa gốc
        }
        free(n->value); // Giải phóng dữ liệu
        free(n);
        t->size--;
        return 1;
    }
    
    // --- Case 2: Chỉ có một con ---
    struct tnode *r = n->right;
    struct tnode *l = n->left;
    struct tnode *child;

    if (l == NULL || r == NULL) {
        child = (l != NULL) ? l : r; // Xác định con còn lại

        if (top == NULL) {
            t->root = child;
        } else {
            // Sửa logic: Cần kiểm tra n là con trái hay con phải của top
            if (n == top->left) {
                top->left = child;
            } else {
                top->right = child;
            }
        }
        child->top = top;
        free(n->value); // Giải phóng dữ liệu
        free(n);
        t->size--;
        return 1;
    }
    
    // --- Case 3 & 4: Nút có hai con (Sử dụng Inorder Successor) ---
    struct tnode *nn = left_most(n->right); // Successor
    struct tnode *nnt = nn->top; // Cha của Successor
    
    // Di chuyển con phải của Successor lên vị trí của Successor (nếu có)
    if (nnt != n) {
        nnt->left = nn->right;
        if (nn->right) {
            nn->right->top = nnt;
        }
        nn->right = n->right;
        n->right->top = nn;
    } 

    // Thay thế n bằng nn
    nn->left = n->left;
    if (n->left) {
        n->left->top = nn;
    }
    
    if (top == NULL) {
        t->root = nn;
    } else {
        if (n == top->left) {
            top->left = nn;
        } else {
            top->right = nn;
        }
    }
    nn->top = top;
    
    free(n->value); // Giải phóng dữ liệu của nút bị xóa
    free(n);
    t->size--;
    return 1;
}

// -----------------------------------------------------------
// 8. Hàm Giải phóng Đệ quy Node (tfree_node) - Hàm Nội bộ
// -----------------------------------------------------------
void tfree_node(struct tnode *node) {
    if (node == NULL) {
        return;
    }
    tfree_node(node->left);
    tfree_node(node->right);
    
    // Giải phóng dữ liệu mà con trỏ 'value' đang trỏ tới
    if (node->value != NULL) {
        free(node->value); 
    }
    free(node);
}

// -----------------------------------------------------------
// 9. Hàm Giải phóng Cây (tree_free) - Hàm Công khai
// -----------------------------------------------------------
void tree_free(struct tree *t) {
    if (t == NULL) return;
    tfree_node(t->root); // Gọi hàm đệ quy để giải phóng node
    free(t); // Giải phóng struct tree
}

// -----------------------------------------------------------
// 10. Hàm Inorder Print (tprint) - Debug
// -----------------------------------------------------------
void tprint(struct tnode *node) {
    if (node == NULL) {
        return;
    }
    tprint(node->left);
    
    // In Key và địa chỉ Value (vì không biết kiểu dữ liệu cụ thể)
    printf("Key: %s, Value Addr: %p\n", node->key, node->value); 
    
    tprint(node->right);
}