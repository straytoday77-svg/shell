// Модульные тесты исполнителя команд (exec, redir, builtins, jobs)

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "exec.h"
#include "jobs.h"
#include "lexer.h"
#include "parser.h"

static int failed = 0;

// Разбирает строку, выполняет AST через exec_ast и возвращает код завершения команды
static int run_cmd(const char *input, int out_fd, int *should_exit, int *exit_code) {
    token *tokens = NULL;
    if (lexer_run(input, &tokens) != LEX_OK) {
        printf("ОШИБКА лексера на [%s]\n", input);
        failed++;
        return -1;
    }
    node *ast = NULL;
    parse_status pst = parse(tokens, &ast);
    tokens_free(tokens);
    if (pst != PARSE_OK) {
        printf("ОШИБКА парсера на [%s]\n", input);
        failed++;
        return -1;
    }

    fflush(stdout);
    int old_out = dup(STDOUT_FILENO);
    int old_err = dup(STDERR_FILENO);
    int null_fd = open("/dev/null", O_WRONLY);
    if (old_out < 0 || old_err < 0 || null_fd < 0) {
        perror("open/dup");
        failed++;
        if (old_out >= 0) close(old_out);
        if (old_err >= 0) close(old_err);
        if (null_fd >= 0) close(null_fd);
        node_free(ast);
        return -1;
    }

    dup2(out_fd >= 0 ? out_fd : null_fd, STDOUT_FILENO);
    dup2(null_fd, STDERR_FILENO);
    close(null_fd);

    int rc = exec_ast(ast, 0, should_exit, exit_code);
    fflush(stdout);

    dup2(old_out, STDOUT_FILENO);
    dup2(old_err, STDERR_FILENO);
    close(old_out);
    close(old_err);

    node_free(ast);
    return rc;
}

// Проверяет стандартный вывод и код возврата команды
static void check_out(const char *cmd, const char *expected_out, int expected_rc) {
    int out_fd = open("_out.tmp", O_RDWR | O_CREAT | O_TRUNC, 0600);
    if (out_fd < 0) {
        perror("open");
        failed++;
        return;
    }

    int ex = 0, code = 0;
    int rc = run_cmd(cmd, out_fd, &ex, &code);

    char buf[512];
    lseek(out_fd, 0, SEEK_SET);
    ssize_t n = read(out_fd, buf, sizeof(buf) - 1);
    close(out_fd);
    buf[n > 0 ? n : 0] = '\0';

    if (rc != expected_rc || strcmp(buf, expected_out) != 0) {
        printf("ОШИБКА: [%s]\n  ожидали:  out=[%s], rc=%d\n  получили: out=[%s], rc=%d\n", cmd,
               expected_out, expected_rc, buf, rc);
        failed++;
    }
}

// Проверяет только код возврата команды
static void check_rc(const char *cmd, int expected_rc) {
    int ex = 0, code = 0;
    int rc = run_cmd(cmd, -1, &ex, &code);
    if (rc != expected_rc) {
        printf("ОШИБКА: [%s] ожидали rc=%d, а получили %d\n", cmd, expected_rc, rc);
        failed++;
    }
}

// Проверяет, что exit выставляет флаг завершения и приводит код по модулю 256
static void check_exit(const char *cmd, int expected_code) {
    int ex = 0, code = 0;
    run_cmd(cmd, -1, &ex, &code);
    if (!ex || code != expected_code) {
        printf("ОШИБКА: [%s] ожидали exit=%d (flag=1), получили %d (flag=%d)\n", cmd, expected_code,
               code, ex);
        failed++;
    }
}

int main(void) {
    char orig_dir[1024];
    char tmpdir[] = "/tmp/mysh_exec_XXXXXX";
    if (!getcwd(orig_dir, sizeof(orig_dir)) || !mkdtemp(tmpdir) || chdir(tmpdir) != 0) {
        perror("подготовка каталога");
        return 1;
    }

    mode_t old_mask = umask(0);
    umask(old_mask);
    jobs_init(0);

    // простые команды и echo
    check_out("echo hello world", "hello world\n", 0);
    check_out("echo -n abc", "abc", 0);

    // коды возврата (обычный, 127, 126, завершение по сигналу 128 + 9)
    check_rc("true", 0);
    check_rc("false", 1);
    check_rc("no_such_command_xyz", 127);
    check_rc(".", 126);
    check_rc("sh -c \"kill -9 $$\"", 137);

    // логические списки &&, || и ;
    check_out("true && echo ok", "ok\n", 0);
    check_out("false && echo no", "", 1);
    check_out("false || echo yes", "yes\n", 0);
    check_out("true || echo no", "", 0);
    check_out("false && echo no || echo yes", "yes\n", 0);
    check_out("echo a; echo b", "a\nb\n", 0);

    // перенаправления <, >, >>, <>, &>, &>> и восстановление stdout после builtin
    check_out("echo one > f1 > f2; cat f1; cat f2", "one\n", 0);
    check_out("echo two >> f2; cat < f2", "one\ntwo\n", 0);
    check_out("cat <> f2", "one\ntwo\n", 0);
    check_out("sh -c \"echo o; echo e >&2\" &> b; sh -c \"echo o2\" &>> b; cat b", "o\ne\no2\n", 0);
    check_rc("cat < no_such_file_xyz", 1);
    check_out("echo hidden > f3; echo visible", "visible\n", 0);

    // конвейеры | и |&, приоритет > перед |& и изоляция builtin в конвейере
    check_out("printf \"b\\na\\n\" | sort | tr a-z A-Z", "A\nB\n", 0);
    check_out("sh -c \"echo out; echo err >&2\" |& sort", "err\nout\n", 0);
    check_out("sh -c \"echo out; echo err >&2\" > only_f |& cat", "", 0);

    char exp_pwd[1100];
    snprintf(exp_pwd, sizeof(exp_pwd), "%s\n", tmpdir);
    check_out("cd / | cat; pwd", exp_pwd, 0);

    // подоболочки: изоляция cd и общее перенаправление
    char exp_sub[1100];
    snprintf(exp_sub, sizeof(exp_sub), "/\n%s\n", tmpdir);
    check_out("(cd /; pwd); pwd", exp_sub, 0);
    check_out("(echo 1; echo 2) > sub; cat sub", "1\n2\n", 0);

    // встроенные команды: cd, umask, exit, exec
    check_rc("cd no_such_dir_xyz", 1);
    check_out("umask 0077; umask", "0077\n", 0);
    check_rc("umask 999", 1);
    umask(old_mask);
    check_exit("exit 257", 1);
    check_out("exec > ex.out; echo inside", "", 0);
    check_out("cat ex.out", "inside\n", 0);

    // фоновый запуск & и ожидание wait
    check_rc("sleep 0.1 & wait", 0);

    // уборка временных файлов и каталога
    const char *tmp_files[] = {"_out.tmp", "f1", "f2", "f3", "b", "only_f", "sub", "ex.out", NULL};
    for (int i = 0; tmp_files[i]; i++) unlink(tmp_files[i]);
    if (chdir(orig_dir) == 0) rmdir(tmpdir);

    if (failed == 0) {
        printf("Все тесты исполнителя прошли успешно\n");
    } else {
        printf("Не прошло тестов: %d\n", failed);
    }
    return failed;
}