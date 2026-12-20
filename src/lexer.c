// Модуль lexer: лексический анализатор (кавычки, экранирование, операторы, комментарии)

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lexer.h"

// Внутреннее состояние лексера при проходе по входной строке
typedef struct {
    const char *text; // вся строка
    int pos;          // где мы сейчас в строке
    char *word;       // сюда собирается текущее слово
    int word_len;     // сколько символов уже в слове
    int word_quoted;  // 1, если слово содержало кавычки или '\'
    token *head;      // первая лексема списка
    token *tail;      // последняя лексема списка
} lexer;

// Прототипы static функций
static int is_blank(char c);
static int is_operator_char(char c);
static int is_word_end(char c);
static lex_status add_token(lexer *lx, token_type type, const char *text, int len, int quoted);
static lex_status add_operator(lexer *lx, token_type type, int len);
static lex_status read_operator(lexer *lx);
static void add_char(lexer *lx, char c);
static lex_status read_single_quote(lexer *lx);
static lex_status read_double_quote(lexer *lx);
static lex_status read_backslash(lexer *lx);
static lex_status read_word(lexer *lx);

// Главная функция лексера: проходит по всей строке и формирует связный список токенов
lex_status lexer_run(const char *text, token **result) {
    lexer lx = {.text = text};

    *result = NULL;

    // буфер под слово не может превысить длину всей входной строки
    lx.word = malloc(strlen(text) + 1);
    if (!lx.word) {
        return LEX_INTERNAL_ERROR;
    }

    lex_status st = LEX_OK;
    while (st == LEX_OK) {
        while (is_blank(lx.text[lx.pos])) lx.pos++; // пропускаем пробелы и табуляции
        char c = lx.text[lx.pos];

        if (c == '\0') break;
        if (c == '#') {
            // комментарий '#' в начале слова отбрасывает все символы до конца текущей строки
            while (lx.text[lx.pos] != '\0' && lx.text[lx.pos] != '\n') lx.pos++;
        } else if (c == '\n') {
            st = add_operator(&lx, TOK_NEWLINE, 1);
        } else if (c == '\\' && lx.text[lx.pos + 1] == '\n') {
            // продолжение строки вне слова: пропускаем '\' и '\n'
            lx.pos += 2;
            if (lx.text[lx.pos] == '\0') st = LEX_INCOMPLETE;
        } else if (is_operator_char(c)) {
            st = read_operator(&lx);
        } else {
            st = read_word(&lx);
        }
    }

    free(lx.word);
    if (st != LEX_OK) {
        // при ошибке или незавершённом вводе освобождаем уже созданные токены без утечек
        tokens_free(lx.head);
        return st;
    }
    *result = lx.head;
    return LEX_OK;
}

// Возвращает текстовое сообщение об ошибке для вывода в stderr
const char *lex_error_message(lex_status status) {
    if (status == LEX_INTERNAL_ERROR) {
        return "internal error: нехватка памяти";
    }
    return "syntax error: незавершённая или некорректная конструкция";
}

// Проверяет пробельные разделители слов (пробел и табуляция)
static int is_blank(char c) { return c == ' ' || c == '\t'; }

// Проверяет символы, из которых строятся операторы
static int is_operator_char(char c) {
    return c == '|' || c == '&' || c == ';' || c == '(' || c == ')' || c == '<' || c == '>';
}

// Проверяет, заканчивается ли текущее слово (конец строки, '\n', пробел или оператор)
static int is_word_end(char c) {
    return c == '\0' || c == '\n' || is_blank(c) || is_operator_char(c);
}

// Создаёт новый токен, копирует в него len символов из text и добавляет в хвост списка
static lex_status add_token(lexer *lx, token_type type, const char *text, int len, int quoted) {
    token *t = malloc(sizeof(token));
    if (!t) {
        return LEX_INTERNAL_ERROR;
    }
    t->text = malloc((size_t)len + 1); // +1 байт под завершающий нуль '\0'
    if (!t->text) {
        free(t);
        return LEX_INTERNAL_ERROR;
    }
    memcpy(t->text, text, (size_t)len);
    t->text[len] = '\0';
    t->type = type;
    t->quoted = quoted;
    t->next = NULL;

    if (!lx->tail) {
        lx->head = t;
    } else {
        lx->tail->next = t;
    }
    lx->tail = t;
    return LEX_OK;
}

// Добавляет токен-оператор длины len и сдвигает позицию лексера pos на len символов
static lex_status add_operator(lexer *lx, token_type type, int len) {
    lex_status st = add_token(lx, type, lx->text + lx->pos, len, 0);
    lx->pos += len;
    return st;
}

