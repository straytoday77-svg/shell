# Makefile проекта
#
# make         - собрать main
# make debug   - то же, но с -g и санитайзерами
# make test    - собрать и запустить тесты лексера
# make clean   - удалить собранные файлы


CC = gcc
CFLAGS = -std=c2x -Wall -Wextra -D_POSIX_C_SOURCE=200809L -Isrc
DEBUG_FLAGS = -g -fsanitize=address,undefined

LEXER_SRC = src/token.h src/token.c src/lexer.c src/lexer.h

all: main

main: $(LEXER_SRC) src/main.c
	$(CC) $(CFLAGS) src/token.c src/lexer.c src/main.c -o main

test_lexer: $(LEXER_SRC) tests/tests_lexer.c
	$(CC) $(CFLAGS) src/token.c src/lexer.c tests/tests_lexer.c -o tests_lexer

test: tests_lexer
	./tests_lexer

debug: $(LEXER_SRC) src/main.c tests/tests_lexer.c
	$(CC) $(CFLAGS) $(DEBUG_FLAGS) src/token.c src/lexer.c src/main.c -o main
	$(CC) $(CFLAGS) $(DEBUG_FLAGS) src/token.c src/lexer.c tests/tests_lexer.c -o tests_lexer

clean:
	rm -f main tests_lexer

.PHONY: all debug test clean