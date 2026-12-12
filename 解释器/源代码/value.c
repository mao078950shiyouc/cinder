/* Values, environments, lists, printing and equality. */
#include "cinder.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Constructors                                                       */
/* ------------------------------------------------------------------ */

Value value_nil(void) {
    Value value;
    value.kind = V_NIL;
    return value;
}

Value value_bool(bool boolean) {
    Value value;
    value.kind = V_BOOL;
    value.as.boolean = boolean;
    return value;
}

Value value_int(int64_t integer) {
    Value value;
    value.kind = V_INT;
    value.as.integer = integer;
    return value;
}

Value value_float(double real) {
    Value value;
    value.kind = V_FLOAT;
    value.as.real = real;
    return value;
}

Value value_str(Str *string) {
    Value value;
    value.kind = V_STR;
    value.as.str = string;
    return value;
}

Value value_sym(Sym *symbol) {
    Value value;
    value.kind = V_SYM;
    value.as.sym = symbol;
    return value;
}

Value value_cons(Value car, Value cdr) {
    Value value;
    value.kind = V_CONS;
    value.as.cons = cons_new(car, cdr);
    return value;
}

Value value_closure(Closure *closure) {
    Value value;
    value.kind = V_CLOSURE;
    value.as.closure = closure;
    return value;
}

Value value_builtin(const BuiltinDef *builtin) {
    Value value;
    value.kind = V_BUILTIN;
    value.as.builtin = builtin;
    return value;
}

Cons *cons_new(Value car, Value cdr) {
    Cons *cons = xmalloc(sizeof *cons);
    cons->car = car;
    cons->cdr = cdr;
    return cons;
}

Closure *closure_new(Param *params, int nparams, Expr **body, int nbody,
                     Env *env, Sym *name) {
    Closure *closure = xmalloc(sizeof *closure);
    closure->params = params;
    closure->nparams = nparams;
    closure->body = body;
    closure->nbody = nbody;
    closure->env = env;
    closure->name = name;
    return closure;
}

Env *env_new(Env *parent) {
    Env *env = xmalloc(sizeof *env);
    env->entries = NULL;
    env->count = 0;
    env->cap = 0;
    env->parent = parent;
    return env;
}

void env_define(Env *env, Sym *name, Value value) {
    for (int index = 0; index < env->count; index++) {
        if (env->entries[index].name == name) {
            env->entries[index].value = value;
            return;
        }
    }
    if (env->count == env->cap) {
        env->cap = env->cap ? env->cap * 2 : 8;
        env->entries = xrealloc(env->entries,
                                (size_t)env->cap * sizeof *env->entries);
    }
    env->entries[env->count].name = name;
    env->entries[env->count].value = value;
    env->count++;
}

bool env_lookup(Env *env, Sym *name, Value *out) {
    for (Env *cursor = env; cursor; cursor = cursor->parent) {
        for (int index = 0; index < cursor->count; index++) {
            if (cursor->entries[index].name == name) {
                *out = cursor->entries[index].value;
                return true;
            }
        }
    }
    return false;
}

bool env_set(Env *env, Sym *name, Value value) {
    for (Env *cursor = env; cursor; cursor = cursor->parent) {
        for (int index = 0; index < cursor->count; index++) {
            if (cursor->entries[index].name == name) {
                cursor->entries[index].value = value;
                return true;
            }
        }
    }
    return false;
}

/* ------------------------------------------------------------------ */
/* Type names, truthiness, equality                                   */
/* ------------------------------------------------------------------ */

const char *value_type_name(Value value) {
    switch (value.kind) {
    case V_NIL:
        return "רשימה ריקה";
    case V_BOOL:
        return "בוליאני";
    case V_INT:
    case V_FLOAT:
        return "מספר";
    case V_STR:
        return "מחרוזת";
    case V_SYM:
        return "סמל";
    case V_CONS:
        return "זוג";
    case V_CLOSURE:
    case V_BUILTIN:
        return "פרוצדורה";
    }
    return "ערך";
}

bool value_truthy(Value value) {
    return !(value.kind == V_BOOL && !value.as.boolean);
}

