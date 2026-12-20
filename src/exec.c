// Модуль exec: выполнение простых команд, конвейеров, логических списков и подоболочек

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "builtins.h"
#include "exec.h"
#include "jobs.h"
#include "redir.h"

// Прототипы локальных функций
static int exec_simple(const node *n, int bg, int last_status, int *should_exit, int *exit_code);
static int exec_pipeline(const node *n, int bg, int last_status);
static int exec_subshell(const node *n, int bg, int last_status);
static void restore_fds(int in, int out, int err);
static void run_external(const node *n);
static int exec_node(const node *n, int last_status, int *should_exit, int *exit_code);
static int exec_group(const node *n, int last_status, int *should_exit, int *exit_code);
static void print_time_report(const struct timespec *t0, const struct timespec *t1,
                              const struct rusage *r0, const struct rusage *r1);

// Формирует NULL-терминированный массив argv и заменяет образ дочернего процесса через execvp
static void run_external(const node *n) {
    char **argv = (char **)malloc(sizeof(char *) * (size_t)(n->argc + 1));
    if (!argv) exit(EXIT_FAILURE);
    for (int i = 0; i < n->argc; i++) argv[i] = n->args[i];
    argv[n->argc] = NULL; // требование execvp: массив аргументов должен заканчиваться NULL

    execvp(argv[0], argv);
    // сюда управление доходит только при ошибке execvp: 127 - файл не найден, 126 - нет
    // прав/каталог
    int code = (errno == ENOENT) ? 127 : 126;
    fprintf(stderr, "mysh: %s: %s\n", argv[0], strerror(errno));
    free((void *)argv);
    exit(code); // дочерний процесс ни в коем случае не должен возвращаться в цикл парсера
}

// Восстанавливает исходные дескрипторы 0, 1, 2 после выполнения встроенной команды с редиректами
static void restore_fds(int in, int out, int err) {
    if (in >= 0) {
        dup2(in, STDIN_FILENO);
        close(in);
    }
    if (out >= 0) {
        dup2(out, STDOUT_FILENO);
        close(out);
    }
    if (err >= 0) {
        dup2(err, STDERR_FILENO);
        close(err);
    }
}

// Печатает строку времени в формате bash: <label>\t<m>m<s>.<ms>s
static void print_time_line(const char *label, long long ms) {
    if (ms < 0) ms = 0;
    fprintf(stderr, "%s\t%lldm%lld.%03llds\n", label, ms / 60000, (ms % 60000) / 1000, ms % 1000);
}

// Печатает реальное и суммарное процессорное время (user/sys) всех завершённых потомков
static void print_time_report(const struct timespec *t0, const struct timespec *t1,
                              const struct rusage *r0, const struct rusage *r1) {
    long long real_ms =
        ((long long)(t1->tv_sec - t0->tv_sec) * 1000) + ((t1->tv_nsec - t0->tv_nsec) / 1000000);
    long long user_ms = ((long long)(r1->ru_utime.tv_sec - r0->ru_utime.tv_sec) * 1000) +
                        ((r1->ru_utime.tv_usec - r0->ru_utime.tv_usec) / 1000);
    long long sys_ms = ((long long)(r1->ru_stime.tv_sec - r0->ru_stime.tv_sec) * 1000) +
                       ((r1->ru_stime.tv_usec - r0->ru_stime.tv_usec) / 1000);
    print_time_line("real", real_ms);
    print_time_line("user", user_ms);
    print_time_line("sys", sys_ms);
}

// Главный рекурсивный диспетчер обхода дерева команд AST (учитывает time и !)
int exec_ast(const node *n, int last_status, int *should_exit, int *exit_code) {
    if (!n) return last_status;

    struct timespec t0 = {0}, t1 = {0};
    struct rusage r0 = {0}, r1 = {0};
    if (n->timed) {
        clock_gettime(CLOCK_MONOTONIC, &t0);
        getrusage(RUSAGE_CHILDREN, &r0);
    }

    int st = exec_node(n, last_status, should_exit, exit_code);
    if (n->negate) st = (st == 0) ? 1 : 0;

    if (n->timed) {
        getrusage(RUSAGE_CHILDREN, &r1);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        print_time_report(&t0, &t1, &r0, &r1);
    }
    return st;
}

