#ifndef AST_H
#define AST_H

#include "token.h"

// Типы перенаправлений ввода-вывода (<, >, >>)
typedef enum {
    REDIR_INPUT,   // <
    REDIR_OUTPUT,  // >
    REDIR_APPEND   // >>
} redir_type;

// Односвязный список перенаправлений
typedef struct redir {
    redir_type type;
    char *filename;
    struct redir *next;
} redir;

// Типы узлов дерева AST
typedef enum {
    NODE_SIMPLE,    // простая команда (ls -l)
    NODE_SUBSHELL,  // подоболочка (cmd)
    NODE_PIPELINE,  // конвейер (cmd1 | cmd2)
    NODE_AND_OR,    // логическое И / ИЛИ (cmd1 && cmd2 / cmd1 || cmd2)
    NODE_LIST       // список (cmd1 ; cmd2 / cmd1 &)
} node_type;

// Основная структура узла дерева AST
typedef struct node {
    node_type type;

    // Для NODE_SIMPLE: имя команды и её аргументы
    char **args;
    int argc;

    // Для NODE_SIMPLE и NODE_SUBSHELL: список перенаправлений
    redir *redirs;

    // Для NODE_SUBSHELL: тело внутри скобок
    struct node *body;

    // Для бинарных операций (PIPELINE, AND_OR, LIST)
    struct node *left;
    struct node *right;
    token_type op; // тип оператора (| , &&, ||, ;, &)
} node;

// Функции для работы с AST
node *node_create(node_type type);
void node_free(node *n);
void node_dump(const node *n, int indent);

redir *redir_create(redir_type type, const char *filename);
void redirs_free(redir *r);

#endif