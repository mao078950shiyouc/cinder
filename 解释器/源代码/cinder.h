/*
 * Cinder / Θράκα — a pure C implementation of the S-expression runtime.
 *
 * This header is shared by the reader, evaluator, primitive procedures,
 * REPL, HTTP back end and the built-in self test.  There is no host
 * language, no embedding, and no code generation at run time.
 */
#ifndef CINDER_H
#define CINDER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define CINDER_NAME "Cinder C"
#define CINDER_VERSION "0.1.0"
#define CINDER_PORT 8103
#define CINDER_MAX_SOURCE (16u * 1024u * 1024u)

/* ------------------------------------------------------------------ */
/* Diagnostics                                                        */
/* ------------------------------------------------------------------ */

typedef struct {
    bool failed;
    int line;      /* 0 means "no line information" */
    char *message; /* owned, UTF-8, never NULL once failed */
} CError;

void cerror_clear(CError *error);
void cerror_set(CError *error, int line, const char *format, ...);
void cerror_set_bare(CError *error, const char *format, ...);
/* Allocates "Cinder error [line N]: msg" (or the bare form). */
char *cerror_format(const CError *error);

/* ------------------------------------------------------------------ */
/* Growable byte buffer                                               */
/* ------------------------------------------------------------------ */

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} Buf;

void buf_init(Buf *buf);
void buf_free(Buf *buf);
void buf_reserve(Buf *buf, size_t extra);
void buf_append(Buf *buf, const void *data, size_t len);
void buf_append_cstr(Buf *buf, const char *text);
void buf_append_char(Buf *buf, char ch);
void buf_append_utf8(Buf *buf, uint32_t codepoint);
char *buf_take(Buf *buf); /* NUL-terminated, caller owns */
void buf_reset(Buf *buf);

/* ------------------------------------------------------------------ */
/* UTF-8 helpers                                                      */
/* ------------------------------------------------------------------ */

/* Decodes one code point; returns bytes consumed (>= 1). Invalid input
 * becomes U+FFFD while still consuming one byte. */
size_t utf8_decode(const char *text, size_t len, uint32_t *out);
size_t utf8_encode(uint32_t codepoint, char out[4]);
size_t utf8_count(const char *text, size_t len);
size_t utf8_byte_index(const char *text, size_t len, size_t cp_index);
bool utf8_valid(const char *text, size_t len);
bool cp_is_space(uint32_t codepoint);
uint32_t cp_fold_greek(uint32_t codepoint);
uint32_t cp_lower(uint32_t codepoint);
char *utf8_lower_fold(const char *text, size_t len); /* malloc'd */

/* ------------------------------------------------------------------ */
/* Strings and interned symbols                                       */
/* ------------------------------------------------------------------ */

typedef struct {
    char *data; /* always NUL-terminated for convenience */
    size_t len;
} Str;

Str *str_new(const char *data, size_t len);
Str *str_from_cstr(const char *text);
char *str_cstr(const Str *string); /* malloc'd copy */

typedef struct Sym Sym;
struct Sym {
    Sym *next;
    char *name;
    size_t len;
    uint64_t hash;
};

Sym *intern(const char *data, size_t len);
Sym *intern_cstr(const char *text);
const char *sym_cstr(Sym *symbol);

/* ------------------------------------------------------------------ */
/* Values                                                             */
/* ------------------------------------------------------------------ */

typedef enum {
    V_NIL,
    V_BOOL,
    V_INT,
    V_FLOAT,
    V_STR,
    V_SYM,
    V_CONS,
    V_CLOSURE,
    V_BUILTIN
} ValueKind;

typedef struct Value Value;
typedef struct Cons Cons;
typedef struct Closure Closure;
typedef struct Env Env;
typedef struct Expr Expr;

struct BuiltinDef {
    const char *name;
    int id;
};
typedef struct BuiltinDef BuiltinDef;

void *xmalloc(size_t size);
void *xrealloc(void *pointer, size_t size);
char *xstrndup(const char *text, size_t len);

