// Модуль token: функции очистки и отладочной печати списка лексем

#include <stdio.h>
#include <stdlib.h>

#include "token.h"

// Последовательно проходит по списку токенов и освобождает строку text и сам узел
void tokens_free(token *head) {
    while (head != NULL) {
        token *next = head->next; // запоминаем следующий узел до вызова free(head)
        free(head->text);
        free(head);
        head = next;
    }
}

// Выводит каждый токен на отдельной строке для отладки лексического анализа (--dump-tokens)
void tokens_dump(const token *head) {
    for (const token *t = head; t != NULL; t = t->next) {
        if (t->type == TOK_WORD) {
            printf("WORD [%s]\n", t->text);
        } else if (t->type == TOK_NEWLINE) {
            printf("NEWLINE\n");
        } else {
            printf("OP [%s]\n", t->text);
        }
    }
}