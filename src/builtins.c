// Модуль builtins: реализация встроенных команд (cd, pwd, echo, help, exit, exec, umask и др.)

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include "builtins.h"
#include "jobs.h"

// Флаг повторного вызова exit при наличии остановленных заданий
static int exit_warned = 0;

// Проверяет, является ли команда встроенной в интерпретатор
int is_builtin(const char *cmd) {
    const char *list[] = {"cd", "pwd", "echo", "help", "exit",   "exec", "umask",  "jobs",
                          "fg", "bg",  "kill", "wait", "disown", "test", "ulimit", NULL};
    for (int i = 0; list[i]; i++) {
        if (strcmp(cmd, list[i]) == 0) return 1;
    }
    return 0;
}

// Разбирает 64-битное целое со знаком для числовых операторов команды test
static int parse_int64(const char *s, long long *out) {
    if (!s || *s == '\0') return 0;
    char *end = NULL;
    errno = 0;
    long long v = strtoll(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0') return 0;
    *out = v;
    return 1;
}

// Проверяет, является ли строка бинарным оператором команды test
static int is_test_binop(const char *op) {
    return strcmp(op, "=") == 0 || strcmp(op, "!=") == 0 || strcmp(op, "-eq") == 0 ||
           strcmp(op, "-ne") == 0 || strcmp(op, "-lt") == 0 || strcmp(op, "-le") == 0 ||
           strcmp(op, "-gt") == 0 || strcmp(op, "-ge") == 0;
}

// Вычисляет выражение команды test: возвращает 0 (истина), 1 (ложь) или 2 (ошибка)
static int eval_test(int argc, char **argv) {
    if (argc == 0) return 1;
    if (argc == 1) return (argv[0][0] != '\0') ? 0 : 1;

    // при 3 аргументах бинарный оператор имеет приоритет над унарным '!' (например, test ! = !)
    if (argc == 3 && is_test_binop(argv[1])) {
        const char *lhs = argv[0];
        const char *op = argv[1];
        const char *rhs = argv[2];
        if (strcmp(op, "=") == 0) return (strcmp(lhs, rhs) == 0) ? 0 : 1;
        if (strcmp(op, "!=") == 0) return (strcmp(lhs, rhs) != 0) ? 0 : 1;

        long long a = 0, b = 0;
        if (!parse_int64(lhs, &a) || !parse_int64(rhs, &b)) {
            fprintf(stderr, "mysh: test: ожидалось целое число\n");
            return 2;
        }
        if (strcmp(op, "-eq") == 0) return (a == b) ? 0 : 1;
        if (strcmp(op, "-ne") == 0) return (a != b) ? 0 : 1;
        if (strcmp(op, "-lt") == 0) return (a < b) ? 0 : 1;
        if (strcmp(op, "-le") == 0) return (a <= b) ? 0 : 1;
        if (strcmp(op, "-gt") == 0) return (a > b) ? 0 : 1;
        return (a >= b) ? 0 : 1;
    }

    if (strcmp(argv[0], "!") == 0) {
        int r = eval_test(argc - 1, argv + 1);
        if (r == 2) return 2;
        return (r == 0) ? 1 : 0;
    }

    if (argc == 2) {
        const char *op = argv[0];
        const char *arg = argv[1];
        struct stat st;
        if (strcmp(op, "-z") == 0) return (arg[0] == '\0') ? 0 : 1;
        if (strcmp(op, "-n") == 0) return (arg[0] != '\0') ? 0 : 1;
        if (strcmp(op, "-e") == 0) return (stat(arg, &st) == 0) ? 0 : 1;
        if (strcmp(op, "-f") == 0) return (stat(arg, &st) == 0 && S_ISREG(st.st_mode)) ? 0 : 1;
        if (strcmp(op, "-d") == 0) return (stat(arg, &st) == 0 && S_ISDIR(st.st_mode)) ? 0 : 1;
        if (strcmp(op, "-r") == 0) return (access(arg, R_OK) == 0) ? 0 : 1;
        if (strcmp(op, "-w") == 0) return (access(arg, W_OK) == 0) ? 0 : 1;
        if (strcmp(op, "-x") == 0) return (access(arg, X_OK) == 0) ? 0 : 1;
        fprintf(stderr, "mysh: test: неизвестный оператор: %s\n", op);
        return 2;
    }

    fprintf(stderr, "mysh: test: ошибка в выражении\n");
    return 2;
}

// Встроенная команда ulimit (-n | -t | -v) [значение]
static int cmd_ulimit(int argc, char **argv) {
    if (argc < 2 || argc > 3) {
        fprintf(stderr, "mysh: ulimit: использование: ulimit (-n|-t|-v) [значение]\n");
        return 1;
    }
    int res = 0;
    unsigned long long scale = 1;
    if (strcmp(argv[1], "-n") == 0) {
        res = RLIMIT_NOFILE;
    } else if (strcmp(argv[1], "-t") == 0) {
        res = RLIMIT_CPU;
    } else if (strcmp(argv[1], "-v") == 0) {
        res = RLIMIT_AS;
        scale = 1024; // значение задаётся и выводится в КиБ
    } else {
        fprintf(stderr, "mysh: ulimit: неизвестная опция: %s\n", argv[1]);
        return 1;
    }

    struct rlimit rl;
    if (argc == 2) {
        if (getrlimit(res, &rl) < 0) {
            fprintf(stderr, "mysh: ulimit: %s\n", strerror(errno));
            return 1;
        }
        if (rl.rlim_cur == RLIM_INFINITY) {
            printf("unlimited\n");
        } else {
            printf("%llu\n", (unsigned long long)(rl.rlim_cur / scale));
        }
        return 0;
    }

    if (strcmp(argv[2], "unlimited") == 0) {
        rl.rlim_cur = RLIM_INFINITY;
        rl.rlim_max = RLIM_INFINITY;
    } else {
        const char *s = argv[2];
        if (*s == '\0' || *s == '-') {
            fprintf(stderr, "mysh: ulimit: неверное значение: %s\n", s);
            return 1;
        }
        char *end = NULL;
        errno = 0;
        unsigned long long val = strtoull(s, &end, 10);
        if (errno != 0 || end == s || *end != '\0' ||
            val > (unsigned long long)RLIM_INFINITY / scale) {
            fprintf(stderr, "mysh: ulimit: неверное значение: %s\n", s);
            return 1;
        }
        rl.rlim_cur = (rlim_t)(val * scale);
        rl.rlim_max = rl.rlim_cur;
    }
    if (setrlimit(res, &rl) < 0) {
        fprintf(stderr, "mysh: ulimit: %s\n", strerror(errno));
        return 1;
    }
    return 0;
}

// Выполняет встроенную команду и возвращает её код завершения (0 при успехе)
int run_builtin(const node *n, int last_status, int *should_exit, int *exit_code) {
    const char *cmd = n->args[0];
    // любая команда, кроме повторного exit, сбрасывает предупреждение об остановленных заданиях
    if (strcmp(cmd, "exit") != 0) exit_warned = 0;

    if (strcmp(cmd, "cd") == 0) {
        if (n->argc > 2) {
            fprintf(stderr, "mysh: cd: слишком много аргументов\n");
            return 1;
        }
        // без аргумента переходим в домашний каталог из переменной окружения HOME
        const char *dir = (n->argc == 2) ? n->args[1] : getenv("HOME");
        if (!dir) {
            fprintf(stderr, "mysh: cd: HOME не задан\n");
            return 1;
        }
        if (chdir(dir) != 0) {
            fprintf(stderr, "mysh: cd: %s\n", strerror(errno));
            return 1;
        }
        return 0;
    }

    if (strcmp(cmd, "pwd") == 0) {
        // getcwd(NULL, 0) автоматически выделяет буфер нужного размера под абсолютный путь
        char *cwd = getcwd(NULL, 0);
        if (!cwd) {
            fprintf(stderr, "mysh: pwd: %s\n", strerror(errno));
            return 1;
        }
        printf("%s\n", cwd);
        free(cwd);
        return 0;
    }

    if (strcmp(cmd, "echo") == 0) {
        int i = 1, n_flag = 0;
        // опция -n подавляет завершающий перевод строки
        if (n->argc > 1 && strcmp(n->args[1], "-n") == 0) {
            n_flag = 1;
            i = 2;
        }
        for (; i < n->argc; i++) {
            printf("%s%s", n->args[i], (i < n->argc - 1) ? " " : "");
        }
        if (!n_flag) printf("\n");
        fflush(stdout);
        return 0;
    }

    if (strcmp(cmd, "help") == 0) {
        printf("Встроенные команды mysh:\n"
               "  cd [dir]       - смена текущего каталога\n"
               "  pwd            - вывод пути текущего каталога\n"
               "  echo [-n] ...  - вывод аргументов в стандартный поток\n"
               "  help           - справка по встроенным командам\n"
               "  exit [code]    - выход из интерпретатора\n"
               "  exec [cmd ...] - замена процесса интерпретатора программой\n"
               "  umask [mask]   - вывод или установка маски прав файлов\n"
               "  jobs           - список активных и остановленных заданий\n"
               "  fg [%%n]        - перевод задания на передний план\n"
               "  bg [%%n]        - продолжение остановленного задания в фоне\n"
               "  kill [-s S] id - отправка сигнала процессу или заданию\n"
               "  wait [id|%%n]   - ожидание завершения фоновых заданий\n"
               "  disown [%%n]    - удаление задания из таблицы заданий\n"
               "  test expr      - проверка условий (файлы, строки, числа)\n"
               "  ulimit opt [v] - просмотр/установка ограничений ресурсов\n");
        return 0;
    }

    if (strcmp(cmd, "exit") == 0) {
        // в интерактивном режиме первая попытка exit при наличии Stopped-заданий предупреждает
        if (jobs_is_interactive() && jobs_has_stopped() && !exit_warned) {
            fprintf(stderr, "mysh: exit: есть остановленные задания\n");
            exit_warned = 1;
            return 1;
        }
        // код выхода приводится к диапазону 0..255 побитовой маской & 255
        int code = (n->argc > 1) ? (atoi(n->args[1]) & 255) : (last_status & 255);
        *should_exit = 1;
        *exit_code = code;
        return code;
    }

    if (strcmp(cmd, "exec") == 0) {
        // exec без аргументов (например, "exec > log") просто оставляет перенаправления в шелле
        if (n->argc == 1) return 0;
        // с аргументами заменяет образ текущего процесса интерпретатора без вызова fork()
        execvp(n->args[1], n->args + 1);
        int code = (errno == ENOENT) ? 127 : 126;
        fprintf(stderr, "mysh: exec: %s\n", strerror(errno));
        // в неинтерактивном режиме неудачный exec завершает работу интерпретатора
        if (!jobs_is_interactive()) {
            *should_exit = 1;
            *exit_code = code;
        }
        return code;
    }

    if (strcmp(cmd, "umask") == 0) {
        if (n->argc == 1) {
            // системный вызов umask() возвращает старую маску, поэтому сразу восстанавливаем её
            mode_t m = umask(0);
            umask(m);
            printf("%04o\n", (unsigned int)m);
            return 0;
        }
        char *end = NULL;
        long m = strtol(n->args[1], &end, 8); // разбираем число строго в 8-ричной системе
        if (n->argc > 2 || *end != '\0' || m < 0 || m > 0777) {
            fprintf(stderr, "mysh: umask: неверная маска\n");
            return 1;
        }
        umask((mode_t)m);
        return 0;
    }

    // команды управления заданиями делегируются модулю jobs
    if (strcmp(cmd, "jobs") == 0) {
        jobs_cmd_jobs();
        return 0;
    }
    if (strcmp(cmd, "fg") == 0) return jobs_cmd_fg(n->argc > 1 ? n->args[1] : NULL);
    if (strcmp(cmd, "bg") == 0) return jobs_cmd_bg(n->argc > 1 ? n->args[1] : NULL);
    if (strcmp(cmd, "kill") == 0) return jobs_cmd_kill(n->argc, n->args);
    if (strcmp(cmd, "wait") == 0) return jobs_cmd_wait(n->argc, n->args);
    if (strcmp(cmd, "disown") == 0) return jobs_cmd_disown(n->argc > 1 ? n->args[1] : NULL);
    if (strcmp(cmd, "test") == 0) return eval_test(n->argc - 1, n->args + 1);
    if (strcmp(cmd, "ulimit") == 0) return cmd_ulimit(n->argc, n->args);
    return 1;
}