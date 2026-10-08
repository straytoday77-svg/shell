
// Читает строки с клавиатуры и печатает лексемы каждой строки.

#include <stdio.h>

#include "lexer.h"

#define MAX_LINE 1000

// Читает одну строку (вместе с '\n') в buf. Возвращает 0, если ввод закончился
static int read_line(char *buf) {
    int len = 0;
    int c = fgetc(stdin);

    while (c != EOF && len < MAX_LINE - 1) {
        buf[len] = c;
        len++;
        if (c == '\n') {
            break;
        }
        c = fgetc(stdin);
    }
    buf[len] = '\0';
    return len > 0;
}

int main(void) {
    char line[MAX_LINE];
    token *tokens;
    lex_status status;

    printf("lex> ");
    while (read_line(line)) {
        status = lexer_run(line, &tokens);
        if (status == LEX_OK) {
            tokens_dump(tokens);
            tokens_free(tokens);
        } else {
            printf("shell: %s\n", lex_error_message(status));
        }
        printf("lex> ");
    }
    printf("\n");
    return 0;
}
