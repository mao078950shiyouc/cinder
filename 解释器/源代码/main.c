/* Command line entry point and the double-click friendly REPL launcher. */
#define _POSIX_C_SOURCE 200809L

#include "cinder.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

bool stdin_is_interactive(void) {
    return isatty(STDIN_FILENO) == 1;
}

bool read_all_stdin(Buf *out, CError *error) {
    char chunk[8192];
    size_t read;
    while ((read = fread(chunk, 1, sizeof chunk, stdin)) > 0) {
        if (out->len + read > CINDER_MAX_SOURCE) {
            cerror_set_bare(error, "source from stdin is too large");
            return false;
        }
        buf_append(out, chunk, read);
    }
    if (ferror(stdin)) {
        cerror_set_bare(error, "cannot read stdin: %s", strerror(errno));
        return false;
    }
    return true;
}

static void print_usage(void) {
    printf("%s %s — a pure C interpreter for Cinder (עברית) and Θράκα "
           "(Ελληνικά).\n",
           CINDER_NAME, CINDER_VERSION);
    printf("\n");
    printf("usage:\n");
    printf("  cinder-c                     interactive REPL "
           "(also when double-clicked)\n");
    printf("  cinder-c repl                same as above\n");
    printf("  cinder-c run FILE            run .cdn (Cinder) or .thr (Θράκα); "
           "'-' reads stdin\n");
    printf("  cinder-c eval [--lang cinder|thraka] 'SRC'\n");
    printf("  cinder-c demo [N]            run embedded examples 1-6\n");
    printf("  cinder-c serve               HTTP API on 127.0.0.1:%d\n",
           CINDER_PORT);
    printf("  cinder-c --selftest          run the built-in regression suite\n");
    printf("  cinder-c --help              show this help\n");
    printf("  cinder-c --version           print version\n");
    printf("\n");
    printf("Interactive commands: :help · :lang · :load · :demo · :reset · "
           ":quit\n");
    printf("Syntax reference: 文档/语言语法.md\n");
}

static int command_run(char **args, int count) {
    if (count != 1) {
        fprintf(stderr, "Cinder: 'run' expects exactly one file\n");
        print_usage();
        return 2;
    }
    const char *path = args[0];
    Buf source;
    buf_init(&source);
    CError error;
    cerror_clear(&error);
    if (strcmp(path, "-") == 0) {
        if (!read_all_stdin(&source, &error)) {
            char *message = cerror_format(&error);
            fprintf(stderr, "%s\n", message);
            free(message);
            buf_free(&source);
            return 1;
        }
    } else if (!read_source_file(path, &source, &error)) {
        char *message = cerror_format(&error);
        fprintf(stderr, "%s\n", message);
        free(message);
        buf_free(&source);
        return 1;
    }

    const Dialect *dialect = &DIALECT_CINDER;
    size_t path_len = strlen(path);
    if (path_len >= 4 && strcmp(path + path_len - 4, ".thr") == 0) {
        dialect = &DIALECT_THRAKA;
    }

    Buf output;
    buf_init(&output);
    cerror_clear(&error);
    bool ok = execute_capture(source.data ? source.data : "", source.len,
                              dialect, &output, &error, NULL);
    if (output.len) {
        fwrite(output.data, 1, output.len, stdout);
        fflush(stdout);
    }
    if (!ok) {
        char *message = cerror_format(&error);
        fprintf(stderr, "%s\n", message);
        free(message);
    }
    buf_free(&output);
    buf_free(&source);
    return ok ? 0 : 1;
}

