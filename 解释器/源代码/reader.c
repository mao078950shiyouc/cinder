/* Reader: lexer + parser producing an AST with line numbers. */
#include "cinder.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Dialects                                                           */
/* ------------------------------------------------------------------ */

static const Alias THRAKA_ALIASES[] = {
    /* Special forms */
    {"ορισε", "הגדר"},
    {"συναρτηση", "למדא"},
    {"αν", "אם"},
    {"τοτε", "אז"},
    {"αλλιως", "אחרת"},
    {"συνθηκες", "תנאים"},
    {"ασε", "תן"},
    {"ασε_σειρα", "תן_סדרתי"},
    {"θεσε", "קבע"},
    {"αρχη", "התחל"},
    {"επιστρεψε", "החזר"},
    {"οσο", "כל_עוד"},
    {"και", "וגם"},
    {"η", "או"},
    {"οταν", "כאשר"},
    {"εκτος_αν", "אלא_אם"},
    {"παραθεση", "צטט"},
    {"παραθεση_σχεδον", "צטט_כמעט"},
    /* Literals */
    {"αληθες", "אמת"},
    {"ψευδες", "שקר"},
    {"κενο", "ריק"},
    /* Core procedures */
    {"οχι", "לא"},
    {"μηκος", "אורך"},
    {"πρωτο", "ראש"},
    {"ουρα", "זנב"},
    {"προσθεσε", "צרף"},
    {"λιστα", "רשימה"},
    {"ζευγος", "הצמד"},
    {"αναποδα", "הפוך"},
    {"στοιχειο", "פריט"},
    {"χαρτης", "מפה"},
    {"φιλτρο", "סנן"},
    {"διπλωσε", "צמצם"},
    {"εφαρμοσε", "הפעל"},
    {"κενο?", "ריק?"},
    {"αριθμος?", "מספר?"},
    {"κειμενο?", "מחרוזת?"},
    {"λιστα?", "רשימה?"},
    {"συμβολο?", "סמל?"},
    {"διαδικασια?", "פרוצדורה?"},
    {"λογικο?", "בוליאני?"},
    {"ισο?", "שווה?"},
    {"τυπωσε", "הדפס"},
    {"γραψε", "כתוב"},
    {"νεα_γραμμη", "שורה_חדשה"},
    {"ενωση", "חבר_מחרוזות"},
    {"αριθμος_σε_κειμενο", "מספר_למחרוזת"},
    {"κειμενο_σε_αριθμο", "מחרוזת_למספר"},
    {"μηκος_κειμενου", "אורך_מחרוזת"},
    {"κειμενο_ισο?", "מחרוזת_שווה?"},
    {"απολυτο", "ערך_מוחלט"},
    {"δαπεδο", "רצפה"},
    {"ριζα", "שורש"},
    {"μεγιστο", "מקסימום"},
    {"ελαχιστο", "מינימום"},
    {"μηδεν?", "אפס?"},
    {"αρτιος?", "זוגי?"},
    {"περιττος?", "אי_זוגי?"},
    {"σφαλμα", "שגיאה"},
    {"υπολοιπο", "שארית"},
    /* Text utilities */
    {"χωρισε", "פיצול"},
    {"λεξεις", "מילים"},
    {"κοψε", "גזור"},
    {"υποσ_κειμενο", "תת_מחרוזת"},
    {"εγκυρος_αριθμος?", "מספר_חוקי?"},
    {"ομαλοποιηση", "נירמול"},
    /* Host procedures */
    {"τρεξε_πηγη", "הרץ_מקור"},
    {"δειγμα", "דגם"},
    {"ονομα_δειγματος", "שם_דגם"},
    {"συνοψη_διεπαφης", "ממשק_סיכום"},
    {"λιμανι", "נמל"},
    /* Canvas procedures */
    {"καθαρισε_καμβα", "נקה_קנבס"},
    {"ορθογωνιο", "מלבן"},
    {"γραμμη", "קו"},
    {"κειμενο", "טקסט"},
    {"εντονο_κειμενο", "טקסט_מודגש"},
    {"κομμενο_κειμενο", "טקסט_חתוך"},
};

