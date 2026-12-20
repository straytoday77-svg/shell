// Модуль parser: синтаксический анализатор методом рекурсивного спуска

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "parser.h"

// Внутреннее состояние парсера: указатель на текущий токен и флаги ошибок
typedef struct {
    const token *cur;     // текущий необработанный токен
    token_type prev_type; // тип прошлого токена (проверка ';'/'\n' перед '}')
    int error;            // 1, если обнаружена синтаксическая ошибка
    int incomplete;       // 1, если команда не закончена и требует продолжения на следующей строке
} parser;

static node *parse_list(parser *p);

// Возвращает текущий токен и сдвигает указатель парсера на следующий
static const token *advance(parser *p) {
    const token *t = p->cur;
    if (p->cur) {
        p->prev_type = p->cur->type;
        p->cur = p->cur->next;
    }
    return t;
}

// Проверяет, что токен является зарезервированным словом word без кавычек и экранирования
static int is_reserved(const token *t, const char *word) {
    return t && t->type == TOK_WORD && !t->quoted && strcmp(t->text, word) == 0;
}

// Проверяет, совпадает ли тип текущего токена с ожидаемым без сдвига указателя
static int check(parser *p, token_type type) { return p->cur && p->cur->type == type; }

// Если текущий токен имеет тип type, потребляет его и возвращает 1; иначе возвращает 0
static int match(parser *p, token_type type) {
    if (check(p, type)) {
        advance(p);
        return 1;
    }
    return 0;
}

// Пропускает ноль или более переводов строки (linebreak = NEWLINE*)
static void skip_newlines(parser *p) {
    while (match(p, TOK_NEWLINE)) {
    }
}

// Разбирает одно перенаправление (redirect-op WORD) и добавляет его в конец списка *head
static int parse_redirection(parser *p, redir **head) {
    redir_type rt;

    if (match(p, TOK_LESS)) {
        rt = REDIR_INPUT;
    } else if (match(p, TOK_GREAT)) {
        rt = REDIR_OUTPUT;
    } else if (match(p, TOK_APPEND)) {
        rt = REDIR_APPEND;
    } else if (match(p, TOK_RDWR)) {
        rt = REDIR_RDWR;
    } else if (match(p, TOK_GREAT_AMP)) {
        rt = REDIR_BOTH_OUT;
    } else if (match(p, TOK_APPEND_AMP)) {
        rt = REDIR_BOTH_APPEND;
    } else {
        return 0;
    }

    // после оператора перенаправления обязательно должно идти имя файла (TOK_WORD)
    if (!check(p, TOK_WORD)) {
        p->error = 1;
        return 0;
    }

    redir *r = redir_create(rt, advance(p)->text);

    // добавляем в конец списка, так как перенаправления применяются строго слева направо
    if (!*head) {
        *head = r;
    } else {
        redir *curr = *head;
        while (curr->next) curr = curr->next;
        curr->next = r;
    }
    return 1;
}

// Разбирает простую команду: simple = redirection* WORD (WORD | redirection)*
static node *parse_simple(parser *p) {
    node *n = node_create(NODE_SIMPLE);

    while (p->cur && !p->error) {
        // перенаправления могут стоять до, между и после аргументов команды
        if (parse_redirection(p, &n->redirs)) {
            continue;
        }
        if (p->error) break;

        if (check(p, TOK_WORD)) {
            // '}' в позиции команды - зарезервированное слово, не имя программы
            if (n->argc == 0 && is_reserved(p->cur, "}")) break;
            const token *t = advance(p);
            n->argc++;
            // расширяем массив указателей args через временную переменную для безопасности
            char **tmp = (char **)realloc((void *)n->args, sizeof(char *) * (size_t)(n->argc + 1));
            if (!tmp) exit(EXIT_FAILURE);
            n->args = tmp;
            n->args[n->argc - 1] = strdup(t->text);
            if (!n->args[n->argc - 1]) exit(EXIT_FAILURE);
            n->args[n->argc] = NULL;
        } else {
            break;
        }
    }

    // простая команда должна содержать хотя бы одно слово (имя команды)
    if (p->error || n->argc == 0) {
        p->error = 1;
        node_free(n);
        return NULL;
    }

    return n;
}

// Разбирает подоболочку: subshell = "(" linebreak list ")" redirection*
static node *parse_subshell(parser *p) {
    advance(p); // потребляем открывающую скобку '('
    skip_newlines(p);
    if (!p->cur) {
        // ввод оборвался сразу после '(' - запрашиваем продолжение на следующей строке
        p->incomplete = 1;
        return NULL;
    }
    node *body = parse_list(p);
    if (!body) return NULL;

    skip_newlines(p);
    if (!p->cur) {
        // скобка '(' ещё не закрыта - команда продолжается на следующей строке
        p->incomplete = 1;
        node_free(body);
        return NULL;
    }
    if (!match(p, TOK_RPAREN)) {
        p->error = 1;
        node_free(body);
        return NULL;
    }
    node *n = node_create(NODE_SUBSHELL);
    n->body = body;
    // после закрывающей скобки ')' могут идти общие перенаправления для всей подоболочки
    while (parse_redirection(p, &n->redirs)) {
    }
    if (p->error) {
        node_free(n);
        return NULL;
    }
    return n;
}

