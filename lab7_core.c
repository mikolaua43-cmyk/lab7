#define _GNU_SOURCE

#include "lab7.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#ifndef F_OFD_SETLK
#error "F_OFD_* locks are required for this lab"
#endif

static off_t record_offset(size_t rec_no) {
    return (off_t)((rec_no - 1u) * sizeof(struct record_s));
}

static int lock_range(const struct app_state *st, short type, off_t start, off_t len, bool wait) {
    struct flock fl;
    memset(&fl, 0, sizeof(fl));
    fl.l_type = type;
    fl.l_whence = SEEK_SET;
    fl.l_start = start;
    fl.l_len = len;

    int cmd = wait ? F_OFD_SETLKW : F_OFD_SETLK;
    if (fcntl(st->fd, cmd, &fl) != 0) {
        perror("fcntl(lock)");
        return -1;
    }
    return 0;
}

static int unlock_range(const struct app_state *st, off_t start, off_t len) {
    struct flock fl;
    memset(&fl, 0, sizeof(fl));
    fl.l_type = F_UNLCK;
    fl.l_whence = SEEK_SET;
    fl.l_start = start;
    fl.l_len = len;

    if (fcntl(st->fd, F_OFD_SETLK, &fl) != 0) {
        perror("fcntl(unlock)");
        return -1;
    }
    return 0;
}

static int record_count(const struct app_state *st, size_t *out_count) {
    struct stat stbuf;
    if (fstat(st->fd, &stbuf) != 0) {
        perror("fstat");
        return -1;
    }

    if ((size_t)stbuf.st_size % sizeof(struct record_s) != 0u) {
        fprintf(stderr,
                "Invalid file size: %zu is not multiple of record size %zu\n",
                (size_t)stbuf.st_size,
                sizeof(struct record_s));
        return -1;
    }

    *out_count = (size_t)stbuf.st_size / sizeof(struct record_s);
    return 0;
}

static int read_record_unlocked(const struct app_state *st, size_t rec_no, struct record_s *out) {
    off_t off = record_offset(rec_no);
    ssize_t rd = pread(st->fd, out, sizeof(*out), off);
    if (rd < 0) {
        perror("pread(record)");
        return -1;
    }
    if ((size_t)rd != sizeof(*out)) {
        fprintf(stderr, "pread(record): short read\n");
        return -1;
    }
    return 0;
}

static int write_record_unlocked(const struct app_state *st, size_t rec_no, const struct record_s *rec) {
    off_t off = record_offset(rec_no);
    ssize_t wr = pwrite(st->fd, rec, sizeof(*rec), off);
    if (wr < 0) {
        perror("pwrite(record)");
        return -1;
    }
    if ((size_t)wr != sizeof(*rec)) {
        fprintf(stderr, "pwrite(record): short write\n");
        return -1;
    }
    return 0;
}

static void fill_default_record(struct record_s *rec, size_t idx) {
    memset(rec, 0, sizeof(*rec));
    snprintf(rec->name, sizeof(rec->name), "Student %zu", idx);
    snprintf(rec->address, sizeof(rec->address), "Address %zu", idx);
    rec->semester = (uint8_t)(((idx - 1u) % 8u) + 1u);
}

static int ensure_min_records(const struct app_state *st) {
    size_t count = 0;
    if (record_count(st, &count) != 0) {
        return -1;
    }

    if (count >= MIN_RECORDS) {
        return 0;
    }

    for (size_t i = count + 1u; i <= MIN_RECORDS; ++i) {
        struct record_s rec;
        fill_default_record(&rec, i);

        off_t off = record_offset(i);
        ssize_t wr = pwrite(st->fd, &rec, sizeof(rec), off);
        if (wr < 0) {
            perror("pwrite(init)");
            return -1;
        }
        if ((size_t)wr != sizeof(rec)) {
            fprintf(stderr, "pwrite(init): short write\n");
            return -1;
        }
    }

    if (fsync(st->fd) != 0) {
        perror("fsync");
        return -1;
    }

    printf("[init] file extended to %d records\n", MIN_RECORDS);
    return 0;
}

static void print_record(size_t no, const struct record_s *rec) {
    printf("%3zu | %-24s | %-24s | sem=%u\n",
           no,
           rec->name,
           rec->address,
           (unsigned int)rec->semester);
}

static void update_dirty_flag(struct app_state *st) {
    st->dirty = (memcmp(&st->rec, &st->rec_wrk, sizeof(st->rec)) != 0);
}

static int parse_rec_no(const char *text, size_t *out_no) {
    errno = 0;
    char *end = NULL;
    unsigned long long tmp = strtoull(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || tmp == 0u) {
        return -1;
    }
    *out_no = (size_t)tmp;
    return 0;
}

