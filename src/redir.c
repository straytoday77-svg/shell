// Модуль redir: открытие файлов и настройка стандартных дескрипторов (<, >, >>, <>, &>, &>>)

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "redir.h"

// Применяет список перенаправлений слева направо (вызывается в потомке или для builtin)
int apply_redirs(const redir *r) {
    while (r) {
        int fd = -1;
        errno = 0;
        // повторяем системный вызов open при прерывании сигналом (EINTR)
        do {
            if (r->type == REDIR_INPUT)
                fd = open(r->filename, O_RDONLY);
            else if (r->type == REDIR_OUTPUT || r->type == REDIR_BOTH_OUT)
                fd = open(r->filename, O_WRONLY | O_CREAT | O_TRUNC, 0666);
            else if (r->type == REDIR_APPEND || r->type == REDIR_BOTH_APPEND)
                fd = open(r->filename, O_WRONLY | O_CREAT | O_APPEND, 0666);
            else if (r->type == REDIR_RDWR)
                fd = open(r->filename, O_RDWR | O_CREAT, 0666);
        } while (fd < 0 && errno == EINTR);

        if (fd < 0) {
            fprintf(stderr, "mysh: %s: %s\n", r->filename, strerror(errno));
            return -1;
        }

        // перенаправляем нужный стандартный дескриптор (0, 1 или оба: 1 и 2) на открытый файл
        if (r->type == REDIR_INPUT || r->type == REDIR_RDWR) {
            dup2(fd, STDIN_FILENO);
        } else if (r->type == REDIR_OUTPUT || r->type == REDIR_APPEND) {
            dup2(fd, STDOUT_FILENO);
        } else {
            // для &> и &>> файл открыт один раз: stdout и stderr делят одну позицию в файле
            dup2(fd, STDOUT_FILENO);
            dup2(fd, STDERR_FILENO);
        }

        // закрываем исходный временный дескриптор, чтобы не было утечки файловых дескрипторов
        if (fd > STDERR_FILENO) close(fd);
        r = r->next;
    }
    return 0;
}