/* parser.h — recursive descent parser producing a Program. */
#ifndef HPHPC_PARSER_H
#define HPHPC_PARSER_H

#include "ast.h"

typedef struct Parser {
    TokenStream *ts;
    const char *file;
    PtrVec pending_contracts;
    int loop_depth;
    bool enforce_memory_safety;
    bool in_ternary_then;
    int depth;          /* recursive-descent depth, see MAX_PARSE_DEPTH */
} Parser;

Program *parse_program(const char *src, const char *filename);
Expr *parse_embedded_expr(const char *src, const char *file);

Parser *parser_new(PtrVec toks, const char *file);

/* shared with sema/codegen diagnostics */
const char *dup_text(const Token *t);

#endif
