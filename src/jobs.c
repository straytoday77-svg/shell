// Модуль jobs: таблица заданий, группы процессов (pgid), управление терминалом и сигналами

#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "jobs.h"

#define MAX_JOBS 64
#define MAX_PROCS 32

// Состояния задания в таблице
enum { JOB_RUN, JOB_STOP, JOB_DONE };

// Запись об одном задании (может объединять несколько процессов конвейера)
typedef struct {
    int used;              // 1, если слот таблицы занят активным/остановленным заданием
    int id;                // пользовательский номер задания [1], [2], ...
    pid_t pgid;            // идентификатор группы процессов задания
    pid_t pids[MAX_PROCS]; // массив PID всех процессов, входящих в задание
    int count;             // общее число процессов в задании
    int alive;             // сколько процессов ещё не завершилось
    int stopped;           // сколько процессов сейчас остановлено (SIGSTOP/SIGTSTP)
    int last_status;       // код возврата последнего процесса конвейера
    int state;             // текущее состояние: JOB_RUN, JOB_STOP или JOB_DONE
    int notified;          // 1, если пользователю уже выведено уведомление о смене статуса
    char cmd[256];         // текстовое представление команды для вывода в jobs/fg/bg
} job;

static job jobs[MAX_JOBS];
static int cur_job = 0;      // номер текущего задания (отмечается '+')
static int prev_job = 0;     // номер предыдущего задания (отмечается '-')
static pid_t shell_pgid = 0; // идентификатор группы процессов самого интерпретатора
static int interactive_mode = 0;

// Пустой async-signal-safe обработчик сигналов (SIGINT и SIGCHLD) с сохранением errno
static void noop_handler(int sig) {
    int saved_errno = errno;
    (void)sig;
    errno = saved_errno;
}

// Устанавливает реакцию на сигнал sig через sigaction
static void set_sig(int sig, void (*fn)(int), int flags) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = fn;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = flags;
    sigaction(sig, &sa, NULL);
}

// Инициализирует управление заданиями: создаёт свою группу процессов и забирает терминал
void jobs_init(int interactive) {
    interactive_mode = interactive;
    if (interactive) {
        // если mysh запущен в фоне, ждём, пока родительский шелл не передаст нам терминал
        while (tcgetpgrp(STDIN_FILENO) != getpgrp()) {
            kill(-getpgrp(), SIGTTIN);
        }
        // игнорируем сигналы терминала и остановки; SIGTTOU важен, чтобы tcsetpgrp не усыпил шелл
        set_sig(SIGQUIT, SIG_IGN, 0);
        set_sig(SIGTSTP, SIG_IGN, 0);
        set_sig(SIGTTIN, SIG_IGN, 0);
        set_sig(SIGTTOU, SIG_IGN, 0);
        // перехватываем SIGINT и SIGCHLD, чтобы системные вызовы прерывались с EINTR при сигналах
        set_sig(SIGINT, noop_handler, 0);
        set_sig(SIGCHLD, noop_handler, SA_RESTART);

        // помещаем интерпретатор в собственную группу процессов и делаем её активной на терминале
        setpgid(0, 0);
        shell_pgid = getpgrp();
        tcsetpgrp(STDIN_FILENO, shell_pgid);
    } else {
        shell_pgid = getpgrp();
    }
}

// Сбрасывает все сигналы в SIG_DFL в дочернем процессе перед запуском внешней программы
void jobs_restore_signals(void) {
    set_sig(SIGINT, SIG_DFL, 0);
    set_sig(SIGQUIT, SIG_DFL, 0);
    set_sig(SIGTSTP, SIG_DFL, 0);
    set_sig(SIGTTIN, SIG_DFL, 0);
    set_sig(SIGTTOU, SIG_DFL, 0);
    set_sig(SIGCHLD, SIG_DFL, 0);
}

int jobs_is_interactive(void) { return interactive_mode; }

// Ищет занятую запись в таблице по номеру задания id
static job *find_job(int id) {
    for (int i = 0; i < MAX_JOBS; i++) {
        if (jobs[i].used && jobs[i].id == id) return &jobs[i];
    }
    return NULL;
}

