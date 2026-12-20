# Makefile проекта

# make         - собрать релизную версию интерпретатора
# make debug   - собрать отладочную версию с -g и санитайзерами
# make test    - собрать и запустить все модульные и интеграционные тесты
# make format      - проверка стиля (ошибка при расхождении с .clang-format)
# make format-fix  - автоформатирование всех .c и .h
# make tidy        - статический анализ по .clang-tidy
# make clean   - удалить собранные файлы


CC ?= gcc
CFLAGS = -std=c2x -Wall -Wextra -D_POSIX_C_SOURCE=200809L -Isrc
DEBUG_FLAGS = -g -fsanitize=address,undefined

SRCS = src/main.c src/token.c src/lexer.c src/ast.c src/parser.c \
       src/redir.c src/exec.c src/builtins.c src/jobs.c src/terminal.c
HEADERS = $(wildcard src/*.h)
TEST_SRCS = $(wildcard tests/*.c)
LEX_TEST_SRCS = tests/tests_lexer.c src/token.c src/lexer.c
PARSE_TEST_SRCS = tests/tests_parser.c src/token.c src/lexer.c src/ast.c src/parser.c
EXEC_TEST_SRCS = tests/tests_exec.c src/token.c src/lexer.c src/ast.c src/parser.c \
                 src/redir.c src/exec.c src/builtins.c src/jobs.c
TERM_TEST_SRCS = tests/tests_terminal.c src/terminal.c

all: mysh

mysh: $(SRCS)
	$(CC) $(CFLAGS) -O2 $(SRCS) -o mysh

test: mysh $(LEX_TEST_SRCS) $(PARSE_TEST_SRCS)
	$(CC) $(CFLAGS) $(DEBUG_FLAGS) $(LEX_TEST_SRCS) -o tests_lexer
	./tests_lexer
	$(CC) $(CFLAGS) $(DEBUG_FLAGS) $(PARSE_TEST_SRCS) -o tests_parser
	./tests_parser
	sh tests/tests.sh
	$(CC) $(CFLAGS) $(DEBUG_FLAGS) $(EXEC_TEST_SRCS) -o tests_exec
	./tests_exec
	$(CC) $(CFLAGS) $(DEBUG_FLAGS) $(TERM_TEST_SRCS) -o tests_terminal
	./tests_terminal

format:
	clang-format --dry-run --Werror $(SRCS) $(HEADERS) $(TEST_SRCS)

format-fix:
	clang-format -i $(SRCS) $(HEADERS) $(TEST_SRCS)

tidy:
	clang-tidy -header-filter='src/' $(SRCS) $(TEST_SRCS) -- $(CFLAGS)

debug: $(SRCS)
	$(CC) $(CFLAGS) $(DEBUG_FLAGS) $(SRCS) -o mysh_debug

clean:
	rm -f mysh mysh_debug tests_lexer tests_parser tests_exec tests_terminal *.o

.PHONY: all debug test format format-fix tidy clean