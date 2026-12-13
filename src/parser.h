// Модуль parser: интерфейс синтаксического анализатора (построение AST из токенов)

#ifndef PARSER_H
#define PARSER_H

#include "ast.h"
#include "token.h"

// Результат синтаксического разбора списка токенов
typedef enum {
    PARSE_OK,         // дерево команд успешно построено (или ввод пуст)
    PARSE_INCOMPLETE, // команда обрывается после оператора или внутри '(' - нужна новая строка
    PARSE_ERROR       // синтаксическая ошибка в грамматике (код возврата 2)
} parse_status;

// Строит дерево команд AST из списка токенов методом рекурсивного спуска
parse_status parse(const token *tokens, node **result);

#endif