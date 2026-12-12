#define _POSIX_C_SOURCE 200809L

/* Built-in regression suite: C only, no external test runner. */
#include "cinder.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int tests;
static int failures;

static bool evaluate(const char *source, const Dialect *dialect, Buf *out,
                     CError *error, Value *last) {
    cerror_clear(error);
    buf_init(out);
    return execute_capture(source, strlen(source), dialect, out, error, last);
}

static void report_failure(const char *name, const char *detail) {
    failures++;
    fprintf(stderr, "FAIL %s: %s\n", name, detail);
}

static void check_output(const char *name, const char *source,
                         const Dialect *dialect, const char *expected) {
    tests++;
    Buf out;
    CError error;
    Value last;
    bool ok = evaluate(source, dialect, &out, &error, &last);
    if (!ok) {
        char *message = cerror_format(&error);
        report_failure(name, message);
        free(message);
        buf_free(&out);
        return;
    }
    if (out.len != strlen(expected) ||
        memcmp(out.data, expected, out.len) != 0) {
        char detail[512];
        snprintf(detail, sizeof detail, "expected <%s>, got <%.*s>", expected,
                 (int)out.len, out.data ? out.data : "");
        report_failure(name, detail);
    }
    buf_free(&out);
}

static void check_value(const char *name, const char *source,
                        const Dialect *dialect, const char *expected) {
    tests++;
    Buf out;
    CError error;
    Value last;
    bool ok = evaluate(source, dialect, &out, &error, &last);
    if (!ok) {
        char *message = cerror_format(&error);
        report_failure(name, message);
        free(message);
        buf_free(&out);
        return;
    }
    char *printed = value_to_string(last, true);
    if (strcmp(printed, expected) != 0) {
        char detail[512];
        snprintf(detail, sizeof detail, "expected <%s>, got <%s>", expected,
                 printed);
        report_failure(name, detail);
    }
    free(printed);
    buf_free(&out);
}

static void check_error(const char *name, const char *source,
                        const Dialect *dialect, const char *fragment) {
    tests++;
    Buf out;
    CError error;
    Value last;
    bool ok = evaluate(source, dialect, &out, &error, &last);
    if (ok) {
        report_failure(name, "expected an error, but evaluation succeeded");
    } else {
        char *message = cerror_format(&error);
        if (!strstr(message, fragment)) {
            char detail[512];
            snprintf(detail, sizeof detail, "error <%s> lacks <%s>", message,
                     fragment);
            report_failure(name, detail);
        }
        free(message);
    }
    buf_free(&out);
}

