// SPDX-License-Identifier: GPL-2.0-only
/*
 * pl2_ioctl_smoke.c - Safe ioctl boundary & open/close smoke tester for PL2.
 *
 * Targets forward-ported 4.19 -> 6.18 character devices using only invalid
 * or bogus ioctl command encodings, NULL/bad user pointers, zeroed buffers,
 * and repeated open()/close() cycles. Intended to shake out missing
 * copy_from_user() checks, NULL derefs, atomic-sleep bugs, and refcount
 * leaks while KFENCE/UBSAN/DEBUG_ATOMIC_SLEEP/DEBUG_LIST watch dmesg.
 *
 * Build:
 *   aarch64-linux-gnu-gcc -static -Os -Wall -Wextra -Werror \
 *       scripts/pl2_tests/pl2_ioctl_smoke.c -o pl2_ioctl_smoke
 */

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define OPEN_CLOSE_ITERS 16
#define PROBE_BUF_SIZE   256

struct pl2_probe_buf {
	uint8_t data[PROBE_BUF_SIZE];
};

static const char *const default_nodes[] = {
	"/dev/kgsl-3d0",
	"/dev/ion",
	"/dev/video0",
	"/dev/video32",
	"/dev/video33",
	"/dev/ipa",
	"/dev/adsprpc-smd",
};

static volatile sig_atomic_t g_timed_out;

static void on_alarm(int sig)
{
	(void)sig;
	g_timed_out = 1;
}

static int open_node(const char *path)
{
	int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);

	if (fd < 0 && errno == EACCES)
		fd = open(path, O_RDWR | O_CLOEXEC | O_NONBLOCK);
	return fd;
}

static void run_open_close_loop(const char *path)
{
	int i, ok = 0, fail = 0, last_err = 0;

	for (i = 0; i < OPEN_CLOSE_ITERS; i++) {
		int fd = open_node(path);

		if (fd < 0) {
			fail++;
			last_err = errno;
			continue;
		}
		ok++;
		close(fd);
	}
	printf("  open/close x%d: ok=%d fail=%d", OPEN_CLOSE_ITERS, ok, fail);
	if (fail > 0)
		printf(" (last errno=%d: %s)", last_err, strerror(last_err));
	putchar('\n');
}

struct ioctl_case {
	const char *label;
	unsigned long cmd;
	int arg_kind; /* 0=NULL, 1=0x1, 2=~0UL, 3=zero_buf */
};

