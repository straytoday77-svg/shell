#ifndef EXEC_H
#define EXEC_H

#include "ast.h"

// Запускает дерево и возвращает 0, если успех
int exec_ast(node *n);

#endif