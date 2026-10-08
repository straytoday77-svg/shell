
// Делит строку на лексемы: слова и операторы.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lexer.h"

typedef struct {
    const char *text;   // вся строка 
    int pos;            // где мы сейчас в строке 
    char *word;         // сюда собирается текущее слово 
    int word_len;       // сколько символов уже в слове 
    token *head;        // первая лексема списка 
    token *tail;        // последняя лексема списка 
} lexer;

static int is_blank(char c) {
    return c == ' ' || c == '\t';
}

static int is_operator_char(char c) {
    return c == '|' || c == '&' || c == ';' || c == '(' || c == ')'
        || c == '<' || c == '>';
}

// Слово заканчивается на пробеле, переводе строки или операторе
static int is_word_end(char c) {
    return c == '\0' || c == '\n' || is_blank(c) || is_operator_char(c);
}

// Добавляет в конец списка лексему, текст берётся из первых len символов text
static lex_status add_token(lexer *lx, token_type type, const char *text, int len) {
    token *t = malloc(sizeof(token));
    if (t == NULL) {
        return LEX_NO_MEMORY;
    }
    t->text = malloc(len + 1);
    if (t->text == NULL) {
        free(t);
        return LEX_NO_MEMORY;
    }
    memcpy(t->text, text, len);
    t->text[len] = '\0';
    t->type = type;
    t->next = NULL;

    if (lx->tail == NULL) {
        lx->head = t;
    } else {
        lx->tail->next = t;
    }
    lx->tail = t;
    return LEX_OK;
}

// Добавляет оператор из len символов, которые лежат в строке с текущей позиции
static lex_status add_operator(lexer *lx, token_type type, int len) {
    lex_status status = add_token(lx, type, lx->text + lx->pos, len);
    lx->pos += len;
    return status;
}

static lex_status read_operator(lexer *lx) {
    char c = lx->text[lx->pos];
    char next = lx->text[lx->pos + 1];

    if (c == '|' && next == '|') {
        return add_operator(lx, TOK_OR, 2);
    }
    if (c == '&' && next == '&') {
        return add_operator(lx, TOK_AND, 2);
    }
    if (c == '>' && next == '>') {
        return add_operator(lx, TOK_APPEND, 2);
    }

    // операторы, которых нет: |& &> << <> <& >| >&
    if (c == '|' && next == '&') {
        return LEX_UNSUPPORTED;
    }
    if (c == '&' && next == '>') {
        return LEX_UNSUPPORTED;
    }
    if (c == '<' && (next == '<' || next == '>' || next == '&')) {
        return LEX_UNSUPPORTED;
    }
    if (c == '>' && (next == '|' || next == '&')) {
        return LEX_UNSUPPORTED;
    }

    if (c == '|') {
        return add_operator(lx, TOK_PIPE, 1);
    }
    if (c == '&') {
        return add_operator(lx, TOK_AMP, 1);
    }
    if (c == ';') {
        return add_operator(lx, TOK_SEMI, 1);
    }
    if (c == '(') {
        return add_operator(lx, TOK_LPAREN, 1);
    }
    if (c == ')') {
        return add_operator(lx, TOK_RPAREN, 1);
    }
    if (c == '<') {
        return add_operator(lx, TOK_LESS, 1);
    }
    return add_operator(lx, TOK_GREAT, 1);
}

static void add_char(lexer *lx, char c) {
    lx->word[lx->word_len] = c;
    lx->word_len++;
}

static int is_continuation(const lexer *lx) {
    return lx->text[lx->pos] == '\\' && lx->text[lx->pos + 1] == '\n';
}

// Пропускает \ и перевод строки, если после них конец текста
static lex_status skip_continuation(lexer *lx) {
    lx->pos += 2;
    if (lx->text[lx->pos] == '\0') {
        return LEX_INCOMPLETE;
    }
    return LEX_OK;
}

// Одинарные кавычки
static lex_status read_single_quote(lexer *lx) {
    lx->pos++;                       // пропускаем первую кавычку
    while (lx->text[lx->pos] != '\'') {
        if (lx->text[lx->pos] == '\0') {
            return LEX_INCOMPLETE;   // кавычку не закрыли
        }
        add_char(lx, lx->text[lx->pos]);
        lx->pos++;
    }
    lx->pos++;                       // пропускаем вторую кавычку
    return LEX_OK;
}

