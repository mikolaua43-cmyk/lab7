#ifndef LAB7_H
#define LAB7_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <limits.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

enum {
    NAME_SIZE = 80,
    ADDR_SIZE = 80,
    MIN_RECORDS = 10
};

struct record_s {
    char name[NAME_SIZE];
    char address[ADDR_SIZE];
    uint8_t semester;
};

struct app_state {
    int fd;
    char path[PATH_MAX];

    struct record_s rec;
    struct record_s rec_wrk;
    size_t rec_no; /* 1-based record number */
    bool has_current;
    bool dirty;
};

void lab7_usage(const char *prog);
int lab7_init(struct app_state *st, const char *path);
void lab7_shutdown(struct app_state *st);

void lab7_print_help(void);
void lab7_trim_spaces(char *text);
int lab7_execute_line(struct app_state *st, char *line, bool *should_exit);

#endif
