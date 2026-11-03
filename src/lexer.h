
// lexer.h - лексер: делит строку на лексемы (слова и операторы).


#ifndef LEXER_H
#define LEXER_H
#include "token.h"

typedef enum {
    LEX_OK,
    LEX_LOGICAL_ERROR,   // логическая ошибка
    LEX_INTERNAL_ERROR   // внутренняя ошибка
} lex_status;


// Делит строку text на лексемы.
// При успехе в *result попадает начало списка (для пустой строки NULL).
// При ошибке в *result будет NULL.
lex_status lexer_run(const char *text, token **result);

const char *lex_error_message(lex_status status);

#endif