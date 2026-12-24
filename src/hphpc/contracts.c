/* Conservative integer contracts for the C/freestanding backend.
 * Unsupported expressions and unproved obligations are rejected. */
#include "ast.h"
#include "sema.h"
#include <string.h>

typedef __int128 Num;
typedef struct { Num lo, hi; bool known; } Range;
typedef struct { const char *name; Range r; } Binding;
typedef struct { Binding b[64]; size_t n; } Facts;
static Range unknown(void) { return (Range){0,0,false}; }
static Range interval(Num lo, Num hi) { return (Range){lo,hi,lo <= hi}; }
static Range type_range(const Type *t) {
    if (!t) return unknown();
    switch (t->kind) {
    case TY_U8: return interval(0,255);
    case TY_U16: return interval(0,65535);
    case TY_U32: return interval(0,4294967295LL);
    case TY_U64: case TY_USIZE: return interval(0,((Num)1<<64)-1);
    default: return unknown();
    }
}
static Range lookup(const Facts *f, const char *name) {
    for (size_t i=f->n;i>0;i--) if (!strcmp(f->b[i-1].name,name)) return f->b[i-1].r;
    return unknown();
}
static void bind(Facts *f, const char *name, Range r) {
    for (size_t i=f->n;i>0;i--) if (!strcmp(f->b[i-1].name,name)) { f->b[i-1].r=r; return; }
    if (f->n < sizeof(f->b)/sizeof(f->b[0])) f->b[f->n++]=(Binding){name,r};
}
static int prove(const Expr *e, const Facts *f);
static void narrow(Facts *f, const Expr *e, bool truth);
static Range value(const Expr *e, const Facts *f) {
    if (!e) return unknown();
    if (e->kind == EX_INT && !e->u.i.is_wide) return interval(e->u.i.ival,e->u.i.ival);
    if (e->kind == EX_VAR) {
        Range r=lookup(f,e->u.var.name);
        return r.known ? r : type_range(e->type);
    }
    if (e->kind==EX_CAST) {
        Range dest=type_range(e->u.cast.to);
        Range src=value(e->u.cast.operand,f);
        if(!dest.known) return unknown();
        return src.known && src.lo>=dest.lo && src.hi<=dest.hi ? src : dest;
    }
    if (e->kind==EX_CALL && e->u.call.target && e->u.call.target->contracts.len) {
        AstFn *fn=e->u.call.target;
        if (fn->params.len!=e->u.call.args.len) return unknown();
        Facts b={0};
        for(size_t i=0;i<fn->params.len;i++) {
            Param *p=fn->params.items[i]; Expr *a=e->u.call.args.items[i];
            if (a->kind!=EX_VAR && a->kind!=EX_INT) return unknown();
            Range r=value(a,f), t=type_range(p->resolved ? p->resolved : p->type);
            if(!r.known || !t.known || r.lo<t.lo || r.hi>t.hi) return unknown();
            bind(&b,p->name,r);
        }
        Range ret=type_range(fn->ret);
        if(!ret.known) return unknown();
        bind(&b,"return",ret);
        for(size_t i=0;i<fn->contracts.len;i++) {
            AstContract *ct=fn->contracts.items[i];
            if(!ct->is_out && prove(ct->expr,&b)!=1) return unknown();
        }
        for(size_t i=0;i<fn->contracts.len;i++) {
            AstContract *ct=fn->contracts.items[i];
            if(ct->is_out) narrow(&b,ct->expr,true);
        }
        return lookup(&b,"return");
    }
    return unknown();
}
static Range fit_range(Range r, const Type *type) {
    Range t=type_range(type);
    if(!t.known) return unknown();
    return r.known && r.lo>=t.lo && r.hi<=t.hi ? r : t;
}
static bool comparison(TokKind k) {
    return k==T_LT || k==T_LE || k==T_GT || k==T_GE || k==T_EQ || k==T_EQ2 || k==T_NEQ || k==T_NEQ2;
}
/* -1 false, 0 unknown, 1 true. Avoid mixed signed/unsigned comparisons
 * involving negative values, whose C conversions depend on operand types. */
