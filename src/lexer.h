
// lexer.h - лексер: делит строку на лексемы (слова и операторы).


#ifndef LEXER_H
#define LEXER_H

typedef enum {
    TOK_WORD,     // слово (кавычки из него уже убраны)
    TOK_PIPE,     // | 
    TOK_AMP,      // & 
    TOK_SEMI,     // ; 
    TOK_AND,      // && 
    TOK_OR,       // || 
    TOK_LPAREN,   // ( 
    TOK_RPAREN,   // ) 
    TOK_LESS,     // < 
    TOK_GREAT,    // > 
    TOK_APPEND,   // >> 
    TOK_NEWLINE   // перевод строки
} token_type;

// Лексемы лежат в односвязном списке
typedef struct token {
    token_type type;
    char *text;           // текст лексемы (у слова без кавычек)
    struct token *next;
} token;

typedef enum {
    LEX_OK,
    LEX_INCOMPLETE,   // не закрыта кавычка или в конце \, нужно дописать строку
    LEX_UNSUPPORTED,  // конструкция, которой нет (например << или 2>)
    LEX_NO_MEMORY
} lex_status;


// Делит строку text на лексемы.
// При успехе в *result попадает начало списка (для пустой строки NULL).
// При ошибке в *result будет NULL.
lex_status lexer_run(const char *text, token **result);

// Освобождает список лексем
void tokens_free(token *head);

// Печатает лексемы
void tokens_dump(const token *head);

const char *lex_error_message(lex_status status);

#endif