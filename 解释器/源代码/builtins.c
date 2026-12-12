#define _POSIX_C_SOURCE 200809L

/* Primitive procedures shared by Cinder and Θράκα. */
#include "cinder.h"

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

enum {
    B_PLUS,
    B_MINUS,
    B_TIMES,
    B_DIVIDE,
    B_REMAINDER,
    B_EQUAL,
    B_LESS,
    B_GREATER,
    B_LESS_EQUAL,
    B_GREATER_EQUAL,
    B_NOT,
    B_LENGTH,
    B_HEAD,
    B_TAIL,
    B_CONS,
    B_LIST,
    B_APPEND,
    B_REVERSE,
    B_ITEM,
    B_MAP,
    B_FILTER,
    B_REDUCE,
    B_APPLY,
    B_IS_EMPTY,
    B_IS_NUMBER,
    B_IS_STRING,
    B_IS_LIST,
    B_IS_SYMBOL,
    B_IS_PROCEDURE,
    B_IS_BOOLEAN,
    B_IS_EQUAL,
    B_PRINT,
    B_WRITE,
    B_NEWLINE,
    B_CONCAT,
    B_NUMBER_TO_STRING,
    B_STRING_TO_NUMBER,
    B_STRING_LENGTH,
    B_STRING_EQUAL,
    B_READ_FILE,
    B_READ_LINES,
    B_FILE_EXISTS,
    B_WRITE_FILE,
    B_ABS,
    B_FLOOR,
    B_SQRT,
    B_MAX,
    B_MIN,
    B_IS_ZERO,
    B_IS_EVEN,
    B_IS_ODD,
    B_ERROR,
    B_SPLIT,
    B_WORDS,
    B_TRIM,
    B_SUBSTRING,
    B_IS_NUMBER_TEXT,
    B_NORMALIZE,
    B_RUN_SOURCE,
    B_EXAMPLE,
    B_EXAMPLE_NAME,
    B_UI_SUMMARY,
    B_PORT,
    B_CLEAR_CANVAS,
    B_RECT,
    B_LINE,
    B_TEXT,
    B_TEXT_BOLD,
    B_TEXT_FIT
};

static const BuiltinDef BUILTINS[] = {
    {"+", B_PLUS},
    {"-", B_MINUS},
    {"*", B_TIMES},
    {"/", B_DIVIDE},
    {"%", B_REMAINDER},
    {"שארית", B_REMAINDER},
    {"=", B_EQUAL},
    {"<", B_LESS},
    {">", B_GREATER},
    {"<=", B_LESS_EQUAL},
    {">=", B_GREATER_EQUAL},
    {"לא", B_NOT},
    {"אורך", B_LENGTH},
    {"ראש", B_HEAD},
    {"זנב", B_TAIL},
    {"צרף", B_CONS},
    {"רשימה", B_LIST},
    {"הצמד", B_APPEND},
    {"הפוך", B_REVERSE},
    {"פריט", B_ITEM},
    {"מפה", B_MAP},
    {"סנן", B_FILTER},
    {"צמצם", B_REDUCE},
    {"הפעל", B_APPLY},
    {"ריק?", B_IS_EMPTY},
    {"מספר?", B_IS_NUMBER},
    {"מחרוזת?", B_IS_STRING},
    {"רשימה?", B_IS_LIST},
    {"סמל?", B_IS_SYMBOL},
    {"פרוצדורה?", B_IS_PROCEDURE},
    {"בוליאני?", B_IS_BOOLEAN},
    {"שווה?", B_IS_EQUAL},
    {"הדפס", B_PRINT},
    {"כתוב", B_WRITE},
    {"שורה_חדשה", B_NEWLINE},
    {"חבר_מחרוזות", B_CONCAT},
    {"מספר_למחרוזת", B_NUMBER_TO_STRING},
    {"מחרוזת_למספר", B_STRING_TO_NUMBER},
    {"אורך_מחרוזת", B_STRING_LENGTH},
    {"מחרוזת_שווה?", B_STRING_EQUAL},
    {"קרא_קובץ", B_READ_FILE},
    {"קרא_שורות", B_READ_LINES},
    {"קובץ_קיים?", B_FILE_EXISTS},
    {"כתוב_קובץ", B_WRITE_FILE},
    {"ערך_מוחלט", B_ABS},
    {"רצפה", B_FLOOR},
    {"שורש", B_SQRT},
    {"מקסימום", B_MAX},
    {"מינימום", B_MIN},
    {"אפס?", B_IS_ZERO},
    {"זוגי?", B_IS_EVEN},
    {"אי_זוגי?", B_IS_ODD},
    {"שגיאה", B_ERROR},
    {"פיצול", B_SPLIT},
    {"מילים", B_WORDS},
    {"גזור", B_TRIM},
    {"תת_מחרוזת", B_SUBSTRING},
    {"מספר_חוקי?", B_IS_NUMBER_TEXT},
    {"נירמול", B_NORMALIZE},
    {"הרץ_מקור", B_RUN_SOURCE},
    {"דגם", B_EXAMPLE},
    {"שם_דגם", B_EXAMPLE_NAME},
    {"ממשק_סיכום", B_UI_SUMMARY},
    {"נמל", B_PORT},
    {"נקה_קנבס", B_CLEAR_CANVAS},
    {"מלבן", B_RECT},
    {"קו", B_LINE},
    {"טקסט", B_TEXT},
    {"טקסט_מודגש", B_TEXT_BOLD},
    {"טקסט_חתוך", B_TEXT_FIT},
};

const char *const *builtin_names(int *count) {
    static const char *names[sizeof BUILTINS / sizeof BUILTINS[0]];
    static bool ready = false;
    if (!ready) {
        ready = true;
        for (size_t index = 0; index < sizeof BUILTINS / sizeof BUILTINS[0];
             index++) {
            names[index] = BUILTINS[index].name;
        }
    }
    *count = (int)(sizeof BUILTINS / sizeof BUILTINS[0]);
    return names;
}