bool value_equal(Value left, Value right) {
    if (left.kind != right.kind) {
        bool left_number = left.kind == V_INT || left.kind == V_FLOAT;
        bool right_number = right.kind == V_INT || right.kind == V_FLOAT;
        if (left_number && right_number) {
            double a = left.kind == V_INT ? (double)left.as.integer
                                          : left.as.real;
            double b = right.kind == V_INT ? (double)right.as.integer
                                           : right.as.real;
            return a == b;
        }
        return false;
    }
    switch (left.kind) {
    case V_NIL:
        return true;
    case V_BOOL:
        return left.as.boolean == right.as.boolean;
    case V_INT:
        return left.as.integer == right.as.integer;
    case V_FLOAT:
        return left.as.real == right.as.real;
    case V_STR:
        return left.as.str->len == right.as.str->len &&
               memcmp(left.as.str->data, right.as.str->data,
                      left.as.str->len) == 0;
    case V_SYM:
        return left.as.sym == right.as.sym;
    case V_CONS:
        return value_equal(left.as.cons->car, right.as.cons->car) &&
               value_equal(left.as.cons->cdr, right.as.cons->cdr);
    case V_CLOSURE:
        return left.as.closure == right.as.closure;
    case V_BUILTIN:
        return left.as.builtin == right.as.builtin;
    }
    return false;
}

/* ------------------------------------------------------------------ */
/* Lists                                                              */
/* ------------------------------------------------------------------ */

Value list_from_values(const Value *items, int count) {
    Value result = value_nil();
    for (int index = count - 1; index >= 0; index--) {
        result = value_cons(items[index], result);
    }
    return result;
}

bool value_is_proper_list(Value value) {
    while (value.kind == V_CONS) {
        value = value.as.cons->cdr;
    }
    return value.kind == V_NIL;
}

bool list_to_values(Value value, const char *who, int line, CError *error,
                    Value **items, int *count) {
    int capacity = 8;
    int length = 0;
    Value *array = xmalloc((size_t)capacity * sizeof *array);
    Value cursor = value;
    for (;;) {
        if (cursor.kind == V_NIL) {
            *items = array;
            *count = length;
            return true;
        }
        if (cursor.kind != V_CONS) {
            cerror_set(error, line, "%s מצפה לרשימה תקינה, קיבל %s", who,
                       value_type_name(cursor));
            free(array);
            return false;
        }
        if (length == capacity) {
            capacity *= 2;
            array = xrealloc(array, (size_t)capacity * sizeof *array);
        }
        array[length++] = cursor.as.cons->car;
        cursor = cursor.as.cons->cdr;
    }
}

/* ------------------------------------------------------------------ */
/* Float formatting                                                   */
/* ------------------------------------------------------------------ */

static void append_exponent_as_decimal(Buf *out, const char *text) {
    /* Convert the %g output "d.ddddde±XX" to plain decimal notation,
     * in plain decimal notation rather than scientific notation. */
    const char *marker = strchr(text, 'e');
    if (!marker) {
        marker = strchr(text, 'E');
    }
    if (!marker) {
        buf_append_cstr(out, text);
        return;
    }
    const char *cursor = text;
    bool negative = false;
    if (*cursor == '-') {
        negative = true;
        cursor++;
    } else if (*cursor == '+') {
        cursor++;
    }
    char digits[64];
    int digit_count = 0;
    int point = -1;
    while (cursor < marker) {
        if (*cursor == '.') {
            point = digit_count;
        } else if (*cursor >= '0' && *cursor <= '9') {
            digits[digit_count++] = *cursor;
        }
        cursor++;
    }
    int exponent = atoi(marker + 1);
    if (point < 0) {
        point = digit_count;
    }
    int decimal_position = point + exponent;
    if (negative) {
        buf_append_char(out, '-');
    }
    if (decimal_position <= 0) {
        buf_append_cstr(out, "0.");
        for (int index = 0; index < -decimal_position; index++) {
            buf_append_char(out, '0');
        }
        buf_append(out, digits, (size_t)digit_count);
    } else if (decimal_position >= digit_count) {
        buf_append(out, digits, (size_t)digit_count);
        for (int index = digit_count; index < decimal_position; index++) {
            buf_append_char(out, '0');
        }
    } else {
        buf_append(out, digits, (size_t)decimal_position);
        buf_append_char(out, '.');
        buf_append(out, digits + decimal_position,
                   (size_t)(digit_count - decimal_position));
    }
}

