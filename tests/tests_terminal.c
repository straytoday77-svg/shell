// Модульные тесты ввода (terminal: чтение из канала и редактирование в raw mode)

#undef _POSIX_C_SOURCE
#define _XOPEN_SOURCE 700 // NOLINT(bugprone-reserved-identifier)

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "terminal.h"

static int failed = 0;

// Пишет строку в канал и проверяет неинтерактивное чтение terminal_read_line(0, ...)
static void check_pipe(const char *input, size_t cap, int exp_status, const char *exp_text) {
    int pfd[2];
    if (pipe(pfd) < 0) {
        perror("pipe");
        failed++;
        return;
    }
    size_t len = strlen(input);
    if (len > 0 && write(pfd[1], input, len) != (ssize_t)len) {
        perror("write");
        close(pfd[0]);
        close(pfd[1]);
        failed++;
        return;
    }
    close(pfd[1]);

    int old_in = dup(STDIN_FILENO);
    if (old_in < 0) {
        perror("dup");
        close(pfd[0]);
        failed++;
        return;
    }
    dup2(pfd[0], STDIN_FILENO);
    close(pfd[0]);

    char buf[128] = "";
    int st = terminal_read_line(0, 0, buf, cap);

    dup2(old_in, STDIN_FILENO);
    close(old_in);

    if (st != exp_status || (exp_status == TERM_READ_OK && strcmp(buf, exp_text) != 0)) {
        printf("ОШИБКА (pipe) на [%s]:\n  ожидали:  st=%d, [%s]\n  получили: st=%d, [%s]\n", input,
               exp_status, exp_text, st, buf);
        failed++;
    }
}

// Проверяет последовательное чтение нескольких строк из одного канала до EOF
static void check_pipe_multiline(void) {
    int pfd[2];
    if (pipe(pfd) < 0) {
        perror("pipe");
        failed++;
        return;
    }
    const char *data = "first\nsecond\n";
    if (write(pfd[1], data, strlen(data)) < 0) {
        perror("write");
        close(pfd[0]);
        close(pfd[1]);
        failed++;
        return;
    }
    close(pfd[1]);

    int old_in = dup(STDIN_FILENO);
    if (old_in < 0) {
        perror("dup");
        close(pfd[0]);
        failed++;
        return;
    }
    dup2(pfd[0], STDIN_FILENO);
    close(pfd[0]);

    char b1[64], b2[64], b3[64];
    int s1 = terminal_read_line(0, 0, b1, sizeof(b1));
    int s2 = terminal_read_line(0, 0, b2, sizeof(b2));
    int s3 = terminal_read_line(0, 0, b3, sizeof(b3));

    dup2(old_in, STDIN_FILENO);
    close(old_in);

    if (s1 != TERM_READ_OK || strcmp(b1, "first\n") != 0 || s2 != TERM_READ_OK ||
        strcmp(b2, "second\n") != 0 || s3 != TERM_READ_EOF) {
        printf("ОШИБКА (pipe multiline): получили s1=%d [%s], s2=%d [%s], s3=%d\n", s1, b1, s2, b2,
               s3);
        failed++;
    }
}

