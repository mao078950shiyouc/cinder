/* Utilities: diagnostics, buffers, UTF-8, strings, symbols, file I/O. */
#include "cinder.h"

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Allocation                                                         */
/* ------------------------------------------------------------------ */

static void out_of_memory(void) {
    fputs("Cinder: out of memory\n", stderr);
    exit(1);
}

void *xmalloc(size_t size) {
    void *pointer = malloc(size ? size : 1);
    if (!pointer) {
        out_of_memory();
    }
    return pointer;
}

void *xrealloc(void *pointer, size_t size) {
    void *next = realloc(pointer, size ? size : 1);
    if (!next) {
        out_of_memory();
    }
    return next;
}

char *xstrndup(const char *text, size_t len) {
    char *copy = xmalloc(len + 1);
    if (len) {
        memcpy(copy, text, len);
    }
    copy[len] = '\0';
    return copy;
}

/* ------------------------------------------------------------------ */
/* Errors                                                             */
/* ------------------------------------------------------------------ */

void cerror_clear(CError *error) {
    error->failed = false;
    error->line = 0;
    error->message = NULL;
}

static void cerror_vset(CError *error, int line, const char *format,
                        va_list arguments) {
    if (error->failed) {
        return; /* keep the first, root-cause diagnostic */
    }
    va_list copy;
    va_copy(copy, arguments);
    int needed = vsnprintf(NULL, 0, format, copy);
    va_end(copy);
    if (needed < 0) {
        needed = 0;
    }
    char *message = xmalloc((size_t)needed + 1);
    vsnprintf(message, (size_t)needed + 1, format, arguments);
    error->failed = true;
    error->line = line;
    error->message = message;
}

void cerror_set(CError *error, int line, const char *format, ...) {
    va_list arguments;
    va_start(arguments, format);
    cerror_vset(error, line, format, arguments);
    va_end(arguments);
}

void cerror_set_bare(CError *error, const char *format, ...) {
    va_list arguments;
    va_start(arguments, format);
    cerror_vset(error, 0, format, arguments);
    va_end(arguments);
}

char *cerror_format(const CError *error) {
    Buf buffer;
    buf_init(&buffer);
    if (error->line > 0) {
        buf_append_cstr(&buffer, "Cinder error [line ");
        char digits[32];
        snprintf(digits, sizeof digits, "%d", error->line);
        buf_append_cstr(&buffer, digits);
        buf_append_cstr(&buffer, "]: ");
    } else {
        buf_append_cstr(&buffer, "Cinder error: ");
    }
    if (error->message) {
        buf_append_cstr(&buffer, error->message);
    } else {
        buf_append_cstr(&buffer, "unknown error");
    }
    return buf_take(&buffer);
}

/* ------------------------------------------------------------------ */
/* Buffer                                                             */
/* ------------------------------------------------------------------ */

void buf_init(Buf *buf) {
    buf->data = NULL;
    buf->len = 0;
    buf->cap = 0;
}

void buf_free(Buf *buf) {
    free(buf->data);
    buf_init(buf);
}

void buf_reserve(Buf *buf, size_t extra) {
    if (extra > SIZE_MAX - buf->len - 1) {
        out_of_memory();
    }
    size_t needed = buf->len + extra + 1;
    if (needed <= buf->cap) {
        return;
    }
    size_t cap = buf->cap ? buf->cap : 64;
    while (cap < needed) {
        if (cap > SIZE_MAX / 2) {
            cap = needed;
            break;
        }
        cap *= 2;
    }
    buf->data = xrealloc(buf->data, cap);
    buf->cap = cap;
}

void buf_append(Buf *buf, const void *data, size_t len) {
    if (len == 0) {
        return;
    }
    buf_reserve(buf, len);
    memcpy(buf->data + buf->len, data, len);
    buf->len += len;
    buf->data[buf->len] = '\0';
}

void buf_append_cstr(Buf *buf, const char *text) {
    buf_append(buf, text, strlen(text));
}