static int compare(TokKind k, Range a, Range b) {
    if (!a.known || !b.known) return 0;
    if ((a.lo<0 && b.hi>0) || (b.lo<0 && a.hi>0)) return 0;
    switch (k) {
    case T_GT: return a.lo>b.hi ? 1 : a.hi<=b.lo ? -1 : 0;
    case T_GE: return a.lo>=b.hi ? 1 : a.hi<b.lo ? -1 : 0;
    case T_LT: return a.hi<b.lo ? 1 : a.lo>=b.hi ? -1 : 0;
    case T_LE: return a.hi<=b.lo ? 1 : a.lo>b.hi ? -1 : 0;
    case T_EQ: case T_EQ2:
        return a.hi<b.lo || b.hi<a.lo ? -1 : a.lo==a.hi && a.lo==b.lo && b.lo==b.hi ? 1 : 0;
    case T_NEQ: case T_NEQ2:
        return a.hi<b.lo || b.hi<a.lo ? 1 : a.lo==a.hi && a.lo==b.lo && b.lo==b.hi ? -1 : 0;
    default: return 0;
    }
}
static int prove(const Expr *e, const Facts *f) {
    if (!e || e->kind!=EX_BIN) return 0;
    TokKind k=e->u.bin.op.kind;
    if (k==T_ANDAND || k==T_OROR) {
        int a=prove(e->u.bin.l,f), b=prove(e->u.bin.r,f);
        return k==T_ANDAND ? (a<0 || b<0 ? -1 : a>0 && b>0 ? 1 : 0)
                           : (a>0 || b>0 ? 1 : a<0 && b<0 ? -1 : 0);
    }
    if (!comparison(k)) return 0;
    const Expr *a=e->u.bin.l, *b=e->u.bin.r;
    if (a && b && a->kind==EX_VAR && b->kind==EX_VAR && !strcmp(a->u.var.name,b->u.var.name))
        return k==T_EQ || k==T_EQ2 || k==T_LE || k==T_GE ? 1 : -1;
    return compare(k,value(a,f),value(b,f));
}
static TokKind inverse(TokKind k) {
    switch(k) {
    case T_LT:return T_GE; case T_LE:return T_GT; case T_GT:return T_LE; case T_GE:return T_LT;
    case T_EQ:case T_EQ2:return T_NEQ; case T_NEQ:case T_NEQ2:return T_EQ;
    default:return T_EOF;
    }
}
static TokKind reverse(TokKind k) {
    switch(k) { case T_LT:return T_GT; case T_LE:return T_GE; case T_GT:return T_LT; case T_GE:return T_LE; default:return k; }
}
static void narrow(Facts *f, const Expr *e, bool truth) {
    if (!e || e->kind!=EX_BIN) return;
    TokKind k=e->u.bin.op.kind;
    if ((k==T_OROR && truth) || (k==T_ANDAND && !truth)) {
        /* Each alternative is possible. Keep only the interval hull. */
        Facts a=*f,b=*f;
        narrow(&a,e->u.bin.l,truth); narrow(&b,e->u.bin.r,truth);
        for(size_t i=0;i<a.n;i++) {
            Range x=a.b[i].r,y=lookup(&b,a.b[i].name);
            if(x.known && y.known)
                bind(f,a.b[i].name,interval(x.lo<y.lo?x.lo:y.lo,x.hi>y.hi?x.hi:y.hi));
        }
        return;
    }
    if ((k==T_ANDAND && truth) || (k==T_OROR && !truth)) {
        narrow(f,e->u.bin.l,truth); narrow(f,e->u.bin.r,truth); return;
    }
    if (!comparison(k)) return;
    const Expr *a=e->u.bin.l, *b=e->u.bin.r;
    if (a && b && a->kind==EX_INT && b->kind==EX_VAR) { const Expr *tmp=a; a=b; b=tmp; k=reverse(k); }
    if (!a || !b || a->kind!=EX_VAR || b->kind!=EX_INT || b->u.i.is_wide) return;
    Range r=lookup(f,a->u.var.name);
    if (!r.known) r=type_range(a->type);
    if (!r.known) return;
    Num v=b->u.i.ival;
    if (!truth) k=inverse(k);
    switch(k) {
    case T_GT: if (r.lo<v+1) r.lo=v+1; break;
    case T_GE: if (r.lo<v) r.lo=v; break;
    case T_LT: if (r.hi>v-1) r.hi=v-1; break;
    case T_LE: if (r.hi>v) r.hi=v; break;
    case T_EQ: case T_EQ2: if (v>=r.lo && v<=r.hi) r.lo=r.hi=v; break;
    case T_NEQ: case T_NEQ2: if (r.lo==v) r.lo++; else if (r.hi==v) r.hi--; break;
    default: break;
    }
    /* An impossible branch gives no useful facts. */
    if (r.lo<=r.hi) bind(f,a->u.var.name,r);
}
static bool valid_operand(const Expr *e, const AstFn *fn, bool out) {
    if (!e) return false;
    if (e->kind==EX_INT) return !e->u.i.is_wide;
    if (e->kind!=EX_VAR) return false;
    if (out && !strcmp(e->u.var.name,"return")) return true;
    for (size_t i=0;i<fn->params.len;i++) {
        Param *p=fn->params.items[i];
        if (!strcmp(e->u.var.name,p->name) && type_range(p->resolved ? p->resolved : p->type).known && !p->by_ref) return true;
    }
    return false;
}
static bool valid_contract(const Expr *e, const AstFn *fn, bool out) {
    if (!e || e->kind!=EX_BIN) return false;
    TokKind k=e->u.bin.op.kind;
    if (k==T_ANDAND || k==T_OROR)
        return valid_contract(e->u.bin.l,fn,out) && valid_contract(e->u.bin.r,fn,out);
    return comparison(k) && valid_operand(e->u.bin.l,fn,out) && valid_operand(e->u.bin.r,fn,out);
}
static Facts parameters(const AstFn *fn) {
    Facts f={0};
    for (size_t i=0;i<fn->params.len;i++) {
        Param *p=fn->params.items[i];
        bind(&f,p->name,type_range(p->resolved ? p->resolved : p->type));
    }
    return f;
}
static bool pure_condition(const Expr *e);
static void verify_returns(const AstFn *fn, PtrVec stmts, Facts f) {
    for (size_t i=0;i<stmts.len;i++) {
        Stmt *s=stmts.items[i];
        if (s->kind==ST_RETURN) {
            Range r=value(s->u.ret.value,&f);
            Range rt=type_range(fn->ret);
            if (!r.known || !rt.known || r.lo<rt.lo || r.hi>rt.hi) { sema_error(&s->tok,"cannot prove contract return value for %s",fn->name); return; }
            bind(&f,"return",r);
            for (size_t j=0;j<fn->contracts.len;j++) {
                AstContract *ct=fn->contracts.items[j];
                if (ct->is_out && prove(ct->expr,&f)!=1)
                    sema_error(&ct->tok,"cannot prove output contract for %s",fn->name);
            }
            return;
        }
        if (s->kind==ST_IF) {
            if (!pure_condition(s->u.if_.cond)) { sema_error(&s->tok,"output contract requires a pure integer condition in %s",fn->name); return; }
            Facts yes=f,no=f;
            narrow(&yes,s->u.if_.cond,true); narrow(&no,s->u.if_.cond,false);
            /* Continue each branch with the remaining statements. */
            PtrVec y={0},n={0};
            for(size_t j=0;j<s->u.if_.then.len;j++) ptrvec_push(&y,s->u.if_.then.items[j]);
            for(size_t j=0;j<s->u.if_.els.len;j++) ptrvec_push(&n,s->u.if_.els.items[j]);
            for(size_t j=i+1;j<stmts.len;j++) { ptrvec_push(&y,stmts.items[j]); ptrvec_push(&n,stmts.items[j]); }
            verify_returns(fn,y,yes); verify_returns(fn,n,no); return;
        }
        if (s->kind==ST_BLOCK) {
            PtrVec body={0};
            for(size_t j=0;j<s->u.block.stmts.len;j++) ptrvec_push(&body,s->u.block.stmts.items[j]);
            for(size_t j=i+1;j<stmts.len;j++) ptrvec_push(&body,stmts.items[j]);
            verify_returns(fn,body,f); return;
        }
        sema_error(&s->tok,"output contracts currently require pure return/if bodies in %s",fn->name);
        return;
    }
    sema_error(&fn->name_tok,"missing return for output contract in %s",fn->name);
}

