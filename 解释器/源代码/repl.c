/* Interactive REPL: the double-click entry point. */
#define _POSIX_C_SOURCE 200809L

#include "cinder.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

typedef struct {
    int depth;
    bool in_string;
    bool in_block;
    int block_depth;
    bool negative;
} Balance;

static void scan_balance(const char *text, size_t len, Balance *balance) {
    memset(balance, 0, sizeof *balance);
    size_t index = 0;
    while (index < len) {
        char ch = text[index];
        if (balance->in_block) {
            if (ch == '#' && index + 1 < len && text[index + 1] == '|') {
                balance->block_depth++;
                index += 2;
                continue;
            }
            if (ch == '|' && index + 1 < len && text[index + 1] == '#') {
                balance->block_depth--;
                index += 2;
                if (balance->block_depth == 0) {
                    balance->in_block = false;
                }
                continue;
            }
            index++;
            continue;
        }
        if (balance->in_string) {
            if (ch == '\\' && index + 1 < len) {
                index += 2;
                continue;
            }
            if (ch == '"') {
                balance->in_string = false;
            }
            index++;
            continue;
        }
        if (ch == ';') {
            while (index < len && text[index] != '\n') {
                index++;
            }
            continue;
        }
        if (ch == '#' && index + 1 < len && text[index + 1] == '|') {
            balance->in_block = true;
            balance->block_depth = 1;
            index += 2;
            continue;
        }
        if (ch == '"') {
            balance->in_string = true;
            index++;
            continue;
        }
        if (ch == '(') {
            balance->depth++;
        } else if (ch == ')') {
            balance->depth--;
            if (balance->depth < 0) {
                balance->negative = true;
                balance->depth = 0;
            }
        }
        index++;
    }
}

static char *trim(char *text) {
    while (*text == ' ' || *text == '\t') {
        text++;
    }
    size_t length = strlen(text);
    while (length > 0 && (text[length - 1] == ' ' ||
                          text[length - 1] == '\t')) {
        text[--length] = '\0';
    }
    return text;
}

static void print_error(const CError *error) {
    char *message = cerror_format(error);
    fprintf(stderr, "%s\n", message);
    free(message);
}

static void print_help(void) {
    printf(
        "Cinder C · interactive help\n"
        "\n"
        "REPL commands\n"
        "  :help              this help\n"
        "  :lang [cinder|thraka]   show or switch surface dialect\n"
        "  :load FILE         execute a .cdn or .thr file in this session\n"
        "  :demo [N]          load embedded example 1-6\n"
        "  :examples          list the embedded examples\n"
        "  :env               list global names\n"
        "  :scene             number of recorded canvas commands\n"
        "  :reset             start a fresh environment\n"
        "  :quit              leave the REPL (also :q)\n"
        "\n"
        "Quick syntax\n"
        "  (הגדר (f x) (+ x 1))       define a procedure\n"
        "  (הדפס \"שלום\") (שורה_חדשה)  print a line\n"
        "  (אם (< 1 2) \"yes\" \"no\")   conditional\n"
        "  (תן ((x 1) (y 2)) (+ x y))  local bindings\n"
        "  (כל_עוד (< i 3) (קבע i (+ i 1)))  loop\n"
        "  Θράκα uses Greek words: (ορισε (f x) ...) (αν ...) (τυπωσε ...)\n"
        "\n"
        "Type an expression and press Enter.  Incomplete parentheses continue\n"
        "on the next line with a ...> prompt.  Values are echoed as => value.\n"
        "Full reference: 文档/语言语法.md\n");
}

static bool read_file_into(const char *path, Buf *source) {
    CError error;
    cerror_clear(&error);
    if (!read_source_file(path, source, &error)) {
        print_error(&error);
        return false;
    }
    return true;
}

static bool eval_in_repl(Interp *interp, const char *source, size_t len,
                         const Dialect *dialect, bool echo_value) {
    CError error;
    cerror_clear(&error);
    size_t previous = interp->out.len;
    Value last = interp_load(interp, source, len, dialect, &error);
    if (interp->out.len > previous) {
        fwrite(interp->out.data + previous, 1, interp->out.len - previous,
               stdout);
        fflush(stdout);
    }
    buf_reset(&interp->out);
    if (error.failed) {
        print_error(&error);
        return false;
    }
    if (echo_value && last.kind != V_NIL) {
        char *printed = value_to_string(last, true);
        printf("=> %s\n", printed);
        free(printed);
    }
    return true;
}

static int run_demo(Interp *interp, int index) {
    if (index < 1) {
        index = 1;
    }
    if (index > 6) {
        index = 6;
    }
    printf("-- %s --\n", EXAMPLE_NAMES[index - 1]);
    const char *source = EXAMPLE_SOURCES[index - 1];
    return eval_in_repl(interp, source, strlen(source), &DIALECT_CINDER,
                        false)
               ? 0
               : 1;
}

static void list_global_names(Interp *interp) {
    for (int index = 0; index < interp->global->count; index++) {
        if (index > 0) {
            putchar(' ');
        }
        fputs(interp->global->entries[index].name->name, stdout);
    }
    putchar('\n');
}