// Двойные кавычки
static lex_status read_double_quote(lexer *lx) {
    char c;
    char next;

    lx->pos++;                       // пропускаем первую кавычку
    while (lx->text[lx->pos] != '"') {
        c = lx->text[lx->pos];
        if (c == '\0') {
            return LEX_INCOMPLETE;   // кавычку не закрыли
        }
        next = lx->text[lx->pos + 1];   // c не конец строки

        if (c == '\\' && (next == '"' || next == '\\')) {
            add_char(lx, next);
            lx->pos += 2;
        } else if (c == '\\' && next == '\n') {
            lx->pos += 2;            // продолжение строки, в слово ничего не идёт
        } else {
            add_char(lx, c);
            lx->pos++;
        }
    }
    lx->pos++;                       // пропускаем вторую кавычку
    return LEX_OK;
}

// \ вне кавычек
static lex_status read_backslash(lexer *lx) {
    char next = lx->text[lx->pos + 1];

    if (next == '\n') {
        return skip_continuation(lx);
    }
    if (next == '\0') {
        add_char(lx, '\\');          // \ в самом конце строки - обычный символ
        lx->pos++;
        return LEX_OK;
    }
    add_char(lx, next);
    lx->pos += 2;
    return LEX_OK;
}


// Слово из цифр (2) или {fd} перед < или > - это перенаправление
// с номером дескриптора (2>file)
// Кавычки не считаются: "2">file - обычное слово.
static int is_fd_redirect(const lexer *lx, int start) {
    const char *word = lx->text + start;
    int len = lx->pos - start;
    char next = lx->text[lx->pos];
    int i;

    if (next != '<' && next != '>') {
        return 0;
    }
    if (word[0] == '{' && word[len - 1] == '}') {
        return 1;
    }
    for (i = 0; i < len; i++) {
        if (word[i] < '0' || word[i] > '9') {
            return 0;
        }
    }
    return 1;
}

static lex_status read_word(lexer *lx) {
    int start = lx->pos;
    lex_status status = LEX_OK;
    char c;

    lx->word_len = 0;
    while (status == LEX_OK && !is_word_end(lx->text[lx->pos])) {
        c = lx->text[lx->pos];

        if (c == '\'') {
            status = read_single_quote(lx);
        } else if (c == '"') {
            status = read_double_quote(lx);
        } else if (c == '\\') {
            status = read_backslash(lx);
        } else {
            add_char(lx, c);
            lx->pos++;
        }
    }
    if (status != LEX_OK) {
        return status;
    }
    if (is_fd_redirect(lx, start)) {
        return LEX_UNSUPPORTED;
    }
    return add_token(lx, TOK_WORD, lx->word, lx->word_len);
}

// Комментарий: пропускаем всё до конца строки (перевод строки остаётся)
static void skip_comment(lexer *lx) {
    while (lx->text[lx->pos] != '\0' && lx->text[lx->pos] != '\n') {
        lx->pos++;
    }
}

// Разбирает всю строку, добавляя лексемы в список
static lex_status lex_all(lexer *lx) {
    lex_status status = LEX_OK;
    char c;

    while (status == LEX_OK) {
        while (is_blank(lx->text[lx->pos])) {
            lx->pos++;
        }
        c = lx->text[lx->pos];

        if (c == '\0') {
            break;
        } else if (c == '#') {
            skip_comment(lx);        // # в начале слова
        } else if (c == '\n') {
            status = add_operator(lx, TOK_NEWLINE, 1);
        } else if (is_continuation(lx)) {
            status = skip_continuation(lx);
        } else if (is_operator_char(c)) {
            status = read_operator(lx);
        } else {
            status = read_word(lx);
        }
    }
    return status;
}

lex_status lexer_run(const char *text, token **result) {
    lexer lx;
    lex_status status;

    *result = NULL;
    lx.text = text;
    lx.pos = 0;
    lx.word_len = 0;
    lx.head = NULL;
    lx.tail = NULL;

    // слово не длиннее всей строки
    lx.word = malloc(strlen(text) + 1);
    if (lx.word == NULL) {
        return LEX_NO_MEMORY;
    }

    status = lex_all(&lx);
    free(lx.word);

    if (status != LEX_OK) {
        tokens_free(lx.head);
        return status;
    }
    *result = lx.head;
    return LEX_OK;
}

void tokens_free(token *head) {
    token *next;

    while (head != NULL) {
        next = head->next;
        free(head->text);
        free(head);
        head = next;
    }
}

void tokens_dump(const token *head) {
    const token *t;

    for (t = head; t != NULL; t = t->next) {
        if (t->type == TOK_WORD) {
            printf("WORD [%s]\n", t->text);
        } else if (t->type == TOK_NEWLINE) {
            printf("NEWLINE\n");
        } else {
            printf("OP [%s]\n", t->text);
        }
    }
}

const char *lex_error_message(lex_status status) {
    if (status == LEX_INCOMPLETE) {
        return "syntax error: неожиданный конец ввода";
    }
    if (status == LEX_UNSUPPORTED) {
        return "syntax error: неподдерживаемый оператор или перенаправление";
    }
    return "недостаточно памяти";
}
