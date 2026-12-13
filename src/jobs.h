// Модуль jobs: интерфейс управления заданиями, группами процессов и сигналами

#ifndef JOBS_H
#define JOBS_H

#include <sys/types.h>

// Инициализирует управление заданиями и настраивает обработчики сигналов при старте mysh
void jobs_init(int interactive);

// Восстанавливает стандартную реакцию на сигналы (SIG_DFL) в дочернем процессе перед exec
void jobs_restore_signals(void);

// Возвращает 1, если интерпретатор запущен в интерактивном режиме, иначе 0
int jobs_is_interactive(void);

// Регистрирует новое задание (один процесс или конвейер) в таблице заданий и возвращает его id
int jobs_add(pid_t pgid, const pid_t *pids, int count, const char *cmd, int bg);

// Ожидает завершения или остановки задания переднего плана и возвращает терминал интерпретатору
int jobs_wait_fg(int id);

// Собирает статусы фоновых процессов через waitpid(WNOHANG) и выводит уведомления при notify=1
void jobs_check_bg(int notify);

// Реализации встроенных команд управления заданиями
void jobs_cmd_jobs(void);
int jobs_cmd_fg(const char *spec);
int jobs_cmd_bg(const char *spec);
int jobs_cmd_kill(int argc, char **argv);
int jobs_cmd_wait(int argc, char **argv);
int jobs_cmd_disown(const char *spec);

// Проверяет, есть ли в таблице остановленные задания (нужно для предупреждения при exit)
int jobs_has_stopped(void);

// Посылает SIGHUP всем заданиям (и SIGCONT остановленным) при выходе из интерактивного шелла
void jobs_hangup_all(void);

#endif