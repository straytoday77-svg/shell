# Makefile проекта

# make         - собрать релизную версию интерпретатора
# make debug   - собрать отладочную версию с -g и санитайзерами
# make test    - собрать и запустить все модульные и интеграционные тесты
# make clean   - удалить собранные файлы


CC ?= gcc
CFLAGS = -std=c2x -Wall -Wextra -D_POSIX_C_SOURCE=200809L -Isrc
DEBUG_FLAGS = -g -fsanitize=address,undefined

SRCS = src/main.c src/token.c src/lexer.c src/ast.c src/parser.c \
       src/redir.c src/exec.c src/builtins.c src/jobs.c src/terminal.c
LEX_TEST_SRCS = tests/tests_lexer.c src/token.c src/lexer.c
PARSE_TEST_SRCS = tests/tests_parser.c src/token.c src/lexer.c src/ast.c src/parser.c

all: mysh

mysh: $(SRCS)
	$(CC) $(CFLAGS) -O2 $(SRCS) -o mysh

test: mysh $(LEX_TEST_SRCS) $(PARSE_TEST_SRCS)
	$(CC) $(CFLAGS) $(DEBUG_FLAGS) $(LEX_TEST_SRCS) -o tests_lexer
	./tests_lexer
	$(CC) $(CFLAGS) $(DEBUG_FLAGS) $(PARSE_TEST_SRCS) -o tests_parser
	./tests_parser
	sh tests/tests.sh

debug: $(SRCS)
	$(CC) $(CFLAGS) $(DEBUG_FLAGS) $(SRCS) -o mysh

clean:
	rm -f mysh tests_lexer tests_parser *.o

.PHONY: all debug test clean