void builtins_install(Env *global) {
    for (size_t index = 0; index < sizeof BUILTINS / sizeof BUILTINS[0];
         index++) {
        env_define(global, intern_cstr(BUILTINS[index].name),
                   value_builtin(&BUILTINS[index]));
    }
}

#define REQUIRE_ARITY(minimum, maximum)                                      \
    do {                                                                     \
        if (!check_arity(def->name, nargs, (minimum), (maximum), line,       \
                         error)) {                                           \
            return value_nil();                                              \
        }                                                                    \
    } while (0)

/* ------------------------------------------------------------------ */
/* Small local parsers (same grammar as the reader)                   */
/* ------------------------------------------------------------------ */

static bool parse_int_text(const char *text, size_t len, int64_t *out) {
    if (len == 0) {
        return false;
    }
    size_t index = 0;
    bool negative = false;
    if (text[index] == '+' || text[index] == '-') {
        negative = text[index] == '-';
        index++;
    }
    if (index >= len) {
        return false;
    }
    uint64_t limit = negative ? 9223372036854775808ull
                              : 9223372036854775807ull;
    uint64_t value = 0;
    for (; index < len; index++) {
        char ch = text[index];
        if (ch < '0' || ch > '9') {
            return false;
        }
        uint64_t digit = (uint64_t)(ch - '0');
        if (value > (limit - digit) / 10) {
            return false;
        }
        value = value * 10 + digit;
    }
    *out = negative ? (value == 9223372036854775808ull
                           ? INT64_MIN
                           : -(int64_t)value)
                    : (int64_t)value;
    return true;
}

static bool parse_float_text(const char *text, size_t len, double *out) {
    if (len == 0) {
        return false;
    }
    size_t index = 0;
    if (text[index] == '+' || text[index] == '-') {
        index++;
    }
    int digits = 0;
    while (index < len && text[index] >= '0' && text[index] <= '9') {
        index++;
        digits++;
    }
    if (index < len && text[index] == '.') {
        index++;
        while (index < len && text[index] >= '0' && text[index] <= '9') {
            index++;
            digits++;
        }
    }
    if (digits == 0) {
        return false;
    }
    if (index < len && (text[index] == 'e' || text[index] == 'E')) {
        index++;
        if (index < len && (text[index] == '+' || text[index] == '-')) {
            index++;
        }
        int exponent_digits = 0;
        while (index < len && text[index] >= '0' && text[index] <= '9') {
            index++;
            exponent_digits++;
        }
        if (exponent_digits == 0) {
            return false;
        }
    }
    if (index != len) {
        return false;
    }
    char *end = NULL;
    double value = strtod(text, &end);
    if (end != text + len || !isfinite(value)) {
        return false;
    }
    *out = value;
    return true;
}

static bool looks_numeric_float(const char *text, size_t len) {
    for (size_t index = 0; index < len; index++) {
        if (text[index] == '.' || text[index] == 'e' || text[index] == 'E') {
            return true;
        }
    }
    return false;
}

static Value string_to_number(const Str *string) {
    int64_t integer;
    if (parse_int_text(string->data, string->len, &integer)) {
        return value_int(integer);
    }
    double real;
    if (looks_numeric_float(string->data, string->len) &&
        parse_float_text(string->data, string->len, &real)) {
        return value_float(real);
    }
    return value_bool(false);
}

static bool checked_add(int64_t left, int64_t right, int64_t *out) {
    return !__builtin_add_overflow(left, right, out);
}

static bool checked_sub(int64_t left, int64_t right, int64_t *out) {
    return !__builtin_sub_overflow(left, right, out);
}

static bool checked_mul(int64_t left, int64_t right, int64_t *out) {
    return !__builtin_mul_overflow(left, right, out);
}

static void integer_overflow(CError *error, int line) {
    cerror_set(error, line, "גלישת מספר שלם");
}

/* ------------------------------------------------------------------ */
/* Scene recording                                                    */
/* ------------------------------------------------------------------ */

static SceneOp *scene_push(Interp *interp) {
    Scene *scene = &interp->scene;
    if (scene->count == scene->cap) {
        scene->cap = scene->cap ? scene->cap * 2 : 16;
        scene->items = xrealloc(scene->items,
                                (size_t)scene->cap * sizeof *scene->items);
    }
    SceneOp *op = &scene->items[scene->count++];
    memset(op, 0, sizeof *op);
    op->fit = -1.0;
    return op;
}

/* ------------------------------------------------------------------ */
/* List helpers                                                       */
/* ------------------------------------------------------------------ */

static Value build_list(Value *items, int count) {
    Value result = list_from_values(items, count);
    return result;
}

static bool read_file_bytes(const Str *path, Buf *out, int line,
                            CError *error) {
    FILE *file = fopen(path->data, "rb");
    if (!file) {
        cerror_set(error, line, "קריאת קובץ נכשלה (%s): %s", path->data,
                   strerror(errno));
        return false;
    }
    char chunk[8192];
    size_t read;
    while ((read = fread(chunk, 1, sizeof chunk, file)) > 0) {
        buf_append(out, chunk, read);
    }
    if (ferror(file)) {
        fclose(file);
        cerror_set(error, line, "קריאת קובץ נכשלה (%s): %s", path->data,
                   strerror(errno));
        return false;
    }
    fclose(file);
    return true;
}

/* ------------------------------------------------------------------ */
/* Builtin dispatch                                                   */
/* ------------------------------------------------------------------ */