// Проверяет интерактивный ввод через псевдотерминал (PTY): raw mode, стрелки, Backspace, Ctrl-C/D
static void check_tty(const char *keys, int secondary, size_t cap, int exp_status,
                      const char *exp_text) {
    int master = posix_openpt(O_RDWR | O_NOCTTY);
    if (master < 0 || grantpt(master) < 0 || unlockpt(master) < 0) {
        perror("pty");
        if (master >= 0) close(master);
        failed++;
        return;
    }
    char *name = ptsname(master);
    int slave = name ? open(name, O_RDWR | O_NOCTTY) : -1;
    if (slave < 0) {
        perror("open slave");
        close(master);
        failed++;
        return;
    }

    int old_in = dup(STDIN_FILENO);
    int old_err = dup(STDERR_FILENO);
    if (old_in < 0 || old_err < 0) {
        perror("dup");
        if (old_in >= 0) close(old_in);
        if (old_err >= 0) close(old_err);
        close(master);
        close(slave);
        failed++;
        return;
    }

    // дочерний процесс ждёт включения raw mode (сброса ICANON) и отправляет байты нажатий клавиш
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        close(old_in);
        close(old_err);
        close(master);
        close(slave);
        failed++;
        return;
    }
    if (pid == 0) {
        close(old_in);
        close(old_err);
        struct termios t;
        struct timespec ts = {0, 1000000};
        while (tcgetattr(slave, &t) == 0 && (t.c_lflag & ICANON)) nanosleep(&ts, NULL);
        size_t len = strlen(keys);
        if (len > 0 && write(master, keys, len) != (ssize_t)len) _exit(1);
        close(master);
        close(slave);
        _exit(0);
    }

    int null_fd = open("/dev/null", O_WRONLY);
    dup2(slave, STDIN_FILENO);
    if (null_fd >= 0) {
        dup2(null_fd, STDERR_FILENO);
        close(null_fd);
    }

    char buf[128] = "";
    int st = terminal_read_line(1, secondary, buf, cap);

    dup2(old_in, STDIN_FILENO);
    dup2(old_err, STDERR_FILENO);
    close(old_in);
    close(old_err);
    waitpid(pid, NULL, 0);

    // проверяем, что после выхода терминал снова в каноническом режиме с эхом и сигналами
    struct termios after;
    int restored = (tcgetattr(slave, &after) == 0 &&
                    (after.c_lflag & (ICANON | ECHO | ISIG)) == (ICANON | ECHO | ISIG));
    close(master);
    close(slave);

    if (!restored) {
        printf("ОШИБКА (tty): режим терминала не восстановлен\n");
        failed++;
    }
    if (st != exp_status || (exp_status == TERM_READ_OK && strcmp(buf, exp_text) != 0)) {
        printf("ОШИБКА (tty): ожидали st=%d [%s], получили st=%d [%s]\n", exp_status, exp_text, st,
               buf);
        failed++;
    }
}

int main(void) {
    // неинтерактивное чтение из файла / канала
    check_pipe("echo hi\n", 128, TERM_READ_OK, "echo hi\n");
    check_pipe("pwd", 128, TERM_READ_OK, "pwd");
    check_pipe("", 128, TERM_READ_EOF, "");
    check_pipe("abcdef\n", 5, TERM_READ_OK, "abcd");
    check_pipe("abc\n", 1, TERM_READ_EOF, "");
    check_pipe_multiline();

    // интерактивное редактирование в raw mode через PTY
    check_tty("ls\n", 0, 128, TERM_READ_OK, "ls\n");
    check_tty("abx\x7f"
              "c\n",
              0, 128, TERM_READ_OK, "abc\n");                           // Backspace (0x7f)
    check_tty("abx\bc\n", 0, 128, TERM_READ_OK, "abc\n");               // Backspace (0x08)
    check_tty("ac\x1b[Db\n", 0, 128, TERM_READ_OK, "abc\n");            // стрелка влево + вставка
    check_tty("axc\x1b[D\x7f\x1b[Cd\n", 0, 128, TERM_READ_OK, "acd\n"); // удаление и →
    check_tty("\x1b[D\x1b[Da\x1b[C\x1b[Cb\n", 0, 128, TERM_READ_OK, "ab\n"); // границы строки
    check_tty("ok\x1b[A!\n", 0, 128, TERM_READ_OK, "ok!\n");                 // неизв. escape-посл.
    check_tty("\x04", 0, 128, TERM_READ_EOF, "");          // Ctrl-D на пустой строке
    check_tty("hi\x04!\n", 0, 128, TERM_READ_OK, "hi!\n"); // Ctrl-D на непустой строке
    check_tty("echo\x03", 0, 128, TERM_READ_CANCEL, "");   // Ctrl-C сбрасывает ввод
    check_tty("end\n", 1, 128, TERM_READ_OK, "end\n");     // вторичное приглашение "> "
    check_tty("abcdef\n", 0, 5, TERM_READ_OK, "abc\n");    // ограничение буфера

    if (failed == 0) {
        printf("Все тесты ввода прошли успешно\n");
    } else {
        printf("Не прошло тестов: %d\n", failed);
    }
    return failed;
}