// Модуль terminal: интерфейс чтения и редактирования командной строки в терминале

#ifndef TERMINAL_H
#define TERMINAL_H

#include <stddef.h>

#define COLOR_RESET "\x1b[0m"
#define COLOR_BLACK "\x1b[30m"
#define COLOR_RED "\x1b[31m"
#define COLOR_GREEN "\x1b[32m"
#define COLOR_YELLOW "\x1b[33m"
#define COLOR_BLUE "\x1b[34m"
#define COLOR_MAGENTA "\x1b[35m"
#define COLOR_CYAN "\x1b[36m"
#define COLOR_WHITE "\x1b[37m"

// Статусы возврата функции чтения строки terminal_read_line
enum {
    TERM_READ_OK,    // строка успешно прочитана (заканчивается '\n')
    TERM_READ_EOF,   // нажат Ctrl-D на пустой строке или достигнут конец файла
    TERM_READ_CANCEL // нажат Ctrl-C (текущий ввод отброшен)
};

// Переводит терминал в неканонический режим без эха (raw mode)
void terminal_init(void);

// Возвращает исходные настройки терминала (канонический режим)
void terminal_restore(void);

// Читает одну строку из терминала (в raw mode с приглашением) или из файла/канала
int terminal_read_line(int interactive, int secondary, char *buf, size_t cap);

#endif