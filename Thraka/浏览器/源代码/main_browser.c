/* Dedicated entry point for the Cinder browser. */
#include "cinder.h"

#include <string.h>

int main(int argc, char **argv) {
    if (argc >= 2 && strcmp(argv[1], "--selftest") == 0) {
        return run_selftest();
    }
    return browser_command(argv + 1, argc - 1);
}