// Назначает задание id текущим ('+'), сдвигая прежнее текущее в предыдущее ('-')
static void set_current(int id) {
    if (id > 0 && cur_job != id) {
        prev_job = cur_job;
        cur_job = id;
    }
}

// Освобождает слот задания в таблице и обновляет указатели '+' и '-'
static void remove_job(job *j) {
    int id = j->id;
    j->used = 0;
    if (cur_job == id) {
        cur_job = prev_job;
        prev_job = 0;
    } else if (prev_job == id) {
        prev_job = 0;
    }
}

// Разбирает спецификатор задания (%+, %%, %- или %n)
static job *parse_spec(const char *s) {
    if (!s || strcmp(s, "%+") == 0 || strcmp(s, "%%") == 0) return find_job(cur_job);
    if (strcmp(s, "%-") == 0) return find_job(prev_job);
    if (s[0] == '%' && isdigit((unsigned char)s[1])) return find_job(atoi(s + 1));
    return NULL;
}

// Обновляет состояние задания по результату waitpid для одного из его дочерних процессов pid
static void on_pid_status(pid_t pid, int st) {
    for (int i = 0; i < MAX_JOBS; i++) {
        job *j = &jobs[i];
        if (!j->used) continue;

        for (int k = 0; k < j->count; k++) {
            if (j->pids[k] != pid) continue;

            if (WIFSTOPPED(st)) {
                j->stopped++;
                if (j->stopped >= j->alive) {
                    j->state = JOB_STOP;
                    j->notified = 0;
                    set_current(j->id);
                }
            } else if (WIFCONTINUED(st)) {
                if (j->stopped > 0) j->stopped--;
                j->state = JOB_RUN;
            } else if (WIFEXITED(st) || WIFSIGNALED(st)) {
                // код возврата конвейера определяется по последней команде (индекс count - 1)
                if (k == j->count - 1) {
                    j->last_status = WIFEXITED(st) ? WEXITSTATUS(st) : (128 + WTERMSIG(st));
                }
                j->pids[k] = -1;
                j->alive--;
                if (j->alive <= 0) {
                    j->state = JOB_DONE;
                    j->notified = 0;
                }
            }
            return;
        }
    }
}

// Добавляет новое задание в первый свободный слот с минимальным свободным номером [id]
int jobs_add(pid_t pgid, const pid_t *pids, int count, const char *cmd, int bg) {
    int slot = -1;
    for (int i = 0; i < MAX_JOBS; i++) {
        if (!jobs[i].used) {
            slot = i;
            break;
        }
    }
    if (slot < 0) return -1;

    // переиспользуем минимальный свободный номер задания (1, 2, ...)
    int id = 1;
    while (find_job(id)) id++;

    job *j = &jobs[slot];
    memset(j, 0, sizeof(*j));
    j->used = 1;
    j->id = id;
    j->pgid = pgid;
    j->count = (count > MAX_PROCS) ? MAX_PROCS : count;
    j->alive = j->count;
    j->state = JOB_RUN;
    j->notified = 1;
    for (int i = 0; i < j->count; i++) j->pids[i] = pids[i];
    snprintf(j->cmd, sizeof(j->cmd), "%s", cmd ? cmd : "");

    if (bg) {
        set_current(id);
        if (interactive_mode) printf("[%d] %d\n", id, (int)pgid);
    }
    return id;
}

// Блокирующе ждёт завершения или остановки (WUNTRACED) задания переднего плана
int jobs_wait_fg(int id) {
    job *j = find_job(id);
    if (!j) return 1;

    while (j->used && j->state == JOB_RUN && j->alive > 0) {
        int st = 0;
        pid_t pid = waitpid(-1, &st, WUNTRACED);
        if (pid < 0 && errno == EINTR) continue;
        if (pid <= 0) break;
        on_pid_status(pid, st);
    }
    // после завершения или остановки задания обязательно возвращаем терминал себе
    if (interactive_mode) tcsetpgrp(STDIN_FILENO, shell_pgid);

    int code = j->last_status;
    if (j->state == JOB_STOP) {
        if (interactive_mode) printf("\n[%d]+ Stopped\t%s\n", j->id, j->cmd);
        j->notified = 1;
        code = 128 + SIGTSTP;
    } else if (j->state == JOB_DONE) {
        remove_job(j);
    }
    return code;
}

