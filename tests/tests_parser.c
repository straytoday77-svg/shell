// Модульные тесты синтаксического анализатора (парсера)

#include "lexer.h"
#include "parser.h"
#include <stdio.h>
#include <string.h>

static int failed = 0;

// Возвращает строковое обозначение оператора перенаправления
static const char *redir_op(redir_type t) {
    if (t == REDIR_INPUT) return "<";
    if (t == REDIR_OUTPUT) return ">";
    if (t == REDIR_APPEND) return ">>";
    if (t == REDIR_RDWR) return "<>";
    if (t == REDIR_BOTH_OUT) return "&>";
    return "&>>";
}

// Безопасно дописывает строку s в конец буфера buf с учётом его ёмкости cap
static void append_str(char *buf, size_t cap, const char *s) {
    size_t len = strlen(buf);
    if (len < cap) snprintf(buf + len, cap - len, "%s", s);
}

// Дописывает список перенаправлений в строковое представление AST
static void redirs_to_string(const redir *r, char *buf, size_t cap) {
    for (; r != NULL; r = r->next) {
        append_str(buf, cap, redir_op(r->type));
        append_str(buf, cap, r->filename);
    }
}

// Сериализует дерево команд AST в компактную строку для сравнения с эталоном
static void ast_to_string(const node *n, char *buf, size_t cap) {
    if (n == NULL) return;

    if (n->type == NODE_SIMPLE) {
        append_str(buf, cap, "[");
        for (int i = 0; i < n->argc; i++) {
            if (i > 0) append_str(buf, cap, " ");
            append_str(buf, cap, n->args[i]);
        }
        redirs_to_string(n->redirs, buf, cap);
        append_str(buf, cap, "]");
    } else if (n->type == NODE_SUBSHELL) {
        append_str(buf, cap, "(");
        ast_to_string(n->body, buf, cap);
        append_str(buf, cap, ")");
        redirs_to_string(n->redirs, buf, cap);
    } else if (n->type == NODE_PIPELINE) {
        append_str(buf, cap, "{");
        ast_to_string(n->left, buf, cap);
        append_str(buf, cap, (n->op == TOK_PIPE_AMP) ? "|&" : "|");
        ast_to_string(n->right, buf, cap);
        append_str(buf, cap, "}");
    } else if (n->type == NODE_AND_OR) {
        append_str(buf, cap, "{");
        ast_to_string(n->left, buf, cap);
        append_str(buf, cap, (n->op == TOK_AND) ? "&&" : "||");
        ast_to_string(n->right, buf, cap);
        append_str(buf, cap, "}");
    } else if (n->type == NODE_LIST) {
        append_str(buf, cap, "{");
        ast_to_string(n->left, buf, cap);
        append_str(buf, cap, (n->op == TOK_AMP) ? "&" : ";");
        if (n->right != NULL) ast_to_string(n->right, buf, cap);
        append_str(buf, cap, "}");
    }
}

// Проверяет успешный разбор строки input и совпадение структуры AST с expected
static void check(const char *input, const char *expected) {
    token *tokens = NULL;
    if (lexer_run(input, &tokens) != LEX_OK) {
        printf("ОШИБКА лексера на [%s]\n", input);
        failed++;
        return;
    }

    node *ast = NULL;
    char buf[512] = "";
    parse_status st = parse(tokens, &ast);
    tokens_free(tokens);

    if (st != PARSE_OK) {
        printf("ОШИБКА: [%s] вернуло статус %d\n", input, st);
        failed++;
        return;
    }
    ast_to_string(ast, buf, sizeof(buf));
    if (strcmp(buf, expected) != 0) {
        printf("ОШИБКА: [%s]\n  ожидали:    %s\n  получили: %s\n", input, expected, buf);
        failed++;
    }
    node_free(ast);
}

// Проверяет ожидаемый статус ошибки (PARSE_ERROR) или неполного ввода (PARSE_INCOMPLETE)
static void check_status(const char *input, parse_status expected) {
    token *tokens = NULL;
    if (lexer_run(input, &tokens) != LEX_OK) {
        printf("ОШИБКА лексера на [%s]\n", input);
        failed++;
        return;
    }

    node *ast = NULL;
    parse_status st = parse(tokens, &ast);
    tokens_free(tokens);

    if (st != expected) {
        printf("ОШИБКА: [%s] ожидали статус %d, а получили %d\n", input, expected, st);
        failed++;
    }
    node_free(ast);
}

int main(void) {
    // пустой ввод и комментарии
    check("", "");
    check("   \n# комментарий\n", "");

    // простые команды и перенаправления в любой позиции
    check("echo hi", "[echo hi]");
    check("> out echo hi", "[echo hi>out]");
    check("cat <in >>log <>rw &>both &>>app", "[cat<in>>log<>rw&>both&>>app]");

    // конвейеры (левая ассоциативность и перенос строки после |)
    check("a | b |& c", "{{[a]|[b]}|&[c]}");
    check("echo a |\ncat", "{[echo a]|[cat]}");

    // приоритеты &&, ||, ;, & и перевод строки внутри списка
    check("a || b && c", "{{[a]||[b]}&&[c]}");
    check("a; b && c", "{[a];{[b]&&[c]}}");
    check("a\nb", "{[a];[b]}");
    check("sleep 1 &", "{[sleep 1]&}");
    check("a & b &", "{[a]&{[b]&}}");

    // подоболочки, вложенность и общие перенаправления
    check("(echo a; echo b) > out", "({[echo a];[echo b]})>out");
    check("((echo a)) | cat", "{(([echo a]))|[cat]}");

    // незавершённые команды (ожидается PARSE_INCOMPLETE)
    check_status("echo a |", PARSE_INCOMPLETE);
    check_status("echo a |&", PARSE_INCOMPLETE);
    check_status("echo a &&", PARSE_INCOMPLETE);
    check_status("echo a ||", PARSE_INCOMPLETE);
    check_status("(echo a", PARSE_INCOMPLETE);

    // синтаксические ошибки (ожидается PARSE_ERROR)
    check_status("()", PARSE_ERROR);
    check_status(";;", PARSE_ERROR);
    check_status("echo >", PARSE_ERROR);
    check_status("| cat", PARSE_ERROR);
    check_status("echo a )", PARSE_ERROR);

    if (failed == 0) {
        printf("Все тесты парсера прошли успешно\n");
    } else {
        printf("Не прошло тестов: %d\n", failed);
    }
    return failed;
}