static bool pure_condition(const Expr *e) {
    if (!e || e->kind!=EX_BIN) return false;
    TokKind k=e->u.bin.op.kind;
    if (k==T_ANDAND || k==T_OROR)
        return pure_condition(e->u.bin.l) && pure_condition(e->u.bin.r);
    if (!comparison(k)) return false;
    const Expr *a=e->u.bin.l,*b=e->u.bin.r;
    return a && b && (a->kind==EX_VAR || a->kind==EX_INT) &&
                      (b->kind==EX_VAR || b->kind==EX_INT);
}
static void visit_expr(const Expr *e, Facts f);
static void visit_stmts(PtrVec v, Facts f);
static void check_call(const Expr *call, const AstFn *fn, PtrVec args, Facts f) {
    if (!fn || !fn->contracts.len) return;
    Facts bound={0};
    bool simple=true;
    for(size_t i=0;i<args.len;i++) {
        Expr *a=args.items[i];
        if(a->kind!=EX_VAR && a->kind!=EX_INT &&
           !(a->kind==EX_CAST && a->u.cast.operand &&
             (a->u.cast.operand->kind==EX_VAR || a->u.cast.operand->kind==EX_INT))) simple=false;
    }
    if(!simple) memset(&f,0,sizeof(f));
    for (size_t i=0;i<fn->params.len;i++) {
        Param *p=fn->params.items[i];
        Range r=i<args.len ? value(args.items[i],&f) : unknown();
        /* The argument must fit the declared unsigned parameter exactly.
         * Never infer a fact across an implicit narrowing conversion. */
        Range t=type_range(p->resolved ? p->resolved : p->type);
        if (!r.known || !t.known || r.lo<t.lo || r.hi>t.hi) r=unknown();
        bind(&bound,p->name,r);
    }
    for (size_t i=0;i<fn->contracts.len;i++) {
        AstContract *ct=fn->contracts.items[i];
        if (!ct->is_out && prove(ct->expr,&bound)!=1)
            sema_error(&call->tok,"cannot prove input contract for %s",fn->name);
    }
}
static void visit_args(PtrVec args, Facts f) {
    (void)f;
    /* Calls in arguments may change variables used by sibling arguments. */
    Facts empty={0};
    for (size_t i=0;i<args.len;i++) visit_expr(args.items[i],empty);
}
static void visit_expr(const Expr *e, Facts f) {
    if (!e) return;
    Facts empty={0};
    switch(e->kind) {
    case EX_CALL:
        check_call(e,e->u.call.target,e->u.call.args,f);
        visit_expr(e->u.call.fn,empty); visit_args(e->u.call.args,empty); break;
    case EX_METHOD:
        check_call(e,e->u.method.target,e->u.method.args,f);
        visit_expr(e->u.method.obj,empty); visit_args(e->u.method.args,empty); break;
    case EX_STATIC:
        check_call(e,e->u.staticcall.target,e->u.staticcall.args,f);
        visit_args(e->u.staticcall.args,empty); break;
    case EX_NEW: visit_args(e->u.newexpr.args,empty); break;
    case EX_BIN: visit_expr(e->u.bin.l,empty); visit_expr(e->u.bin.r,empty); break;
    case EX_ASSIGN: visit_expr(e->u.assign.target,empty); visit_expr(e->u.assign.value,empty); break;
    case EX_UN: visit_expr(e->u.un.operand,empty); break;
    case EX_FIELD: visit_expr(e->u.field.obj,empty); break;
    case EX_INDEX: visit_expr(e->u.index.obj,empty); visit_expr(e->u.index.idx,empty); break;
    case EX_TERNARY:
        visit_expr(e->u.tern.cond,empty); visit_expr(e->u.tern.then,empty);
        visit_expr(e->u.tern.els,empty); break;
    case EX_CAST: visit_expr(e->u.cast.operand,empty); break;
    case EX_IS: visit_expr(e->u.ischeck.operand,empty); break;
    case EX_BORROW: case EX_MUTBORROW: visit_expr(e->u.borrow.operand,empty); break;
    case EX_DEREF: visit_expr(e->u.deref.operand,empty); break;
    case EX_ELLIPSIS: visit_expr(e->u.ellipsis.inner,empty); break;
    case EX_ARRAY_LIT: visit_args(e->u.arr.elems,empty); break;
    case EX_TUPLE_LIT: visit_args(e->u.tuple.elems,empty); break;
    case EX_MAP_LIT: visit_args(e->u.map.keys,empty); visit_args(e->u.map.vals,empty); break;
    case EX_TPL: visit_args(e->u.tpl.exprs,empty); break;
    case EX_MATCH:
        visit_expr(e->u.matchexpr.subject,empty);
        for(size_t i=0;i<e->u.matchexpr.cases.len;i++) {
            MatchCase *m=e->u.matchexpr.cases.items[i];
            visit_args(m->patterns,empty); visit_expr(m->body,empty);
        }
        visit_expr(e->u.matchexpr.dflt,empty); break;
    case EX_CLOSURE:
        visit_stmts(e->u.closure.fn->body,parameters(e->u.closure.fn)); break;
    default: break;
    }
}
static void visit_stmts(PtrVec v, Facts f) {
    Facts empty={0};
    for(size_t i=0;i<v.len;i++) {
        Stmt *s=v.items[i];
        switch(s->kind) {
        case ST_EXPR: visit_expr(s->u.expr.expr,f); break;
        case ST_LET: visit_expr(s->u.let.init,f); break;
        case ST_RETURN: visit_expr(s->u.ret.value,f); break;
        case ST_PRINT: visit_expr(s->u.print.expr,f); break;
        case ST_ECHO: visit_args(s->u.echo.exprs,empty); break;
        case ST_IF: {
            visit_expr(s->u.if_.cond,f);
            Facts y=f,n=f;
            if (pure_condition(s->u.if_.cond)) {
                narrow(&y,s->u.if_.cond,true); narrow(&n,s->u.if_.cond,false);
            } else { y=empty; n=empty; }
            visit_stmts(s->u.if_.then,y); visit_stmts(s->u.if_.els,n); break;
        }
        case ST_BLOCK: visit_stmts(s->u.block.stmts,f); break;
        case ST_UNSAFE_BLOCK: visit_stmts(s->u.unsafe.stmts,f); break;
        case ST_WHILE: visit_expr(s->u.while_.cond,empty); visit_stmts(s->u.while_.body,empty); break;
        case ST_DO: visit_stmts(s->u.do_.body,empty); visit_expr(s->u.do_.cond,empty); break;
        case ST_FOR:
            visit_stmts(s->u.for_.init,empty); visit_expr(s->u.for_.cond,empty);
            visit_stmts(s->u.for_.step,empty); visit_stmts(s->u.for_.body,empty); break;
        case ST_FOREACH: visit_expr(s->u.foreach.iter,empty); visit_stmts(s->u.foreach.body,empty); break;
        case ST_THROW: visit_expr(s->u.throw.expr,empty); break;
        case ST_TRY:
            visit_stmts(s->u.try.body,empty); visit_stmts(s->u.try.fin,empty);
            for(size_t j=0;j<s->u.try.catches.len;j++) {
                CatchClause *c=s->u.try.catches.items[j]; visit_stmts(c->body,empty);
            } break;
        case ST_SWITCH:
            visit_expr(s->u.switch_.cond,empty);
            for(size_t j=0;j<s->u.switch_.cases.len;j++) {
                SwitchCase *c=s->u.switch_.cases.items[j];
                visit_args(c->patterns,empty); visit_stmts(c->body,empty);
            } break;
        default: break;
        }
        /* A preceding statement can change any binding. Retain only
         * declared type ranges via expression types after that point. */
        Facts next={0};
        if (s->kind==ST_LET && s->u.let.init)
            bind(&next,s->u.let.name,fit_range(value(s->u.let.init,&f),s->u.let.ann ? s->u.let.ann : s->u.let.init->type));
        if (s->kind==ST_EXPR && s->u.expr.expr && s->u.expr.expr->kind==EX_ASSIGN) {
            Expr *a=s->u.expr.expr;
            if(a->u.assign.op.kind==T_ASSIGN && a->u.assign.target &&
               a->u.assign.target->kind==EX_VAR)
                {
                    const Type *t=a->u.assign.ann ? a->u.assign.ann : a->u.assign.target->type;
                    if(!t) t=a->u.assign.value->type;
                    bind(&next,a->u.assign.target->u.var.name,fit_range(value(a->u.assign.value,&f),t));
                }
        }
        f=next;
    }
}
/* A return-only postcondition can be checked across arbitrary statements
 * when every return is an integer literal. No mutable local facts are used. */