// Неблокирующе собирает статусы всех изменившихся дочерних процессов (исключает зомби)
void jobs_check_bg(int notify) {
    while (1) {
        int st = 0;
        pid_t pid = waitpid(-1, &st, WNOHANG | WUNTRACED | WCONTINUED);
        if (pid < 0 && errno == EINTR) continue;
        if (pid <= 0) break;
        on_pid_status(pid, st);
    }
    for (int i = 0; i < MAX_JOBS; i++) {
        job *j = &jobs[i];
        if (!j->used) continue;
        if (j->state == JOB_STOP && !j->notified) {
            if (notify && interactive_mode) printf("[%d]+ Stopped\t%s\n", j->id, j->cmd);
            j->notified = 1;
        } else if (j->state == JOB_DONE) {
            if (notify && interactive_mode && !j->notified)
                printf("[%d] Done\t%s\n", j->id, j->cmd);
            remove_job(j);
        }
    }
}

// Встроенная команда jobs: печатает список активных и остановленных заданий
void jobs_cmd_jobs(void) {
    jobs_check_bg(1);
    for (int id = 1; id <= MAX_JOBS; id++) {
        job *j = find_job(id);
        if (!j) continue;
        char mark = ' ';
        if (id == cur_job)
            mark = '+';
        else if (id == prev_job)
            mark = '-';
        const char *st = (j->state == JOB_RUN) ? "Running" : "Stopped";
        printf("[%d]%c %s\t%s%s\n", j->id, mark, st, j->cmd, (j->state == JOB_RUN) ? " &" : "");
    }
}

// Встроенная команда fg [%n]: переводит задание на передний план и отдаёт ему терминал
int jobs_cmd_fg(const char *spec) {
    if (!interactive_mode) {
        fprintf(stderr, "mysh: fg: недоступно в неинтерактивном режиме\n");
        return 1;
    }
    job *j = parse_spec(spec);
    if (!j) {
        fprintf(stderr, "mysh: fg: задание не найдено\n");
        return 1;
    }
    set_current(j->id);
    printf("%s\n", j->cmd);
    j->state = JOB_RUN;
    j->stopped = 0;
    j->notified = 1;
    tcsetpgrp(STDIN_FILENO, j->pgid);
    kill(-j->pgid, SIGCONT); // отрицательный PID посылает сигнал всей группе процессов
    return jobs_wait_fg(j->id);
}

// Встроенная команда bg [%n]: возобновляет остановленное задание в фоновом режиме
int jobs_cmd_bg(const char *spec) {
    if (!interactive_mode) {
        fprintf(stderr, "mysh: bg: недоступно в неинтерактивном режиме\n");
        return 1;
    }
    job *j = parse_spec(spec);
    if (!j) {
        fprintf(stderr, "mysh: bg: задание не найдено\n");
        return 1;
    }
    set_current(j->id);
    j->state = JOB_RUN;
    j->stopped = 0;
    j->notified = 1;
    kill(-j->pgid, SIGCONT);
    printf("[%d]+ %s &\n", j->id, j->cmd);
    return 0;
}

// Преобразует номер или имя сигнала (9, TERM, SIGTERM) в числовую константу сигнала
static int parse_sig(const char *s) {
    if (s[0] == '-') s++;
    if (strncmp(s, "SIG", 3) == 0) s += 3;
    if (isdigit((unsigned char)s[0])) return atoi(s);
    if (strcmp(s, "HUP") == 0) return SIGHUP;
    if (strcmp(s, "INT") == 0) return SIGINT;
    if (strcmp(s, "QUIT") == 0) return SIGQUIT;
    if (strcmp(s, "KILL") == 0) return SIGKILL;
    if (strcmp(s, "TERM") == 0) return SIGTERM;
    if (strcmp(s, "STOP") == 0) return SIGSTOP;
    if (strcmp(s, "TSTP") == 0) return SIGTSTP;
    if (strcmp(s, "CONT") == 0) return SIGCONT;
    if (strcmp(s, "USR1") == 0) return SIGUSR1;
    if (strcmp(s, "USR2") == 0) return SIGUSR2;
    return -1;
}

