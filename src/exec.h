// Модуль exec: интерфейс исполнителя дерева команд (AST)

#ifndef EXEC_H
#define EXEC_H

#include "ast.h"

// Обходит дерево команд n, запускает процессы/встроенные команды и возвращает код завершения
int exec_ast(const node *n, int last_status, int *should_exit, int *exit_code);

#endif