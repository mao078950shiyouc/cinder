/* Cinder 的图形浏览器：AppKit 原生窗口、Thraka 会话、场景回放、
 * 脚本按键和 PPM 导出。 */
#define _POSIX_C_SOURCE 200809L

#include "cinder.h"

#include <CoreGraphics/CoreGraphics.h>
#include <CoreFoundation/CoreFoundation.h>
#include <objc/message.h>
#include <objc/runtime.h>

#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#define BROWSER_WIDTH 1020
#define BROWSER_HEIGHT 700

typedef struct {
    Interp *interp;
    Value state;
} Session;

/* ------------------------------------------------------------------ */
/* Objective-C runtime helpers (C, not Objective-C)                   */
/* ------------------------------------------------------------------ */

static id objc_class(const char *name) {
    return (id)objc_getClass(name);
}

static SEL objc_selector(const char *name) {
    return sel_registerName(name);
}

static id send_id(id object, const char *selector) {
    return ((id(*)(id, SEL))objc_msgSend)(object,
                                          objc_selector(selector));
}

static id send_id_id(id object, const char *selector, id argument) {
    return ((id(*)(id, SEL, id))objc_msgSend)(object,
                                              objc_selector(selector),
                                              argument);
}

static void send_void(id object, const char *selector) {
    ((void(*)(id, SEL))objc_msgSend)(object, objc_selector(selector));
}

static void send_void_id(id object, const char *selector, id argument) {
    ((void(*)(id, SEL, id))objc_msgSend)(object,
                                         objc_selector(selector), argument);
}

static void send_void_nil(id object, const char *selector) {
    ((void(*)(id, SEL, id))objc_msgSend)(object,
                                         objc_selector(selector), NULL);
}

static unsigned long long send_u64(id object, const char *selector) {
    return ((unsigned long long(*)(id, SEL))objc_msgSend)(
        object, objc_selector(selector));
}

static bool send_bool(id object, const char *selector) {
    return ((bool(*)(id, SEL))objc_msgSend)(object,
                                            objc_selector(selector));
}

static id nsstring(const char *text) {
    return send_id_id((id)objc_class("NSString"),
                      "stringWithUTF8String:", (id)text);
}

static id nsimage_from_canvas(Canvas *canvas) {
    CGImageRef image = (CGImageRef)canvas_cgimage(canvas);
    if (!image) {
        return NULL;
    }
    id alloc = send_id((id)objc_class("NSImage"), "alloc");
    CGSize size = CGSizeMake((CGFloat)canvas_width(canvas),
                             (CGFloat)canvas_height(canvas));
    id result = ((id(*)(id, SEL, CGImageRef, CGSize))objc_msgSend)(
        alloc, objc_selector("initWithCGImage:size:"), image, size);
    CGImageRelease(image);
    return result;
}

/* ------------------------------------------------------------------ */
/* Session                                                            */
/* ------------------------------------------------------------------ */

static void print_session_error(const CError *error) {
    char *message = cerror_format(error);
    fprintf(stderr, "Θράκα: %s\n", message);
    free(message);
}

static bool session_new(Session *session) {
    session->interp = interp_new();
    CError error;
    cerror_clear(&error);
    size_t ui_len = 0;
    const char *ui = cinder_ui_source(&ui_len);
    interp_load(session->interp, ui, ui_len, &DIALECT_THRAKA, &error);
    if (error.failed) {
        print_session_error(&error);
        return false;
    }
    Value state;
    if (!interp_invoke(session->interp, "αρχικη_κατασταση", NULL, 0, &state,
                       &error)) {
        print_session_error(&error);
        return false;
    }
    session->state = state;
    return true;
}

static void session_load_example(Session *session, int number) {
    CError error;
    cerror_clear(&error);
    Value arguments[2] = {session->state, value_int(number)};
    Value state;
    if (!interp_invoke(session->interp, "φορτωσε", arguments, 2, &state,
                       &error)) {
        print_session_error(&error);
        return;
    }
    session->state = state;
}

