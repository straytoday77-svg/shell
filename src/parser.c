#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "parser.h"

typedef struct {
    const token *cur;
    int error;
} parser;

static const token *peek(parser *p) {
    return p->cur;
}

static const token *advance(parser *p) {
    const token *t = p->cur;
    if (p->cur) p->cur = p->cur->next;
    return t;
}

static int check(parser *p, token_type type) {
    const token *t = peek(p);
    if (!t) {
        return 0;
    }
    return t->type == type;
}

static int match(parser *p, token_type type) {
    if (check(p, type)) {
        advance(p);
        return 1;
    }
    return 0;
}

static int expect(parser *p, token_type type) {
    if (check(p, type)) {
        advance(p);
        return 1;
    }
    p->error = 1;
    return 0;
}

// Прототипы функций грамматики
static node *parse_list(parser *p);
static node *parse_and_or(parser *p);
static node *parse_pipeline(parser *p);
static node *parse_command(parser *p);
static node *parse_subshell(parser *p);
static node *parse_simple(parser *p);
static int parse_redirection(parser *p, redir **redirs_head);

// Разбор перенаправления: ( "<" | ">" | ">>" ) , word
static int parse_redirection(parser *p, redir **redirs_head) {
    redir_type rtype;

    if (match(p, TOK_LESS)) rtype = REDIR_INPUT;
    else if (match(p, TOK_GREAT)) rtype = REDIR_OUTPUT;
    else if (match(p, TOK_APPEND)) rtype = REDIR_APPEND;
    else return 0;

    if (!check(p, TOK_WORD)) {
        p->error = 1;
        return 0;
    }

    const token *arg = advance(p);
    redir *r = redir_create(rtype, arg->text);

    // добавляем в конец списка перенаправлений
    if (*redirs_head == NULL) {
        *redirs_head = r;
    } else {
        redir *curr = *redirs_head;
        while (curr->next) curr = curr->next;
        curr->next = r;
    }
    return 1;
}

// simple = { redirection } , word , { word | redirection }
static node *parse_simple(parser *p) {
    node *n = node_create(NODE_SIMPLE);

    while (p->cur && !p->error) {
        if (parse_redirection(p, &n->redirs)) {
            continue;
        }

        if (check(p, TOK_WORD)) {
            const token *t = advance(p);
            n->argc++;
            n->args = realloc(n->args, sizeof(char *) * n->argc);
            if (!n->args) exit(EXIT_FAILURE);
            n->args[n->argc - 1] = strdup(t->text);
        } else {
            break;
        }
    }

    // простая команда должна содержать хотя бы одно слово
    if (n->argc == 0) {
        p->error = 1;
        node_free(n);
        return NULL;
    }

    return n;
}

// subshell = "(" , list , ")" , { redirection }
static node *parse_subshell(parser *p) {
    expect(p, TOK_LPAREN);
    node *body = parse_list(p);
    expect(p, TOK_RPAREN);

    if (p->error) {
        node_free(body);
        return NULL;
    }

    node *n = node_create(NODE_SUBSHELL);
    n->body = body;

    while (parse_redirection(p, &n->redirs));
    return n;
}

// command = simple | subshell
static node *parse_command(parser *p) {
    if (check(p, TOK_LPAREN)) {
        return parse_subshell(p);
    }
    return parse_simple(p);
}

// pipeline = command , { "|" , command }
static node *parse_pipeline(parser *p) {
    node *left = parse_command(p);
    if (!left) return NULL;

    while (match(p, TOK_PIPE)) {
        node *right = parse_command(p);
        if (!right) {
            node_free(left);
            return NULL;
        }
        node *parent = node_create(NODE_PIPELINE);
        parent->op = TOK_PIPE;
        parent->left = left;
        parent->right = right;
        left = parent;
    }
    return left;
}

// and_or = pipeline , { ( "&&" | "||" ) , pipeline }
static node *parse_and_or(parser *p) {
    node *left = parse_pipeline(p);
    if (!left) return NULL;

    while (check(p, TOK_AND) || check(p, TOK_OR)) {
        token_type op = advance(p)->type;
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

// list = and_or , { ( ";" | "&" ) , [ and_or ] }
static node *parse_list(parser *p) {
    node *left = parse_and_or(p);
    if (!left) return NULL;

    while (check(p, TOK_SEMI) || check(p, TOK_AMP) || check(p, TOK_NEWLINE)) {
        token_type op = advance(p)->type;

        // перенос строки заменяем на ';'
        if (op == TOK_NEWLINE) op = TOK_SEMI;

        // проверяем, есть ли правая часть
        if (p->cur && !check(p, TOK_RPAREN)) {
            node *right = parse_and_or(p);
            if (right) {
                node *parent = node_create(NODE_LIST);
                parent->op = op;
                parent->left = left;
                parent->right = right;
                left = parent;
                continue;
            }
        }

        // последний ';' или '&' без команды справа
        node *parent = node_create(NODE_LIST);
        parent->op = op;
        parent->left = left;
        parent->right = NULL;
        left = parent;
    }
    return left;
}


node *parse(const token *tokens) {
    if (!tokens) return NULL;

    parser p = { .cur = tokens, .error = 0 };
    node *ast = parse_list(&p);

    if (p.error || p.cur != NULL) { // если не все токены были разобраны
        node_free(ast);
        return NULL;
    }

    return ast;
}