static int parse_semester(const char *text, uint8_t *out) {
    errno = 0;
    char *end = NULL;
    unsigned long value = strtoul(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || value == 0ul || value > 255ul) {
        return -1;
    }
    *out = (uint8_t)value;
    return 0;
}

static int cmd_lst(struct app_state *st) {
    size_t count = 0;
    if (record_count(st, &count) != 0) {
        return -1;
    }

    if (count == 0u) {
        printf("[LST] file is empty\n");
        return 0;
    }

    printf(" No | Name                     | Address                  | Semester\n");
    printf("----+--------------------------+--------------------------+---------\n");

    for (size_t i = 1u; i <= count; ++i) {
        struct record_s rec;
        off_t off = record_offset(i);

        if (lock_range(st, F_RDLCK, off, (off_t)sizeof(rec), true) != 0) {
            return -1;
        }
        int rc = read_record_unlocked(st, i, &rec);
        int unlock_rc = unlock_range(st, off, (off_t)sizeof(rec));
        if (rc != 0 || unlock_rc != 0) {
            return -1;
        }

        print_record(i, &rec);
    }

    return 0;
}

static int cmd_get(struct app_state *st, const char *arg) {
    size_t rec_no = 0;
    if (parse_rec_no(arg, &rec_no) != 0) {
        printf("GET usage: GET <rec_no>\n");
        return -1;
    }

    size_t count = 0;
    if (record_count(st, &count) != 0) {
        return -1;
    }
    if (rec_no > count) {
        printf("[GET] record %zu is out of range (max=%zu)\n", rec_no, count);
        return -1;
    }

    off_t off = record_offset(rec_no);
    if (lock_range(st, F_RDLCK, off, (off_t)sizeof(struct record_s), true) != 0) {
        return -1;
    }

    struct record_s rec;
    int rc = read_record_unlocked(st, rec_no, &rec);
    int unlock_rc = unlock_range(st, off, (off_t)sizeof(struct record_s));
    if (rc != 0 || unlock_rc != 0) {
        return -1;
    }

    st->rec = rec;
    st->rec_wrk = rec;
    st->rec_no = rec_no;
    st->has_current = true;
    st->dirty = false;

    printf("[GET] loaded record %zu\n", rec_no);
    print_record(rec_no, &st->rec);
    return 0;
}

static int cmd_show(const struct app_state *st) {
    if (!st->has_current) {
        printf("[SHOW] no current record, use GET first\n");
        return -1;
    }

    printf("Current from file:\n");
    print_record(st->rec_no, &st->rec);
    printf("Working copy:\n");
    print_record(st->rec_no, &st->rec_wrk);
    printf("Modified: %s\n", st->dirty ? "yes" : "no");
    return 0;
}

static int cmd_set(struct app_state *st, const char *field, const char *value) {
    if (!st->has_current) {
        printf("[SET] no current record, use GET first\n");
        return -1;
    }
    if (!field || !value) {
        printf("SET usage: SET NAME <text> | SET ADDR <text> | SET SEM <num>\n");
        return -1;
    }

    if (strcasecmp(field, "NAME") == 0) {
        snprintf(st->rec_wrk.name, sizeof(st->rec_wrk.name), "%s", value);
    } else if (strcasecmp(field, "ADDR") == 0 || strcasecmp(field, "ADDRESS") == 0) {
        snprintf(st->rec_wrk.address, sizeof(st->rec_wrk.address), "%s", value);
    } else if (strcasecmp(field, "SEM") == 0 || strcasecmp(field, "SEMESTER") == 0) {
        uint8_t sem = 0;
        if (parse_semester(value, &sem) != 0) {
            printf("[SET] invalid semester value\n");
            return -1;
        }
        st->rec_wrk.semester = sem;
    } else {
        printf("[SET] unknown field '%s'\n", field);
        return -1;
    }

    update_dirty_flag(st);
    printf("[SET] working copy updated\n");
    return 0;
}

