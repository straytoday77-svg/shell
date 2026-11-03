
#include <stdio.h>
#include <stdlib.h>
#include "token.h"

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
            printf("WORD [%s]\n", t-> text);
        } else if (t->type == TOK_NEWLINE) {
            printf("NEWLINE\n");
        } else {
            printf("OP [%s]\n", t->text);
        }
    }
}