static int command_eval(char **args, int count) {
    const Dialect *dialect = &DIALECT_CINDER;
    int index = 0;
    if (index < count && strcmp(args[index], "--lang") == 0) {
        if (index + 1 >= count) {
            fprintf(stderr, "Cinder: --lang expects 'cinder' or 'thraka'\n");
            return 2;
        }
        const char *language = args[index + 1];
        if (strcmp(language, "thraka") == 0 ||
            strcmp(language, "θρακα") == 0 ||
            strcmp(language, "Θράκα") == 0) {
            dialect = &DIALECT_THRAKA;
        } else if (strcmp(language, "cinder") == 0) {
            dialect = &DIALECT_CINDER;
        } else {
            fprintf(stderr, "Cinder: --lang expects 'cinder' or 'thraka'\n");
            return 2;
        }
        index += 2;
    } else if (index < count && strcmp(args[index], "--thraka") == 0) {
        dialect = &DIALECT_THRAKA;
        index++;
    }
    if (index >= count) {
        fprintf(stderr, "Cinder: 'eval' expects source text\n");
        print_usage();
        return 2;
    }
    Buf source;
    buf_init(&source);
    for (int position = index; position < count; position++) {
        if (position > index) {
            buf_append_char(&source, ' ');
        }
        buf_append_cstr(&source, args[position]);
    }
    Buf output;
    buf_init(&output);
    CError error;
    cerror_clear(&error);
    bool ok = execute_capture(source.data ? source.data : "", source.len,
                              dialect, &output, &error, NULL);
    if (output.len) {
        fwrite(output.data, 1, output.len, stdout);
        fflush(stdout);
    }
    if (!ok) {
        char *message = cerror_format(&error);
        fprintf(stderr, "%s\n", message);
        free(message);
    }
    buf_free(&output);
    buf_free(&source);
    return ok ? 0 : 1;
}

static int run_example(int index, bool labelled) {
    if (index < 1) {
        index = 1;
    }
    if (index > 6) {
        index = 6;
    }
    if (labelled) {
        printf("== %s ==\n", EXAMPLE_NAMES[index - 1]);
    }
    Buf output;
    buf_init(&output);
    CError error;
    cerror_clear(&error);
    bool ok = execute_capture(EXAMPLE_SOURCES[index - 1],
                              strlen(EXAMPLE_SOURCES[index - 1]),
                              &DIALECT_CINDER, &output, &error, NULL);
    if (output.len) {
        fwrite(output.data, 1, output.len, stdout);
        fflush(stdout);
    }
    if (!ok) {
        char *message = cerror_format(&error);
        fprintf(stderr, "%s\n", message);
        free(message);
    }
    buf_free(&output);
    return ok ? 0 : 1;
}

static int command_demo(char **args, int count) {
    if (count > 1) {
        fprintf(stderr, "Cinder: 'demo' expects at most one example number\n");
        return 2;
    }
    if (count == 0) {
        int status = 0;
        for (int index = 1; index <= 6; index++) {
            if (index > 1) {
                putchar('\n');
            }
            if (run_example(index, true) != 0) {
                status = 1;
            }
        }
        return status;
    }
    char *end = NULL;
    long number = strtol(args[0], &end, 10);
    if (!end || *end != '\0' || end == args[0]) {
        fprintf(stderr, "Cinder: 'demo' expects a number from 1 to 6\n");
        return 2;
    }
    return run_example((int)number, false);
}

int main(int argc, char **argv) {
    if (argc < 2) {
        return repl_run(&DIALECT_CINDER);
    }
    const char *command = argv[1];
    if (strcmp(command, "--help") == 0 || strcmp(command, "-h") == 0) {
        print_usage();
        return 0;
    }
    if (strcmp(command, "--version") == 0 || strcmp(command, "-v") == 0) {
        printf("%s %s\n", CINDER_NAME, CINDER_VERSION);
        return 0;
    }
    if (strcmp(command, "--selftest") == 0 ||
        strcmp(command, "selftest") == 0) {
        return run_selftest();
    }
    if (strcmp(command, "repl") == 0) {
        return repl_run(&DIALECT_CINDER);
    }
    if (strcmp(command, "run") == 0) {
        return command_run(argv + 2, argc - 2);
    }
    if (strcmp(command, "eval") == 0) {
        return command_eval(argv + 2, argc - 2);
    }
    if (strcmp(command, "demo") == 0) {
        return command_demo(argv + 2, argc - 2);
    }
    if (strcmp(command, "serve") == 0) {
        if (argc != 2) {
            fprintf(stderr, "Cinder: 'serve' takes no arguments\n");
            return 2;
        }
        return http_serve(CINDER_PORT);
    }
    fprintf(stderr, "Cinder: unknown command '%s'\n", command);
    print_usage();
    return 2;
}