// Распознаёт оператор по правилу максимального совпадения (сначала 3 символа, затем 2, затем 1)
static lex_status read_operator(lexer *lx) {
    char c = lx->text[lx->pos];
    char next = lx->text[lx->pos + 1];

    // трёхсимвольный оператор &>> проверяется раньше двухсимвольного &> и односимвольного &
    if (c == '&' && next == '>' && lx->text[lx->pos + 2] == '>') {
        return add_operator(lx, TOK_APPEND_AMP, 3);
    }

    // двухсимвольные операторы
    if (c == '|' && next == '|') {
        return add_operator(lx, TOK_OR, 2);
    }
    if (c == '&' && next == '&') {
        return add_operator(lx, TOK_AND, 2);
    }
    if (c == '|' && next == '&') {
        return add_operator(lx, TOK_PIPE_AMP, 2);
    }
    if (c == '>' && next == '>') {
        return add_operator(lx, TOK_APPEND, 2);
    }
    if (c == '<' && next == '>') {
        return add_operator(lx, TOK_RDWR, 2);
    }
    if (c == '&' && next == '>') {
        return add_operator(lx, TOK_GREAT_AMP, 2);
    }

    // односимвольные операторы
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

// Добавляет один обработанный символ в буфер текущего слова
static void add_char(lexer *lx, char c) {
    lx->word[lx->word_len] = c;
    lx->word_len++;
}

// Разбирает одинарные кавычки '': все символы внутри (включая '\') сохраняются буквально
static lex_status read_single_quote(lexer *lx) {
    lx->pos++; // пропускаем первую кавычку
    while (lx->text[lx->pos] != '\'') {
        if (lx->text[lx->pos] == '\0') {
            return LEX_INCOMPLETE; // кавычку не закрыли -> ждём ввод
        }
        add_char(lx, lx->text[lx->pos]);
        lx->pos++;
    }
    lx->pos++; // пропускаем вторую кавычку
    return LEX_OK;
}

// Разбирает двойные кавычки "": '\' экранирует только '"', '\' и перевод строки '\n'
static lex_status read_double_quote(lexer *lx) {
    lx->pos++; // пропускаем первую кавычку
    while (lx->text[lx->pos] != '"') {
        char c = lx->text[lx->pos];
        if (c == '\0') {
            return LEX_INCOMPLETE; // кавычку не закрыли
        }
        char next = lx->text[lx->pos + 1]; // c не конец строки

        if (c == '\\' && (next == '"' || next == '\\')) {
            // внутри "" комбинации \" и \\ превращаются в " и \ соответственно
            add_char(lx, next);
            lx->pos += 2;
        } else if (c == '\\' && next == '\n') {
            // продолжение строки внутри кавычек: оба символа (\ и \n) просто удаляются
            lx->pos += 2;
            if (lx->text[lx->pos] == '\0') {
                return LEX_INCOMPLETE;
            }
        } else {
            // перед любым другим символом (например, \t) слэш остаётся обычным символом
            add_char(lx, c);
            lx->pos++;
        }
    }
    lx->pos++; // пропускаем вторую кавычку
    return LEX_OK;
}

// Обрабатывает экранирование символом '\' вне кавычек
static lex_status read_backslash(lexer *lx) {
    char next = lx->text[lx->pos + 1];

    if (next == '\n') {
        // сочетание \ + \n склеивает текущую строку со следующей (line continuation)
        lx->pos += 2;
        return (lx->text[lx->pos] == '\0') ? LEX_INCOMPLETE : LEX_OK;
    }
    if (next == '\0') {
        add_char(lx, '\\'); // \ в самом конце строки - обычный символ
        lx->pos++;
        return LEX_OK;
    }
    // любой другой символ после '\' теряет специальное значение и добавляется буквально
    add_char(lx, next);
    lx->pos += 2;
    return LEX_OK;
}

// Собирает одно слово (склеивает обычные символы, кавычки и экранирования в единый токен)
static lex_status read_word(lexer *lx) {
    lex_status st = LEX_OK;

    lx->word_len = 0;
    lx->word_quoted = 0;
    while (st == LEX_OK && !is_word_end(lx->text[lx->pos])) {
        char c = lx->text[lx->pos];

        if (c == '\'') {
            lx->word_quoted = 1;
            st = read_single_quote(lx);
        } else if (c == '"') {
            lx->word_quoted = 1;
            st = read_double_quote(lx);
        } else if (c == '\\') {
            if (lx->text[lx->pos + 1] != '\n') lx->word_quoted = 1;
            st = read_backslash(lx);
        } else {
            add_char(lx, c);
            lx->pos++;
        }
    }
    if (st != LEX_OK) {
        return st;
    }
    // даже если слово состояло из пустых кавычек "", word_len == 0 и создаётся пустой аргумент
    return add_token(lx, TOK_WORD, lx->word, lx->word_len, lx->word_quoted);
}