static void session_key(Session *session, const char *key) {
    CError error;
    cerror_clear(&error);
    Value arguments[2] = {session->state, value_str(str_from_cstr(key))};
    Value state;
    if (!interp_invoke(session->interp, "χειριστηκε", arguments, 2, &state,
                       &error)) {
        print_session_error(&error);
        return;
    }
    session->state = state;
}

static bool list_nth(Value list, int index, Value *out) {
    Value cursor = list;
    int current = 0;
    while (cursor.kind == V_CONS) {
        if (current == index) {
            *out = cursor.as.cons->car;
            return true;
        }
        cursor = cursor.as.cons->cdr;
        current++;
    }
    return false;
}

static bool session_quit(const Session *session) {
    Value flag;
    if (!list_nth(session->state, 10, &flag)) {
        return false;
    }
    return value_truthy(flag);
}

/* ------------------------------------------------------------------ */
/* Scene replay                                                       */
/* ------------------------------------------------------------------ */

static CanvasColor default_color(void) {
    CanvasColor color = {0.86, 0.82, 0.75};
    return color;
}

static int hex_digit(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

static CanvasColor parse_color(const Str *text) {
    if (!text) {
        return default_color();
    }
    const char *bytes = text->data;
    size_t len = text->len;
    if (len > 0 && bytes[0] == '#') {
        bytes++;
        len--;
    }
    if (len != 6) {
        return default_color();
    }
    int digits[6];
    for (int index = 0; index < 6; index++) {
        digits[index] = hex_digit(bytes[index]);
        if (digits[index] < 0) {
            return default_color();
        }
    }
    CanvasColor color;
    color.r = (digits[0] * 16 + digits[1]) / 255.0;
    color.g = (digits[2] * 16 + digits[3]) / 255.0;
    color.b = (digits[4] * 16 + digits[5]) / 255.0;
    return color;
}

static bool run_is_rtl(const char *text, size_t len) {
    /* The run is homogeneous, so one code point is enough. */
    if (len == 0) {
        return false;
    }
    uint32_t codepoint;
    utf8_decode(text, len, &codepoint);
    return (codepoint >= 0x0590 && codepoint <= 0x08FF) ||
           (codepoint >= 0xFB1D && codepoint <= 0xFDFF) ||
           (codepoint >= 0xFE70 && codepoint <= 0xFEFF);
}

static void draw_directional(Canvas *canvas, const SceneOp *op) {
    if (!op->text || op->text->len == 0) {
        return;
    }
    const char *text = op->text->data;
    size_t len = op->text->len;
    CanvasColor color = parse_color(op->color);
    double cursor = op->x;
    size_t offset = 0;
    while (offset < len) {
        uint32_t codepoint;
        size_t used = utf8_decode(text + offset, len - offset, &codepoint);
        if (used == 0) {
            break;
        }
        bool rtl = (codepoint >= 0x0590 && codepoint <= 0x08FF) ||
                   (codepoint >= 0xFB1D && codepoint <= 0xFDFF) ||
                   (codepoint >= 0xFE70 && codepoint <= 0xFEFF);
        size_t start = offset;
        offset += used;
        while (offset < len) {
            size_t next_used =
                utf8_decode(text + offset, len - offset, &codepoint);
            if (next_used == 0) {
                break;
            }
            bool next_rtl = (codepoint >= 0x0590 && codepoint <= 0x08FF) ||
                            (codepoint >= 0xFB1D && codepoint <= 0xFDFF) ||
                            (codepoint >= 0xFE70 && codepoint <= 0xFEFF);
            if (next_rtl != rtl) {
                break;
            }
            offset += next_used;
        }
        (void)run_is_rtl;
        double remaining = op->fit >= 0.0 ? op->fit - (cursor - op->x)
                                          : -1.0;
        if (op->fit >= 0.0 && remaining <= 0.0) {
            break;
        }
        if (op->bold) {
            canvas_text_bold(canvas, cursor, op->y, op->size, color,
                             text + start, offset - start);
        } else if (op->fit >= 0.0) {
            canvas_text_fit(canvas, cursor, op->y, op->size, color,
                            text + start, offset - start, remaining);
        } else {
            canvas_text(canvas, cursor, op->y, op->size, color,
                        text + start, offset - start);
        }
        cursor += canvas_text_width(canvas, op->size, text + start,
                                    offset - start);
    }
}

static void replay(Canvas *canvas, const Scene *scene) {
    for (int index = 0; index < scene->count; index++) {
        const SceneOp *op = &scene->items[index];
        switch (op->kind) {
        case OP_CLEAR:
            canvas_fill(canvas, 0, 0, (double)canvas_width(canvas),
                        (double)canvas_height(canvas),
                        parse_color(op->color));
            break;
        case OP_RECT:
            canvas_rounded(canvas, op->x, op->y, op->w, op->h, op->radius,
                           op->fill != NULL, parse_color(op->fill),
                           op->border != NULL, parse_color(op->border));
            break;
        case OP_LINE:
            canvas_line(canvas, op->x, op->y, op->x2, op->y2,
                        parse_color(op->color));
            break;
        case OP_TEXT:
            draw_directional(canvas, op);
            break;
        }
    }
}

static void session_draw(Session *session, Canvas *canvas) {
    interp_clear_scene(session->interp);
    CError error;
    cerror_clear(&error);
    Value arguments[1] = {session->state};
    Value ignored;
    if (!interp_invoke(session->interp, "σχεδιασε", arguments, 1, &ignored,
                       &error)) {
        print_session_error(&error);
    }
    replay(canvas, &session->interp->scene);
}

/* ------------------------------------------------------------------ */
/* Scripted keys                                                      */
/* ------------------------------------------------------------------ */

static char *unescape_keys(const char *script) {
    Buf out;
    buf_init(&out);
    size_t index = 0;
    size_t len = strlen(script);
    while (index < len) {
        char ch = script[index++];
        if (ch != '\\') {
            buf_append_char(&out, ch);
            continue;
        }
        if (index >= len) {
            break;
        }
        char escaped = script[index++];
        switch (escaped) {
        case 'n':
            buf_append_char(&out, '\n');
            break;
        case 'b':
            buf_append_char(&out, '\b');
            break;
        case 't':
            buf_append_char(&out, '\t');
            break;
        case 'e':
            buf_append_char(&out, '\x1b');
            break;
        case 'u': {
            char code[16];
            int count = 0;
            bool braced = index < len && script[index] == '{';
            if (braced) {
                index++;
            }
            int limit = braced ? 15 : 4;
            while (index < len && count < limit) {
                char next = script[index];
                if (braced && next == '}') {
                    index++;
                    break;
                }
                code[count++] = next;
                index++;
            }
            code[count] = '\0';
            unsigned long value = strtoul(code, NULL, 16);
            if (value <= 0x10FFFF) {
                buf_append_utf8(&out, (uint32_t)value);
            }
            break;
        }
        default:
            buf_append_char(&out, escaped);
            break;
        }
    }
    return buf_take(&out);
}

static void feed_keys(Session *session, const char *script) {
    char *text = unescape_keys(script);
    size_t len = strlen(text);
    size_t offset = 0;
    while (offset < len) {
        uint32_t codepoint;
        size_t used = utf8_decode(text + offset, len - offset, &codepoint);
        if (used == 0) {
            break;
        }
        char name[5] = {0};
        if (codepoint == '\n') {
            session_key(session, "Enter");
        } else if (codepoint == '\b') {
            session_key(session, "Backspace");
        } else if (codepoint == 0x1B) {
            session_key(session, "Escape");
        } else if (codepoint == '\t') {
            session_key(session, "Tab");
        } else {
            memcpy(name, text + offset, used);
            name[used] = '\0';
            session_key(session, name);
        }
        offset += used;
        if (session_quit(session)) {
            break;
        }
    }
    free(text);
}

/* ------------------------------------------------------------------ */
/* Native window                                                      */
/* ------------------------------------------------------------------ */

static char *decode_key_event(id event) {
    unsigned long long code = send_u64(event, "keyCode");
    if (code == 36 || code == 76) {
        return xstrndup("Enter", 5);
    }
    if (code == 51 || code == 117) {
        return xstrndup("Backspace", 9);
    }
    if (code == 53) {
        return xstrndup("Escape", 6);
    }
    if (code == 48) {
        return xstrndup("Tab", 3);
    }
    unsigned long long flags = send_u64(event, "modifierFlags");
    bool command = (flags & (1ULL << 20)) != 0;
    if (command && code == 12) { /* Cmd+Q */
        return xstrndup("Quit", 4);
    }
    id characters = send_id(event, "characters");
    if (!characters) {
        return NULL;
    }
    const char *utf8 =
        ((const char *(*)(id, SEL))objc_msgSend)(characters,
                                                 objc_selector("UTF8String"));
    if (!utf8) {
        return NULL;
    }
    if (command && strcasecmp(utf8, "q") == 0) {
        return xstrndup("Quit", 4);
    }
    size_t len = strlen(utf8);
    uint32_t codepoint;
    size_t used = utf8_decode(utf8, len, &codepoint);
    if (used == 0 || used != len) {
        return NULL;
    }
    return xstrndup(utf8, len);
}

static int run_window(Session *session) {
    Canvas *canvas = canvas_new(BROWSER_WIDTH, BROWSER_HEIGHT);
    if (!canvas) {
        fprintf(stderr, "browser: cannot create framebuffer\n");
        return 1;
    }
    session_draw(session, canvas);
    if (session_quit(session)) {
        canvas_free(canvas);
        return 0;
    }

    id app = send_id((id)objc_class("NSApplication"),
                     "sharedApplication");
    ((void(*)(id, SEL, long))objc_msgSend)(
        app, objc_selector("setActivationPolicy:"), 0);

    CGRect rect = CGRectMake(80.0, 80.0, BROWSER_WIDTH, BROWSER_HEIGHT);
    id window_alloc = send_id((id)objc_class("NSWindow"), "alloc");
    id window = ((id(*)(id, SEL, CGRect, unsigned long, unsigned long,
                        bool))objc_msgSend)(
        window_alloc,
        objc_selector("initWithContentRect:styleMask:backing:defer:"), rect,
        7, 2, false);
    send_void_id(window, "setTitle:", nsstring("Cinder Cell — Θράκα"));

    id image_view_alloc = send_id((id)objc_class("NSImageView"), "alloc");
    id image_view = ((id(*)(id, SEL, CGRect))objc_msgSend)(
        image_view_alloc, objc_selector("initWithFrame:"), rect);
    send_void_id(window, "setContentView:", image_view);
    send_void_nil(window, "makeKeyAndOrderFront:");
    ((void(*)(id, SEL, bool))objc_msgSend)(
        app, objc_selector("activateIgnoringOtherApps:"), true);

    id image = nsimage_from_canvas(canvas);
    if (image) {
        send_void_id(image_view, "setImage:", image);
    }

    bool running = true;
    while (running) {
        id pool = send_id(send_id((id)objc_class("NSAutoreleasePool"),
                                  "alloc"),
                          "init");
        id date = send_id((id)objc_class("NSDate"), "distantPast");
        id event = ((id(*)(id, SEL, unsigned long long, id, id, bool))
                        objc_msgSend)(
            app,
            objc_selector(
                "nextEventMatchingMask:untilDate:inMode:dequeue:"),
            ULLONG_MAX, date, (id)kCFRunLoopDefaultMode, true);
        if (!event) {
            usleep(6000);
        } else {
            unsigned long long type = send_u64(event, "type");
            if (type == 10) {
                char *key = decode_key_event(event);
                if (key) {
                    session_key(session, key);
                    free(key);
                    if (session_quit(session)) {
                        running = false;
                    } else {
                        session_draw(session, canvas);
                        id next = nsimage_from_canvas(canvas);
                        if (next) {
                            send_void_id(image_view, "setImage:", next);
                            if (image) {
                                send_void(image, "release");
                            }
                            image = next;
                        }
                        send_void(window, "displayIfNeeded");
                    }
                }
            } else {
                send_void_id(app, "sendEvent:", event);
            }
            if (!send_bool(window, "isVisible")) {
                running = false;
            }
        }
        send_void(pool, "drain");
    }
    if (image) {
        send_void(image, "release");
    }
    canvas_free(canvas);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Command                                                            */
/* ------------------------------------------------------------------ */

static void browser_usage(void) {
    printf("usage: cinder-browser [--width N --height N]\n");
    printf("       cinder-browser --out frame.ppm [--width N --height N] "
           "[--example N] [--keys TEXT]\n");
}

int browser_command(char **args, int count) {
    const char *out = NULL;
    int width = BROWSER_WIDTH;
    int height = BROWSER_HEIGHT;
    bool has_example = false;
    int example = 0;
    const char *keys = NULL;

    for (int index = 0; index < count; index++) {
        const char *argument = args[index];
        if (strcmp(argument, "--out") == 0 ||
            strcmp(argument, "-o") == 0) {
            if (++index >= count) {
                fprintf(stderr, "browser: --out needs a path\n");
                return 2;
            }
            out = args[index];
        } else if (strcmp(argument, "--width") == 0) {
            if (++index >= count) {
                continue;
            }
            char *end = NULL;
            long value = strtol(args[index], &end, 10);
            if (end && *end == '\0' && value > 0) {
                width = (int)value;
            }
        } else if (strcmp(argument, "--height") == 0) {
            if (++index >= count) {
                continue;
            }
            char *end = NULL;
            long value = strtol(args[index], &end, 10);
            if (end && *end == '\0' && value > 0) {
                height = (int)value;
            }
        } else if (strcmp(argument, "--keys") == 0 ||
                   strcmp(argument, "-k") == 0) {
            if (++index >= count) {
                fprintf(stderr, "browser: --keys needs a string\n");
                return 2;
            }
            keys = args[index];
        } else if (strcmp(argument, "--example") == 0 ||
                   strcmp(argument, "-e") == 0) {
            if (++index >= count) {
                continue;
            }
            char *end = NULL;
            long value = strtol(args[index], &end, 10);
            if (end && *end == '\0') {
                has_example = true;
                example = (int)value;
            }
        } else if (strcmp(argument, "--help") == 0 ||
                   strcmp(argument, "-h") == 0) {
            browser_usage();
            return 0;
        } else {
            fprintf(stderr, "browser: unknown option %s\n", argument);
            return 2;
        }
    }

    Session session;
    if (!session_new(&session)) {
        return 1;
    }
    if (has_example) {
        session_load_example(&session, example);
    }

    if (out) {
        if (keys) {
            feed_keys(&session, keys);
        }
        Canvas *canvas = canvas_new(BROWSER_WIDTH, BROWSER_HEIGHT);
        if (!canvas) {
            fprintf(stderr, "browser: cannot create framebuffer\n");
            return 1;
        }
        session_draw(&session, canvas);
        int out_width = width > 320 ? width : 320;
        int out_height = height > 240 ? height : 240;
        char *error = canvas_write_ppm(canvas, out, out_width, out_height);
        canvas_free(canvas);
        if (error) {
            fprintf(stderr, "browser: %s\n", error);
            free(error);
            return 1;
        }
        printf("wrote %s (%dx%d)\n", out, out_width, out_height);
        return 0;
    }
    return run_window(&session);
}