void buf_append_char(Buf *buf, char ch) {
    buf_append(buf, &ch, 1);
}

void buf_append_utf8(Buf *buf, uint32_t codepoint) {
    char encoded[4];
    size_t length = utf8_encode(codepoint, encoded);
    buf_append(buf, encoded, length);
}

char *buf_take(Buf *buf) {
    if (!buf->data) {
        buf->data = xmalloc(1);
        buf->data[0] = '\0';
        buf->cap = 1;
    }
    char *data = buf->data;
    buf_init(buf);
    return data;
}

void buf_reset(Buf *buf) {
    buf->len = 0;
    if (buf->data) {
        buf->data[0] = '\0';
    }
}

/* ------------------------------------------------------------------ */
/* UTF-8                                                              */
/* ------------------------------------------------------------------ */

size_t utf8_decode(const char *text, size_t len, uint32_t *out) {
    if (len == 0) {
        *out = 0xFFFD;
        return 0;
    }
    const unsigned char *bytes = (const unsigned char *)text;
    unsigned char first = bytes[0];
    if (first < 0x80) {
        *out = first;
        return 1;
    }
    int needed;
    uint32_t codepoint;
    if ((first & 0xE0) == 0xC0) {
        needed = 2;
        codepoint = first & 0x1F;
    } else if ((first & 0xF0) == 0xE0) {
        needed = 3;
        codepoint = first & 0x0F;
    } else if ((first & 0xF8) == 0xF0) {
        needed = 4;
        codepoint = first & 0x07;
    } else {
        *out = 0xFFFD;
        return 1;
    }
    if ((size_t)needed > len) {
        *out = 0xFFFD;
        return 1;
    }
    for (int index = 1; index < needed; index++) {
        if ((bytes[index] & 0xC0) != 0x80) {
            *out = 0xFFFD;
            return 1;
        }
        codepoint = (codepoint << 6) | (bytes[index] & 0x3F);
    }
    bool overlong = (needed == 2 && codepoint < 0x80) ||
                    (needed == 3 && codepoint < 0x800) ||
                    (needed == 4 && codepoint < 0x10000);
    if (overlong || codepoint > 0x10FFFF ||
        (codepoint >= 0xD800 && codepoint <= 0xDFFF)) {
        *out = 0xFFFD;
        return (size_t)needed;
    }
    *out = codepoint;
    return (size_t)needed;
}