static int probe_node(const char *path, int timeout_sec, int dry_run)
{
	struct pl2_probe_buf zbuf;
	const struct ioctl_case cases[] = {
		{ "cmd=0 arg=NULL", 0x0UL, 0 },
		{ "cmd=0 arg=0x1", 0x0UL, 1 },
		{ "cmd=0xffffffff arg=NULL", 0xffffffffUL, 0 },
		{ "cmd=0xffffffff arg=zbuf", 0xffffffffUL, 3 },
		{ "IO(0xfe,0xff) arg=NULL", _IO(0xfe, 0xff), 0 },
		{ "IO(0xfe,0xff) arg=0x1", _IO(0xfe, 0xff), 1 },
		{ "IO(0xfe,0xff) arg=~0UL", _IO(0xfe, 0xff), 2 },
		{ "IOR(0xfe,0xfe,u64) arg=NULL", _IOR(0xfe, 0xfe, uint64_t), 0 },
		{ "IOR(0xfe,0xfe,u64) arg=0x1", _IOR(0xfe, 0xfe, uint64_t), 1 },
		{ "IOR(0xfe,0xfe,u64) arg=zbuf", _IOR(0xfe, 0xfe, uint64_t), 3 },
		{ "IOWR(0xfe,0xfd,buf) arg=NULL", _IOWR(0xfe, 0xfd, struct pl2_probe_buf), 0 },
		{ "IOWR(0xfe,0xfd,buf) arg=0x1", _IOWR(0xfe, 0xfd, struct pl2_probe_buf), 1 },
		{ "IOWR(0xfe,0xfd,buf) arg=zbuf", _IOWR(0xfe, 0xfd, struct pl2_probe_buf), 3 },
		{ "IOC_BIG(0xfe,0xfc,0x3fff) arg=NULL", _IOC(_IOC_READ | _IOC_WRITE, 0xfe, 0xfc, 0x3fff), 0 },
		{ "IOC_BIG(0xfe,0xfc,0x3fff) arg=zbuf", _IOC(_IOC_READ | _IOC_WRITE, 0xfe, 0xfc, 0x3fff), 3 },
	};
	size_t i, ncases = sizeof(cases) / sizeof(cases[0]);
	int fd, ok_zero = 0, err_cnt = 0, timeout_cnt = 0;

	if (access(path, F_OK) != 0) {
		printf("[SKIP] %s (missing)\n", path);
		return 0;
	}

	printf("[NODE] %s\n", path);
	if (dry_run) {
		printf("  dry-run: would run open/close x%d and %zu ioctl probes\n",
		       OPEN_CLOSE_ITERS, ncases);
		return 0;
	}

	run_open_close_loop(path);

	fd = open_node(path);
	if (fd < 0) {
		printf("  open failed for ioctl probes: errno=%d (%s)\n",
		       errno, strerror(errno));
		return 0;
	}

	for (i = 0; i < ncases; i++) {
		unsigned long arg = 0;
		int rc;

		memset(&zbuf, 0, sizeof(zbuf));
		switch (cases[i].arg_kind) {
		case 0:
			arg = 0;
			break;
		case 1:
			arg = 0x1UL;
			break;
		case 2:
			arg = ~0UL;
			break;
		case 3:
			arg = (unsigned long)(uintptr_t)&zbuf;
			break;
		default:
			arg = 0;
			break;
		}

		g_timed_out = 0;
		alarm((unsigned int)timeout_sec);
		rc = ioctl(fd, cases[i].cmd, (void *)(uintptr_t)arg);
		alarm(0);

		if (g_timed_out || (rc < 0 && errno == EINTR)) {
			timeout_cnt++;
			printf("  [TIMEOUT] %s (>%ds)\n", cases[i].label, timeout_sec);
		} else if (rc == 0) {
			ok_zero++;
			printf("  [WARN rc=0] %s succeeded unexpectedly\n",
			       cases[i].label);
		} else {
			err_cnt++;
		}
	}

	close(fd);
	printf("  ioctls: rejected=%d unexpected_zero=%d timeouts=%d\n",
	       err_cnt, ok_zero, timeout_cnt);
	return timeout_cnt > 0 ? 1 : 0;
}

static void usage(const char *prog)
{
	fprintf(stderr,
		"Usage: %s [--only <dev-path>] [--timeout <sec>] [--dry-run]\n",
		prog);
}

int main(int argc, char **argv)
{
	struct sigaction sa;
	const char *only = NULL;
	int timeout_sec = 3;
	int dry_run = 0;
	int i, rc = 0;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--only") == 0 && i + 1 < argc) {
			only = argv[++i];
		} else if (strcmp(argv[i], "--timeout") == 0 && i + 1 < argc) {
			timeout_sec = atoi(argv[++i]);
			if (timeout_sec <= 0 || timeout_sec > 30) {
				fprintf(stderr, "Invalid timeout: %d (1..30)\n",
					timeout_sec);
				return 2;
			}
		} else if (strcmp(argv[i], "--dry-run") == 0) {
			dry_run = 1;
		} else if (strcmp(argv[i], "--help") == 0 ||
			   strcmp(argv[i], "-h") == 0) {
			usage(argv[0]);
			return 0;
		} else {
			usage(argv[0]);
			return 2;
		}
	}

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_alarm;
	sigemptyset(&sa.sa_mask);
	sa.sa_flags = 0;
	if (sigaction(SIGALRM, &sa, NULL) != 0) {
		perror("sigaction");
		return 1;
	}

	printf("pl2_ioctl_smoke: timeout=%ds dry_run=%d\n", timeout_sec, dry_run);
	if (only) {
		rc |= probe_node(only, timeout_sec, dry_run);
	} else {
		size_t n = sizeof(default_nodes) / sizeof(default_nodes[0]);
		size_t j;

		for (j = 0; j < n; j++)
			rc |= probe_node(default_nodes[j], timeout_sec, dry_run);
	}

	printf("Done. Inspect dmesg for KFENCE, UBSAN, sleeping-in-atomic, "
	       "list corruption, Oops, or WARNING.\n");
	return rc;
}
