
#include <stdio.h>
#include <string.h>
#include "lexer.h"
#include "parser.h"

#define MAX_LINE 1000

static int read_line(char *buf) {
    int len = 0;
    int c = fgetc(stdin);

    while (c != EOF && len < MAX_LINE - 1) {
        buf[len] = c;
        len++;
        if (c == '\n') break;
        c = fgetc(stdin);
    }
    buf[len] = '\0';
    return len > 0;
}

int main(int argc, char **argv) {
    int dump_ast = 0;
    if (argc > 1 && strcmp(argv[1], "--dump-ast") == 0) {
        dump_ast = 1;
    }

    char line[MAX_LINE];
    token *tokens;
    lex_status status;

    printf("shell> ");
    while (read_line(line)) {
        status = lexer_run(line, &tokens);
        if (status == LEX_OK) {
            node *ast = parser(tokens);
            if (ast) {
                if (dump_ast) {
                    node_dump(ast, 0);
                } else {
                    printf("[AST построен успешно]\n");
                }
                node_free(ast);
            } else {
                printf("shell: syntax error: неверный синтаксис команды\n");
            }
            tokens_free(tokens);
        } else {
            printf("shell: %s\n", lex_error_message(status));
        }
        printf("shell> ");
    }
    printf("\n");
    return 0;
}