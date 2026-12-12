/* Evaluator: special forms, lexical closures, tail-call trampoline. */
#include "cinder.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Cached canonical symbols                                           */
/* ------------------------------------------------------------------ */

static Sym *S_DEFINE;
static Sym *S_LAMBDA;
static Sym *S_IF;
static Sym *S_THEN;
static Sym *S_ELSE;
static Sym *S_COND;
static Sym *S_LET;
static Sym *S_LET_SEQ;
static Sym *S_SET;
static Sym *S_BEGIN;
static Sym *S_RETURN;
static Sym *S_WHILE;
static Sym *S_AND;
static Sym *S_OR;
static Sym *S_WHEN;
static Sym *S_UNLESS;
static Sym *S_QUOTE;
static Sym *S_QUASI;
static Sym *S_UNQUOTE;
static Sym *S_UNQUOTE_SPLICE;

static void ensure_symbols(void) {
    static bool ready = false;
    if (ready) {
        return;
    }
    ready = true;
    S_DEFINE = intern_cstr("הגדר");
    S_LAMBDA = intern_cstr("למדא");
    S_IF = intern_cstr("אם");
    S_THEN = intern_cstr("אז");
    S_ELSE = intern_cstr("אחרת");
    S_COND = intern_cstr("תנאים");
    S_LET = intern_cstr("תן");
    S_LET_SEQ = intern_cstr("תן_סדרתי");
    S_SET = intern_cstr("קבע");
    S_BEGIN = intern_cstr("התחל");
    S_RETURN = intern_cstr("החזר");
    S_WHILE = intern_cstr("כל_עוד");
    S_AND = intern_cstr("וגם");
    S_OR = intern_cstr("או");
    S_WHEN = intern_cstr("כאשר");
    S_UNLESS = intern_cstr("אלא_אם");
    S_QUOTE = intern_cstr("צטט");
    S_QUASI = intern_cstr("צטט_כמעט");
    S_UNQUOTE = intern_cstr("בטל_ציטוט");
    S_UNQUOTE_SPLICE = intern_cstr("בטל_ציטוט_פיזור");
}

/* ------------------------------------------------------------------ */
/* Helpers                                                            */
/* ------------------------------------------------------------------ */

static const char *expr_kind_name(const Expr *expr) {
    switch (expr->kind) {
    case E_INT:
    case E_FLOAT:
        return "מספר";
    case E_BOOL:
        return "בוליאני";
    case E_STR:
        return "מחרוזת";
    case E_SYM:
        return "סמל";
    case E_LIST:
        return "רשימה";
    case E_DOTTED:
        return "רשימה לא תקינה";
    case E_QUOTE:
        return "צורה מצוטטת";
    case E_QUASI:
        return "צורה בצטט_כמעט";
    case E_UNQUOTE:
        return "צורת ביטול_ציטוט";
    case E_UNQUOTE_SPLICE:
        return "צורת פיזור";
    }
    return "ביטוי";
}

static bool expr_is_sym(const Expr *expr, const Sym *symbol) {
    return expr->kind == E_SYM && expr->as.sym == symbol;
}

static bool sym_name(const Expr *expr, const char *context, Sym **out,
                     CError *error) {
    if (expr->kind != E_SYM) {
        cerror_set(error, expr->line, "%s מצפה לסמל, קיבל %s", context,
                   expr_kind_name(expr));
        return false;
    }
    *out = expr->as.sym;
    return true;
}

static void arity_error(const char *name, int min, int max, int got, int line,
                        CError *error) {
    char expected[96];
    if (max >= 0 && max == min) {
        if (min == 1) {
            snprintf(expected, sizeof expected, "ארגומנט אחד");
        } else {
            snprintf(expected, sizeof expected, "%d ארגומנטים", min);
        }
    } else if (max >= 0) {
        snprintf(expected, sizeof expected, "בין %d ל-%d ארגומנטים", min, max);
    } else if (min == 1) {
        snprintf(expected, sizeof expected, "לפחות ארגומנט אחד");
    } else {
        snprintf(expected, sizeof expected, "לפחות %d ארגומנטים", min);
    }
    cerror_set(error, line, "%s מצפה ל%s, קיבל %d", name, expected, got);
}

bool check_arity(const char *name, int got, int min, int max, int line,
                 CError *error) {
    if (got >= min && (max < 0 || got <= max)) {
        return true;
    }
    arity_error(name, min, max, got, line, error);
    return false;
}