static bool return_only(const Expr *e) {
    if (!e || e->kind!=EX_BIN) return false;
    TokKind k=e->u.bin.op.kind;
    if(k==T_ANDAND || k==T_OROR) return return_only(e->u.bin.l) && return_only(e->u.bin.r);
    const Expr *a=e->u.bin.l,*b=e->u.bin.r;
    if(!comparison(k) || !a || !b) return false;
    return (a->kind==EX_INT || (a->kind==EX_VAR && !strcmp(a->u.var.name,"return"))) &&
           (b->kind==EX_INT || (b->kind==EX_VAR && !strcmp(b->u.var.name,"return")));
}
static bool literal_returns(const AstFn *fn, PtrVec stmts, bool *valid) {
    bool definite=false;
    for(size_t i=0;i<stmts.len;i++) {
        Stmt *s=stmts.items[i];
        bool ends=false;
        switch(s->kind) {
        case ST_RETURN: {
            const Expr *e=s->u.ret.value;
            Range rt=type_range(fn->ret);
            if(!e || e->kind!=EX_INT || e->u.i.is_wide || !rt.known ||
               e->u.i.ival<rt.lo || e->u.i.ival>rt.hi) { *valid=false; break; }
            Facts f={0}; bind(&f,"return",value(e,&f));
            for(size_t j=0;j<fn->contracts.len;j++) {
                AstContract *ct=fn->contracts.items[j];
                if(ct->is_out && prove(ct->expr,&f)!=1) *valid=false;
            }
            ends=true; break;
        }
        case ST_IF: {
            bool a=literal_returns(fn,s->u.if_.then,valid);
            bool b=literal_returns(fn,s->u.if_.els,valid);
            ends=a && b; break;
        }
        case ST_BLOCK: ends=literal_returns(fn,s->u.block.stmts,valid); break;
        case ST_UNSAFE_BLOCK: ends=literal_returns(fn,s->u.unsafe.stmts,valid); break;
        case ST_WHILE: literal_returns(fn,s->u.while_.body,valid); break;
        case ST_DO: literal_returns(fn,s->u.do_.body,valid); break;
        case ST_FOR: literal_returns(fn,s->u.for_.body,valid); break;
        case ST_FOREACH: literal_returns(fn,s->u.foreach.body,valid); break;
        case ST_TRY:
            literal_returns(fn,s->u.try.body,valid);
            literal_returns(fn,s->u.try.fin,valid);
            for(size_t j=0;j<s->u.try.catches.len;j++)
                literal_returns(fn,((CatchClause *)s->u.try.catches.items[j])->body,valid);
            break;
        case ST_SWITCH:
            for(size_t j=0;j<s->u.switch_.cases.len;j++)
                literal_returns(fn,((SwitchCase *)s->u.switch_.cases.items[j])->body,valid);
            break;
        default: break;
        }
        definite |= ends;
    }
    return definite;
}
static void check_function(AstFn *fn) {
    if (fn->contracts.len) {
        if (fn->is_method || !fn->has_body || fn->is_export)
            sema_error(&fn->name_tok,"C backend contracts require a defined, non-exported free function: %s",fn->name);
        Facts f=parameters(fn);
        bool out=false;
        for(size_t i=0;i<fn->contracts.len;i++) {
            AstContract *ct=fn->contracts.items[i];
            if (!valid_contract(ct->expr,fn,ct->is_out))
                sema_error(&ct->tok,"unsupported integer contract in %s",fn->name);
            out |= ct->is_out;
        }
        for(size_t i=0;i<fn->contracts.len;i++) {
            AstContract *ct=fn->contracts.items[i];
            if (!ct->is_out) narrow(&f,ct->expr,true);
        }
        if (out) {
            bool independent=true,valid=true;
            for(size_t i=0;i<fn->contracts.len;i++) {
                AstContract *ct=fn->contracts.items[i];
                if(ct->is_out && !return_only(ct->expr)) independent=false;
            }
            bool definite=independent && literal_returns(fn,fn->body,&valid);
            if(!independent || !valid || !definite) verify_returns(fn,fn->body,f);
        }
    }
    Facts body=parameters(fn);
    for(size_t i=0;i<fn->contracts.len;i++) {
        AstContract *ct=fn->contracts.items[i];
        if(!ct->is_out) narrow(&body,ct->expr,true);
    }
    visit_stmts(fn->body,body);
}
void contracts_check(Program *p) {
    bool any=false;
    for(size_t i=0;i<p->decls.len;i++) {
        Decl *d=p->decls.items[i];
        if(d->kind==DK_FN) any |= d->u.fn->contracts.len!=0;
        else if(d->kind==DK_CLASS || d->kind==DK_TRAIT || d->kind==DK_INTERFACE || d->kind==DK_STRUCT)
            for(size_t j=0;j<d->u.cls->methods.len;j++)
                any |= ((AstFn *)d->u.cls->methods.items[j])->contracts.len!=0;
    }
    if(!any) return;
    for(size_t i=0;i<p->decls.len;i++) {
        Decl *d=p->decls.items[i];
        if(d->kind==DK_FN) check_function(d->u.fn);
        else if(d->kind==DK_CLASS || d->kind==DK_TRAIT || d->kind==DK_INTERFACE || d->kind==DK_STRUCT)
            for(size_t j=0;j<d->u.cls->methods.len;j++) check_function(d->u.cls->methods.items[j]);
    }
    Facts empty={0}; visit_stmts(p->stmts,empty);
}