int repl_run(const Dialect *initial) {
    Interp *interp = interp_new();
    const Dialect *dialect = initial;
    bool interactive = stdin_is_interactive();

    if (interactive) {
        printf("%s %s — pure C interpreter\n", CINDER_NAME, CINDER_VERSION);
        printf("Cinder (עברית) · Θράκα (Ελληνικά) · type :help for commands\n");
        printf("Try: (הדפס \"שלום, עולם!\") (שורה_חדשה)\n\n");
        fflush(stdout);
    }

    Buf source;
    buf_init(&source);
    char *line = NULL;
    size_t capacity = 0;
    bool collecting = false;
    int status = 0;

    for (;;) {
        if (interactive) {
            if (collecting) {
                printf("...> ");
            } else {
                printf("%s> ", dialect == &DIALECT_THRAKA ? "θράκα" : "cinder");
            }
            fflush(stdout);
        }
        ssize_t length = getline(&line, &capacity, stdin);
        if (length < 0) {
            if (ferror(stdin)) {
                fprintf(stderr, "Cinder: cannot read input: %s\n",
                        strerror(errno));
                status = 1;
            } else if (collecting && source.len > 0) {
                fprintf(stderr,
                        "Cinder error: unexpected end of input\n");
                status = 1;
            }
            break;
        }
        while (length > 0 && (line[length - 1] == '\n' ||
                              line[length - 1] == '\r')) {
            line[--length] = '\0';
        }

        if (!collecting) {
            char *trimmed = trim(line);
            if (trimmed[0] == '\0') {
                continue;
            }
            if (trimmed[0] == ':') {
                char *command = trimmed + 1;
                char *argument = command;
                while (*argument && *argument != ' ' && *argument != '\t') {
                    argument++;
                }
                if (*argument) {
                    *argument++ = '\0';
                }
                argument = trim(argument);
                if (strcmp(command, "help") == 0 ||
                    strcmp(command, "?") == 0) {
                    print_help();
                } else if (strcmp(command, "quit") == 0 ||
                           strcmp(command, "q") == 0 ||
                           strcmp(command, "exit") == 0) {
                    break;
                } else if (strcmp(command, "lang") == 0) {
                    if (*argument == '\0') {
                        printf("language: %s\n", dialect->name);
                    } else if (strcmp(argument, "cinder") == 0 ||
                               strcmp(argument, "hebrew") == 0 ||
                               strcmp(argument, "עברית") == 0) {
                        dialect = &DIALECT_CINDER;
                        printf("language: Cinder (עברית)\n");
                    } else if (strcmp(argument, "thraka") == 0 ||
                               strcmp(argument, "greek") == 0 ||
                               strcmp(argument, "θρακα") == 0 ||
                               strcmp(argument, "Θράκα") == 0) {
                        dialect = &DIALECT_THRAKA;
                        printf("language: Θράκα (Ελληνικά)\n");
                    } else {
                        fprintf(stderr,
                                "Cinder: :lang expects cinder or thraka\n");
                        if (!interactive) {
                            status = 1;
                        }
                    }
                } else if (strcmp(command, "load") == 0) {
                    if (*argument == '\0') {
                        fprintf(stderr, "Cinder: :load expects a file\n");
                        if (!interactive) {
                            status = 1;
                        }
                    } else {
                        Buf file;
                        buf_init(&file);
                        if (read_file_into(argument, &file)) {
                            const Dialect *file_dialect = dialect;
                            size_t path_len = strlen(argument);
                            if (path_len >= 4 &&
                                strcmp(argument + path_len - 4, ".thr") == 0) {
                                file_dialect = &DIALECT_THRAKA;
                            } else if (path_len >= 4 &&
                                       strcmp(argument + path_len - 4,
                                              ".cdn") == 0) {
                                file_dialect = &DIALECT_CINDER;
                            }
                            if (!eval_in_repl(interp,
                                              file.data ? file.data : "",
                                              file.len, file_dialect,
                                              false) &&
                                !interactive) {
                                status = 1;
                            }
                        } else if (!interactive) {
                            status = 1;
                        }
                        buf_free(&file);
                    }
                } else if (strcmp(command, "demo") == 0) {
                    int index = 1;
                    if (*argument != '\0') {
                        char *end = NULL;
                        long number = strtol(argument, &end, 10);
                        if (!end || *end != '\0' || end == argument) {
                            fprintf(stderr,
                                    "Cinder: :demo expects a number 1-6\n");
                            index = 0;
                            if (!interactive) {
                                status = 1;
                            }
                        } else {
                            index = (int)number;
                        }
                    }
                    if (index != 0 && run_demo(interp, index) != 0) {
                        status = 1;
                    }
                } else if (strcmp(command, "examples") == 0) {
                    for (int index = 0; index < 6; index++) {
                        printf("%d  %s\n", index + 1, EXAMPLE_NAMES[index]);
                    }
                } else if (strcmp(command, "env") == 0) {
                    list_global_names(interp);
                } else if (strcmp(command, "scene") == 0) {
                    printf("scene ops: %d\n", interp->scene.count);
                } else if (strcmp(command, "reset") == 0) {
                    interp = interp_new();
                    printf("environment reset\n");
                } else {
                    fprintf(stderr,
                            "Cinder: unknown command ':%s' (try :help)\n",
                            command);
                    if (!interactive) {
                        status = 1;
                    }
                }
                continue;
            }
        }

        if (source.len) {
            buf_append_char(&source, '\n');
        }
        buf_append(&source, line, (size_t)length);

        Balance balance;
        scan_balance(source.data ? source.data : "", source.len, &balance);
        if (balance.negative) {
            fprintf(stderr, "Cinder: unexpected ')'\n");
            buf_reset(&source);
            collecting = false;
            continue;
        }
        if (balance.depth > 0 || balance.in_string || balance.in_block) {
            collecting = true;
            continue;
        }
        collecting = false;
        if (!eval_in_repl(interp, source.data ? source.data : "",
                          source.len, dialect, interactive) &&
            !interactive) {
            status = 1;
        }
        buf_reset(&source);
    }

    if (interactive) {
        putchar('\n');
        fflush(stdout);
    }
    free(line);
    buf_free(&source);
    return status;
}
