// Модуль ast: создание, освобождение памяти и отладочный вывод дерева команд (AST)

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ast.h"

// Возвращает строковое обозначение оператора перенаправления для печати дерева
static const char *redir_str(redir_type t) {
    if (t == REDIR_INPUT) return "<";
    if (t == REDIR_OUTPUT) return ">";
    if (t == REDIR_APPEND) return ">>";
    if (t == REDIR_RDWR) return "<>";
    if (t == REDIR_BOTH_OUT) return "&>";
    return "&>>";
}

// Выделяет память под узел AST через calloc (все указатели = NULL)
node *node_create(node_type type) {
    node *n = calloc(1, sizeof(node));
    if (!n) exit(EXIT_FAILURE);
    n->type = type;
    return n;
}

// Создаёт элемент списка перенаправлений и дублирует строку с именем файла
redir *redir_create(redir_type type, const char *filename) {
    redir *r = malloc(sizeof(redir));
    if (!r) exit(EXIT_FAILURE);
    r->type = type;
    r->filename = strdup(filename);
    if (!r->filename) exit(EXIT_FAILURE);
    r->next = NULL;
    return r;
}

// Освобождает односвязный список перенаправлений
void redirs_free(redir *r) {
    while (r) {
        redir *next = r->next;
        free(r->filename);
        free(r);
        r = next;
    }
}

// Рекурсивно освобождает узел AST, массив его аргументов, перенаправления и поддеревья
void node_free(node *n) {
    if (!n) return;

    for (int i = 0; i < n->argc; i++) free(n->args[i]);
    free((void *)n->args);

    redirs_free(n->redirs);
    node_free(n->body);
    node_free(n->left);
    node_free(n->right);
    free(n);
}

// Выводит дерево команд в консоль с отступами для флага --dump-ast
void node_dump(const node *n, int indent) {
    if (!n) return;

    for (int i = 0; i < indent; i++) printf("  ");
    if (n->timed) printf("TIME ");
    if (n->negate) printf("NOT ");

    if (n->type == NODE_SIMPLE) {
        printf("SIMPLE:");
        for (int i = 0; i < n->argc; i++) printf(" [%s]", n->args[i]);
        for (redir *r = n->redirs; r; r = r->next)
            printf(" (%s %s)", redir_str(r->type), r->filename);
        printf("\n");
    } else if (n->type == NODE_SUBSHELL) {
        printf("SUBSHELL:\n");
        node_dump(n->body, indent + 1);
    } else if (n->type == NODE_GROUP) {
        printf("GROUP:\n");
        node_dump(n->body, indent + 1);
    } else if (n->type == NODE_PIPELINE) {
        printf("PIPELINE (%s):\n", (n->op == TOK_PIPE_AMP) ? "|&" : "|");
        node_dump(n->left, indent + 1);
        node_dump(n->right, indent + 1);
    } else if (n->type == NODE_AND_OR) {
        printf("AND_OR (%s):\n", (n->op == TOK_AND) ? "&&" : "||");
        node_dump(n->left, indent + 1);
        node_dump(n->right, indent + 1);
    } else if (n->type == NODE_LIST) {
        printf("LIST (%s):\n", (n->op == TOK_AMP) ? "&" : ";");
        node_dump(n->left, indent + 1);
        if (n->right) node_dump(n->right, indent + 1);
    }
}

// Сериализует узел AST обратно в строку команды
void node_to_buf(const node *n, char *buf, int max_len) {
    if (!n || max_len <= 1) return;
    int len = (int)strlen(buf);
    if (n->timed) len += snprintf(buf + len, (size_t)(max_len - len), "time ");
    if (n->negate) len += snprintf(buf + len, (size_t)(max_len - len), "! ");
    if (len >= max_len - 1) return;

    if (n->type == NODE_SIMPLE) {
        for (int i = 0; i < n->argc; i++) {
            len += snprintf(buf + len, (size_t)(max_len - len), "%s%s", i ? " " : "", n->args[i]);
            if (len >= max_len - 1) return;
        }
    } else if (n->type == NODE_SUBSHELL) {
        snprintf(buf + len, (size_t)(max_len - len), "( ");
        node_to_buf(n->body, buf, max_len);
        len = (int)strlen(buf);
        snprintf(buf + len, (size_t)(max_len - len), " )");
    } else if (n->type == NODE_GROUP) {
        snprintf(buf + len, (size_t)(max_len - len), "{ ");
        node_to_buf(n->body, buf, max_len);
        len = (int)strlen(buf);
        snprintf(buf + len, (size_t)(max_len - len), "; }");
    } else if (n->type == NODE_PIPELINE) {
        node_to_buf(n->left, buf, max_len);
        len = (int)strlen(buf);
        snprintf(buf + len, (size_t)(max_len - len), (n->op == TOK_PIPE_AMP) ? " |& " : " | ");
        node_to_buf(n->right, buf, max_len);
    } else if (n->type == NODE_AND_OR) {
        node_to_buf(n->left, buf, max_len);
        len = (int)strlen(buf);
        snprintf(buf + len, (size_t)(max_len - len), (n->op == TOK_AND) ? " && " : " || ");
        node_to_buf(n->right, buf, max_len);
    } else if (n->type == NODE_LIST) {
        node_to_buf(n->left, buf, max_len);
        if (n->right) {
            len = (int)strlen(buf);
            snprintf(buf + len, (size_t)(max_len - len), (n->op == TOK_AMP) ? " & " : "; ");
            node_to_buf(n->right, buf, max_len);
        }
    }
}