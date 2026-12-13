
// Модуль lexer: интерфейс лексического анализатора (разбиение строки на токены)

#ifndef LEXER_H
#define LEXER_H

#include "token.h"

// Код результата работы лексического анализатора
typedef enum {
    LEX_OK,            // строка успешно разбита на токены
    LEX_INCOMPLETE,    // незакрытая кавычка или '\' перед концом ввода
    LEX_LOGICAL_ERROR, // синтаксическая/логическая ошибка
    LEX_INTERNAL_ERROR // ошибка памяти
} lex_status;

// Делит строку text на лексемы.
// При успехе в *result попадает начало списка (для пустой строки NULL).
lex_status lexer_run(const char *text, token **result);

// Возвращает описание ошибки лексера по её коду
const char *lex_error_message(lex_status status);

#endif