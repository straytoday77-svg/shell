// Модуль main: точка входа интерпретатора mysh, разбор аргументов запуска и главный цикл REPL

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "exec.h"
#include "jobs.h"
#include "lexer.h"
#include "parser.h"
#include "terminal.h"

#define MAX_CMD 8192

// Прогоняет накопленный буфер через фазы: лексер -> парсер -> исполнитель
// Возвращает 0, если команда не завершена (LEX_INCOMPLETE / PARSE_INCOMPLETE), и 1 иначе
static int run_buffer(const char *buf, int mode, int interactive, int *last_status,
                      int *should_exit, int *exit_code) {
    token *tokens = NULL;
    lex_status lst = lexer_run(buf, &tokens);
    if (lst == LEX_INCOMPLETE) return 0; // незакрытая кавычка или '\', то ждём следующую строку
    if (lst != LEX_OK) {
        fprintf(stderr, "mysh: %s\n", lex_error_message(lst));
        *last_status = 2;
        if (!interactive) {
            *should_exit = 1;
            *exit_code = 2;
        }
        return 1;
    }

    // отладочный режим --dump-tokens: печатаем поток лексем и завершаем работу
    if (mode == 1) {
        tokens_dump(tokens);
        tokens_free(tokens);
        *should_exit = 1;
        return 1;
    }

    node *ast = NULL;
    parse_status pst = parse(tokens, &ast);
    tokens_free(tokens);
    if (pst == PARSE_INCOMPLETE) return 0; // оборванный оператор (| / && / () -> ждём продолжение
    if (pst == PARSE_ERROR) {
        fprintf(stderr, "mysh: syntax error: неверный синтаксис\n");
        *last_status = 2;
        if (!interactive) {
            *should_exit = 1;
            *exit_code = 2;
        }
        return 1;
    }

    // отладочный режим --dump-ast: печатаем дерево команд и завершаем работу
    if (mode == 2) {
        if (ast) {
            node_dump(ast, 0);
            node_free(ast);
        }
        *should_exit = 1;
        return 1;
    }

    // выполняем построенное дерево команд и освобождаем его память
    if (ast) {
        *last_status = exec_ast(ast, *last_status, should_exit, exit_code);
        node_free(ast);
    }
    return 1;
}

int main(int argc, char **argv) {
    int mode = 0; // 0 = обычный режим, 1 = --dump-tokens, 2 = --dump-ast
    if (argc > 1 && strcmp(argv[1], "--dump-tokens") == 0)
        mode = 1;
    else if (argc > 1 && strcmp(argv[1], "--dump-ast") == 0)
        mode = 2;

    // режим выполнения одной строки: mysh -c 'команда'
    if (argc > 1 && strcmp(argv[1], "-c") == 0) {
        if (argc < 3) {
            fprintf(stderr, "mysh: -c: нужен аргумент\n");
            return 2;
        }
        jobs_init(0);
        int status = 0, exit_flag = 0, exit_code = 0;
        if (!run_buffer(argv[2], 0, 0, &status, &exit_flag, &exit_code)) {
            fprintf(stderr, "mysh: syntax error: незавершённая команда\n");
            return 2;
        }
        return exit_flag ? exit_code : status;
    }

    // интерактивный режим включается только тогда, когда stdin связан с терминалом (isatty)
    int interactive = (mode == 0 && isatty(STDIN_FILENO));
    jobs_init(interactive);

    char line[MAX_CMD];
    char accum[MAX_CMD] = ""; // буфер для склейки многострочных команд
    int secondary = 0, status = 0, exit_flag = 0, exit_code = 0;

    while (!exit_flag) {
        // перед выводом основного приглашения проверяем фоновые задания и печатаем уведомления
        if (!secondary) jobs_check_bg(interactive);

        int r = terminal_read_line(interactive, secondary, line, sizeof(line));
        if (r == TERM_READ_CANCEL) {
            // при Ctrl-C сбрасываем буфер команды и возвращаем обычное приглашение
            accum[0] = '\0';
            secondary = 0;
            status = 130;
            continue;
        }
        if (r == TERM_READ_EOF) {
            if (secondary) {
                fprintf(stderr, "mysh: syntax error: неожиданный конец ввода\n");
                status = 2;
            }
            break;
        }

        size_t accum_len = strlen(accum);
        size_t line_len = strlen(line);
        if (accum_len + line_len >= sizeof(accum)) {
            fprintf(stderr, "mysh: команда слишком длинная\n");
            accum[0] = '\0';
            secondary = 0;
            status = 2;
            if (!interactive) break;
            continue;
        }
        memcpy(accum + accum_len, line, line_len + 1);

        if (run_buffer(accum, mode, interactive, &status, &exit_flag, &exit_code)) {
            accum[0] = '\0';
            secondary = 0;
        } else {
            // команда не завершена - на следующей итерации покажем вторичное приглашение "> "
            secondary = 1;
        }
    }

    // при завершении интерактивного сеанса отправляем SIGHUP всем оставшимся заданиям
    if (interactive) jobs_hangup_all();
    return exit_flag ? exit_code : status;
}