// Модуль builtins: интерфейс проверки и выполнения встроенных команд интерпретатора

#ifndef BUILTINS_H
#define BUILTINS_H

#include "ast.h"

// Возвращает 1, если имя cmd совпадает с одной из встроенных команд базового набора, иначе 0
int is_builtin(const char *cmd);

// Выполняет встроенную команду в текущем процессе
// При вызове exit или фатальной ошибке неинтерактивного exec выставляет *should_exit = 1.
int run_builtin(const node *n, int last_status, int *should_exit, int *exit_code);

#endif