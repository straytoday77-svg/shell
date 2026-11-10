#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>
#include "exec.h"

// Прототипы локальных функций
static int apply_redirs(redir *r);
static int is_builtin(const char *cmd);
static int run_builtin(node *n);
static int exec_simple(node *n);
static int exec_pipeline(node *n);
static int exec_and_or(node *n);
static int exec_list(node *n);
static int exec_subshell(node *n);


// Главная функция обхода (выбирает, как выполнять узел)
int exec_ast(node *n) {
    if (!n) return 0;

    switch (n->type) {
        case NODE_SIMPLE:   return exec_simple(n);
        case NODE_PIPELINE: return exec_pipeline(n);
        case NODE_AND_OR:   return exec_and_or(n);
        case NODE_LIST:     return exec_list(n);
        case NODE_SUBSHELL: return exec_subshell(n);
    }
    return 0;
}


// Применяет перенаправления (<, >, >>) через open и dup2
static int apply_redirs(redir *r) {
    while (r) {
        int fd;
        if (r->type == REDIR_INPUT) {
            fd = open(r->filename, O_RDONLY);
        } else if (r->type == REDIR_OUTPUT) {
            // флаги: запись, создать если нет, обрезать до 0. Права 0666
            fd = open(r->filename, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        } else {
            // флаги: запись, создать если нет, писать в конец
            fd = open(r->filename, O_WRONLY | O_CREAT | O_APPEND, 0666);
        }

        if (fd < 0) {
            perror("shell"); // Выведет ошибку, если файл не найден или нет прав
            return -1;
        }

        // подменяем стандартные потоки
        if (r->type == REDIR_INPUT) dup2(fd, STDIN_FILENO);
        else dup2(fd, STDOUT_FILENO);

        close(fd);
        r = r->next;
    }
    return 0;
}


// Встроенные команды (builtins)
static int is_builtin(const char *cmd) {
    return strcmp(cmd, "cd") == 0 || strcmp(cmd, "pwd") == 0 ||
           strcmp(cmd, "echo") == 0 || strcmp(cmd, "exit") == 0 ||
           strcmp(cmd, "help") == 0;
}

static int run_builtin(node *n) {
    char *cmd = n->args[0];

    if (strcmp(cmd, "cd") == 0) {
        char *dir = n->argc > 1 ? n->args[1] : getenv("HOME");
        if (!dir) {
            fprintf(stderr, "shell: cd: HOME не задан\n");
            return 1;
        }
        if (chdir(dir) != 0) {
            perror("shell: cd");
            return 1;
        }
        return 0;
    }
    
    if (strcmp(cmd, "pwd") == 0) {
        char cwd[1024];
        if (getcwd(cwd, sizeof(cwd))) {
            printf("%s\n", cwd);
            return 0;
        } else {
            perror("shell: pwd");
            return 1;
        }
    }
    
    if (strcmp(cmd, "echo") == 0) {
        int i = 1;
        int n_flag = 0;
        if (n->argc > 1 && strcmp(n->args[1], "-n") == 0) {
            n_flag = 1;
            i = 2;
        }
        for (; i < n->argc; i++) {
            printf("%s", n->args[i]);
            if (i < n->argc - 1) printf(" ");
        }
        if (!n_flag) printf("\n");
        return 0;
    }
    
    if (strcmp(cmd, "exit") == 0) {
        exit(n->argc > 1 ? atoi(n->args[1]) : 0);
    }
    
    if (strcmp(cmd, "help") == 0) {
        printf("Встроенные команды: cd, pwd, echo, exit, help\n");
        return 0;
    }
    return 0;
}


static int exec_simple(node *n) {
    if (n->argc == 0) {
        // команды нет, только редиректы (> file.txt)
        return apply_redirs(n->redirs) == 0 ? 0 : 1;
    }

    if (is_builtin(n->args[0])) {
        // сохраняем потоки после редиректов
        int saved_in = dup(STDIN_FILENO);
        int saved_out = dup(STDOUT_FILENO);

        if (apply_redirs(n->redirs) < 0) {
            dup2(saved_in, STDIN_FILENO); dup2(saved_out, STDOUT_FILENO);
            close(saved_in); close(saved_out);
            return 1;
        }

        int status = run_builtin(n);

        // возвращаем как было
        dup2(saved_in, STDIN_FILENO); dup2(saved_out, STDOUT_FILENO);
        close(saved_in); close(saved_out);
        return status;
    }

    // для внешней команды делаем fork
    pid_t pid = fork();
    if (pid == 0) { // код ребёнка
        if (apply_redirs(n->redirs) < 0) {
            exit(1);
        }
        
        char **argv = malloc((n->argc + 1) * sizeof(char *));
        for (int i = 0; i < n->argc; i++) argv[i] = n->args[i];
        argv[n->argc] = NULL;

        execvp(argv[0], argv);
        
        // если execvp вернул управление, значит произошла ошибка (файл не найден)
        perror("shell: exec");
        exit(127);
    } else if (pid > 0) { // код родителя
        int status;
        waitpid(pid, &status, 0); // ждём завершения ребенка
        if (WIFEXITED(status)) return WEXITSTATUS(status);
        if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    }
    return 1;
}


// Запуск (pipe): cmd1 | cmd2
static int exec_pipeline(node *n) {
    int fd[2];
    pipe(fd); // fd[0] - чтение, fd[1] - запись

    pid_t pid1 = fork();
    if (pid1 == 0) {
        dup2(fd[1], STDOUT_FILENO); // вывод идет в канал
        close(fd[0]);
        close(fd[1]);
        exit(exec_ast(n->left));    // рекурсивно запускаем левую команду
    }

    pid_t pid2 = fork();
    if (pid2 == 0) {
        dup2(fd[0], STDIN_FILENO);  // чтение идет из канала
        close(fd[0]);
        close(fd[1]);
        exit(exec_ast(n->right));   // рекурсивно запускаем правую команду
    }

    close(fd[0]);
    close(fd[1]);

    int status1, status2;
    waitpid(pid1, &status1, 0);
    waitpid(pid2, &status2, 0);

    // код возврата - код последней команды
    if (WIFEXITED(status2)) return WEXITSTATUS(status2);
    return 1;
}


// Логическое И / ИЛИ: cmd1 && cmd2
static int exec_and_or(node *n) {
    int status = exec_ast(n->left);
    
    if (n->op == TOK_AND && status == 0) { // &&
        return exec_ast(n->right);
    } else if (n->op == TOK_OR && status != 0) { // ||
        return exec_ast(n->right);
    }
    
    return status;
}


// Список команд: cmd1 ; cmd2 &
static int exec_list(node *n) {
    if (n->op == TOK_AMP) { // & (запуск в фоне)
        pid_t pid = fork();
        if (pid == 0) {
            exit(exec_ast(n->left));
        }
        printf("[Запущено в фоне, PID: %d]\n", pid);
        if (n->right) return exec_ast(n->right);
        return 0;
    } else { // ; (последовательное)
        int status = exec_ast(n->left);
        if (n->right) return exec_ast(n->right);
        return status;
    }
}


// Подоболочка: ( cmd1 ; cmd2 )
static int exec_subshell(node *n) {
    pid_t pid = fork();
    if (pid == 0) {
        if (apply_redirs(n->redirs) < 0) exit(1);
        exit(exec_ast(n->body)); // весь список выполняется внутри ребенка
    } else if (pid > 0) {
        int status;
        waitpid(pid, &status, 0);
        if (WIFEXITED(status)) return WEXITSTATUS(status);
        if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    }
    return 1;
}