Value call_builtin(Interp *interp, const BuiltinDef *def, Value *args,
                   int nargs, int line, CError *error) {
    switch (def->id) {
    case B_PLUS: {
        bool use_float = false;
        for (int index = 0; index < nargs; index++) {
            if (args[index].kind == V_FLOAT) {
                use_float = true;
            }
        }
        if (use_float) {
            double sum = 0.0;
            for (int index = 0; index < nargs; index++) {
                Num number;
                if (!number_value(args[index], def->name, line, error,
                                  &number)) {
                    return value_nil();
                }
                sum += number.real;
            }
            return value_float(sum);
        }
        int64_t sum = 0;
        for (int index = 0; index < nargs; index++) {
            int64_t number;
            if (!integer_value(args[index], def->name, line, error,
                               &number)) {
                return value_nil();
            }
            if (!checked_add(sum, number, &sum)) {
                integer_overflow(error, line);
                return value_nil();
            }
        }
        return value_int(sum);
    }
    case B_MINUS: {
        REQUIRE_ARITY(1, -1);
        bool use_float = false;
        for (int index = 0; index < nargs; index++) {
            if (args[index].kind == V_FLOAT) {
                use_float = true;
            }
        }
        if (use_float) {
            Num first;
            if (!number_value(args[0], def->name, line, error, &first)) {
                return value_nil();
            }
            double accumulator = first.real;
            if (nargs == 1) {
                return value_float(-accumulator);
            }
            for (int index = 1; index < nargs; index++) {
                Num number;
                if (!number_value(args[index], def->name, line, error,
                                  &number)) {
                    return value_nil();
                }
                accumulator -= number.real;
            }
            return value_float(accumulator);
        }
        int64_t first;
        if (!integer_value(args[0], def->name, line, error, &first)) {
            return value_nil();
        }
        if (nargs == 1) {
            if (first == INT64_MIN) {
                integer_overflow(error, line);
                return value_nil();
            }
            return value_int(-first);
        }
        int64_t accumulator = first;
        for (int index = 1; index < nargs; index++) {
            int64_t number;
            if (!integer_value(args[index], def->name, line, error,
                               &number)) {
                return value_nil();
            }
            if (!checked_sub(accumulator, number, &accumulator)) {
                integer_overflow(error, line);
                return value_nil();
            }
        }
        return value_int(accumulator);
    }
    case B_TIMES: {
        bool use_float = false;
        for (int index = 0; index < nargs; index++) {
            if (args[index].kind == V_FLOAT) {
                use_float = true;
            }
        }
        if (use_float) {
            double product = 1.0;
            for (int index = 0; index < nargs; index++) {
                Num number;
                if (!number_value(args[index], def->name, line, error,
                                  &number)) {
                    return value_nil();
                }
                product *= number.real;
            }
            return value_float(product);
        }
        int64_t product = 1;
        for (int index = 0; index < nargs; index++) {
            int64_t number;
            if (!integer_value(args[index], def->name, line, error,
                               &number)) {
                return value_nil();
            }
            if (!checked_mul(product, number, &product)) {
                integer_overflow(error, line);
                return value_nil();
            }
        }
        return value_int(product);
    }
    case B_DIVIDE: {
        REQUIRE_ARITY(1, -1);
        bool use_float = false;
        for (int index = 0; index < nargs; index++) {
            if (args[index].kind == V_FLOAT) {
                use_float = true;
            }
        }
        if (use_float) {
            Num first;
            if (!number_value(args[0], def->name, line, error, &first)) {
                return value_nil();
            }
            if (nargs == 1) {
                if (first.real == 0.0) {
                    cerror_set(error, line, "חלוקה באפס");
                    return value_nil();
                }
                return value_float(1.0 / first.real);
            }
            double accumulator = first.real;
            for (int index = 1; index < nargs; index++) {
                Num number;
                if (!number_value(args[index], def->name, line, error,
                                  &number)) {
                    return value_nil();
                }
                if (number.real == 0.0) {
                    cerror_set(error, line, "חלוקה באפס");
                    return value_nil();
                }
                accumulator /= number.real;
            }
            return value_float(accumulator);
        }
        int64_t first;
        if (!integer_value(args[0], def->name, line, error, &first)) {
            return value_nil();
        }
        if (nargs == 1) {
            if (first == 0) {
                cerror_set(error, line, "חלוקה באפס");
                return value_nil();
            }
            return value_int(1 / first);
        }
        int64_t accumulator = first;
        for (int index = 1; index < nargs; index++) {
            int64_t divisor;
            if (!integer_value(args[index], def->name, line, error,
                               &divisor)) {
                return value_nil();
            }
            if (divisor == 0) {
                cerror_set(error, line, "חלוקה באפס");
                return value_nil();
            }
            if (accumulator == INT64_MIN && divisor == -1) {
                integer_overflow(error, line);
                return value_nil();
            }
            accumulator /= divisor;
        }
        return value_int(accumulator);
    }
    case B_REMAINDER: {
        REQUIRE_ARITY(2, 2);
        int64_t left;
        int64_t right;
        if (!integer_value(args[0], def->name, line, error, &left) ||
            !integer_value(args[1], def->name, line, error, &right)) {
            return value_nil();
        }
        if (right == 0) {
            cerror_set(error, line, "שארית באפס");
            return value_nil();
        }
        if (left == INT64_MIN && right == -1) {
            integer_overflow(error, line);
            return value_nil();
        }
        int64_t remainder = left % right;
        if (remainder != 0 && ((remainder < 0) != (right < 0))) {
            remainder += right;
        }
        return value_int(remainder);
    }
    case B_EQUAL:
    case B_LESS:
    case B_GREATER:
    case B_LESS_EQUAL:
    case B_GREATER_EQUAL: {
        REQUIRE_ARITY(1, -1);
        Num previous;
        if (!number_value(args[0], def->name, line, error, &previous)) {
            return value_nil();
        }
        for (int index = 1; index < nargs; index++) {
            Num current;
            if (!number_value(args[index], def->name, line, error,
                              &current)) {
                return value_nil();
            }
            bool ok = false;
            switch (def->id) {
            case B_EQUAL:
                ok = previous.real == current.real;
                break;
            case B_LESS:
                ok = previous.real < current.real;
                break;
            case B_GREATER:
                ok = previous.real > current.real;
                break;
            case B_LESS_EQUAL:
                ok = previous.real <= current.real;
                break;
            default:
                ok = previous.real >= current.real;
                break;
            }
            if (!ok) {
                return value_bool(false);
            }
            previous = current;
        }
        return value_bool(true);
    }
    case B_NOT:
        REQUIRE_ARITY(1, 1);
        return value_bool(!value_truthy(args[0]));
    case B_LENGTH: {
        REQUIRE_ARITY(1, 1);
        Value *items;
        int count;
        if (!list_to_values(args[0], def->name, line, error, &items,
                            &count)) {
            return value_nil();
        }
        free(items);
        return value_int(count);
    }
    case B_HEAD:
        REQUIRE_ARITY(1, 1);
        if (args[0].kind == V_CONS) {
            return args[0].as.cons->car;
        }
        if (args[0].kind == V_NIL) {
            cerror_set(error, line, "ראש של רשימה ריקה");
        } else {
            cerror_set(error, line, "ראש מצפה לרשימה, קיבל %s",
                       value_type_name(args[0]));
        }
        return value_nil();
    case B_TAIL:
        REQUIRE_ARITY(1, 1);
        if (args[0].kind == V_CONS) {
            return args[0].as.cons->cdr;
        }
        if (args[0].kind == V_NIL) {
            cerror_set(error, line, "זנב של רשימה ריקה");
        } else {
            cerror_set(error, line, "זנב מצפה לרשימה, קיבל %s",
                       value_type_name(args[0]));
        }
        return value_nil();
    case B_CONS:
        REQUIRE_ARITY(2, 2);
        return value_cons(args[0], args[1]);
    case B_LIST:
        return build_list(args, nargs);
    case B_APPEND: {
        if (nargs == 0) {
            return value_nil();
        }
        Value last = args[nargs - 1];
        int capacity = 8;
        int count = 0;
        Value *items = xmalloc((size_t)capacity * sizeof *items);
        for (int index = 0; index < nargs - 1; index++) {
            Value *part;
            int part_count;
            if (!list_to_values(args[index], def->name, line, error, &part,
                                &part_count)) {
                free(items);
                return value_nil();
            }
            while (count + part_count > capacity) {
                capacity *= 2;
                items = xrealloc(items, (size_t)capacity * sizeof *items);
            }
            for (int sub = 0; sub < part_count; sub++) {
                items[count++] = part[sub];
            }
            free(part);
        }
        Value tail;
        if (last.kind == V_NIL) {
            tail = value_nil();
        } else if (last.kind == V_CONS) {
            Value *part;
            int part_count;
            if (!list_to_values(last, def->name, line, error, &part,
                                &part_count)) {
                free(items);
                return value_nil();
            }
            while (count + part_count > capacity) {
                capacity *= 2;
                items = xrealloc(items, (size_t)capacity * sizeof *items);
            }
            for (int sub = 0; sub < part_count; sub++) {
                items[count++] = part[sub];
            }
            free(part);
            tail = value_nil();
        } else {
            tail = last;
        }
        Value result = tail;
        for (int index = count - 1; index >= 0; index--) {
            result = value_cons(items[index], result);
        }
        free(items);
        return result;
    }
    case B_REVERSE: {
        REQUIRE_ARITY(1, 1);
        Value *items;
        int count;
        if (!list_to_values(args[0], def->name, line, error, &items,
                            &count)) {
            return value_nil();
        }
        for (int index = 0; index < count / 2; index++) {
            Value temporary = items[index];
            items[index] = items[count - 1 - index];
            items[count - 1 - index] = temporary;
        }
        Value result = list_from_values(items, count);
        free(items);
        return result;
    }
    case B_ITEM: {
        REQUIRE_ARITY(2, 2);
        Value *items;
        int count;
        if (!list_to_values(args[0], def->name, line, error, &items,
                            &count)) {
            return value_nil();
        }
        int64_t index;
        if (!integer_value(args[1], def->name, line, error, &index)) {
            free(items);
            return value_nil();
        }
        if (index < 0) {
            cerror_set(error, line,
                       "אינדקס פריט חייב להיות אי-שלילי, קיבל %lld",
                       (long long)index);
            free(items);
            return value_nil();
        }
        if (index >= count) {
            cerror_set(error, line, "אינדקס פריט מחוץ לטווח: %lld",
                       (long long)index);
            free(items);
            return value_nil();
        }
        Value result = items[index];
        free(items);
        return result;
    }
    case B_MAP: {
        REQUIRE_ARITY(2, 2);
        Value *items;
        int count;
        if (!list_to_values(args[1], def->name, line, error, &items,
                            &count)) {
            return value_nil();
        }
        Value *mapped = xmalloc((size_t)(count ? count : 1) * sizeof *mapped);
        for (int index = 0; index < count; index++) {
            mapped[index] =
                apply_value(interp, args[0], &items[index], 1, line, error);
            if (error->failed) {
                free(items);
                free(mapped);
                return value_nil();
            }
        }
        Value result = list_from_values(mapped, count);
        free(items);
        free(mapped);
        return result;
    }
    case B_FILTER: {
        REQUIRE_ARITY(2, 2);
        Value *items;
        int count;
        if (!list_to_values(args[1], def->name, line, error, &items,
                            &count)) {
            return value_nil();
        }
        Value *kept = xmalloc((size_t)(count ? count : 1) * sizeof *kept);
        int kept_count = 0;
        for (int index = 0; index < count; index++) {
            Value keep =
                apply_value(interp, args[0], &items[index], 1, line, error);
            if (error->failed) {
                free(items);
                free(kept);
                return value_nil();
            }
            if (value_truthy(keep)) {
                kept[kept_count++] = items[index];
            }
        }
        Value result = list_from_values(kept, kept_count);
        free(items);
        free(kept);
        return result;
    }
    case B_REDUCE: {
        REQUIRE_ARITY(2, 3);
        if (nargs == 2) {
            Value *items;
            int count;
            if (!list_to_values(args[1], def->name, line, error, &items,
                                &count)) {
                return value_nil();
            }
            if (count == 0) {
                free(items);
                cerror_set(error, line,
                           "צמצום של רשימה ריקה ללא ערך התחלתי");
                return value_nil();
            }
            Value accumulator = items[0];
            for (int index = 1; index < count; index++) {
                Value call_args[2] = {accumulator, items[index]};
                accumulator = apply_value(interp, args[0], call_args, 2, line,
                                          error);
                if (error->failed) {
                    free(items);
                    return value_nil();
                }
            }
            free(items);
            return accumulator;
        }
        Value *items;
        int count;
        if (!list_to_values(args[2], def->name, line, error, &items,
                            &count)) {
            return value_nil();
        }
        Value accumulator = args[1];
        for (int index = 0; index < count; index++) {
            Value call_args[2] = {accumulator, items[index]};
            accumulator = apply_value(interp, args[0], call_args, 2, line,
                                      error);
            if (error->failed) {
                free(items);
                return value_nil();
            }
        }
        free(items);
        return accumulator;
    }
    case B_APPLY: {
        REQUIRE_ARITY(2, -1);
        Value *tail_items;
        int tail_count;
        if (!list_to_values(args[nargs - 1], def->name, line, error,
                            &tail_items, &tail_count)) {
            return value_nil();
        }
        int fixed = nargs - 2;
        int total = fixed + tail_count;
        Value *call_args = xmalloc((size_t)(total ? total : 1) *
                                   sizeof *call_args);
        for (int index = 0; index < fixed; index++) {
            call_args[index] = args[index + 1];
        }
        for (int index = 0; index < tail_count; index++) {
            call_args[fixed + index] = tail_items[index];
        }
        Value result = apply_value(interp, args[0], call_args, total, line,
                                   error);
        free(tail_items);
        free(call_args);
        return result;
    }
    case B_IS_EMPTY:
        REQUIRE_ARITY(1, 1);
        return value_bool(args[0].kind == V_NIL);
    case B_IS_NUMBER:
        REQUIRE_ARITY(1, 1);
        return value_bool(args[0].kind == V_INT || args[0].kind == V_FLOAT);
    case B_IS_STRING:
        REQUIRE_ARITY(1, 1);
        return value_bool(args[0].kind == V_STR);
    case B_IS_LIST:
        REQUIRE_ARITY(1, 1);
        return value_bool(value_is_proper_list(args[0]));
    case B_IS_SYMBOL:
        REQUIRE_ARITY(1, 1);
        return value_bool(args[0].kind == V_SYM);
    case B_IS_PROCEDURE:
        REQUIRE_ARITY(1, 1);
        return value_bool(args[0].kind == V_CLOSURE ||
                          args[0].kind == V_BUILTIN);
    case B_IS_BOOLEAN:
        REQUIRE_ARITY(1, 1);
        return value_bool(args[0].kind == V_BOOL);
    case B_IS_EQUAL:
        REQUIRE_ARITY(2, 2);
        return value_bool(value_equal(args[0], args[1]));
    case B_PRINT:
        REQUIRE_ARITY(1, 1);
        value_append(&interp->out, args[0], false);
        return value_nil();
    case B_WRITE:
        REQUIRE_ARITY(1, 1);
        value_append(&interp->out, args[0], true);
        return value_nil();
    case B_NEWLINE:
        REQUIRE_ARITY(0, 0);
        buf_append_char(&interp->out, '\n');
        return value_nil();
    case B_CONCAT: {
        Buf result;
        buf_init(&result);
        for (int index = 0; index < nargs; index++) {
            Str *text = string_value(args[index], def->name, line, error);
            if (!text) {
                buf_free(&result);
                return value_nil();
            }
            buf_append(&result, text->data, text->len);
        }
        Str *string = str_new(result.data ? result.data : "", result.len);
        buf_free(&result);
        return value_str(string);
    }
    case B_NUMBER_TO_STRING: {
        REQUIRE_ARITY(1, 1);
        Num number;
        if (!number_value(args[0], def->name, line, error, &number)) {
            return value_nil();
        }
        char *text = value_to_string(args[0], false);
        Str *string = str_from_cstr(text);
        free(text);
        return value_str(string);
    }
    case B_STRING_TO_NUMBER:
        REQUIRE_ARITY(1, 1);
        {
            Str *text = string_value(args[0], def->name, line, error);
            if (!text) {
                return value_nil();
            }
            return string_to_number(text);
        }
    case B_STRING_LENGTH:
        REQUIRE_ARITY(1, 1);
        {
            Str *text = string_value(args[0], def->name, line, error);
            if (!text) {
                return value_nil();
            }
            return value_int((int64_t)utf8_count(text->data, text->len));
        }
    case B_STRING_EQUAL: {
        REQUIRE_ARITY(1, -1);
        Str *first = string_value(args[0], def->name, line, error);
        if (!first) {
            return value_nil();
        }
        for (int index = 1; index < nargs; index++) {
            Str *text = string_value(args[index], def->name, line, error);
            if (!text) {
                return value_nil();
            }
            if (text->len != first->len ||
                memcmp(text->data, first->data, text->len) != 0) {
                return value_bool(false);
            }
        }
        return value_bool(true);
    }
    case B_READ_FILE: {
        REQUIRE_ARITY(1, 1);
        Str *path = string_value(args[0], def->name, line, error);
        if (!path) {
            return value_nil();
        }
        Buf data;
        buf_init(&data);
        if (!read_file_bytes(path, &data, line, error)) {
            buf_free(&data);
            return value_nil();
        }
        Str *string = str_new(data.data ? data.data : "", data.len);
        buf_free(&data);
        return value_str(string);
    }
    case B_READ_LINES: {
        REQUIRE_ARITY(1, 1);
        Str *path = string_value(args[0], def->name, line, error);
        if (!path) {
            return value_nil();
        }
        Buf data;
        buf_init(&data);
        if (!read_file_bytes(path, &data, line, error)) {
            buf_free(&data);
            return value_nil();
        }
        int capacity = 8;
        int count = 0;
        Value *lines = xmalloc((size_t)capacity * sizeof *lines);
        size_t start = 0;
        if (data.len > 0) {
            for (size_t index = 0; index < data.len; index++) {
                if (data.data[index] != '\n') {
                    continue;
                }
                size_t end = index;
                if (end > start && data.data[end - 1] == '\r') {
                    end--;
                }
                if (count == capacity) {
                    capacity *= 2;
                    lines = xrealloc(lines, (size_t)capacity * sizeof *lines);
                }
                lines[count++] = value_str(str_new(data.data + start,
                                                   end - start));
                start = index + 1;
            }
            if (start < data.len) {
                size_t end = data.len;
                if (count == capacity) {
                    capacity *= 2;
                    lines = xrealloc(lines, (size_t)capacity * sizeof *lines);
                }
                lines[count++] = value_str(str_new(data.data + start,
                                                   end - start));
            }
        }
        Value result = list_from_values(lines, count);
        free(lines);
        buf_free(&data);
        return result;
    }
    case B_FILE_EXISTS: {
        REQUIRE_ARITY(1, 1);
        Str *path = string_value(args[0], def->name, line, error);
        if (!path) {
            return value_nil();
        }
        struct stat info;
        return value_bool(stat(path->data, &info) == 0 &&
                          S_ISREG(info.st_mode));
    }
    case B_WRITE_FILE: {
        REQUIRE_ARITY(2, 2);
        Str *path = string_value(args[0], def->name, line, error);
        Str *content = string_value(args[1], def->name, line, error);
        if (!path || !content) {
            return value_nil();
        }
        FILE *file = fopen(path->data, "wb");
        if (!file) {
            cerror_set(error, line, "כתיבת קובץ נכשלה (%s): %s", path->data,
                       strerror(errno));
            return value_nil();
        }
        if (content->len &&
            fwrite(content->data, 1, content->len, file) != content->len) {
            fclose(file);
            cerror_set(error, line, "כתיבת קובץ נכשלה (%s): %s", path->data,
                       strerror(errno));
            return value_nil();
        }
        if (fclose(file) != 0) {
            cerror_set(error, line, "כתיבת קובץ נכשלה (%s): %s", path->data,
                       strerror(errno));
            return value_nil();
        }
        return value_nil();
    }
    case B_ABS: {
        REQUIRE_ARITY(1, 1);
        Num number;
        if (!number_value(args[0], def->name, line, error, &number)) {
            return value_nil();
        }
        if (number.is_int) {
            if (number.integer == INT64_MIN) {
                integer_overflow(error, line);
                return value_nil();
            }
            return value_int(number.integer < 0 ? -number.integer
                                                : number.integer);
        }
        return value_float(fabs(number.real));
    }
    case B_FLOOR: {
        REQUIRE_ARITY(1, 1);
        Num number;
        if (!number_value(args[0], def->name, line, error, &number)) {
            return value_nil();
        }
        if (number.is_int) {
            return value_int(number.integer);
        }
        if (!isfinite(number.real)) {
            cerror_set(error, line, "רצפה מצפה למספר סופי");
            return value_nil();
        }
        double floored = floor(number.real);
        if (floored < -9223372036854775808.0) {
            cerror_set(error, line, "תוצאת רצפה מחוץ לטווח");
            return value_nil();
        }
        if (floored >= 9223372036854775808.0) {
            return value_int(INT64_MAX);
        }
        return value_int((int64_t)floored);
    }
    case B_SQRT: {
        REQUIRE_ARITY(1, 1);
        double value;
        Num number;
        if (!number_value(args[0], def->name, line, error, &number)) {
            return value_nil();
        }
        value = number.real;
        if (value < 0.0) {
            cerror_set(error, line, "שורש של מספר שלילי");
            return value_nil();
        }
        return value_float(sqrt(value));
    }
    case B_MAX:
    case B_MIN: {
        REQUIRE_ARITY(1, -1);
        Num *numbers = xmalloc((size_t)nargs * sizeof *numbers);
        bool use_float = false;
        for (int index = 0; index < nargs; index++) {
            if (!number_value(args[index], def->name, line, error,
                              &numbers[index])) {
                free(numbers);
                return value_nil();
            }
            if (!numbers[index].is_int) {
                use_float = true;
            }
        }
        if (use_float) {
            double best = numbers[0].real;
            for (int index = 1; index < nargs; index++) {
                double value = numbers[index].real;
                if ((def->id == B_MAX && value > best) ||
                    (def->id == B_MIN && value < best)) {
                    best = value;
                }
            }
            free(numbers);
            return value_float(best);
        }
        int64_t best = numbers[0].integer;
        for (int index = 1; index < nargs; index++) {
            int64_t value = numbers[index].integer;
            if ((def->id == B_MAX && value > best) ||
                (def->id == B_MIN && value < best)) {
                best = value;
            }
        }
        free(numbers);
        return value_int(best);
    }
    case B_IS_ZERO: {
        REQUIRE_ARITY(1, 1);
        Num number;
        if (!number_value(args[0], def->name, line, error, &number)) {
            return value_nil();
        }
        return value_bool(number.real == 0.0);
    }
    case B_IS_EVEN:
    case B_IS_ODD: {
        REQUIRE_ARITY(1, 1);
        int64_t number;
        if (!integer_value(args[0], def->name, line, error, &number)) {
            return value_nil();
        }
        bool even = number % 2 == 0;
        return value_bool(def->id == B_IS_EVEN ? even : !even);
    }
    case B_ERROR: {
        REQUIRE_ARITY(1, -1);
        Buf message;
        buf_init(&message);
        for (int index = 0; index < nargs; index++) {
            if (index > 0) {
                buf_append_char(&message, ' ');
            }
            value_append(&message, args[index], false);
        }
        char *text = buf_take(&message);
        cerror_set(error, line, "%s", text);
        free(text);
        return value_nil();
    }
    case B_SPLIT: {
        REQUIRE_ARITY(2, 2);
        Str *text = string_value(args[0], def->name, line, error);
        Str *separator = string_value(args[1], def->name, line, error);
        if (!text || !separator) {
            return value_nil();
        }
        if (separator->len == 0) {
            Value item = value_str(str_new(text->data, text->len));
            return list_from_values(&item, 1);
        }
        int capacity = 8;
        int count = 0;
        Value *parts = xmalloc((size_t)capacity * sizeof *parts);
        size_t start = 0;
        for (;;) {
            size_t found = SIZE_MAX;
            for (size_t index = start;
                 index + separator->len <= text->len; index++) {
                if (memcmp(text->data + index, separator->data,
                           separator->len) == 0) {
                    found = index;
                    break;
                }
            }
            if (found == SIZE_MAX) {
                if (count == capacity) {
                    capacity *= 2;
                    parts = xrealloc(parts,
                                     (size_t)capacity * sizeof *parts);
                }
                parts[count++] =
                    value_str(str_new(text->data + start, text->len - start));
                break;
            }
            if (count == capacity) {
                capacity *= 2;
                parts = xrealloc(parts, (size_t)capacity * sizeof *parts);
            }
            parts[count++] =
                value_str(str_new(text->data + start, found - start));
            start = found + separator->len;
            if (start > text->len) {
                break;
            }
        }
        Value result = list_from_values(parts, count);
        free(parts);
        return result;
    }
    case B_WORDS: {
        REQUIRE_ARITY(1, 1);
        Str *text = string_value(args[0], def->name, line, error);
        if (!text) {
            return value_nil();
        }
        int capacity = 8;
        int count = 0;
        Value *words = xmalloc((size_t)capacity * sizeof *words);
        size_t offset = 0;
        while (offset < text->len) {
            uint32_t codepoint;
            size_t used = utf8_decode(text->data + offset,
                                      text->len - offset, &codepoint);
            if (used == 0) {
                break;
            }
            if (cp_is_space(codepoint)) {
                offset += used;
                continue;
            }
            size_t start = offset;
            while (offset < text->len) {
                used = utf8_decode(text->data + offset,
                                   text->len - offset, &codepoint);
                if (used == 0 || cp_is_space(codepoint)) {
                    break;
                }
                offset += used;
            }
            if (count == capacity) {
                capacity *= 2;
                words = xrealloc(words, (size_t)capacity * sizeof *words);
            }
            words[count++] =
                value_str(str_new(text->data + start, offset - start));
        }
        Value result = list_from_values(words, count);
        free(words);
        return result;
    }
    case B_TRIM: {
        REQUIRE_ARITY(1, 1);
        Str *text = string_value(args[0], def->name, line, error);
        if (!text) {
            return value_nil();
        }
        size_t start = 0;
        while (start < text->len) {
            uint32_t codepoint;
            size_t used = utf8_decode(text->data + start,
                                      text->len - start, &codepoint);
            if (used == 0 || !cp_is_space(codepoint)) {
                break;
            }
            start += used;
        }
        size_t end = text->len;
        while (end > start) {
            size_t previous = end - 1;
            while (previous > start &&
                   ((unsigned char)text->data[previous] & 0xC0) == 0x80) {
                previous--;
            }
            uint32_t codepoint;
            utf8_decode(text->data + previous, end - previous, &codepoint);
            if (!cp_is_space(codepoint)) {
                break;
            }
            end = previous;
        }
        return value_str(str_new(text->data + start, end - start));
    }
    case B_SUBSTRING: {
        REQUIRE_ARITY(3, 3);
        Str *text = string_value(args[0], def->name, line, error);
        int64_t start;
        int64_t end;
        if (!text ||
            !integer_value(args[1], def->name, line, error, &start) ||
            !integer_value(args[2], def->name, line, error, &end)) {
            return value_nil();
        }
        if (start < 0) {
            start = 0;
        }
        if (end < 0) {
            end = 0;
        }
        size_t total = utf8_count(text->data, text->len);
        size_t start_index = (size_t)start;
        size_t end_index = (size_t)end;
        if (start_index > total) {
            start_index = total;
        }
        if (end_index > total) {
            end_index = total;
        }
        if (end_index < start_index) {
            end_index = start_index;
        }
        size_t byte_start = utf8_byte_index(text->data, text->len,
                                            start_index);
        size_t byte_end = utf8_byte_index(text->data, text->len, end_index);
        return value_str(str_new(text->data + byte_start,
                                 byte_end - byte_start));
    }
    case B_IS_NUMBER_TEXT: {
        REQUIRE_ARITY(1, 1);
        Str *text = string_value(args[0], def->name, line, error);
        if (!text) {
            return value_nil();
        }
        size_t start = 0;
        size_t end = text->len;
        while (start < end) {
            uint32_t codepoint;
            size_t used = utf8_decode(text->data + start, end - start,
                                      &codepoint);
            if (used == 0 || !cp_is_space(codepoint)) {
                break;
            }
            start += used;
        }
        while (end > start) {
            size_t previous = end - 1;
            while (previous > start &&
                   ((unsigned char)text->data[previous] & 0xC0) == 0x80) {
                previous--;
            }
            uint32_t codepoint;
            utf8_decode(text->data + previous, end - previous, &codepoint);
            if (!cp_is_space(codepoint)) {
                break;
            }
            end = previous;
        }
        int64_t integer;
        double real;
        bool valid =
            parse_int_text(text->data + start, end - start, &integer) ||
            (looks_numeric_float(text->data + start, end - start) &&
             parse_float_text(text->data + start, end - start, &real));
        return value_bool(valid);
    }
    case B_NORMALIZE: {
        REQUIRE_ARITY(1, 1);
        Str *text = string_value(args[0], def->name, line, error);
        if (!text) {
            return value_nil();
        }
        char *folded = utf8_lower_fold(text->data, text->len);
        Str *result = str_from_cstr(folded);
        free(folded);
        return value_str(result);
    }
    case B_RUN_SOURCE: {
        REQUIRE_ARITY(1, 1);
        Str *source = string_value(args[0], def->name, line, error);
        if (!source) {
            return value_nil();
        }
        Buf output;
        buf_init(&output);
        CError inner;
        cerror_clear(&inner);
        execute_capture(source->data, source->len, &DIALECT_CINDER, &output,
                        &inner, NULL);
        char *message = inner.failed ? cerror_format(&inner)
                                     : xstrndup("", 0);
        Value fields[2] = {
            value_str(str_new(output.data ? output.data : "", output.len)),
            value_str(str_from_cstr(message))};
        free(message);
        buf_free(&output);
        return list_from_values(fields, 2);
    }
    case B_EXAMPLE:
    case B_EXAMPLE_NAME: {
        REQUIRE_ARITY(1, 1);
        int64_t index;
        if (!integer_value(args[0], def->name, line, error, &index)) {
            return value_nil();
        }
        if (index < 1) {
            index = 1;
        }
        if (index > 6) {
            index = 6;
        }
        const char *text = def->id == B_EXAMPLE ? EXAMPLE_SOURCES[index - 1]
                                                : EXAMPLE_NAMES[index - 1];
        return value_str(str_from_cstr(text));
    }
    case B_UI_SUMMARY:
        REQUIRE_ARITY(0, 0);
        return value_str(str_from_cstr(CINDER_UI_SUMMARY));
    case B_PORT:
        REQUIRE_ARITY(0, 0);
        return value_int(CINDER_PORT);
    case B_CLEAR_CANVAS: {
        REQUIRE_ARITY(1, 1);
        Str *color = string_value(args[0], def->name, line, error);
        if (!color) {
            return value_nil();
        }
        SceneOp *op = scene_push(interp);
        op->kind = OP_CLEAR;
        op->color = color;
        return value_nil();
    }
    case B_RECT: {
        REQUIRE_ARITY(7, 7);
        Num x, y, width, height, radius;
        if (!number_value(args[0], def->name, line, error, &x) ||
            !number_value(args[1], def->name, line, error, &y) ||
            !number_value(args[2], def->name, line, error, &width) ||
            !number_value(args[3], def->name, line, error, &height) ||
            !number_value(args[4], def->name, line, error, &radius)) {
            return value_nil();
        }
        Str *fill = string_value(args[5], def->name, line, error);
        Str *border = string_value(args[6], def->name, line, error);
        if (!fill || !border) {
            return value_nil();
        }
        SceneOp *op = scene_push(interp);
        op->kind = OP_RECT;
        op->x = x.real;
        op->y = y.real;
        op->w = width.real;
        op->h = height.real;
        op->radius = radius.real;
        op->fill = fill->len ? fill : NULL;
        op->border = border->len ? border : NULL;
        return value_nil();
    }
    case B_LINE: {
        REQUIRE_ARITY(5, 5);
        Num x1, y1, x2, y2;
        if (!number_value(args[0], def->name, line, error, &x1) ||
            !number_value(args[1], def->name, line, error, &y1) ||
            !number_value(args[2], def->name, line, error, &x2) ||
            !number_value(args[3], def->name, line, error, &y2)) {
            return value_nil();
        }
        Str *color = string_value(args[4], def->name, line, error);
        if (!color) {
            return value_nil();
        }
        SceneOp *op = scene_push(interp);
        op->kind = OP_LINE;
        op->x = x1.real;
        op->y = y1.real;
        op->x2 = x2.real;
        op->y2 = y2.real;
        op->color = color;
        return value_nil();
    }
    case B_TEXT:
    case B_TEXT_BOLD:
    case B_TEXT_FIT: {
        bool fit = def->id == B_TEXT_FIT;
        REQUIRE_ARITY(fit ? 6 : 5, fit ? 6 : 5);
        Num x, y, size;
        if (!number_value(args[0], def->name, line, error, &x) ||
            !number_value(args[1], def->name, line, error, &y) ||
            !number_value(args[2], def->name, line, error, &size)) {
            return value_nil();
        }
        Str *color = string_value(args[3], def->name, line, error);
        Str *text = string_value(args[4], def->name, line, error);
        if (!color || !text) {
            return value_nil();
        }
        SceneOp *op = scene_push(interp);
        op->kind = OP_TEXT;
        op->x = x.real;
        op->y = y.real;
        op->size = size.real;
        op->color = color;
        op->text = text;
        op->bold = def->id != B_TEXT;
        if (fit) {
            Num limit;
            if (!number_value(args[5], def->name, line, error, &limit)) {
                return value_nil();
            }
            op->fit = limit.real;
        }
        return value_nil();
    }
    }
    cerror_set(error, line, "פרימיטיב לא מוכר: %s", def->name);
    return value_nil();
}
