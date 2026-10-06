# Makefile проекта
#
# make         - собрать lex_demo
# make debug   - то же, но с -g и санитайзерами
# make test    - собрать и запустить тесты лексера
# make clean   - удалить собранные файлы


CC = gcc
CFLAGS = -std=c2x -Wall -Wextra -D_POSIX_C_SOURCE=200809L -Isrc
DEBUG_FLAGS = -g -fsanitize=address,undefined

LEXER_SRC = src/lexer.c src/lexer.h

all: lex_demo

lex_demo: $(LEXER_SRC) tests/lex_demo.c
	$(CC) $(CFLAGS) src/lexer.c tests/lex_demo.c -o lex_demo

test_lexer: $(LEXER_SRC) tests/test_lexer.c
	$(CC) $(CFLAGS) src/lexer.c tests/test_lexer.c -o test_lexer

test: test_lexer
	./test_lexer

debug: $(LEXER_SRC) tests/lex_demo.c tests/test_lexer.c
	$(CC) $(CFLAGS) $(DEBUG_FLAGS) src/lexer.c tests/lex_demo.c -o lex_demo
	$(CC) $(CFLAGS) $(DEBUG_FLAGS) src/lexer.c tests/test_lexer.c -o test_lexer

clean:
	rm -f lex_demo test_lexer

.PHONY: all debug test clean