// Выполняет один узел AST без обработки обёрток time и !
static int exec_node(const node *n, int last_status, int *should_exit, int *exit_code) {
    if (n->type == NODE_SIMPLE) return exec_simple(n, 0, last_status, should_exit, exit_code);
    if (n->type == NODE_PIPELINE) return exec_pipeline(n, 0, last_status);
    if (n->type == NODE_SUBSHELL) return exec_subshell(n, 0, last_status);
    if (n->type == NODE_GROUP) return exec_group(n, last_status, should_exit, exit_code);

    // условные операторы && и || с вычислением
    if (n->type == NODE_AND_OR) {
        int st = exec_ast(n->left, last_status, should_exit, exit_code);
        if (*should_exit) return st;
        if (n->op == TOK_AND && st == 0) return exec_ast(n->right, st, should_exit, exit_code);
        if (n->op == TOK_OR && st != 0) return exec_ast(n->right, st, should_exit, exit_code);
        return st;
    }

    // список команд через ';' (последовательно) или '&' (запуск левой части в фоне)
    if (n->type == NODE_LIST) {
        int st = 0;
        if (n->op == TOK_AMP) {
            if (n->left->type == NODE_SIMPLE && !is_builtin(n->left->args[0]) && !n->left->timed &&
                !n->left->negate) {
                st = exec_simple(n->left, 1, last_status, should_exit, exit_code);
            } else if (n->left->type == NODE_PIPELINE && !n->left->timed && !n->left->negate) {
                st = exec_pipeline(n->left, 1, last_status);
            } else if (n->left->type == NODE_SUBSHELL && !n->left->timed && !n->left->negate) {
                st = exec_subshell(n->left, 1, last_status);
            } else {
                // составной элемент списка в фоне (например, "a && b &") идёт в отдельном потомке
                pid_t pid = fork();
                if (pid < 0) {
                    fprintf(stderr, "mysh: fork: %s\n", strerror(errno));
                    return 1;
                }
                if (pid == 0) {
                    if (jobs_is_interactive()) {
                        setpgid(0, 0);
                        jobs_restore_signals();
                    }
                    int ex = 0, code = 0;
                    int r = exec_ast(n->left, last_status, &ex, &code);
                    exit(ex ? code : r);
                }
                if (jobs_is_interactive()) setpgid(pid, pid);
                char cmd[256] = "";
                node_to_buf(n->left, cmd, sizeof(cmd));
                jobs_add(pid, &pid, 1, cmd, 1);
            }
        } else {
            st = exec_ast(n->left, last_status, should_exit, exit_code);
        }
        if (*should_exit) return st;
        return n->right ? exec_ast(n->right, st, should_exit, exit_code) : st;
    }
    return 0;
}

// Выполняет простую команду (встроенную в текущем процессе или внешнюю через fork + execvp)
static int exec_simple(const node *n, int bg, int last_status, int *should_exit, int *exit_code) {
    if (is_builtin(n->args[0])) {
        // сохраняем оригинальные 0, 1, 2 перед перенаправлением, чтобы восстановить их после
        // builtin
        int in = dup(STDIN_FILENO);
        int out = dup(STDOUT_FILENO);
        int err = dup(STDERR_FILENO);
        if (in < 0 || out < 0 || err < 0) {
            restore_fds(in, out, err);
            fprintf(stderr, "mysh: dup: %s\n", strerror(errno));
            return 1;
        }
        if (apply_redirs(n->redirs) < 0) {
            restore_fds(in, out, err);
            return 1;
        }
        if (strcmp(n->args[0], "exec") == 0) {
            // для exec не восстанавливаем дескрипторы: "exec > log" меняет потоки самого шелла
            close(in);
            close(out);
            close(err);
            return run_builtin(n, last_status, should_exit, exit_code);
        }
        int st = run_builtin(n, last_status, should_exit, exit_code);
        restore_fds(in, out, err);
        return st;
    }

    // для внешней команды делаем fork
    pid_t pid = fork();
    if (pid < 0) {
        fprintf(stderr, "mysh: fork: %s\n", strerror(errno));
        return 1;
    }
    if (pid == 0) {
        // в дочернем процессе настраиваем группу процессов и возвращаем стандартную реакцию на
        // сигналы
        if (jobs_is_interactive()) {
            setpgid(0, 0);
            if (!bg) tcsetpgrp(STDIN_FILENO, getpid());
            jobs_restore_signals();
        }
        if (apply_redirs(n->redirs) < 0) exit(1);
        run_external(n);
    }

    // дублируем setpgid в родителе, чтобы избежать гонки race condition с дочерним процессом
    if (jobs_is_interactive()) setpgid(pid, pid);
    char cmd[256] = "";
    node_to_buf(n, cmd, sizeof(cmd));
    int id = jobs_add(pid, &pid, 1, cmd, bg);
    return bg ? 0 : jobs_wait_fg(id);
}

