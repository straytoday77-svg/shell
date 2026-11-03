#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ast.h"

node *node_create(node_type type) {
    node *n = calloc(1, sizeof(node));
    if (!n) exit(EXIT_FAILURE);
    n->type = type;
    return n;
}

redir *redir_create(redir_type type, const char *filename) {
    redir *r = malloc(sizeof(redir));
    if (!r) exit(EXIT_FAILURE);
    r->type = type;
    r->filename = strdup(filename);
    if (!r->filename) exit(EXIT_FAILURE);
    r->next = NULL;
    return r;
}

void redirs_free(redir *r) {
    while (r) {
        redir *next = r->next;
        free(r->filename);
        free(r);
        r = next;
    }
}

void node_free(node *n) {
    if (!n) return;

    if (n->args) {
        for (int i = 0; i < n->argc; i++) {
            free(n->args[i]);
        }
        free(n->args);
    }

    redirs_free(n->redirs);
    node_free(n->body);
    node_free(n->left);
    node_free(n->right);
    free(n);
}

// Печать дерева с отступами
void node_dump(const node *n, int indent) {
    if (!n) return;

    for (int i = 0; i < indent; i++) printf("  ");

    switch (n->type) {
        case NODE_SIMPLE:
            printf("SIMPLE:");
            for (int i = 0; i < n->argc; i++) {
                printf(" [%s]", n->args[i]);
            }
            for (redir *r = n->redirs; r; r = r->next) {
                const char *op = (r->type == REDIR_INPUT) ? "<" :
                                 (r->type == REDIR_OUTPUT) ? ">" : ">>";
                printf(" (%s %s)", op, r->filename);
            }
            printf("\n");
            break;

        case NODE_SUBSHELL:
            printf("SUBSHELL:\n");
            node_dump(n->body, indent + 1);
            break;

        case NODE_PIPELINE:
            printf("PIPELINE (|):\n");
            node_dump(n->left, indent + 1);
            node_dump(n->right, indent + 1);
            break;

        case NODE_AND_OR:
            printf("AND_OR (%s):\n", (n->op == TOK_AND) ? "&&" : "||");
            node_dump(n->left, indent + 1);
            node_dump(n->right, indent + 1);
            break;

        case NODE_LIST:
            printf("LIST (%s):\n", (n->op == TOK_AMP) ? "&" : ";");
            node_dump(n->left, indent + 1);
            if (n->right) node_dump(n->right, indent + 1);
            break;
    }
}