struct Value {
    ValueKind kind;
    union {
        bool boolean;
        int64_t integer;
        double real;
        Str *str;
        Sym *sym;
        Cons *cons;
        Closure *closure;
        const BuiltinDef *builtin;
    } as;
};

struct Cons {
    Value car;
    Value cdr;
};

typedef enum { PARAM_FIXED, PARAM_REST } ParamKind;

typedef struct {
    ParamKind kind;
    Sym *name;
} Param;

struct Closure {
    Param *params;
    int nparams;
    Expr **body;
    int nbody;
    Env *env;
    Sym *name; /* NULL for anonymous λ */
};

typedef struct {
    Sym *name;
    Value value;
} EnvEntry;

struct Env {
    EnvEntry *entries;
    int count;
    int cap;
    Env *parent;
};

typedef enum {
    OP_CLEAR,
    OP_RECT,
    OP_LINE,
    OP_TEXT
} SceneOpKind;

typedef struct {
    SceneOpKind kind;
    double x, y, w, h, radius;
    double x2, y2;
    double size;
    double fit; /* < 0 means "not fitted" */
    bool bold;
    Str *fill;
    Str *border;
    Str *color;
    Str *text;
} SceneOp;

typedef struct {
    SceneOp *items;
    int count;
    int cap;
} Scene;

typedef struct {
    Env *global;
    Buf out;
    Scene scene;
} Interp;

Value value_nil(void);
Value value_bool(bool boolean);
Value value_int(int64_t integer);
Value value_float(double real);
Value value_str(Str *string);
Value value_sym(Sym *symbol);
Value value_cons(Value car, Value cdr);
Value value_closure(Closure *closure);
Value value_builtin(const BuiltinDef *builtin);

Cons *cons_new(Value car, Value cdr);
Closure *closure_new(Param *params, int nparams, Expr **body, int nbody,
                     Env *env, Sym *name);
Env *env_new(Env *parent);
void env_define(Env *env, Sym *name, Value value);
bool env_set(Env *env, Sym *name, Value value);
bool env_lookup(Env *env, Sym *name, Value *out);

const char *value_type_name(Value value);
bool value_truthy(Value value);
bool value_equal(Value left, Value right);
void value_append(Buf *out, Value value, bool write);
char *value_to_string(Value value, bool write);
Value list_from_values(const Value *items, int count);
bool list_to_values(Value value, const char *who, int line, CError *error,
                    Value **items, int *count);
bool value_is_proper_list(Value value);

/* ------------------------------------------------------------------ */
/* Reader / AST                                                       */
/* ------------------------------------------------------------------ */

typedef enum {
    E_INT,
    E_FLOAT,
    E_BOOL,
    E_STR,
    E_SYM,
    E_LIST,
    E_DOTTED,
    E_QUOTE,
    E_QUASI,
    E_UNQUOTE,
    E_UNQUOTE_SPLICE
} ExprKind;

struct Expr {
    ExprKind kind;
    int line;
    union {
        int64_t integer;
        double real;
        bool boolean;
        Str *str;
        Sym *sym;
        struct {
            Expr **items;
            int count;
            Expr *tail;
        } list;
        Expr *inner;
    } as;
};

typedef struct {
    const char *surface;
    const char *canonical;
} Alias;

typedef struct {
    const char *name;
    const Alias *aliases;
    int alias_count;
} Dialect;

extern const Dialect DIALECT_CINDER;
extern const Dialect DIALECT_THRAKA;

const char *dialect_canonical(const Dialect *dialect, const char *atom,
                              size_t len);

/* Parses every top-level form.  Returns NULL on error. */
Expr **parse_all(const char *source, size_t len, const Dialect *dialect,
                 int *out_count, CError *error);

/* ------------------------------------------------------------------ */
/* Evaluator                                                          */
/* ------------------------------------------------------------------ */

