// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// perfcount COMMAND [ARGS...]: runs COMMAND and prints the user-space
// instructions and CPU nanoseconds of its whole process tree, one line per
// line received on stdin. Instruction counts barely change with the load on
// the build machine, unlike time. Prints 0 instructions without a PMU (most
// virtual machines). End of input kills COMMAND.
#define _GNU_SOURCE
#include <linux/perf_event.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

static int counter(uint32_t type, uint64_t config, pid_t pid) {
    struct perf_event_attr attr;
    memset(&attr, 0, sizeof attr);
    attr.size = sizeof attr;
    attr.type = type;
    attr.config = config;
    attr.inherit = 1;
    attr.exclude_kernel = type == PERF_TYPE_HARDWARE;
    attr.exclude_hv = 1;
    return (int)syscall(SYS_perf_event_open, &attr, pid, -1, -1, 0);
}

static uint64_t value(int fd) {
    uint64_t v = 0;
    return fd >= 0 && read(fd, &v, sizeof v) == sizeof v ? v : 0;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    int gate[2];
    if (pipe(gate)) return 1;
    pid_t pid = fork();
    if (pid == 0) {
        char c;
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        setpgid(0, 0);
        close(gate[1]);
        if (read(gate[0], &c, 1) != 1) _exit(1);  // wait for the counters
        close(gate[0]);
        // stdin carries the commands, stdout the counts.
        dup2(2, 1);
        close(0);
        execvp(argv[1], argv + 1);
        perror(argv[1]);
        _exit(127);
    }
    int instructions = counter(PERF_TYPE_HARDWARE, PERF_COUNT_HW_INSTRUCTIONS, pid);
    int clock = counter(PERF_TYPE_SOFTWARE, PERF_COUNT_SW_TASK_CLOCK, pid);
    if (write(gate[1], "", 1) != 1) return 1;
    char line[64];
    while (fgets(line, sizeof line, stdin)) {
        if (line[0] == 'w') waitpid(pid, NULL, 0);  // count a whole run
        printf("%llu %llu\n", (unsigned long long)value(instructions),
               (unsigned long long)value(clock));
        fflush(stdout);
    }
    kill(-pid, SIGKILL);
    waitpid(pid, NULL, 0);
    return 0;
}