const Dialect DIALECT_CINDER = {"Cinder", NULL, 0};
const Dialect DIALECT_THRAKA = {
    "Θράκα", THRAKA_ALIASES,
    (int)(sizeof THRAKA_ALIASES / sizeof THRAKA_ALIASES[0])};

static bool same_word(const char *left, size_t left_len, const char *right,
                      size_t right_len) {
    size_t a = 0;
    size_t b = 0;
    while (a < left_len && b < right_len) {
        uint32_t cp_a;
        uint32_t cp_b;
        size_t used_a = utf8_decode(left + a, left_len - a, &cp_a);
        size_t used_b = utf8_decode(right + b, right_len - b, &cp_b);
        if (used_a == 0 || used_b == 0) {
            break;
        }
        if (cp_fold_greek(cp_a) != cp_fold_greek(cp_b)) {
            return false;
        }
        a += used_a;
        b += used_b;
    }
    return a == left_len && b == right_len;
}

const char *dialect_canonical(const Dialect *dialect, const char *atom,
                              size_t len) {
    for (int index = 0; index < dialect->alias_count; index++) {
        const Alias *alias = &dialect->aliases[index];
        if (same_word(alias->surface, strlen(alias->surface), atom, len)) {
            return alias->canonical;
        }
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Lexer                                                              */
/* ------------------------------------------------------------------ */

typedef enum {
    T_LPAREN,
    T_RPAREN,
    T_DOT,
    T_QUOTE,
    T_QUASI,
    T_COMMA,
    T_COMMA_AT,
    T_STRING,
    T_ATOM,
    T_TRUE,
    T_FALSE
} TokenKind;

typedef struct {
    TokenKind kind;
    int line;
    char *text;
    size_t len;
} Token;

typedef struct {
    const char *source;
    size_t len;
    size_t pos;
    int line;
} Lexer;

typedef struct {
    Token *items;
    int count;
    int cap;
} TokenList;

static void token_push(TokenList *list, Token token) {
    if (list->count == list->cap) {
        list->cap = list->cap ? list->cap * 2 : 32;
        list->items = xrealloc(list->items,
                               (size_t)list->cap * sizeof *list->items);
    }
    list->items[list->count++] = token;
}

static bool lexer_peek_byte(const Lexer *lexer, size_t ahead, char *out) {
    if (lexer->pos + ahead >= lexer->len) {
        return false;
    }
    *out = lexer->source[lexer->pos + ahead];
    return true;
}

static bool lexer_peek_cp(const Lexer *lexer, uint32_t *out) {
    if (lexer->pos >= lexer->len) {
        return false;
    }
    utf8_decode(lexer->source + lexer->pos, lexer->len - lexer->pos, out);
    return true;
}

static char lexer_bump(Lexer *lexer) {
    char ch = lexer->source[lexer->pos++];
    if (ch == '\n') {
        lexer->line++;
    }
    return ch;
}

static void lexer_advance_cp(Lexer *lexer, size_t used) {
    for (size_t index = 0; index < used; index++) {
        lexer_bump(lexer);
    }
}

static bool is_ascii_delimiter(char ch) {
    return ch == '(' || ch == ')' || ch == '"' || ch == ';' || ch == '\'' ||
           ch == '`' || ch == ',';
}

static bool delimiter_at(const Lexer *lexer) {
    uint32_t codepoint;
    if (!lexer_peek_cp(lexer, &codepoint)) {
        return true;
    }
    if (cp_is_space(codepoint)) {
        return true;
    }
    return codepoint < 0x80 && is_ascii_delimiter((char)codepoint);
}

static void skip_whitespace(Lexer *lexer) {
    while (lexer->pos < lexer->len) {
        uint32_t codepoint;
        lexer_peek_cp(lexer, &codepoint);
        if (!cp_is_space(codepoint)) {
            break;
        }
        size_t used = utf8_decode(lexer->source + lexer->pos,
                                  lexer->len - lexer->pos, &codepoint);
        lexer_advance_cp(lexer, used ? used : 1);
    }
}

static char *read_atom(Lexer *lexer, size_t *out_len) {
    Buf buffer;
    buf_init(&buffer);
    while (lexer->pos < lexer->len) {
        if (delimiter_at(lexer)) {
            break;
        }
        uint32_t codepoint;
        size_t used = utf8_decode(lexer->source + lexer->pos,
                                  lexer->len - lexer->pos, &codepoint);
        if (used == 0) {
            used = 1;
        }
        buf_append(&buffer, lexer->source + lexer->pos, used);
        lexer_advance_cp(lexer, used);
    }
    *out_len = buffer.len;
    return buf_take(&buffer);
}

static bool read_string(Lexer *lexer, int start_line, char **out,
                        size_t *out_len, CError *error) {
    lexer_bump(lexer); /* opening quote */
    Buf buffer;
    buf_init(&buffer);
    for (;;) {
        if (lexer->pos >= lexer->len) {
            buf_free(&buffer);
            cerror_set(error, start_line, "מחרוזת לא סגורה");
            return false;
        }
        char ch = lexer->source[lexer->pos];
        if (ch == '"') {
            lexer_bump(lexer);
            *out_len = buffer.len;
            *out = buf_take(&buffer);
            return true;
        }
        if (ch == '\\') {
            lexer_bump(lexer);
            if (lexer->pos >= lexer->len) {
                buf_free(&buffer);
                cerror_set(error, start_line, "בריחה לא סגורה במחרוזת");
                return false;
            }
            uint32_t escaped;
            size_t used = utf8_decode(lexer->source + lexer->pos,
                                      lexer->len - lexer->pos, &escaped);
            if (used == 0) {
                used = 1;
            }
            if (used == 1 && escaped == 'n') {
                buf_append_char(&buffer, '\n');
            } else if (used == 1 && escaped == 't') {
                buf_append_char(&buffer, '\t');
            } else if (used == 1 && escaped == 'r') {
                buf_append_char(&buffer, '\r');
            } else if (used == 1 && escaped == '"') {
                buf_append_char(&buffer, '"');
            } else if (used == 1 && escaped == '\\') {
                buf_append_char(&buffer, '\\');
            } else {
                Buf shown;
                buf_init(&shown);
                buf_append(&shown, lexer->source + lexer->pos, used);
                char *text = buf_take(&shown);
                cerror_set(error, lexer->line,
                           "בריחה לא מוכרת במחרוזת: \\%s", text);
                free(text);
                buf_free(&buffer);
                return false;
            }
            lexer_advance_cp(lexer, used);
            continue;
        }
        uint32_t codepoint;
        size_t used = utf8_decode(lexer->source + lexer->pos,
                                  lexer->len - lexer->pos, &codepoint);
        if (used == 0) {
            used = 1;
        }
        buf_append(&buffer, lexer->source + lexer->pos, used);
        lexer_advance_cp(lexer, used);
    }
}

static bool skip_block_comment(Lexer *lexer, int start_line, CError *error) {
    int depth = 1;
    while (lexer->pos < lexer->len) {
        char ch = lexer_bump(lexer);
        char next;
        if (ch == '#' && lexer_peek_byte(lexer, 0, &next) && next == '|') {
            lexer_bump(lexer);
            depth++;
        } else if (ch == '|' && lexer_peek_byte(lexer, 0, &next) &&
                   next == '#') {
            lexer_bump(lexer);
            depth--;
            if (depth == 0) {
                return true;
            }
        }
    }
    cerror_set(error, start_line, "הערת בלוק לא סגורה (נדרש |#)");
    return false;
}

static bool tokenize(const char *source, size_t len, TokenList *out,
                     CError *error) {
    Lexer lexer = {source, len, 0, 1};
    out->items = NULL;
    out->count = 0;
    out->cap = 0;
    while (lexer.pos < lexer.len) {
        skip_whitespace(&lexer);
        if (lexer.pos >= lexer.len) {
            break;
        }
        int line = lexer.line;
        char ch = lexer.source[lexer.pos];
        if (ch == ';') {
            while (lexer.pos < lexer.len &&
                   lexer.source[lexer.pos] != '\n') {
                lexer_bump(&lexer);
            }
            continue;
        }
        if (ch == '#') {
            char next;
            if (lexer_peek_byte(&lexer, 1, &next) && next == '|') {
                lexer_bump(&lexer);
                lexer_bump(&lexer);
                if (!skip_block_comment(&lexer, line, error)) {
                    return false;
                }
                continue;
            }
            size_t atom_len;
            char *atom = read_atom(&lexer, &atom_len);
            if (strcmp(atom, "#t") == 0 || strcmp(atom, "#true") == 0) {
                token_push(out, (Token){T_TRUE, line, NULL, 0});
            } else if (strcmp(atom, "#f") == 0 ||
                       strcmp(atom, "#false") == 0) {
                token_push(out, (Token){T_FALSE, line, NULL, 0});
            } else {
                cerror_set(error, line, "ליטרל # לא מוכר: %s", atom);
                free(atom);
                return false;
            }
            free(atom);
            continue;
        }
        if (ch == '(') {
            lexer_bump(&lexer);
            token_push(out, (Token){T_LPAREN, line, NULL, 0});
            continue;
        }
        if (ch == ')') {
            lexer_bump(&lexer);
            token_push(out, (Token){T_RPAREN, line, NULL, 0});
            continue;
        }
        if (ch == '\'') {
            lexer_bump(&lexer);
            token_push(out, (Token){T_QUOTE, line, NULL, 0});
            continue;
        }
        if (ch == '`') {
            lexer_bump(&lexer);
            token_push(out, (Token){T_QUASI, line, NULL, 0});
            continue;
        }
        if (ch == ',') {
            lexer_bump(&lexer);
            char next;
            if (lexer_peek_byte(&lexer, 0, &next) && next == '@') {
                lexer_bump(&lexer);
                token_push(out, (Token){T_COMMA_AT, line, NULL, 0});
            } else {
                token_push(out, (Token){T_COMMA, line, NULL, 0});
            }
            continue;
        }
        if (ch == '"') {
            char *text;
            size_t text_len;
            if (!read_string(&lexer, line, &text, &text_len, error)) {
                return false;
            }
            token_push(out, (Token){T_STRING, line, text, text_len});
            continue;
        }
        if (ch == '.') {
            char next;
            if (lexer_peek_byte(&lexer, 1, &next) &&
                next >= '0' && next <= '9') {
                size_t atom_len;
                char *atom = read_atom(&lexer, &atom_len);
                token_push(out, (Token){T_ATOM, line, atom, atom_len});
            } else {
                lexer_bump(&lexer);
                token_push(out, (Token){T_DOT, line, NULL, 0});
            }
            continue;
        }
        size_t atom_len;
        char *atom = read_atom(&lexer, &atom_len);
        if (atom_len == 0) {
            lexer_bump(&lexer);
            free(atom);
        } else {
            token_push(out, (Token){T_ATOM, line, atom, atom_len});
        }
    }
    return true;
}

/* ------------------------------------------------------------------ */
/* Atom classification                                                */
/* ------------------------------------------------------------------ */

static bool bytes_equal(const char *text, size_t len, const char *literal) {
    size_t literal_len = strlen(literal);
    return len == literal_len && memcmp(text, literal, len) == 0;
}

static bool parse_i64_strict(const char *text, size_t len, int64_t *out) {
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
    if (negative) {
        if (value == 9223372036854775808ull) {
            *out = INT64_MIN;
        } else {
            *out = -(int64_t)value;
        }
    } else {
        *out = (int64_t)value;
    }
    return true;
}

static bool parse_f64_strict(const char *text, size_t len, double *out) {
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
    if (end != text + len) {
        return false;
    }
    if (!isfinite(value)) {
        return false;
    }
    *out = value;
    return true;
}

static bool looks_float(const char *text, size_t len) {
    for (size_t index = 0; index < len; index++) {
        if (text[index] == '.' || text[index] == 'e' || text[index] == 'E') {
            return true;
        }
    }
    return false;
}

static Expr *make_expr(ExprKind kind, int line) {
    Expr *expr = xmalloc(sizeof *expr);
    expr->kind = kind;
    expr->line = line;
    expr->as.list.items = NULL;
    expr->as.list.count = 0;
    expr->as.list.tail = NULL;
    return expr;
}

static bool atom_expr(const Dialect *dialect, const char *text, size_t len,
                      int line, Expr **out, CError *error) {
    const char *canonical = dialect_canonical(dialect, text, len);
    const char *word = canonical ? canonical : text;
    size_t word_len = canonical ? strlen(canonical) : len;

    if (bytes_equal(word, word_len, "אמת")) {
        Expr *expr = make_expr(E_BOOL, line);
        expr->as.boolean = true;
        *out = expr;
        return true;
    }
    if (bytes_equal(word, word_len, "שקר")) {
        Expr *expr = make_expr(E_BOOL, line);
        expr->as.boolean = false;
        *out = expr;
        return true;
    }
    if (bytes_equal(word, word_len, "ריק")) {
        *out = make_expr(E_LIST, line);
        return true;
    }
    int64_t integer;
    if (parse_i64_strict(word, word_len, &integer)) {
        Expr *expr = make_expr(E_INT, line);
        expr->as.integer = integer;
        *out = expr;
        return true;
    }
    if (looks_float(word, word_len)) {
        double real;
        if (parse_f64_strict(word, word_len, &real)) {
            Expr *expr = make_expr(E_FLOAT, line);
            expr->as.real = real;
            *out = expr;
            return true;
        }
    }
    if (word_len == 0) {
        cerror_set(error, line, "אטום ריק");
        return false;
    }
    Expr *expr = make_expr(E_SYM, line);
    expr->as.sym = intern(word, word_len);
    *out = expr;
    return true;
}

/* ------------------------------------------------------------------ */
/* Parser                                                             */
/* ------------------------------------------------------------------ */

typedef struct {
    Token *tokens;
    int count;
    int index;
    const Dialect *dialect;
} Parser;

static bool parser_next(Parser *parser, Token *out) {
    if (parser->index >= parser->count) {
        return false;
    }
    *out = parser->tokens[parser->index++];
    return true;
}

static bool parse_expr(Parser *parser, Expr **out, CError *error);

static bool parse_list(Parser *parser, int open_line, Expr **out,
                       CError *error) {
    Expr **items = NULL;
    int count = 0;
    int capacity = 0;
    for (;;) {
        Token token;
        if (!parser_next(parser, &token)) {
            cerror_set(error, open_line, "סוף קלט לא צפוי: missing ')'");
            return false;
        }
        if (token.kind == T_RPAREN) {
            Expr *expr = make_expr(E_LIST, open_line);
            expr->as.list.items = items;
            expr->as.list.count = count;
            *out = expr;
            return true;
        }
        if (token.kind == T_DOT) {
            if (count == 0) {
                cerror_set(error, token.line,
                           "'.' לא יכול להופיע בראש רשימה");
                return false;
            }
            Expr *tail;
            if (!parse_expr(parser, &tail, error)) {
                return false;
            }
            Token closing;
            if (!parser_next(parser, &closing)) {
                cerror_set(error, open_line,
                           "סוף קלט לא צפוי after dotted tail");
                return false;
            }
            if (closing.kind != T_RPAREN) {
                cerror_set(error, closing.line,
                           "נדרש ')' אחרי הזנב הנקוד");
                return false;
            }
            Expr *expr = make_expr(E_DOTTED, open_line);
            expr->as.list.items = items;
            expr->as.list.count = count;
            expr->as.list.tail = tail;
            *out = expr;
            return true;
        }
        if (count == capacity) {
            capacity = capacity ? capacity * 2 : 4;
            items = xrealloc(items, (size_t)capacity * sizeof *items);
        }
        Expr *item = NULL;
        switch (token.kind) {
        case T_LPAREN:
            if (!parse_list(parser, token.line, &item, error)) {
                return false;
            }
            break;
        case T_QUOTE:
        case T_QUASI:
        case T_COMMA:
        case T_COMMA_AT: {
            Expr *inner;
            if (!parse_expr(parser, &inner, error)) {
                return false;
            }
            ExprKind kind = token.kind == T_QUOTE       ? E_QUOTE
                            : token.kind == T_QUASI     ? E_QUASI
                            : token.kind == T_COMMA     ? E_UNQUOTE
                                                        : E_UNQUOTE_SPLICE;
            item = make_expr(kind, token.line);
            item->as.inner = inner;
            break;
        }
        case T_STRING:
            item = make_expr(E_STR, token.line);
            item->as.str = str_new(token.text, token.len);
            break;
        case T_ATOM:
            if (!atom_expr(parser->dialect, token.text, token.len, token.line,
                           &item, error)) {
                return false;
            }
            break;
        case T_TRUE:
        case T_FALSE:
            item = make_expr(E_BOOL, token.line);
            item->as.boolean = token.kind == T_TRUE;
            break;
        case T_RPAREN:
        case T_DOT:
            /* Already handled above; kept for compiler exhaustiveness. */
            break;
        }
        if (!item) {
            cerror_set(error, token.line, "אטום לא תקין");
            return false;
        }
        items[count++] = item;
    }
}

static bool parse_expr(Parser *parser, Expr **out, CError *error) {
    Token token;
    if (!parser_next(parser, &token)) {
        cerror_set(error, 1, "סוף קלט לא צפוי");
        return false;
    }
    switch (token.kind) {
    case T_LPAREN:
        return parse_list(parser, token.line, out, error);
    case T_RPAREN:
        cerror_set(error, token.line, "')' לא צפוי");
        return false;
    case T_DOT:
        cerror_set(error, token.line, "'.' לא צפוי מחוץ לרשימה");
        return false;
    case T_QUOTE:
    case T_QUASI:
    case T_COMMA:
    case T_COMMA_AT: {
        Expr *inner;
        if (!parse_expr(parser, &inner, error)) {
            return false;
        }
        ExprKind kind = token.kind == T_QUOTE       ? E_QUOTE
                        : token.kind == T_QUASI     ? E_QUASI
                        : token.kind == T_COMMA     ? E_UNQUOTE
                                                    : E_UNQUOTE_SPLICE;
        Expr *expr = make_expr(kind, token.line);
        expr->as.inner = inner;
        *out = expr;
        return true;
    }
    case T_STRING: {
        Expr *expr = make_expr(E_STR, token.line);
        expr->as.str = str_new(token.text, token.len);
        *out = expr;
        return true;
    }
    case T_ATOM:
        return atom_expr(parser->dialect, token.text, token.len, token.line,
                         out, error);
    case T_TRUE:
    case T_FALSE: {
        Expr *expr = make_expr(E_BOOL, token.line);
        expr->as.boolean = token.kind == T_TRUE;
        *out = expr;
        return true;
    }
    }
    cerror_set(error, token.line, "טוקן לא תקין");
    return false;
}

Expr **parse_all(const char *source, size_t len, const Dialect *dialect,
                 int *out_count, CError *error) {
    TokenList tokens;
    if (!tokenize(source, len, &tokens, error)) {
        return NULL;
    }
    Parser parser = {tokens.items, tokens.count, 0, dialect};
    Expr **forms = NULL;
    int count = 0;
    int capacity = 0;
    while (parser.index < parser.count) {
        Expr *form = NULL;
        if (!parse_expr(&parser, &form, error)) {
            return NULL;
        }
        if (count == capacity) {
            capacity = capacity ? capacity * 2 : 8;
            forms = xrealloc(forms, (size_t)capacity * sizeof *forms);
        }
        forms[count++] = form;
    }
    *out_count = count;
    return forms;
}
