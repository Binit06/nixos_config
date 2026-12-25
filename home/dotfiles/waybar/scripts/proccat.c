#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <signal.h>

#define MAX_PROCS 8192
#define WAKE_CYCLES 2
#define FRAME_NS 120000000L // 0.12s

static const char *AWAKE_FRAMES[] = {"A", "B", "C", "D", "E"};
static const char *SLEEP_FRAMES[] = {"G", "H", "I", "J", "K", "L", "M", "N"};
static const char *IGNORE_COMMS[] = {
    "coreutils", "bash", "sh", "zsh", "fish",
    "git", "dircolors", "sleep", "gawk"
};

typedef struct {
    int pid;
    int ppid;
    char comm[64];
    bool ignored;
} Proc;

static Proc procs[MAX_PROCS];
static int known_pids[MAX_PROCS];
static int known_count = 0;
static bool first_run = true;

static int cmp_int(const void *a, const void *b) {
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

static int cmp_proc(const void *a, const void *b) {
    int x = ((const Proc *)a)->pid, y = ((const Proc *)b)->pid;
    return (x > y) - (x < y);
}

static bool is_ignored_comm(const char *comm) {
    for (size_t i = 0; i < sizeof(IGNORE_COMMS) / sizeof(IGNORE_COMMS[0]); i++) {
        if (strcmp(comm, IGNORE_COMMS[i]) == 0) return true;
    }
    return false;
}

static Proc *find_proc(int n, int pid) {
    Proc key = {.pid = pid};
    return bsearch(&key, procs, (size_t)n, sizeof(Proc), cmp_proc);
}

static bool check_spawn(void) {
    DIR *dir = opendir("/proc");
    if (!dir) return false;

    int dfd = dirfd(dir);
    int n = 0;
    struct dirent *ent;
    char path[64], buf[512];

    while ((ent = readdir(dir)) != NULL && n < MAX_PROCS) {
        if (!isdigit((unsigned char)ent->d_name[0])) continue;

        int pid = atoi(ent->d_name);
        if (pid <= 0) continue;

        snprintf(path, sizeof(path), "%d/stat", pid);
        int fd = openat(dfd, path, O_RDONLY);
        if (fd < 0) continue;

        ssize_t len = read(fd, buf, sizeof(buf) - 1);
        close(fd);
        if (len <= 0) continue;
        buf[len] = '\0';

        char *lp = strchr(buf, '(');
        char *rp = strrchr(buf, ')');
        if (!lp || !rp || rp <= lp) continue;

        int ppid = 0;
        if (sscanf(rp + 1, " %*c %d", &ppid) != 1) continue;

        Proc *p = &procs[n++];
        p->pid = pid;
        p->ppid = ppid;

        size_t clen = (size_t)(rp - lp - 1);
        if (clen >= sizeof(p->comm)) clen = sizeof(p->comm) - 1;
        memcpy(p->comm, lp + 1, clen);
        p->comm[clen] = '\0';

        p->ignored = (strcmp(p->comm, "waybar") == 0 ||
                      strcmp(p->comm, ".waybar-wrapped") == 0);
    }
    closedir(dir);

    qsort(procs, (size_t)n, sizeof(Proc), cmp_proc);

    bool changed = true;
    while (changed) {
        changed = false;
        for (int i = 0; i < n; i++) {
            if (!procs[i].ignored && procs[i].ppid > 0) {
                Proc *parent = find_proc(n, procs[i].ppid);
                if (parent && parent->ignored) {
                    procs[i].ignored = true;
                    changed = true;
                }
            }
        }
    }

    int next_known[MAX_PROCS];
    int next_count = 0;
    bool launched = false;

    for (int i = 0; i < n; i++) {
        if (procs[i].ignored || is_ignored_comm(procs[i].comm)) continue;
        next_known[next_count++] = procs[i].pid;
        if (!first_run &&
            !bsearch(&procs[i].pid, known_pids, (size_t)known_count, sizeof(int), cmp_int)) {
            launched = true;
        }
    }

    memcpy(known_pids, next_known, (size_t)next_count * sizeof(int));
    known_count = next_count;
    first_run = false;

    return launched;
}

static void fast_sleep(void) {
    struct timespec ts = {.tv_sec = 0, .tv_nsec = FRAME_NS};
    nanosleep(&ts, NULL);
}

int main(void) {
    signal(SIGPIPE, SIG_DFL);
    setvbuf(stdout, NULL, _IOLBF, 0);
    int awake_cycles_left = 0;

    for (;;) {
        if (check_spawn()) awake_cycles_left = WAKE_CYCLES;

        if (awake_cycles_left > 0) {
            for (size_t i = 0; i < sizeof(AWAKE_FRAMES) / sizeof(AWAKE_FRAMES[0]); i++) {
                if (puts(AWAKE_FRAMES[i]) == EOF) return 0;
                fast_sleep();
            }
            awake_cycles_left--;
        } else {
            for (size_t i = 0; i < sizeof(SLEEP_FRAMES) / sizeof(SLEEP_FRAMES[0]); i++) {
                if (check_spawn()) {
                    awake_cycles_left = WAKE_CYCLES;
                    break;
                }
                if (puts(SLEEP_FRAMES[i]) == EOF) return 0;
                fast_sleep();
            }
        }
    }
}