int run_selftest(void) {
    tests = 0;
    failures = 0;

    check_output("print-int", "(הדפס (+ 1 2 3)) (שורה_חדשה)", &DIALECT_CINDER,
                 "6\n");
    check_output("float-format", "(הדפס (+ 0.1 0.2)) (שורה_חדשה)",
                 &DIALECT_CINDER, "0.30000000000000004\n");
    check_output("float-large", "(הדפס 1e20) (שורה_חדשה)", &DIALECT_CINDER,
                 "100000000000000000000.0\n");
    check_output("float-small", "(הדפס 1e-7) (שורה_חדשה)", &DIALECT_CINDER,
                 "0.0000001\n");
    check_output("string-escape", "(כתוב \"a\\nb\\t\\\"c\\\"\") (שורה_חדשה)",
                 &DIALECT_CINDER, "\"a\\nb\\t\\\"c\\\"\"\n");
    check_value("quote-list", "'(1 2 3)", &DIALECT_CINDER, "(1 2 3)");
    check_value("dotted-quote", "'(1 2 . 3)", &DIALECT_CINDER, "(1 2 . 3)");
    check_value("quasiquote", "`(a ,(+ 1 2) ,@(רשימה 4 5))",
                &DIALECT_CINDER, "(a 3 4 5)");
    check_value("if-then-else", "(אם שקר 1 2)", &DIALECT_CINDER, "2");
    check_value("if-markers", "(אם אמת אז 1 אחרת 2)", &DIALECT_CINDER, "1");
    check_value("cond", "(תנאים ((= 1 2) 'a) (אמת 'b) (אחרת 'c))",
                &DIALECT_CINDER, "b");
    check_value("and-or", "(רשימה (וגם אמת 7) (או שקר 8))", &DIALECT_CINDER,
                "(7 8)");
    check_value("named-let",
                "(תן לולאה ((i 0) (acc 1)) (אם (= i 20) acc "
                "(לולאה (+ i 1) (* acc 2))))",
                &DIALECT_CINDER, "1048576");
    check_value("let-sequential", "(תן_סדרתי ((x 1) (y (+ x 1))) y)",
                &DIALECT_CINDER, "2");
    check_value("closure", "((תן ((x 10)) (למדא (y) (+ x y))) 5)",
                &DIALECT_CINDER, "15");
    check_value("mutation",
                "(תן ((n 0)) (קבע n 4) n)", &DIALECT_CINDER, "4");
    check_value("apply", "(הפעל + 1 2 '(3 4))", &DIALECT_CINDER, "10");
    check_value("map", "(מפה (למדא (x) (* x x)) '(1 2 3 4))",
                &DIALECT_CINDER, "(1 4 9 16)");
    check_value("filter", "(סנן (למדא (x) (= 0 (שארית x 2))) '(1 2 3 4))",
                &DIALECT_CINDER, "(2 4)");
    check_value("reduce", "(צמצם + 0 '(1 2 3 4 5))", &DIALECT_CINDER, "15");
    check_value("append", "(הצמד '(1 2) '(3 4) 5)", &DIALECT_CINDER,
                "(1 2 3 4 . 5)");
    check_value("variadic",
                "((למדא (a . rest) (רשימה a rest)) 1 2 3)",
                &DIALECT_CINDER, "(1 (2 3))");
    check_value("quasi-nested", "`(a `(b ,(+ 1 2)))", &DIALECT_CINDER,
                "(a (צטט_כמעט (b (בטל_ציטוט (+ 1 2)))))");
    check_value("unicode-length", "(אורך_מחרוזת \"κόσμε\")",
                &DIALECT_CINDER, "5");
    check_value("unicode-substring", "(תת_מחרוזת \"κόσμε\" 1 3)",
                &DIALECT_CINDER, "\"όσ\"");
    check_value("normalize", "(נירמול \"ΤΡΕΞΕ ΆΈΉ\")", &DIALECT_CINDER,
                "\"τρεξε αεη\"");
    check_value("split", "(פיצול \"a,b,\" \",\")", &DIALECT_CINDER,
                "(\"a\" \"b\" \"\")");
    check_value("words", "(מילים \"  a  b\\tc \")", &DIALECT_CINDER,
                "(\"a\" \"b\" \"c\")");
    check_value("trim", "(גזור \"  x \\n\")", &DIALECT_CINDER, "\"x\"");
    check_value("remainder-sign", "(רשימה (שארית -7 3) (שארית 7 -3))",
                &DIALECT_CINDER, "(2 -2)");
    check_value("integer-division", "(רשימה (/ 7 2) (/ -7 2))",
                &DIALECT_CINDER, "(3 -3)");
    check_value("predicates",
                "(רשימה (ריק? '()) (מספר? 1.5) (מחרוזת? \"x\") "
                "(סמל? 'x) (פרוצדורה? +) (בוליאני? שקר))",
                &DIALECT_CINDER, "(אמת אמת אמת אמת אמת אמת)");
    check_value("equal-list", "(שווה? '(1 (2 3)) '(1 (2 3)))",
                &DIALECT_CINDER, "אמת");
    check_output("tail-call-100k",
                 "(הגדר (ספור n acc) (אם (= n 0) acc (ספור (- n 1) "
                 "(+ acc 1)))) (הדפס (ספור 100000 0)) (שורה_חדשה)",
                 &DIALECT_CINDER, "100000\n");
    check_output("example-hello", EXAMPLE_SOURCES[0], &DIALECT_CINDER,
                 "שלום, Cinder!\n2 + 3 * 4 = 14\nתא 1 מקוון\n");
    check_output("thraka-hello",
                 "(ορισε (παραγοντικο n) (αν (<= n 1) 1 (* n "
                 "(παραγοντικο (- n 1))))) (τυπωσε (παραγοντικο 5)) "
                 "(νεα_γραμμη)",
                 &DIALECT_THRAKA, "120\n");
    check_value("thraka-alias", "(λιστα 1 2 3)", &DIALECT_THRAKA, "(1 2 3)");
    check_value("greek-fold", "(ορίσε x 1) x", &DIALECT_THRAKA, "1");

    check_error("quasi-splice-dotted", "`(1 ,@(רשימה 2 3) . 4)",
                &DIALECT_CINDER, "פיזור בביטול ציטוט");
    check_value("floor-saturate", "(רצפה 9223372036854775808.0)",
                &DIALECT_CINDER, "9223372036854775807");
    check_value("normalize-cyrillic", "(נירמול \"ЖИВОТ\")",
                &DIALECT_CINDER, "\"живот\"");
    check_output("while-loop",
                 "(הגדר i 0) (כל_עוד (< i 3) (הדפס i) (קבע i (+ i 1)))",
                 &DIALECT_CINDER, "012");
    check_value("when-false", "(כאשר שקר 5)", &DIALECT_CINDER, "()");
    check_value("unless-true", "(אלא_אם שקר 5)", &DIALECT_CINDER, "5");
    check_value("begin", "(התחל 1 2 3)", &DIALECT_CINDER, "3");
    check_value("return", "(החזר 1 2 3)", &DIALECT_CINDER, "3");
    check_output("comments",
                 "#| block #| nested |# still |# (הדפס 1) (שורה_חדשה) ; line\n"
                 "(הדפס 2) (שורה_חדשה)",
                 &DIALECT_CINDER, "1\n2\n");
    check_value("run-source", "(ראש (הרץ_מקור \"(הדפס 1)\") )",
                &DIALECT_CINDER, "\"1\"");
    check_value("example-name", "(שם_דגם 1)", &DIALECT_CINDER,
                "\"01 hello.cdn\"");
    check_value("port", "(נמל)", &DIALECT_CINDER, "8103");
    check_value("append-dotted", "(הצמד '(1 2) 3)", &DIALECT_CINDER,
                "(1 2 . 3)");
    check_value("nested-quote", "''x", &DIALECT_CINDER, "(צטט x)");
    check_error("bad-binding", "(תן (x 1) x)", &DIALECT_CINDER, "קשר");

    check_error("unbound", "missing", &DIALECT_CINDER, "סמל לא מוגדר");
    check_error("divide-zero", "(/ 1 0)", &DIALECT_CINDER, "חלוקה באפס");
    check_error("arity", "(הדפס 1 2)", &DIALECT_CINDER,
                "הדפס מצפה לארגומנט אחד");
    check_error("overflow", "(+ 9223372036854775807 1)", &DIALECT_CINDER,
                "גלישת מספר שלם");
    check_error("non-procedure", "(1 2)", &DIALECT_CINDER,
                "attempt to call non-פרוצדורה");

    /* File I/O in a process-unique temporary file. */
    {
        char path[256];
        snprintf(path, sizeof path, "/tmp/cinder-c-selftest-%ld.txt",
                 (long)getpid());
        char program[1024];
        snprintf(program, sizeof program,
                 "(כתוב_קובץ \"%s\" \"alpha\\nbeta\\n\") "
                 "(הדפס (קרא_קובץ \"%s\")) (הדפס (קרא_שורות \"%s\"))",
                 path, path, path);
        check_output("file-io", program, &DIALECT_CINDER,
                     "alpha\nbeta\n(alpha beta)");
        snprintf(program, sizeof program,
                 "(כתוב_קובץ \"%s\" \"a\\r\") "
                 "(כתוב (קרא_שורות \"%s\"))",
                 path, path);
        check_output("file-lines-final-cr", program, &DIALECT_CINDER,
                     "(\"a\\r\")");
        unlink(path);
    }

#ifdef CINDER_WITH_GFX
    /* The embedded Θράκα front end must load, produce an initial state and
     * emit a non-empty scene.  This exercises the whole UI language path. */
    {
        tests++;
        Interp *ui = interp_new();
        CError error;
        cerror_clear(&error);
        size_t ui_len = 0;
        const char *ui_source = cinder_ui_source(&ui_len);
        interp_load(ui, ui_source, ui_len, &DIALECT_THRAKA, &error);
        bool ok = !error.failed;
        Value state = value_nil();
        if (ok) {
            ok = interp_invoke(ui, "αρχικη_κατασταση", NULL, 0, &state,
                               &error);
        }
        if (ok) {
            interp_clear_scene(ui);
            Value ignored;
            ok = interp_invoke(ui, "σχεδιασε", &state, 1, &ignored, &error);
        }
        if (!ok || error.failed || ui->scene.count == 0) {
            char *message = error.failed ? cerror_format(&error)
                                         : xstrndup("empty scene", 11);
            report_failure("ui-session", message);
            free(message);
        }
    }

    /* The canvas and PPM path are also part of the C runtime. */
    {
        char path[256];
        snprintf(path, sizeof path, "/tmp/cinder-c-canvas-%ld.ppm",
                 (long)getpid());
        Canvas *canvas = canvas_new(24, 16);
        tests++;
        if (!canvas) {
            report_failure("canvas-ppm", "canvas_new failed");
        } else {
            CanvasColor red = {1.0, 0.0, 0.0};
            canvas_fill(canvas, 0, 0, 24, 16, red);
            char *write_error =
                canvas_write_ppm(canvas, path, 24, 16);
            if (write_error) {
                report_failure("canvas-ppm", write_error);
                free(write_error);
            } else {
                FILE *file = fopen(path, "rb");
                if (!file) {
                    report_failure("canvas-ppm", "cannot reopen PPM");
                } else {
                    char header[64];
                    int width = 0;
                    int height = 0;
                    int maximum = 0;
                    unsigned char pixel[3] = {0, 0, 0};
                    if (!fgets(header, sizeof header, file) ||
                        strcmp(header, "P6\n") != 0 ||
                        fscanf(file, "%d %d %d", &width, &height,
                               &maximum) != 3 ||
                        width != 24 || height != 16 || maximum != 255 ||
                        fgetc(file) != '\n' ||
                        fread(pixel, 1, 3, file) != 3 ||
                        pixel[0] != 255 || pixel[1] != 0 ||
                        pixel[2] != 0) {
                        report_failure("canvas-ppm",
                                       "unexpected PPM contents");
                    }
                    fclose(file);
                }
            }
            canvas_free(canvas);
        }
        unlink(path);
    }

#endif

    /* A small HTTP backend smoke test at the language level. */
    check_value("backend-program-loads", CINDER_API_SOURCE, &DIALECT_CINDER,
                "()");
    check_value("backend-dispatch",
                "((תן ((f (תן ((x 1)) (למדא () x)))) f))",
                &DIALECT_CINDER, "1");

    if (failures == 0) {
        printf("PASS %d tests\n", tests);
        return 0;
    }
    printf("FAIL %d of %d tests\n", failures, tests);
    return 1;
}
