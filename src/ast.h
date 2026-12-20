// Модуль ast: структуры абстрактного синтаксического дерева (AST) и перенаправлений

#ifndef AST_H
#define AST_H

#include "token.h"

// Типы перенаправлений ввода-вывода
typedef enum {
    REDIR_INPUT,      // < (чтение на дескриптор 0)
    REDIR_OUTPUT,     // > (запись с обрезанием на дескриптор 1)
    REDIR_APPEND,     // >> (дозапись в конец на дескриптор 1)
    REDIR_RDWR,       // <> файл  (чтение и запись на дескриптор 0)
    REDIR_BOTH_OUT,   // &> файл  (запись stdout и stderr в один файл)
    REDIR_BOTH_APPEND // &>> файл (дозапись stdout и stderr в один файл)
} redir_type;

// Узел односвязного списка перенаправлений команды (применяются слева направо)
typedef struct redir {
    redir_type type;    // тип перенаправления
    char *filename;     // имя целевого файла
    struct redir *next; // следующее перенаправление в списке
} redir;

// Типы узлов дерева AST
typedef enum {
    NODE_SIMPLE,   // простая команда: имя, аргументы и список перенаправлений
    NODE_SUBSHELL, // подоболочка: ( список ) с возможными перенаправлениями
    NODE_GROUP,    // группа команд: { список; } (выполняется в текущем процессе)
    NODE_PIPELINE, // конвейер: left | right или left |& right
    NODE_AND_OR,   // условное выполнение: left && right или left || right
    NODE_LIST      // список команд: left ; right или фоновый запуск left & right
} node_type;

// Узел абстрактного синтаксического дерева команд
typedef struct node {
    node_type type;     // тип узла
    char **args;        // массив аргументов для NODE_SIMPLE (args[0] - имя команды)
    int argc;           // количество элементов в args
    redir *redirs;      // список перенаправлений (для NODE_SIMPLE и NODE_SUBSHELL)
    struct node *body;  // внутренний список команд для NODE_SUBSHELL и NODE_GROUP
    struct node *left;  // левое поддерево для бинарных узлов (PIPELINE, AND_OR, LIST)
    struct node *right; // правое поддерево для бинарных узлов
    token_type op;      // оператор узла (TOK_PIPE, TOK_AND, TOK_OR, TOK_SEMI, TOK_AMP и др)
    int negate;         // 1, если перед конвейером стояло ! (инверсия кода возврата)
    int timed;          // 1, если перед конвейером стояло time (замер времени)
} node;

// Функции для работы с AST

// Выделяет и обнуляет новый узел AST заданного типа
node *node_create(node_type type);

// Рекурсивно освобождает весь узел AST и все его дочерние поддеревья
void node_free(node *n);

// Печатает структуру AST с отступами (для флага --dump-ast)
void node_dump(const node *n, int indent);

// Восстанавливает текстовое представление команды из AST (для вывода в jobs/fg/bg)
void node_to_buf(const node *n, char *buf, int max_len);

// Создаёт новый узел списка перенаправлений
redir *redir_create(redir_type type, const char *filename);

// Освобождает весь список перенаправлений
void redirs_free(redir *r);

#endif