bool number_value(Value value, const char *who, int line, CError *error,
                  Num *out) {
    if (value.kind == V_INT) {
        out->is_int = true;
        out->integer = value.as.integer;
        out->real = (double)value.as.integer;
        return true;
    }
    if (value.kind == V_FLOAT) {
        out->is_int = false;
        out->integer = 0;
        out->real = value.as.real;
        return true;
    }
    cerror_set(error, line, "%s מצפה למספר, קיבל %s", who,
               value_type_name(value));
    return false;
}

bool integer_value(Value value, const char *who, int line, CError *error,
                   int64_t *out) {
    if (value.kind == V_INT) {
        *out = value.as.integer;
        return true;
    }
    cerror_set(error, line, "%s מצפה למספר שלם, קיבל %s", who,
               value_type_name(value));
    return false;
}

Str *string_value(Value value, const char *who, int line, CError *error) {
    if (value.kind == V_STR) {
        return value.as.str;
    }
    cerror_set(error, line, "%s מצפה למחרוזת, קיבל %s", who,
               value_type_name(value));
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Parameters and bindings                                            */
/* ------------------------------------------------------------------ */

static bool parse_params(const Expr *expr, Param **out_params,
                         int *out_count, CError *error) {
    Param *params = NULL;
    int count = 0;

    if (expr->kind == E_SYM) {
        params = xmalloc(sizeof *params);
        params[0].kind = PARAM_REST;
        params[0].name = expr->as.sym;
        count = 1;
    } else if (expr->kind == E_LIST || expr->kind == E_DOTTED) {
        int total = expr->as.list.count;
        bool is_dotted = expr->kind == E_DOTTED;
        params = xmalloc((size_t)(total + (is_dotted ? 1 : 0)) *
                         sizeof *params);
        for (int index = 0; index < total; index++) {
            Sym *name;
            if (!sym_name(expr->as.list.items[index], "רשימת פרמטרים",
                          &name, error)) {
                return false;
            }
            params[count].kind = PARAM_FIXED;
            params[count].name = name;
            count++;
        }
        if (is_dotted) {
            Sym *name;
            if (!sym_name(expr->as.list.tail, "רשימת פרמטרים", &name,
                          error)) {
                return false;
            }
            params[count].kind = PARAM_REST;
            params[count].name = name;
            count++;
        }
    } else {
        cerror_set(error, expr->line,
                   "רשימת פרמטרים חייבת להיות רשימת סמלים, קיבלה %s",
                   expr_kind_name(expr));
        return false;
    }

    for (int index = 0; index < count; index++) {
        for (int other = index + 1; other < count; other++) {
            if (params[index].name == params[other].name) {
                cerror_set(error, expr->line, "פרמטר כפול: %s",
                           params[index].name->name);
                return false;
            }
        }
    }
    *out_params = params;
    *out_count = count;
    return true;
}

typedef struct {
    Sym *name;
    Expr *init;
} Binding;

static bool parse_bindings(const Expr *expr, const char *context,
                           Binding **out_bindings, int *out_count,
                           CError *error) {
    if (expr->kind != E_LIST) {
        cerror_set(error, expr->line,
                   "%s חייב להיות רשימה של קשרים, קיבל %s", context,
                   expr_kind_name(expr));
        return false;
    }
    Binding *bindings = xmalloc((size_t)(expr->as.list.count ? 
                                             expr->as.list.count : 1) *
                                sizeof *bindings);
    int count = 0;
    for (int index = 0; index < expr->as.list.count; index++) {
        const Expr *entry = expr->as.list.items[index];
        if (entry->kind != E_LIST || entry->as.list.count != 2) {
            cerror_set(error, entry->line,
                       "קשר %s חייב להיראות כמו (שם ערך), קיבל %s", context,
                       expr_kind_name(entry));
            return false;
        }
        Sym *name;
        if (!sym_name(entry->as.list.items[0], context, &name, error)) {
            return false;
        }
        bindings[count].name = name;
        bindings[count].init = entry->as.list.items[1];
        count++;
    }
    *out_bindings = bindings;
    *out_count = count;
    return true;
}

/* ------------------------------------------------------------------ */
/* Quoting                                                            */
/* ------------------------------------------------------------------ */

static Value quote_value(const Expr *expr);

static Value list_from_exprs(const Expr *expr, bool quasi) {
    int count = expr->as.list.count;
    Value *values = xmalloc((size_t)(count ? count : 1) * sizeof *values);
    for (int index = 0; index < count; index++) {
        values[index] = quote_value(expr->as.list.items[index]);
    }
    if (expr->kind == E_DOTTED) {
        Value tail = quote_value(expr->as.list.tail);
        for (int index = count - 1; index >= 0; index--) {
            tail = value_cons(values[index], tail);
        }
        free(values);
        return tail;
    }
    Value result = list_from_values(values, count);
    free(values);
    (void)quasi;
    return result;
}

static Value quote_value(const Expr *expr) {
    switch (expr->kind) {
    case E_INT:
        return value_int(expr->as.integer);
    case E_FLOAT:
        return value_float(expr->as.real);
    case E_BOOL:
        return value_bool(expr->as.boolean);
    case E_STR:
        return value_str(str_new(expr->as.str->data, expr->as.str->len));
    case E_SYM:
        return value_sym(expr->as.sym);
    case E_LIST:
        return list_from_exprs(expr, false);
    case E_DOTTED:
        return list_from_exprs(expr, false);
    case E_QUOTE: {
        Value values[2] = {value_sym(S_QUOTE),
                           quote_value(expr->as.inner)};
        return list_from_values(values, 2);
    }
    case E_QUASI: {
        Value values[2] = {value_sym(S_QUASI),
                           quote_value(expr->as.inner)};
        return list_from_values(values, 2);
    }
    case E_UNQUOTE: {
        Value values[2] = {value_sym(S_UNQUOTE),
                           quote_value(expr->as.inner)};
        return list_from_values(values, 2);
    }
    case E_UNQUOTE_SPLICE: {
        Value values[2] = {value_sym(S_UNQUOTE_SPLICE),
                           quote_value(expr->as.inner)};
        return list_from_values(values, 2);
    }
    }
    return value_nil();
}

/* ------------------------------------------------------------------ */
/* Eval flow                                                          */
/* ------------------------------------------------------------------ */

typedef struct {
    bool is_tail;
    Value value;
    Expr *expr;
    Env *env;
} Flow;

static Flow flow_done(Value value) {
    Flow flow;
    flow.is_tail = false;
    flow.value = value;
    flow.expr = NULL;
    flow.env = NULL;
    return flow;
}

static Flow flow_tail(Expr *expr, Env *env) {
    Flow flow;
    flow.is_tail = true;
    flow.value = value_nil();
    flow.expr = expr;
    flow.env = env;
    return flow;
}

static Value eval_expr(Interp *interp, Expr *expr, Env *env, CError *error);

static Flow enter_body(Interp *interp, Expr **body, int count, Env *env,
                       CError *error) {
    if (count <= 0) {
        return flow_done(value_nil());
    }
    for (int index = 0; index < count - 1; index++) {
        eval_expr(interp, body[index], env, error);
        if (error->failed) {
            return flow_done(value_nil());
        }
    }
    return flow_tail(body[count - 1], env);
}

static bool bind_closure(Closure *closure, Value *args, int nargs, int line,
                         Env **out_env, CError *error) {
    int fixed = 0;
    bool has_rest = false;
    for (int index = 0; index < closure->nparams; index++) {
        if (closure->params[index].kind == PARAM_FIXED) {
            fixed++;
        } else {
            has_rest = true;
        }
    }
    const char *label = closure->name ? closure->name->name : "למדא";
    if (has_rest) {
        if (nargs < fixed) {
            arity_error(label, fixed, -1, nargs, line, error);
            return false;
        }
    } else if (nargs != fixed) {
        arity_error(label, fixed, fixed, nargs, line, error);
        return false;
    }

    Env *call_env = env_new(closure->env);
    int argument_index = 0;
    for (int index = 0; index < closure->nparams; index++) {
        Param *param = &closure->params[index];
        if (param->kind == PARAM_FIXED) {
            env_define(call_env, param->name, args[argument_index++]);
        } else {
            int rest_count = nargs - fixed;
            Value *rest = xmalloc((size_t)(rest_count ? rest_count : 1) *
                                  sizeof *rest);
            for (int item = 0; item < rest_count; item++) {
                rest[item] = args[fixed + item];
            }
            Value list = list_from_values(rest, rest_count);
            free(rest);
            env_define(call_env, param->name, list);
            argument_index = nargs;
        }
    }
    *out_env = call_env;
    return true;
}

Value apply_value(Interp *interp, Value callable, Value *args, int nargs,
                  int line, CError *error) {
    if (callable.kind == V_CLOSURE) {
        Closure *closure = callable.as.closure;
        Env *call_env;
        if (!bind_closure(closure, args, nargs, line, &call_env, error)) {
            return value_nil();
        }
        Value last = value_nil();
        for (int index = 0; index < closure->nbody; index++) {
            last = eval_expr(interp, closure->body[index], call_env, error);
            if (error->failed) {
                return value_nil();
            }
        }
        return last;
    }
    if (callable.kind == V_BUILTIN) {
        return call_builtin(interp, callable.as.builtin, args, nargs, line,
                            error);
    }
    char *printed = value_to_string(callable, true);
    cerror_set(error, line, "attempt to call non-פרוצדורה value: %s",
               printed);
    free(printed);
    return value_nil();
}

/* ------------------------------------------------------------------ */
/* Quasiquote evaluation                                              */
/* ------------------------------------------------------------------ */

static Value eval_quasi(Interp *interp, Expr *expr, int depth, Env *env,
                        CError *error);

static Value eval_quasi_list(Interp *interp, Expr *expr, int depth, Env *env,
                             CError *error) {
    int capacity = expr->as.list.count + 4;
    int count = 0;
    Value *items = xmalloc((size_t)capacity * sizeof *items);
    for (int index = 0; index < expr->as.list.count; index++) {
        Expr *item = expr->as.list.items[index];
        if (depth == 1 && item->kind == E_UNQUOTE) {
            Value value = eval_expr(interp, item->as.inner, env, error);
            if (error->failed) {
                free(items);
                return value_nil();
            }
            if (count == capacity) {
                capacity *= 2;
                items = xrealloc(items, (size_t)capacity * sizeof *items);
            }
            items[count++] = value;
            continue;
        }
        if (depth == 1 && item->kind == E_UNQUOTE_SPLICE) {
            Value value = eval_expr(interp, item->as.inner, env, error);
            if (error->failed) {
                free(items);
                return value_nil();
            }
            Value *spliced = NULL;
            int spliced_count = 0;
            if (!list_to_values(value, "בטל_ציטוט_פיזור", item->line, error,
                                &spliced, &spliced_count)) {
                free(items);
                return value_nil();
            }
            while (count + spliced_count > capacity) {
                capacity *= 2;
                items = xrealloc(items, (size_t)capacity * sizeof *items);
            }
            for (int sub = 0; sub < spliced_count; sub++) {
                items[count++] = spliced[sub];
            }
            free(spliced);
            continue;
        }
        Value value = eval_quasi(interp, item, depth, env, error);
        if (error->failed) {
            free(items);
            return value_nil();
        }
        if (count == capacity) {
            capacity *= 2;
            items = xrealloc(items, (size_t)capacity * sizeof *items);
        }
        items[count++] = value;
    }
    Value result = list_from_values(items, count);
    free(items);
    return result;
}

static Value eval_quasi(Interp *interp, Expr *expr, int depth, Env *env,
                        CError *error) {
    switch (expr->kind) {
    case E_UNQUOTE:
        if (depth == 1) {
            return eval_expr(interp, expr->as.inner, env, error);
        } else {
            Value values[2] = {
                value_sym(S_UNQUOTE),
                eval_quasi(interp, expr->as.inner, depth - 1, env, error)};
            if (error->failed) {
                return value_nil();
            }
            return list_from_values(values, 2);
        }
    case E_UNQUOTE_SPLICE:
        if (depth == 1) {
            cerror_set(error, expr->line,
                       "פיזור בביטול ציטוט תקף רק בתוך רשימת צטט_כמעט");
            return value_nil();
        } else {
            Value values[2] = {
                value_sym(S_UNQUOTE_SPLICE),
                eval_quasi(interp, expr->as.inner, depth - 1, env, error)};
            if (error->failed) {
                return value_nil();
            }
            return list_from_values(values, 2);
        }
    case E_QUASI:
        {
            Value values[2] = {
                value_sym(S_QUASI),
                eval_quasi(interp, expr->as.inner, depth + 1, env, error)};
            if (error->failed) {
                return value_nil();
            }
            return list_from_values(values, 2);
        }
    case E_LIST:
        return eval_quasi_list(interp, expr, depth, env, error);
    case E_DOTTED: {
        Value tail =
            eval_quasi(interp, expr->as.list.tail, depth, env, error);
        if (error->failed) {
            return value_nil();
        }
        for (int index = expr->as.list.count - 1; index >= 0; index--) {
            Value item = eval_quasi(interp, expr->as.list.items[index], depth,
                                    env, error);
            if (error->failed) {
                return value_nil();
            }
            tail = value_cons(item, tail);
        }
        return tail;
    }
    default:
        return quote_value(expr);
    }
}

/* ------------------------------------------------------------------ */
/* Special forms                                                      */
/* ------------------------------------------------------------------ */

static bool form_define(Interp *interp, Expr *expr, Expr **items, int count,
                        Env *env, CError *error) {
    (void)interp;
    if (count < 3) {
        cerror_set(error, expr->line, "הגדר מצפה לשם ולערך");
        return false;
    }
    if (items[1]->kind == E_SYM) {
        if (count != 3) {
            cerror_set(error, expr->line,
                       "הגדר מצפה ל-2 ארגומנטים, קיבל %d", count - 1);
            return false;
        }
        Value value = eval_expr(interp, items[2], env, error);
        if (error->failed) {
            return false;
        }
        env_define(env, items[1]->as.sym, value);
        return true;
    }

    Expr *header = items[1];
    if (header->kind != E_LIST && header->kind != E_DOTTED) {
        cerror_set(error, header->line,
                   "הגדר מצפה לסמל או לכותרת פונקציה");
        return false;
    }
    if (header->as.list.count == 0) {
        cerror_set(error, header->line,
                   "כותרת פונקציה בהגדר לא יכולה להיות ריקה");
        return false;
    }
    Sym *name;
    if (!sym_name(header->as.list.items[0], "הגדר", &name, error)) {
        return false;
    }
    Expr params_view;
    params_view.kind = header->kind;
    params_view.line = header->line;
    params_view.as.list.items = header->as.list.items + 1;
    params_view.as.list.count = header->as.list.count - 1;
    params_view.as.list.tail = header->as.list.tail;
    Param *params;
    int param_count;
    if (!parse_params(&params_view, &params, &param_count, error)) {
        return false;
    }
    Closure *closure =
        closure_new(params, param_count, items + 2, count - 2, env, name);
    env_define(env, name, value_closure(closure));
    return true;
}

/* Forward declaration so the tail-evaluating let path can return a Flow
 * directly instead of discarding it. */
static Flow step(Interp *interp, Expr *expr, Env *env, CError *error);

static Flow eval_special_let(Interp *interp, Expr *expr, Expr **items,
                             int count, Env *env, bool sequential,
                             CError *error) {
    const char *form = sequential ? "תן_סדרתי" : "תן";
    if (count < 3) {
        cerror_set(error, expr->line, "%s מצפה לקשרים וגוף", form);
        return flow_done(value_nil());
    }

    if (!sequential && items[1]->kind == E_SYM) {
        if (count < 4) {
            cerror_set(error, expr->line,
                       "תן עם שם מצפה לקשרים וגוף");
            return flow_done(value_nil());
        }
        Binding *bindings;
        int binding_count;
        if (!parse_bindings(items[2], "תן עם שם", &bindings, &binding_count,
                            error)) {
            return flow_done(value_nil());
        }
        for (int index = 0; index < binding_count; index++) {
            for (int other = index + 1; other < binding_count; other++) {
                if (bindings[index].name == bindings[other].name) {
                    cerror_set(error, items[2]->line, "קשר כפול: %s",
                               bindings[index].name->name);
                    return flow_done(value_nil());
                }
            }
        }
        Param *params = xmalloc((size_t)(binding_count ? binding_count : 1) *
                                sizeof *params);
        for (int index = 0; index < binding_count; index++) {
            params[index].kind = PARAM_FIXED;
            params[index].name = bindings[index].name;
        }
        Env *rec_env = env_new(env);
        Closure *closure = closure_new(params, binding_count, items + 3,
                                       count - 3, rec_env,
                                       items[1]->as.sym);
        env_define(rec_env, items[1]->as.sym, value_closure(closure));
        Value *values = xmalloc((size_t)(binding_count ? binding_count : 1) *
                                sizeof *values);
        for (int index = 0; index < binding_count; index++) {
            values[index] =
                eval_expr(interp, bindings[index].init, env, error);
            if (error->failed) {
                free(values);
                return flow_done(value_nil());
            }
        }
        Env *call_env;
        if (!bind_closure(closure, values, binding_count, expr->line,
                          &call_env, error)) {
            free(values);
            return flow_done(value_nil());
        }
        free(values);
        return enter_body(interp, items + 3, count - 3, call_env, error);
    }

    Binding *bindings;
    int binding_count;
    if (!parse_bindings(items[1], form, &bindings, &binding_count, error)) {
        return flow_done(value_nil());
    }
    if (!sequential) {
        for (int index = 0; index < binding_count; index++) {
            for (int other = index + 1; other < binding_count; other++) {
                if (bindings[index].name == bindings[other].name) {
                    cerror_set(error, items[1]->line, "קשר כפול: %s",
                               bindings[index].name->name);
                    return flow_done(value_nil());
                }
            }
        }
    }
    Env *child = env_new(env);
    for (int index = 0; index < binding_count; index++) {
        Env *value_env = sequential ? child : env;
        Value value = eval_expr(interp, bindings[index].init, value_env,
                                error);
        if (error->failed) {
            return flow_done(value_nil());
        }
        env_define(child, bindings[index].name, value);
    }
    return enter_body(interp, items + 2, count - 2, child, error);
}

static Flow step(Interp *interp, Expr *expr, Env *env, CError *error) {
    switch (expr->kind) {
    case E_INT:
        return flow_done(value_int(expr->as.integer));
    case E_FLOAT:
        return flow_done(value_float(expr->as.real));
    case E_BOOL:
        return flow_done(value_bool(expr->as.boolean));
    case E_STR:
        return flow_done(
            value_str(str_new(expr->as.str->data, expr->as.str->len)));
    case E_SYM: {
        Value value;
        if (env_lookup(env, expr->as.sym, &value)) {
            return flow_done(value);
        }
        cerror_set(error, expr->line, "סמל לא מוגדר: %s",
                   expr->as.sym->name);
        return flow_done(value_nil());
    }
    case E_QUOTE:
        return flow_done(quote_value(expr->as.inner));
    case E_QUASI:
        return flow_done(eval_quasi(interp, expr->as.inner, 1, env, error));
    case E_UNQUOTE:
    case E_UNQUOTE_SPLICE:
        cerror_set(error, expr->line, "ביטול ציטוט מחוץ לצטט_כמעט");
        return flow_done(value_nil());
    case E_DOTTED:
        cerror_set(error, expr->line, "לא ניתן להעריך רשימה לא תקינה");
        return flow_done(value_nil());
    case E_LIST:
        break;
    }

    Expr **items = expr->as.list.items;
    int count = expr->as.list.count;
    if (count == 0) {
        return flow_done(value_nil());
    }

    if (items[0]->kind == E_SYM) {
        Sym *head = items[0]->as.sym;
        if (head == S_QUOTE) {
            if (count != 2) {
                cerror_set(error, expr->line,
                           "צטט מצפה לארגומנט אחד, קיבל %d", count - 1);
                return flow_done(value_nil());
            }
            return flow_done(quote_value(items[1]));
        }
        if (head == S_QUASI) {
            if (count != 2) {
                cerror_set(error, expr->line,
                           "צטט_כמעט מצפה לארגומנט אחד, קיבל %d", count - 1);
                return flow_done(value_nil());
            }
            return flow_done(eval_quasi(interp, items[1], 1, env, error));
        }
        if (head == S_IF) {
            int args = count - 1;
            if (args == 0) {
                cerror_set(error, expr->line, "אם מצפה לתנאי ולענף");
                return flow_done(value_nil());
            }
            Value condition = eval_expr(interp, items[1], env, error);
            if (error->failed) {
                return flow_done(value_nil());
            }
            int index = 2;
            if (index < count && expr_is_sym(items[index], S_THEN)) {
                index++;
            }
            if (index >= count) {
                cerror_set(error, expr->line, "אם מצפה לענף אחרי אז");
                return flow_done(value_nil());
            }
            Expr *then_branch = items[index++];
            if (index < count && expr_is_sym(items[index], S_ELSE)) {
                index++;
            }
            if (count - index > 1) {
                cerror_set(error, expr->line,
                           "אם מצפה לשני או שלושה ארגומנטים, קיבל %d",
                           count - 1);
                return flow_done(value_nil());
            }
            if (value_truthy(condition)) {
                return flow_tail(then_branch, env);
            }
            if (index < count) {
                return flow_tail(items[index], env);
            }
            return flow_done(value_nil());
        }
        if (head == S_RETURN) {
            if (count < 2) {
                cerror_set(error, expr->line, "החזר מצפה לערך");
                return flow_done(value_nil());
            }
            return enter_body(interp, items + 1, count - 1, env, error);
        }
        if (head == S_BEGIN) {
            return enter_body(interp, items + 1, count - 1, env, error);
        }
        if (head == S_DEFINE) {
            if (!form_define(interp, expr, items, count, env, error)) {
                return flow_done(value_nil());
            }
            return flow_done(value_nil());
        }
        if (head == S_LAMBDA) {
            if (count < 3) {
                cerror_set(error, expr->line,
                           "למדא מצפה לרשימת פרמטרים וגוף");
                return flow_done(value_nil());
            }
            Param *params;
            int param_count;
            if (!parse_params(items[1], &params, &param_count, error)) {
                return flow_done(value_nil());
            }
            Closure *closure =
                closure_new(params, param_count, items + 2, count - 2, env,
                            NULL);
            return flow_done(value_closure(closure));
        }
        if (head == S_LET || head == S_LET_SEQ) {
            return eval_special_let(interp, expr, items, count, env,
                                    head == S_LET_SEQ, error);
        }
        if (head == S_SET) {
            if (count != 3) {
                cerror_set(error, expr->line,
                           "קבע מצפה ל-2 ארגומנטים, קיבל %d", count - 1);
                return flow_done(value_nil());
            }
            Sym *name;
            if (!sym_name(items[1], "קבע", &name, error)) {
                return flow_done(value_nil());
            }
            Value value = eval_expr(interp, items[2], env, error);
            if (error->failed) {
                return flow_done(value_nil());
            }
            if (!env_set(env, name, value)) {
                cerror_set(error, items[1]->line,
                           "קבע של סמל לא מוגדר: %s", name->name);
                return flow_done(value_nil());
            }
            return flow_done(value_nil());
        }
        if (head == S_COND) {
            if (count == 1) {
                return flow_done(value_nil());
            }
            for (int index = 1; index < count; index++) {
                Expr *clause = items[index];
                if (clause->kind != E_LIST) {
                    cerror_set(error, clause->line,
                               "סעיף תנאים חייב להיות רשימה, קיבל %s",
                               expr_kind_name(clause));
                    return flow_done(value_nil());
                }
                Expr **parts = clause->as.list.items;
                int parts_count = clause->as.list.count;
                if (parts_count == 0) {
                    cerror_set(error, clause->line,
                               "סעיף תנאים לא יכול להיות ריק");
                    return flow_done(value_nil());
                }
                bool is_else = expr_is_sym(parts[0], S_ELSE);
                Value test_value = value_bool(true);
                if (!is_else) {
                    test_value = eval_expr(interp, parts[0], env, error);
                    if (error->failed) {
                        return flow_done(value_nil());
                    }
                }
                if (value_truthy(test_value)) {
                    if (parts_count == 1) {
                        return flow_done(test_value);
                    }
                    return enter_body(interp, parts + 1, parts_count - 1, env,
                                      error);
                }
            }
            return flow_done(value_nil());
        }
        if (head == S_AND) {
            if (count == 1) {
                return flow_done(value_bool(true));
            }
            for (int index = 1; index < count - 1; index++) {
                Value value = eval_expr(interp, items[index], env, error);
                if (error->failed) {
                    return flow_done(value_nil());
                }
                if (!value_truthy(value)) {
                    return flow_done(value_bool(false));
                }
            }
            return flow_tail(items[count - 1], env);
        }
        if (head == S_OR) {
            if (count == 1) {
                return flow_done(value_bool(false));
            }
            for (int index = 1; index < count - 1; index++) {
                Value value = eval_expr(interp, items[index], env, error);
                if (error->failed) {
                    return flow_done(value_nil());
                }
                if (value_truthy(value)) {
                    return flow_done(value);
                }
            }
            return flow_tail(items[count - 1], env);
        }
        if (head == S_WHEN || head == S_UNLESS) {
            if (count < 2) {
                cerror_set(error, expr->line, "%s מצפה לתנאי",
                           head->name);
                return flow_done(value_nil());
            }
            Value condition = eval_expr(interp, items[1], env, error);
            if (error->failed) {
                return flow_done(value_nil());
            }
            bool run = head == S_WHEN ? value_truthy(condition)
                                      : !value_truthy(condition);
            if (run) {
                return enter_body(interp, items + 2, count - 2, env, error);
            }
            return flow_done(value_nil());
        }
        if (head == S_WHILE) {
            if (count < 2) {
                cerror_set(error, expr->line,
                           "כל_עוד מצפה לתנאי ולגוף");
                return flow_done(value_nil());
            }
            Value last = value_nil();
            for (;;) {
                Value condition = eval_expr(interp, items[1], env, error);
                if (error->failed) {
                    return flow_done(value_nil());
                }
                if (!value_truthy(condition)) {
                    break;
                }
                for (int index = 2; index < count - 1; index++) {
                    eval_expr(interp, items[index], env, error);
                    if (error->failed) {
                        return flow_done(value_nil());
                    }
                }
                if (count > 2) {
                    last = eval_expr(interp, items[count - 1], env, error);
                    if (error->failed) {
                        return flow_done(value_nil());
                    }
                }
            }
            return flow_done(last);
        }
    }

    Value callable = eval_expr(interp, items[0], env, error);
    if (error->failed) {
        return flow_done(value_nil());
    }
    Value *args = xmalloc((size_t)(count > 1 ? count - 1 : 1) * sizeof *args);
    for (int index = 1; index < count; index++) {
        args[index - 1] = eval_expr(interp, items[index], env, error);
        if (error->failed) {
            free(args);
            return flow_done(value_nil());
        }
    }
    if (callable.kind == V_CLOSURE) {
        Closure *closure = callable.as.closure;
        Env *call_env;
        if (!bind_closure(closure, args, count - 1, expr->line, &call_env,
                          error)) {
            free(args);
            return flow_done(value_nil());
        }
        free(args);
        return enter_body(interp, closure->body, closure->nbody, call_env,
                          error);
    }
    if (callable.kind == V_BUILTIN) {
        Value result = call_builtin(interp, callable.as.builtin, args,
                                    count - 1, expr->line, error);
        free(args);
        return flow_done(result);
    }
    char *printed = value_to_string(callable, true);
    cerror_set(error, expr->line,
               "attempt to call non-פרוצדורה value: %s", printed);
    free(printed);
    free(args);
    return flow_done(value_nil());
}

static Value eval_expr(Interp *interp, Expr *expr, Env *env, CError *error) {
    Expr *current = expr;
    Env *current_env = env;
    for (;;) {
        Flow flow = step(interp, current, current_env, error);
        if (error->failed) {
            return value_nil();
        }
        if (!flow.is_tail) {
            return flow.value;
        }
        current = flow.expr;
        current_env = flow.env;
    }
}

/* ------------------------------------------------------------------ */
/* Interpreter API                                                    */
/* ------------------------------------------------------------------ */

Interp *interp_new(void) {
    ensure_symbols();
    Interp *interp = xmalloc(sizeof *interp);
    interp->global = env_new(NULL);
    buf_init(&interp->out);
    interp->scene.items = NULL;
    interp->scene.count = 0;
    interp->scene.cap = 0;
    builtins_install(interp->global);
    return interp;
}

void interp_clear_scene(Interp *interp) {
    interp->scene.count = 0;
}

Value interp_run_forms(Interp *interp, Expr **forms, int count,
                       CError *error) {
    Value last = value_nil();
    for (int index = 0; index < count; index++) {
        last = eval_expr(interp, forms[index], interp->global, error);
        if (error->failed) {
            return value_nil();
        }
    }
    return last;
}

Value interp_load(Interp *interp, const char *source, size_t len,
                  const Dialect *dialect, CError *error) {
    int count = 0;
    Expr **forms = parse_all(source, len, dialect, &count, error);
    if (error->failed) {
        return value_nil();
    }
    return interp_run_forms(interp, forms, count, error);
}

bool interp_invoke(Interp *interp, const char *name, Value *args, int nargs,
                   Value *out, CError *error) {
    Sym *symbol = intern_cstr(name);
    Value callable;
    if (!env_lookup(interp->global, symbol, &callable)) {
        cerror_set_bare(error, "פרוצדורה לא מוגדרת: %s", name);
        return false;
    }
    *out = apply_value(interp, callable, args, nargs, 0, error);
    return !error->failed;
}

bool execute_capture(const char *source, size_t len, const Dialect *dialect,
                     Buf *out, CError *error, Value *last) {
    Interp *interp = interp_new();
    Value value = interp_load(interp, source, len, dialect, error);
    if (out->len + interp->out.len > 0) {
        buf_append(out, interp->out.data, interp->out.len);
    }
    if (last) {
        *last = value;
    }
    return !error->failed;
}