// Разбирает группу команд в текущем процессе: group = "{" linebreak list "}" redirection*
static node *parse_group(parser *p) {
    advance(p); // потребляем '{'
    skip_newlines(p);
    if (!p->cur) {
        p->incomplete = 1;
        return NULL;
    }
    node *body = parse_list(p);
    if (!body) return NULL;

    skip_newlines(p);
    if (!p->cur) {
        p->incomplete = 1;
        node_free(body);
        return NULL;
    }
    // перед '}' обязателен разделитель ';', '&' или перевод строки
    if (!is_reserved(p->cur, "}") ||
        (p->prev_type != TOK_SEMI && p->prev_type != TOK_NEWLINE && p->prev_type != TOK_AMP)) {
        p->error = 1;
        node_free(body);
        return NULL;
    }
    advance(p); // потребляем '}'

    node *n = node_create(NODE_GROUP);
    n->body = body;
    while (parse_redirection(p, &n->redirs)) {
    }
    if (p->error) {
        node_free(n);
        return NULL;
    }
    return n;
}

// Разбирает базовую единицу команды: command = simple | subshell | group
static node *parse_command(parser *p) {
    if (check(p, TOK_LPAREN)) {
        return parse_subshell(p);
    }
    if (is_reserved(p->cur, "{")) {
        return parse_group(p);
    }
    return parse_simple(p);
}

// Разбирает конвейер: pipeline = "time"? "!"? command (("|" | "|&") linebreak command)*
static node *parse_pipeline(parser *p) {
    int timed = 0;
    int negate = 0;
    if (is_reserved(p->cur, "time")) {
        advance(p);
        timed = 1;
    }
    if (is_reserved(p->cur, "!")) {
        advance(p);
        negate = 1;
    }

    node *left = parse_command(p);
    if (!left) return NULL;

    while (check(p, TOK_PIPE) || check(p, TOK_PIPE_AMP)) {
        token_type op = advance(p)->type;
        skip_newlines(p);
        if (!p->cur) {
            p->incomplete = 1;
            node_free(left);
            return NULL;
        }
        node *right = parse_command(p);
        if (!right) {
            node_free(left);
            return NULL;
        }
        node *parent = node_create(NODE_PIPELINE);
        parent->op = op;
        parent->left = left;
        parent->right = right;
        left = parent;
    }
    left->timed = timed;
    left->negate = negate;
    return left;
}

// Разбирает логические списки && и || (одинаковый приоритет, левая ассоциативность)
static node *parse_and_or(parser *p) {
    node *left = parse_pipeline(p);
    if (!left) return NULL;

    while (check(p, TOK_AND) || check(p, TOK_OR)) {
        token_type op = advance(p)->type;
        skip_newlines(p); // после '&&' или '||' допускается перенос команды на следующую строку
        if (!p->cur) {
            p->incomplete = 1;
            node_free(left);
            return NULL;
        }
        node *right = parse_pipeline(p);
        if (!right) {
            node_free(left);
            return NULL;
        }
        node *parent = node_create(NODE_AND_OR);
        parent->op = op;
        parent->left = left;
        parent->right = right;
        left = parent;
    }
    return left;
}

// В is_cmd_start запрещаем '}' как начало следующей команды в списке:
static int is_cmd_start(const token *t) {
    if (!t || is_reserved(t, "}")) return 0;
    return t->type == TOK_WORD || t->type == TOK_LPAREN || t->type == TOK_LESS ||
           t->type == TOK_GREAT || t->type == TOK_APPEND || t->type == TOK_RDWR ||
           t->type == TOK_GREAT_AMP || t->type == TOK_APPEND_AMP;
}

// Разбирает список команд: list = and-or ((";" | "&" | NEWLINE) and-or?)*
static node *parse_list(parser *p) {
    node *left = parse_and_or(p);
    if (!left) return NULL;

    while (check(p, TOK_SEMI) || check(p, TOK_AMP) || check(p, TOK_NEWLINE)) {
        token_type op = advance(p)->type;
        if (op == TOK_NEWLINE) {
            skip_newlines(p);
            // перевод строки внутри списка эквивалентен ';', если за ним идёт новая команда
            if (!is_cmd_start(p->cur)) break;
            op = TOK_SEMI;
        } else {
            skip_newlines(p);
        }

        if (is_cmd_start(p->cur)) {
            node *right = parse_and_or(p);
            if (!right) {
                node_free(left);
                return NULL;
            }
            node *parent = node_create(NODE_LIST);
            parent->op = op;
            parent->left = left;
            parent->right = right;
            left = parent;
        } else {
            // завершающий '&' в конце списка (например, "sleep 5 &" или "a & b &")
            if (op == TOK_AMP) {
                if (left->type == NODE_LIST && left->right != NULL) {
                    // в конструкции "a & b &" второй '&' относится только к последней команде b
                    node *wrap = node_create(NODE_LIST);
                    wrap->op = TOK_AMP;
                    wrap->left = left->right;
                    left->right = wrap;
                } else {
                    node *parent = node_create(NODE_LIST);
                    parent->op = TOK_AMP;
                    parent->left = left;
                    left = parent;
                }
            }
            break;
        }
    }
    return left;
}

// Точка входа парсера: разбирает input = linebreak list? и проверяет, что все токены потреблены
parse_status parse(const token *tokens, node **result) {
    *result = NULL;
    parser p = {.cur = tokens};
    skip_newlines(&p);
    if (!p.cur) return PARSE_OK; // пустая строка или строка из одного комментария

    node *ast = parse_list(&p);
    if (p.incomplete) {
        node_free(ast);
        return PARSE_INCOMPLETE;
    }
    // если осталась лишняя закрывающая скобка ')' или двойной оператор ';;', p.cur != NULL
    if (p.error || !ast || p.cur != NULL) {
        node_free(ast);
        return PARSE_ERROR;
    }
    *result = ast;
    return PARSE_OK;
}