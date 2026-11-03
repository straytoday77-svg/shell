
#ifndef TOKEN_H
#define TOKEN_H

typedef enum {
    TOK_WORD,      // слово (кавычки из него уже убраны)
    TOK_PIPE,      // | 
    TOK_AMP,       // & 
    TOK_SEMI,      // ; 
    TOK_AND,       // && 
    TOK_OR,        // || 
    TOK_LPAREN,    // ( 
    TOK_RPAREN,    // ) 
    TOK_LESS,      // < 
    TOK_GREAT,     // > 
    TOK_APPEND,    // >> 
    TOK_GREAT_AMP, // >&
    TOK_NEWLINE    // перевод строки
} token_type;

// Лексемы лежат в односвязном списке
typedef struct token {
    token_type type;
    char *text;           // текст лексемы (у слова без кавычек)
    struct token *next;
} token;

void tokens_free(token *head);
void tokens_dump(const token *head);

#endif