size_t utf8_encode(uint32_t codepoint, char out[4]) {
    if (codepoint <= 0x7F) {
        out[0] = (char)codepoint;
        return 1;
    }
    if (codepoint <= 0x7FF) {
        out[0] = (char)(0xC0 | (codepoint >> 6));
        out[1] = (char)(0x80 | (codepoint & 0x3F));
        return 2;
    }
    if (codepoint <= 0xFFFF) {
        out[0] = (char)(0xE0 | (codepoint >> 12));
        out[1] = (char)(0x80 | ((codepoint >> 6) & 0x3F));
        out[2] = (char)(0x80 | (codepoint & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (codepoint >> 18));
    out[1] = (char)(0x80 | ((codepoint >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((codepoint >> 6) & 0x3F));
    out[3] = (char)(0x80 | (codepoint & 0x3F));
    return 4;
}

size_t utf8_count(const char *text, size_t len) {
    size_t count = 0;
    size_t offset = 0;
    while (offset < len) {
        uint32_t codepoint;
        size_t used = utf8_decode(text + offset, len - offset, &codepoint);
        (void)codepoint;
        if (used == 0) {
            break;
        }
        offset += used;
        count++;
    }
    return count;
}

size_t utf8_byte_index(const char *text, size_t len, size_t cp_index) {
    size_t count = 0;
    size_t offset = 0;
    while (offset < len && count < cp_index) {
        uint32_t codepoint;
        size_t used = utf8_decode(text + offset, len - offset, &codepoint);
        (void)codepoint;
        if (used == 0) {
            break;
        }
        offset += used;
        count++;
    }
    return offset;
}

bool utf8_valid(const char *text, size_t len) {
    size_t offset = 0;
    while (offset < len) {
        uint32_t codepoint;
        size_t used = utf8_decode(text + offset, len - offset, &codepoint);
        if (used == 0 || codepoint == 0xFFFD) {
            /* A literal U+FFFD is valid UTF-8 but our decoder also uses it
             * for malformed input.  Check the bytes to distinguish. */
            if (used == 3 && (unsigned char)text[offset] == 0xEF &&
                (unsigned char)text[offset + 1] == 0xBF &&
                (unsigned char)text[offset + 2] == 0xBD) {
                offset += used;
                continue;
            }
            return false;
        }
        offset += used;
    }
    return true;
}

bool cp_is_space(uint32_t codepoint) {
    if (codepoint == ' ' || codepoint == '\t' || codepoint == '\n' ||
        codepoint == '\r' || codepoint == '\v' || codepoint == '\f') {
        return true;
    }
    return codepoint == 0x0085 || codepoint == 0x00A0 ||
           codepoint == 0x1680 ||
           (codepoint >= 0x2000 && codepoint <= 0x200A) ||
           codepoint == 0x2028 || codepoint == 0x2029 ||
           codepoint == 0x202F || codepoint == 0x205F ||
           codepoint == 0x3000;
}

uint32_t cp_fold_greek(uint32_t codepoint) {
    switch (codepoint) {
    case 0x03C2: /* ς */
        return 0x03C3;
    case 0x03AC: /* ά */
    case 0x0386: /* Ά */
        return 0x03B1;
    case 0x03AD: /* έ */
    case 0x0388: /* Έ */
        return 0x03B5;
    case 0x03AE: /* ή */
    case 0x0389: /* Ή */
        return 0x03B7;
    case 0x03AF: /* ί */
    case 0x038A: /* Ί */
    case 0x03CA: /* ϊ */
    case 0x0390: /* ΐ */
        return 0x03B9;
    case 0x03CC: /* ό */
    case 0x038C: /* Ό */
        return 0x03BF;
    case 0x03CD: /* ύ */
    case 0x038E: /* Ύ */
    case 0x03CB: /* ϋ */
    case 0x03B0: /* ΰ */
        return 0x03C5;
    case 0x03CE: /* ώ */
    case 0x038F: /* Ώ */
        return 0x03C9;
    default:
        return codepoint;
    }
}

uint32_t cp_lower(uint32_t codepoint) {
    if (codepoint >= 'A' && codepoint <= 'Z') {
        return codepoint + ('a' - 'A');
    }
    if (codepoint >= 0x00C0 && codepoint <= 0x00D6) {
        return codepoint + 0x20;
    }
    if (codepoint >= 0x00D8 && codepoint <= 0x00DE) {
        return codepoint + 0x20;
    }
    if (codepoint >= 0x0391 && codepoint <= 0x03A1) {
        return codepoint + 0x20;
    }
    if (codepoint >= 0x0410 && codepoint <= 0x042F) {
        return codepoint + 0x20;
    }
    if (codepoint >= 0x0400 && codepoint <= 0x040F) {
        return codepoint + 0x50;
    }
    if (codepoint >= 0x03A3 && codepoint <= 0x03AB) {
        return codepoint + 0x20;
    }
    switch (codepoint) {
    case 0x0386:
        return 0x03AC;
    case 0x0388:
        return 0x03AD;
    case 0x0389:
        return 0x03AE;
    case 0x038A:
        return 0x03AF;
    case 0x038C:
        return 0x03CC;
    case 0x038E:
        return 0x03CD;
    case 0x038F:
        return 0x03CE;
    default:
        return codepoint;
    }
}

char *utf8_lower_fold(const char *text, size_t len) {
    Buf buffer;
    buf_init(&buffer);
    size_t offset = 0;
    while (offset < len) {
        uint32_t codepoint;
        size_t used = utf8_decode(text + offset, len - offset, &codepoint);
        if (used == 0) {
            break;
        }
        codepoint = cp_lower(codepoint);
        if (codepoint == 0x0130) { /* İ -> i + combining dot */
            buf_append_char(&buffer, 'i');
            buf_append_utf8(&buffer, 0x0307);
        } else if (codepoint == 0x1E9E) { /* ẞ -> ß */
            buf_append_utf8(&buffer, 0x00DF);
        } else {
            buf_append_utf8(&buffer, cp_fold_greek(codepoint));
        }
        offset += used;
    }
    return buf_take(&buffer);
}

/* ------------------------------------------------------------------ */
/* Strings                                                            */
/* ------------------------------------------------------------------ */

Str *str_new(const char *data, size_t len) {
    Str *string = xmalloc(sizeof *string);
    string->data = xstrndup(data ? data : "", len);
    string->len = len;
    return string;
}

Str *str_from_cstr(const char *text) {
    return str_new(text, strlen(text));
}

char *str_cstr(const Str *string) {
    return xstrndup(string->data, string->len);
}

/* ------------------------------------------------------------------ */
/* Symbols                                                            */
/* ------------------------------------------------------------------ */

#define SYMBOL_BUCKETS 509

static Sym *symbol_table[SYMBOL_BUCKETS];
static size_t symbol_count;

static uint64_t hash_bytes(const char *text, size_t len) {
    uint64_t hash = 1469598103934665603ull;
    for (size_t index = 0; index < len; index++) {
        hash ^= (unsigned char)text[index];
        hash *= 1099511628211ull;
    }
    return hash;
}

Sym *intern(const char *data, size_t len) {
    uint64_t hash = hash_bytes(data, len);
    size_t bucket = (size_t)(hash % SYMBOL_BUCKETS);
    for (Sym *symbol = symbol_table[bucket]; symbol; symbol = symbol->next) {
        if (symbol->hash == hash && symbol->len == len &&
            memcmp(symbol->name, data, len) == 0) {
            return symbol;
        }
    }
    Sym *symbol = xmalloc(sizeof *symbol);
    symbol->name = xstrndup(data, len);
    symbol->len = len;
    symbol->hash = hash;
    symbol->next = symbol_table[bucket];
    symbol_table[bucket] = symbol;
    symbol_count++;
    return symbol;
}

Sym *intern_cstr(const char *text) {
    return intern(text, strlen(text));
}

const char *sym_cstr(Sym *symbol) {
    return symbol->name;
}

size_t symbol_interned_count(void) {
    return symbol_count;
}

/* ------------------------------------------------------------------ */
/* File I/O                                                           */
/* ------------------------------------------------------------------ */

bool read_source_file(const char *path, Buf *out, CError *error) {
    FILE *file = fopen(path, "rb");
    if (!file) {
        cerror_set_bare(error, "cannot read file '%s': %s", path,
                        strerror(errno));
        return false;
    }
    char chunk[8192];
    size_t read;
    while ((read = fread(chunk, 1, sizeof chunk, file)) > 0) {
        if (out->len + read > CINDER_MAX_SOURCE) {
            fclose(file);
            cerror_set_bare(error, "file '%s' is too large", path);
            return false;
        }
        buf_append(out, chunk, read);
    }
    if (ferror(file)) {
        fclose(file);
        cerror_set_bare(error, "cannot read file '%s': %s", path,
                        strerror(errno));
        return false;
    }
    fclose(file);
    return true;
}

bool write_source_file(const char *path, const char *data, size_t len,
                       CError *error) {
    FILE *file = fopen(path, "wb");
    if (!file) {
        cerror_set_bare(error, "cannot write file '%s': %s", path,
                        strerror(errno));
        return false;
    }
    if (len && fwrite(data, 1, len, file) != len) {
        fclose(file);
        cerror_set_bare(error, "cannot write file '%s': %s", path,
                        strerror(errno));
        return false;
    }
    if (fclose(file) != 0) {
        cerror_set_bare(error, "cannot write file '%s': %s", path,
                        strerror(errno));
        return false;
    }
    return true;
}
