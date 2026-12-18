// Модульные тесты лексического анализатора

#include <stdio.h>
#include <string.h>

#include "lexer.h"

static int failed = 0;

// Безопасно дописывает строку s в конец буфера buf с учётом его ёмкости cap
static void append_str(char *buf, size_t cap, const char *s) {
    size_t len = strlen(buf);
    if (len < cap) snprintf(buf + len, cap - len, "%s", s);
}

// Сериализует список токенов в компактную строку вида "[word]|[word]NL" для сравнения с эталоном
static void tokens_to_string(const token *head, char *buf, size_t cap) {
    if (cap == 0) return;
    buf[0] = '\0';
    for (const token *t = head; t != NULL; t = t->next) {
        if (t->type == TOK_WORD) {
            append_str(buf, cap, "[");
            append_str(buf, cap, t->text);
            append_str(buf, cap, "]");
        } else if (t->type == TOK_NEWLINE) {
            append_str(buf, cap, "NL");
        } else {
            append_str(buf, cap, t->text);
        }
    }
}

// Проверяет успешный разбор строки input и совпадение потока токенов с expected
static void check(const char *input, const char *expected) {
    token *tokens = NULL;
    char buf[512];
    lex_status status = lexer_run(input, &tokens);

    if (status != LEX_OK) {
        printf("ОШИБКА: [%s] дало ошибку\n", input);
        failed++;
        return;
    }
    tokens_to_string(tokens, buf, sizeof(buf));
    if (strcmp(buf, expected) != 0) {
        printf("ОШИБКА: [%s]\n  ожидали:    %s\n  получили: %s\n", input, expected, buf);
        failed++;
    }
    tokens_free(tokens);
}

// Проверяет ожидаемый статус ошибки или неполного ввода (например, LEX_INCOMPLETE)
static void check_status(const char *input, lex_status expected) {
    token *tokens = NULL;
    lex_status status = lexer_run(input, &tokens);

    if (status != expected) {
        printf("ОШИБКА: [%s] ожидали статус %d, а получили %d\n", input, expected, status);
        failed++;
    }
    tokens_free(tokens);
}

int main(void) {
    // базовое разбиение на слова и операторы (правило максимального совпадения)
    check("", "");
    check("echo hello   world", "[echo][hello][world]");
    check("a|b", "[a]|[b]");
    check("a |& b", "[a]|&[b]");
    check("a && b || c", "[a]&&[b]||[c]");
    check("a;b&c", "[a];[b]&[c]");
    check("(ls) >out", "([ls])>[out]");
    check("cat <in >>log <>rw &>both &>>both_app", "[cat]<[in]>>[log]<>[rw]&>[both]&>>[both_app]");
    check("a &&& b", "[a]&&&[b]");
    check("a\nb", "[a]NL[b]");

    // одинарные и двойные кавычки, склейка частей слова, пустые кавычки
    check("echo 'a  b'", "[echo][a  b]");
    check("echo '\\n'", "[echo][\\n]");
    check("echo \"a|b\"", "[echo][a|b]");
    check("echo \"a\\tb\"", "[echo][a\\tb]");
    check("echo \"a\\\"b\"", "[echo][a\"b]");
    check("a\"b c\"d", "[ab cd]");
    check("echo ''", "[echo][]");

    // экранирование символом '\' и продолжение строки '\' + '\n'
    check("a\\ b", "[a b]");
    check("a\\|b", "[a|b]");
    check("echo a \\\nb", "[echo][a][b]");

    // комментарии '#' (действуют только в начале слова вне кавычек)
    check("echo hi # comment", "[echo][hi]");
    check("echo a#b", "[echo][a#b]");

    // слова с цифрами перед операторами перенаправления
    check("echo 2>file", "[echo][2]>[file]");
    check("echo \"2\">file", "[echo][2]>[file]");

    // незавершённый ввод (возвращает LEX_INCOMPLETE для запроса следующей строки)
    check_status("echo 'abc", LEX_INCOMPLETE);
    check_status("echo \"abc", LEX_INCOMPLETE);
    check_status("echo a \\\n", LEX_INCOMPLETE);

    if (failed == 0) {
        printf("Все тесты лексера прошли успешно\n");
    } else {
        printf("Не прошло тестов: %d\n", failed);
    }
    return failed;
}
