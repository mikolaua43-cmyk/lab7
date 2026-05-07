#include "lab7.h"

#include <stdio.h>

int main(int argc, char **argv) {
    if (argc != 2) {
        lab7_usage(argv[0]);
        return 1;
    }

    struct app_state st;
    if (lab7_init(&st, argv[1]) != 0) {
        return 1;
    }

    char line[1024];
    for (;;) {
        printf("lab7> ");
        fflush(stdout);

        if (!fgets(line, sizeof(line), stdin)) {
            printf("\n");
            break;
        }

        bool should_exit = false;
        (void)lab7_execute_line(&st, line, &should_exit);
        if (should_exit) {
            break;
        }
    }

    lab7_shutdown(&st);
    return 0;
}
