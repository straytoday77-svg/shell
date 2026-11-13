# Makefile проекта
#
# make         - собрать main
# make debug   - то же, но с -g и санитайзерами
# make test    - собрать и запустить тесты лексера
# make clean   - удалить собранные файлы


CC = gcc
CFLAGS = -std=c2x -Wall -Wextra -D_POSIX_C_SOURCE=200809L -Isrc
DEBUG_FLAGS = -g -fsanitize=address,undefined

SRC = src/token.c src/lexer.c src/ast.c src/parser.c src/exec.c

all: main

main: $(SRC) src/main.c
	$(CC) $(CFLAGS) $(SRC) src/main.c -o main

test_lexer: $(SRC) tests/tests_lexer.c
	$(CC) $(CFLAGS) $(SRC) tests/tests_lexer.c -o tests_lexer

test: tests_lexer
	./tests_lexer

debug: $(SRC) src/main.c tests/tests_lexer.c
	$(CC) $(CFLAGS) $(DEBUG_FLAGS) $(SRC) src/main.c -o main
	$(CC) $(CFLAGS) $(DEBUG_FLAGS) $(SRC) tests/tests_lexer.c -o tests_lexer

clean:
	rm -f main tests_lexer

.PHONY: all debug test clean