static void append_float(Buf *out, double value) {
    if (isnan(value)) {
        buf_append_cstr(out, "nan");
        return;
    }
    if (isinf(value)) {
        buf_append_cstr(out, value > 0 ? "inf" : "-inf");
        return;
    }
    if (value == 0.0) {
        buf_append_cstr(out, signbit(value) ? "-0.0" : "0.0");
        return;
    }
    char candidate[64];
    char shortest[64];
    shortest[0] = '\0';
    for (int precision = 1; precision <= 17; precision++) {
        snprintf(candidate, sizeof candidate, "%.*g", precision, value);
        char *end = NULL;
        double parsed = strtod(candidate, &end);
        if (end && *end == '\0' && parsed == value) {
            snprintf(shortest, sizeof shortest, "%s", candidate);
            break;
        }
    }
    if (shortest[0] == '\0') {
        snprintf(shortest, sizeof shortest, "%.17g", value);
    }
    Buf plain;
    buf_init(&plain);
    if (strchr(shortest, 'e') || strchr(shortest, 'E')) {
        append_exponent_as_decimal(&plain, shortest);
    } else {
        buf_append_cstr(&plain, shortest);
    }
    if (!strchr(plain.data, '.')) {
        buf_append_cstr(&plain, ".0");
    }
    buf_append(out, plain.data, plain.len);
    buf_free(&plain);
}

/* ------------------------------------------------------------------ */
/* Printing                                                           */
/* ------------------------------------------------------------------ */

static void append_escaped(Buf *out, const Str *string) {
    buf_append_char(out, '"');
    for (size_t index = 0; index < string->len; index++) {
        char ch = string->data[index];
        switch (ch) {
        case '"':
            buf_append_cstr(out, "\\\"");
            break;
        case '\\':
            buf_append_cstr(out, "\\\\");
            break;
        case '\n':
            buf_append_cstr(out, "\\n");
            break;
        case '\t':
            buf_append_cstr(out, "\\t");
            break;
        case '\r':
            buf_append_cstr(out, "\\r");
            break;
        default:
            buf_append_char(out, ch);
            break;
        }
    }
    buf_append_char(out, '"');
}

void value_append(Buf *out, Value value, bool write) {
    switch (value.kind) {
    case V_NIL:
        buf_append_cstr(out, "()");
        break;
    case V_BOOL:
        buf_append_cstr(out, value.as.boolean ? "אמת" : "שקר");
        break;
    case V_INT: {
        char digits[32];
        snprintf(digits, sizeof digits, "%lld",
                 (long long)value.as.integer);
        buf_append_cstr(out, digits);
        break;
    }
    case V_FLOAT:
        append_float(out, value.as.real);
        break;
    case V_STR:
        if (write) {
            append_escaped(out, value.as.str);
        } else {
            buf_append(out, value.as.str->data, value.as.str->len);
        }
        break;
    case V_SYM:
        buf_append(out, value.as.sym->name, value.as.sym->len);
        break;
    case V_CONS: {
        buf_append_char(out, '(');
        bool first = true;
        Value cursor = value;
        for (;;) {
            if (cursor.kind == V_NIL) {
                break;
            }
            if (cursor.kind == V_CONS) {
                if (!first) {
                    buf_append_char(out, ' ');
                }
                value_append(out, cursor.as.cons->car, write);
                cursor = cursor.as.cons->cdr;
                first = false;
            } else {
                buf_append_cstr(out, " . ");
                value_append(out, cursor, write);
                break;
            }
        }
        buf_append_char(out, ')');
        break;
    }
    case V_CLOSURE:
        if (value.as.closure->name) {
            buf_append_cstr(out, "#<פרוצדורה:");
            buf_append(out, value.as.closure->name->name,
                       value.as.closure->name->len);
            buf_append_char(out, '>');
        } else {
            buf_append_cstr(out, "#<פרוצדורה>");
        }
        break;
    case V_BUILTIN:
        buf_append_cstr(out, "#<פרימיטיב:");
        buf_append_cstr(out, value.as.builtin->name);
        buf_append_char(out, '>');
        break;
    }
}

char *value_to_string(Value value, bool write) {
    Buf out;
    buf_init(&out);
    value_append(&out, value, write);
    return buf_take(&out);
}
