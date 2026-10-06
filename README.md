# shell

shell на C для Linux.

## Сборка

```
make          # собрать lex_demo
make test     # запустить тесты лексера
make debug    # сборка с -g и -fsanitize=address,undefined
make clean
```

## Файлы

- `src/lexer.c`, `src/lexer.h` - лексер
- `tests/lex_demo.c` - вводишь строку, видишь лексемы
- `tests/test_lexer.c` - тесты лексера