static int cmd_put(struct app_state *st) {
    if (!st->has_current) {
        printf("[PUT] no current record, use GET first\n");
        return -1;
    }
    if (!st->dirty) {
        printf("[PUT] nothing to save\n");
        return 0;
    }

    off_t off = record_offset(st->rec_no);
    if (lock_range(st, F_WRLCK, off, (off_t)sizeof(struct record_s), true) != 0) {
        return -1;
    }

    struct record_s rec_new;
    int rc = read_record_unlocked(st, st->rec_no, &rec_new);
    if (rc != 0) {
        (void)unlock_range(st, off, (off_t)sizeof(struct record_s));
        return -1;
    }

    if (memcmp(&rec_new, &st->rec, sizeof(st->rec)) != 0) {
        int unlock_rc = unlock_range(st, off, (off_t)sizeof(struct record_s));
        if (unlock_rc != 0) {
            return -1;
        }

        printf("[PUT] conflict: record was changed by another process\n");
        st->rec = rec_new;
        st->rec_wrk = rec_new;
        st->dirty = false;
        printf("[PUT] reloaded latest version:\n");
        print_record(st->rec_no, &st->rec);
        return 1;
    }

    rc = write_record_unlocked(st, st->rec_no, &st->rec_wrk);
    if (rc != 0) {
        (void)unlock_range(st, off, (off_t)sizeof(struct record_s));
        return -1;
    }

    if (unlock_range(st, off, (off_t)sizeof(struct record_s)) != 0) {
        return -1;
    }

    st->rec = st->rec_wrk;
    st->dirty = false;
    printf("[PUT] saved record %zu\n", st->rec_no);
    return 0;
}

static void print_banner(const struct app_state *st) {
    printf("\n");
    printf("============================================================\n");
    printf("                     LAB7 RECORD MANAGER                    \n");
    printf("============================================================\n");
    printf("  File: %s\n", st->path);
    printf("  Mode: concurrent access with fcntl(F_OFD_*) locks\n");
    printf("============================================================\n");
}

void lab7_usage(const char *prog) {
    fprintf(stderr, "Usage: %s <records_file>\n", prog);
}

int lab7_init(struct app_state *st, const char *path) {
    memset(st, 0, sizeof(*st));
    st->fd = -1;

    snprintf(st->path, sizeof(st->path), "%s", path);
    st->fd = open(st->path, O_RDWR | O_CREAT, 0644);
    if (st->fd < 0) {
        perror("open");
        return -1;
    }

    if (ensure_min_records(st) != 0) {
        lab7_shutdown(st);
        return -1;
    }

    print_banner(st);
    lab7_print_help();
    return 0;
}

void lab7_shutdown(struct app_state *st) {
    if (st && st->fd >= 0) {
        close(st->fd);
        st->fd = -1;
    }
}

void lab7_print_help(void) {
    printf("\n");
    printf("+----------------------------------------------------------+\n");
    printf("|                          MENU                            |\n");
    printf("+----------------------------------------------------------+\n");
    printf("| LST                    | Show all records                |\n");
    printf("| GET <rec_no>           | Load record by number           |\n");
    printf("| SET NAME <text>        | Change name in working copy     |\n");
    printf("| SET ADDR <text>        | Change address in working copy  |\n");
    printf("| SET SEM <num>          | Change semester in working copy |\n");
    printf("| SHOW                   | Show current + working record   |\n");
    printf("| PUT                    | Save working copy to file       |\n");
    printf("| HELP                   | Show this menu again            |\n");
    printf("| QUIT / EXIT            | Exit program                    |\n");
    printf("+----------------------------------------------------------+\n");
    printf("Tip: use GET -> SET -> SHOW -> PUT workflow.\n");
    printf("\n");
}

void lab7_trim_spaces(char *text) {
    size_t n = strlen(text);
    while (n > 0 && isspace((unsigned char)text[n - 1])) {
        text[n - 1] = '\0';
        n--;
    }
}

int lab7_execute_line(struct app_state *st, char *line, bool *should_exit) {
    if (should_exit) {
        *should_exit = false;
    }

    lab7_trim_spaces(line);
    if (line[0] == '\0') {
        return 0;
    }

    char *cmd = strtok(line, " \t");
    if (!cmd) {
        return 0;
    }

    if (strcasecmp(cmd, "LST") == 0) {
        return cmd_lst(st);
    }
    if (strcasecmp(cmd, "GET") == 0) {
        char *arg = strtok(NULL, " \t");
        if (!arg) {
            printf("GET usage: GET <rec_no>\n");
            return -1;
        }
        return cmd_get(st, arg);
    }
    if (strcasecmp(cmd, "SET") == 0) {
        char *field = strtok(NULL, " \t");
        char *value = strtok(NULL, "");
        if (value) {
            while (*value != '\0' && isspace((unsigned char)*value)) {
                value++;
            }
        }
        return cmd_set(st, field, value);
    }
    if (strcasecmp(cmd, "SHOW") == 0) {
        return cmd_show(st);
    }
    if (strcasecmp(cmd, "PUT") == 0) {
        return cmd_put(st);
    }
    if (strcasecmp(cmd, "HELP") == 0) {
        lab7_print_help();
        return 0;
    }
    if (strcasecmp(cmd, "QUIT") == 0 || strcasecmp(cmd, "EXIT") == 0) {
        if (should_exit) {
            *should_exit = true;
        }
        printf("Exiting Lab7. Bye.\n");
        return 0;
    }

    printf("Unknown command. Type HELP to open menu.\n");
    return -1;
}
