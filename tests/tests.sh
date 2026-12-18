#!/bin/sh
# Интеграционные тесты интерпретатора mysh

MYSH="$(pwd)/mysh"
if [ ! -x "$MYSH" ]; then
    echo "ОШИБКА: исполняемый файл $MYSH не найден"
    exit 1
fi

TMPDIR=$(mktemp -d)
trap 'rm -rf "$TMPDIR"' EXIT
cd "$TMPDIR" || exit 1

FAILED=0

# Проверяет стандартный вывод и код возврата команды
check_out() {
    desc="$1"
    cmd="$2"
    exp_out="$3"
    exp_rc="$4"

    out=$("$MYSH" -c "$cmd" 2>"$TMPDIR/err.log")
    rc=$?
    if [ "$out" != "$exp_out" ] || [ "$rc" -ne "$exp_rc" ]; then
        echo "ОШИБКА [$desc]:"
        echo "  ожидали: out=[$exp_out], rc=$exp_rc"
        echo "  получили: out=[$out], rc=$rc"
        FAILED=$((FAILED + 1))
    fi
}

# Проверяет только код возврата команды
check_rc() {
    desc="$1"
    cmd="$2"
    exp_rc="$3"

    "$MYSH" -c "$cmd" >/dev/null 2>"$TMPDIR/err.log"
    rc=$?
    if [ "$rc" -ne "$exp_rc" ]; then
        echo "ОШИБКА [$desc]: ожидали rc=$exp_rc, получили rc=$rc"
        FAILED=$((FAILED + 1))
    fi
}

# 1. Простые команды, кавычки и опция echo -n
check_out "простой echo" "echo hello world" "hello world" 0
check_out "echo без перевода строки" "echo -n abc" "abc" 0
check_out "кавычки и склейка" "echo a\"b c\"d 'x|y'" "ab cd x|y" 0

# 2. Коды возврата (обычный, 127, 126, 2, 128 + сигнал)
check_rc "код ошибки false" "false" 1
check_rc "команда не найдена (127)" "no_such_command_xyz" 127
check_rc "запуск каталога (126)" "." 126
check_rc "синтаксическая ошибка (2)" ";;" 2
check_rc "завершение по SIGKILL (137)" 'sh -c "kill -9 $$"' 137

# 3. Перенаправления ввода-вывода (<, >, >>, <>, &>, &>>)
check_out "редиректы слева направо" "echo one > f1 > f2; cat f1; cat f2" "one" 0
check_out "дозапись >> и чтение <" "echo two >> f2; cat < f2" "one
two" 0
check_out "открытие <> на чтение-запись" "cat <> f2" "one
two" 0
check_out "редирект &> и &>>" 'sh -c "echo o; echo e >&2" &> b; sh -c "echo o2" &>> b; cat b' "o
e
o2" 0
check_rc "ошибка открытия входного файла" "cat < no_such_file_xyz" 1
check_out "восстановление stdout после builtin" "echo hidden > f3; echo visible" "visible" 0

# 4. Конвейеры, списки (&&, ||, ;, &) и подоболочки
check_out "конвейер из 3 команд" 'printf "b\na\n" | sort | tr a-z A-Z' "A
B" 0
check_out "конвейер |&" 'sh -c "echo out; echo err >&2" |& sort' "err
out" 0
check_out "приоритет > перед |&" 'sh -c "echo out; echo err >&2" > only_f |& cat' "" 0
check_out "builtin в конвейере изолирован" "cd /tmp | cat; pwd" "$TMPDIR" 0
check_out "списки && и ||" "false && echo no || echo yes" "yes" 0
check_rc "фоновый запуск & и wait" "sleep 0.1 & wait" 0
check_out "изоляция cd в подоболочке" "(cd /tmp; pwd); pwd" "/tmp
$TMPDIR" 0
check_out "редирект подоболочки" "(echo 1; echo 2) > sub; cat sub" "1
2" 0

# 5. Встроенные команды (umask, exit, exec) и отладочные флаги
check_out "установка и вывод umask" "umask 0077; umask" "0077" 0
check_rc "приведение кода exit по модулю 256" "exit 257" 1

"$MYSH" -c "exec > ex.out; echo inside"
if [ $? -ne 0 ] || [ "$(cat ex.out)" != "inside" ]; then
    echo "ОШИБКА [exec с перенаправлением]"
    FAILED=$((FAILED + 1))
fi

for flag in --dump-tokens --dump-ast; do
    "$MYSH" "$flag" </dev/null >/dev/null
    if [ $? -ne 0 ]; then
        echo "ОШИБКА [флаг $flag]"
        FAILED=$((FAILED + 1))
    fi
done

# 6. Проверка утечек памяти и дескрипторов (>= 3) через valgrind
if command -v valgrind >/dev/null 2>&1; then
    VG_LOG="$TMPDIR/valgrind.log"
    valgrind --leak-check=full --error-exitcode=42 \
        "$MYSH" -c 'echo a | cat > vg.out; (echo b && echo c)' >/dev/null 2>"$VG_LOG"
    vg_rc=$?
    valgrind --track-fds=yes \
        "$MYSH" -c 'echo a | cat > vg.out; (echo b && echo c)' >/dev/null 2>>"$VG_LOG"
    if [ "$vg_rc" -ne 0 ] || grep -qE 'Open file descriptor ([3-9]|[1-9][0-9]+):' "$VG_LOG"; then
        echo "ОШИБКА [valgrind]: обнаружены утечки памяти или дескрипторов"
        cat "$VG_LOG"
        FAILED=$((FAILED + 1))
    fi
fi
if [ "$FAILED" -eq 0 ]; then
    echo "Все интеграционные тесты прошли успешно"
fi
exit "$FAILED"