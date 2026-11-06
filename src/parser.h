#ifndef PARSER_H
#define PARSER_H

#include "token.h"
#include "ast.h"

// При ошибке разбора возвращает NULL
node *parse(const token *tokens);

#endif