// Выполняет конвейер из произвольного числа команд (cmd1 | cmd2 | ... | cmdk) параллельно
static int exec_pipeline(const node *n, int bg, int last_status) {
    const node *cmds[32];
    token_type ops[32];
    int k = 0;

    // парсер строит левоассоциативное дерево ((c1 | c2) | c3) - раскладываем его в плоский массив
    const node *cur = n;
    while (cur->type == NODE_PIPELINE && k < 31) {
        cmds[k] = cur->right;
        ops[k] = cur->op;
        k++;
        cur = cur->left;
    }
    cmds[k++] = cur;
    if (k < 2) return 1;

    // разворачиваем массив, чтобы команды шли слева направо: cmds[0], cmds[1], ..., cmds[k-1]
    for (int i = 0; i < k / 2; i++) {
        const node *tmp = cmds[i];
        cmds[i] = cmds[k - 1 - i];
        cmds[k - 1 - i] = tmp;
        if (i < (k - 1) / 2) {
            token_type top = ops[i];
            ops[i] = ops[k - 2 - i];
            ops[k - 2 - i] = top;
        }
    }

    // создаём k - 1 каналов (pipe) между соседними командами конвейера
    int pfd[32][2];
    pid_t pids[32];
    for (int i = 0; i < k - 1; i++) {
        if (pipe(pfd[i]) < 0) {
            for (int j = 0; j < i; j++) {
                close(pfd[j][0]);
                close(pfd[j][1]);
            }
            fprintf(stderr, "mysh: pipe: %s\n", strerror(errno));
            return 1;
        }
    }

    // порождаем все k процессов конвейера одновременно
    for (int i = 0; i < k; i++) {
        pids[i] = fork();
        if (pids[i] < 0) {
            for (int j = 0; j < k - 1; j++) {
                close(pfd[j][0]);
                close(pfd[j][1]);
            }
            fprintf(stderr, "mysh: fork: %s\n", strerror(errno));
            return 1;
        }
        if (pids[i] == 0) {
            if (jobs_is_interactive()) {
                // все процессы конвейера объединяются в одну группу с pgid первого процесса pids[0]
                pid_t pg = (i == 0) ? getpid() : pids[0];
                setpgid(0, pg);
                if (!bg && i == 0) tcsetpgrp(STDIN_FILENO, pg);
                jobs_restore_signals();
            }
            // подключаем stdin к предыдущему каналу, а stdout - к следующему каналу
            if (i > 0) dup2(pfd[i - 1][0], STDIN_FILENO);
            if (i < k - 1) dup2(pfd[i][1], STDOUT_FILENO);
            // закрываем все концы всех каналов, иначе читатель не получит EOF и конвейер зависнет
            for (int j = 0; j < k - 1; j++) {
                close(pfd[j][0]);
                close(pfd[j][1]);
            }

            const node *st = cmds[i];
            // сначала применяем собственные перенаправления команды, затем |& (по ТЗ)
            if (apply_redirs(st->redirs) < 0) exit(1);
            if (i < k - 1 && ops[i] == TOK_PIPE_AMP) dup2(STDOUT_FILENO, STDERR_FILENO);

            if (st->type == NODE_SIMPLE) {
                // встроенная команда в конвейере работает в потомке и не меняет состояние шелла
                if (is_builtin(st->args[0])) {
                    int dummy1 = 0, dummy2 = 0;
                    exit(run_builtin(st, last_status, &dummy1, &dummy2));
                }
                run_external(st);
            } else {
                // подоболочка внутри конвейера (например, (a; b) | c)
                int dummy1 = 0, dummy2 = 0;
                int r = exec_ast(st->body, last_status, &dummy1, &dummy2);
                exit(dummy1 ? dummy2 : r);
            }
        }
        if (jobs_is_interactive()) setpgid(pids[i], pids[0]);
    }

    // родитель обязан закрыть все дескрипторы каналов у себя
    for (int j = 0; j < k - 1; j++) {
        close(pfd[j][0]);
        close(pfd[j][1]);
    }

    char cmd[256] = "";
    node_to_buf(n, cmd, sizeof(cmd));
    int id = jobs_add(pids[0], pids, k, cmd, bg);
    return bg ? 0 : jobs_wait_fg(id);
}

// Выполняет подоболочку ( список ) в отдельном дочернем процессе
static int exec_subshell(const node *n, int bg, int last_status) {
    pid_t pid = fork();
    if (pid < 0) {
        fprintf(stderr, "mysh: fork: %s\n", strerror(errno));
        return 1;
    }
    if (pid == 0) {
        if (jobs_is_interactive()) {
            setpgid(0, 0);
            if (!bg) tcsetpgrp(STDIN_FILENO, getpid());
            jobs_restore_signals();
        }
        if (apply_redirs(n->redirs) < 0) exit(1);
        int ex = 0, code = 0;
        int st = exec_ast(n->body, last_status, &ex, &code);
        exit(ex ? code : st);
    }
    if (jobs_is_interactive()) setpgid(pid, pid);
    char cmd[256] = "";
    node_to_buf(n, cmd, sizeof(cmd));
    int id = jobs_add(pid, &pid, 1, cmd, bg);
    return bg ? 0 : jobs_wait_fg(id);
}

// Выполняет группу команд { список; } в текущем процессе с сохранением и восстановлением fd
static int exec_group(const node *n, int last_status, int *should_exit, int *exit_code) {
    if (!n->redirs) {
        return exec_ast(n->body, last_status, should_exit, exit_code);
    }
    int in = dup(STDIN_FILENO);
    int out = dup(STDOUT_FILENO);
    int err = dup(STDERR_FILENO);
    if (in < 0 || out < 0 || err < 0) {
        restore_fds(in, out, err);
        fprintf(stderr, "mysh: dup: %s\n", strerror(errno));
        return 1;
    }
    int st = 1;
    if (apply_redirs(n->redirs) == 0) {
        st = exec_ast(n->body, last_status, should_exit, exit_code);
    }
    restore_fds(in, out, err);
    return st;
}