// Встроенная команда kill [-s СИГНАЛ | -СИГНАЛ] (pid | %n)
int jobs_cmd_kill(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "mysh: kill: не указана цель\n");
        return 1;
    }
    int sig = SIGTERM, idx = 1;
    if (strcmp(argv[1], "-s") == 0 && argc >= 4) {
        sig = parse_sig(argv[2]);
        idx = 3;
    } else if (argv[1][0] == '-') {
        sig = parse_sig(argv[1]);
        idx = 2;
    }
    if (sig < 0 || idx >= argc) {
        fprintf(stderr, "mysh: kill: неверные аргументы\n");
        return 1;
    }
    const char *target = argv[idx];
    if (target[0] == '%') {
        job *j = parse_spec(target);
        if (!j || kill(-j->pgid, sig) < 0) {
            fprintf(stderr, "mysh: kill: %s\n", j ? strerror(errno) : "задание не найдено");
            return 1;
        }
        return 0;
    }
    if (kill((pid_t)atoi(target), sig) < 0) {
        fprintf(stderr, "mysh: kill: %s\n", strerror(errno));
        return 1;
    }
    return 0;
}

// Встроенная команда wait [pid | %n]: ждёт завершения всех или указанного фонового задания
int jobs_cmd_wait(int argc, char **argv) {
    if (argc == 1) {
        while (1) {
            int any = 0;
            for (int i = 0; i < MAX_JOBS; i++) {
                if (jobs[i].used && jobs[i].state == JOB_RUN) any = 1;
            }
            if (!any) break;
            int st = 0;
            pid_t pid = waitpid(-1, &st, WUNTRACED);
            if (pid < 0 && errno == EINTR) continue;
            if (pid <= 0) break;
            on_pid_status(pid, st);
        }
        jobs_check_bg(0);
        return 0;
    }
    job *j = (argv[1][0] == '%') ? parse_spec(argv[1]) : NULL;
    if (!j) {
        pid_t p = (pid_t)atoi(argv[1]);
        for (int i = 0; i < MAX_JOBS && !j; i++) {
            for (int k = 0; k < jobs[i].count; k++) {
                if (jobs[i].used && jobs[i].pids[k] == p) j = &jobs[i];
            }
        }
    }
    if (!j) return 127;
    while (j->used && j->state == JOB_RUN && j->alive > 0) {
        int st = 0;
        pid_t pid = waitpid(-1, &st, WUNTRACED);
        if (pid < 0 && errno == EINTR) continue;
        if (pid <= 0) break;
        on_pid_status(pid, st);
    }
    int code = j->last_status;
    if (j->state == JOB_DONE) remove_job(j);
    return code;
}

// Встроенная команда disown [%n]: убирает задание из таблицы (оно не получит SIGHUP при выходе)
int jobs_cmd_disown(const char *spec) {
    job *j = parse_spec(spec);
    if (!j) {
        fprintf(stderr, "mysh: disown: задание не найдено\n");
        return 1;
    }
    remove_job(j);
    return 0;
}

// Проверяет, есть ли хотя бы одно задание в состоянии JOB_STOP
int jobs_has_stopped(void) {
    for (int i = 0; i < MAX_JOBS; i++) {
        if (jobs[i].used && jobs[i].state == JOB_STOP) return 1;
    }
    return 0;
}

// При выходе из интерактивного шелла посылает SIGHUP всем заданиям (и SIGCONT остановленным)
void jobs_hangup_all(void) {
    for (int i = 0; i < MAX_JOBS; i++) {
        if (!jobs[i].used) continue;
        kill(-jobs[i].pgid, SIGHUP);
        if (jobs[i].state == JOB_STOP) kill(-jobs[i].pgid, SIGCONT);
    }
}