Interp *interp_new(void);
void interp_clear_scene(Interp *interp);
Value interp_run_forms(Interp *interp, Expr **forms, int count, CError *error);
Value interp_load(Interp *interp, const char *source, size_t len,
                  const Dialect *dialect, CError *error);
bool interp_invoke(Interp *interp, const char *name, Value *args, int nargs,
                   Value *out, CError *error);
bool execute_capture(const char *source, size_t len, const Dialect *dialect,
                     Buf *out, CError *error, Value *last);
bool read_source_file(const char *path, Buf *out, CError *error);
bool write_source_file(const char *path, const char *data, size_t len,
                       CError *error);

/* ------------------------------------------------------------------ */
/* Primitive procedures                                               */
/* ------------------------------------------------------------------ */

const char *const *builtin_names(int *count);
void builtins_install(Env *global);

typedef struct {
    bool is_int;
    int64_t integer;
    double real;
} Num;

bool check_arity(const char *name, int got, int min, int max, int line,
                 CError *error);
bool number_value(Value value, const char *who, int line, CError *error,
                  Num *out);
bool integer_value(Value value, const char *who, int line, CError *error,
                   int64_t *out);
Str *string_value(Value value, const char *who, int line, CError *error);
Value apply_value(Interp *interp, Value callable, Value *args, int nargs,
                  int line, CError *error);
Value call_builtin(Interp *interp, const BuiltinDef *builtin, Value *args,
                   int nargs, int line, CError *error);

/* ------------------------------------------------------------------ */
/* Embedded programs                                                  */
/* ------------------------------------------------------------------ */

extern const char *const EXAMPLE_NAMES[6];
extern const char *const EXAMPLE_SOURCES[6];
extern const char *const CINDER_API_SOURCE;
extern const char *const CINDER_UI_SUMMARY;
const char *cinder_ui_source(size_t *out_len);

/* ------------------------------------------------------------------ */
/* Canvas / native browser                                            */
/* ------------------------------------------------------------------ */

typedef struct Canvas Canvas;

typedef struct {
    double r;
    double g;
    double b;
} CanvasColor;

Canvas *canvas_new(int width, int height);
void canvas_free(Canvas *canvas);
int canvas_width(const Canvas *canvas);
int canvas_height(const Canvas *canvas);
void canvas_fill(Canvas *canvas, double x, double y, double width,
                 double height, CanvasColor color);
void canvas_stroke(Canvas *canvas, double x, double y, double width,
                   double height, CanvasColor color);
void canvas_line(Canvas *canvas, double x1, double y1, double x2, double y2,
                 CanvasColor color);
void canvas_rounded(Canvas *canvas, double x, double y, double width,
                    double height, double radius, bool has_fill,
                    CanvasColor fill, bool has_stroke, CanvasColor stroke);
void canvas_text(Canvas *canvas, double x, double y, double size,
                 CanvasColor color, const char *text, size_t len);
void canvas_text_bold(Canvas *canvas, double x, double y, double size,
                      CanvasColor color, const char *text, size_t len);
void canvas_text_fit(Canvas *canvas, double x, double y, double size,
                     CanvasColor color, const char *text, size_t len,
                     double max_width);
double canvas_text_width(Canvas *canvas, double size, const char *text,
                         size_t len);
/* Returns a retained CGImageRef (macOS CoreGraphics). */
void *canvas_cgimage(Canvas *canvas);
/* Returns NULL on success, or a malloc'd error message. */
char *canvas_write_ppm(Canvas *canvas, const char *path, int out_width,
                       int out_height);

/* ------------------------------------------------------------------ */
/* Front ends                                                         */
/* ------------------------------------------------------------------ */

int repl_run(const Dialect *initial);
int http_serve(int port);
int run_selftest(void);
int browser_command(char **args, int count);

/* Small platform helpers shared by main.c and repl.c. */
bool stdin_is_interactive(void);
bool read_all_stdin(Buf *out, CError *error);

#endif /* CINDER_H */
