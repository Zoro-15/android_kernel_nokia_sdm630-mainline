// SPDX-License-Identifier: Apache-2.0
/*
 * pl2_diag_init.c - Pre-exec diagnostic /init wrapper for Nokia 6.1 (PL2)
 *
 * Runs as PID 1 from the -android initramfs, captures /dev/kmsg from t=0.000s,
 * forks a diagnostic worker into a private mount namespace (CLONE_NEWNS), and
 * immediately hands PID 1 off to /system/bin/init via execv().
 *
 * Logging targets:
 *   1. Normal path: waits for first_stage_init to mount /metadata (logdump ext4)
 *      cleanly (avoiding e2fsck EBUSY), rotates pl2_kmsg.log -> pl2_kmsg.prev.log,
 *      writes bounded /metadata/pl2_kmsg.log with fsync(), and spawns bounded
 *      logcat (-r 1024 -n 1) once /dev/socket/logd appears.
 *   2. Fallback 1 (12s timeout): self-mounts PARTNAME=logdump ext4 inside private
 *      mount namespace, writes pl2_kmsg.log, fsyncs, and unmounts cleanly.
 *   3. Fallback 2 (15s UDC-idle or pl2.diag_usb=1): binds configfs acm.gs0
 *      (configs/c.2) on UDC a800000.dwc3 and streams /dev/kmsg from t=0.000s
 *      over /dev/ttyGS<N> to a host PC COM port.
 *   4. Optional ADB key injection: if /pl2_adbkey.pub was packed into ramdisk,
 *      appends it to /data/misc/adb/adb_keys once /data mounts.
 */

#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#ifndef EXT4_SUPER_MAGIC
#define EXT4_SUPER_MAGIC 0xef53
#endif

#ifndef F2FS_SUPER_MAGIC
#define F2FS_SUPER_MAGIC 0xf2f52010
#endif

#define KMSG_LOG_MAX_BYTES   (4U * 1024U * 1024U)
#define META_WAIT_TIMEOUT_MS 12000ULL
#define USB_WAIT_TIMEOUT_MS  15000ULL
#define LOOP_TICK_MS         50
#define UDC_NAME             "a800000.dwc3"
#define UDC_STATE_PATH       "/sys/class/udc/" UDC_NAME "/state"
#define CONFIGFS_MNT         "/mnt/config"
#define GADGET_BASE          CONFIGFS_MNT "/usb_gadget/pl2_diag"

static char g_adbkey[4096];
static size_t g_adbkey_len;

static uint64_t monotonic_ms(void)
{
	struct timespec ts;

	if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
		return 0;
	return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
}

static int write_all(int fd, const char *buf, size_t len)
{
	size_t off = 0;

	while (off < len) {
		ssize_t n = write(fd, buf + off, len - off);

		if (n < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		off += (size_t)n;
	}
	return 0;
}

static int write_str_file(const char *path, const char *val)
{
	int fd = open(path, O_WRONLY | O_TRUNC | O_CLOEXEC);
	int rc;

	if (fd < 0)
		return -1;
	rc = write_all(fd, val, strlen(val));
	close(fd);
	return rc;
}

static int read_str_file(const char *path, char *buf, size_t sz)
{
	int fd;
	ssize_t n;

	if (sz == 0)
		return -1;
	fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return -1;
	n = read(fd, buf, sz - 1);
	close(fd);
	if (n < 0)
		return -1;
	buf[n] = '\0';
	while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r' ||
			 buf[n - 1] == ' ' || buf[n - 1] == '\t')) {
		buf[--n] = '\0';
	}
	return 0;
}

static void kmsg_diag_print(const char *fmt, ...)
{
	char msg[512];
	char out[576];
	va_list ap;
	int fd;
	int n;

	va_start(ap, fmt);
	vsnprintf(msg, sizeof(msg), fmt, ap);
	va_end(ap);

	n = snprintf(out, sizeof(out), "<6>pl2_diag_init: %s\n", msg);
	if (n <= 0)
		return;

	fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
	if (fd >= 0) {
		if (write(fd, out, (size_t)n) < 0) {
			/* best-effort diagnostic print */
		}
		close(fd);
	}
}

static int cmdline_has_token(const char *cmdline, const char *token)
{
	size_t tlen = strlen(token);
	const char *p = cmdline;

	while ((p = strstr(p, token)) != NULL) {
		int start_ok = (p == cmdline || p[-1] == ' ' || p[-1] == '\t');
		char end_ch = p[tlen];
		int end_ok = (end_ch == '\0' || end_ch == ' ' ||
			      end_ch == '\t' || end_ch == '\n' || end_ch == '\r');
		if (start_ok && end_ok)
			return 1;
		p += tlen;
	}
	return 0;
}

static int is_supported_blk_fs(const char *fstype)
{
	return strcmp(fstype, "ext4") == 0 || strcmp(fstype, "f2fs") == 0;
}

static int verify_blk_mount_fd(int dir_fd)
{
	struct statfs sfs;

	if (dir_fd < 0)
		return 0;
	if (fstatfs(dir_fd, &sfs) != 0)
		return 0;
	return (uint64_t)sfs.f_type == EXT4_SUPER_MAGIC ||
	       (uint64_t)sfs.f_type == F2FS_SUPER_MAGIC;
}

/*
 * Parses /proc/1/mountinfo to check whether target_mp1 (or optional target_mp2)
 * is mounted with ext4 or f2fs in PID 1's mount namespace.
 */
static int find_pid1_mount(const char *target_mp1, const char *target_mp2,
			   char *out_mp, size_t out_mp_sz)
{
	FILE *fp = fopen("/proc/1/mountinfo", "re");
	char line[2048];
	int found = 0;

	if (!fp)
		return 0;

	while (fgets(line, sizeof(line), fp) != NULL) {
		char *save = NULL;
		char *tok;
		char *mp = NULL;
		char *fstype = NULL;
		int idx = 0;
		int seen_sep = 0;

		for (tok = strtok_r(line, " \t\r\n", &save); tok != NULL;
		     tok = strtok_r(NULL, " \t\r\n", &save)) {
			if (!seen_sep) {
				if (idx == 4)
					mp = tok;
				else if (strcmp(tok, "-") == 0)
					seen_sep = 1;
			} else {
				fstype = tok;
				break;
			}
			idx++;
		}

		if (mp && fstype && is_supported_blk_fs(fstype)) {
			if (strcmp(mp, target_mp1) == 0 ||
			    (target_mp2 && strcmp(mp, target_mp2) == 0)) {
				size_t mplen = strlen(mp);

				if (mplen < out_mp_sz) {
					memcpy(out_mp, mp, mplen + 1);
					found = 1;
				}
				break;
			}
		}
	}

	fclose(fp);
	return found;
}

static int find_pid1_mount_any(const char *target_mp)
{
	FILE *fp = fopen("/proc/1/mountinfo", "re");
	char line[2048];
	int found = 0;

	if (!fp)
		return 0;

	while (fgets(line, sizeof(line), fp) != NULL) {
		char *save = NULL;
		char *tok;
		int idx = 0;

		for (tok = strtok_r(line, " \t\r\n", &save); tok != NULL;
		     tok = strtok_r(NULL, " \t\r\n", &save)) {
			if (idx == 4 && strcmp(tok, target_mp) == 0) {
				found = 1;
				break;
			}
			if (idx >= 4)
				break;
			idx++;
		}
		if (found)
			break;
	}

	fclose(fp);
	return found;
}

static void preserve_pl2_modules(void)
{
	DIR *dir;
	struct dirent *de;
	int copied = 0;

	if (access("/pl2_modules/modules.load", R_OK) != 0)
		return;

	(void)mkdir("/mnt/pl2_modules", 0755);
	dir = opendir("/pl2_modules");
	if (!dir)
		return;

	while ((de = readdir(dir)) != NULL) {
		char src[512];
		char dst[512];
		struct stat st;
		char buf[8192];
		int sfd;
		int dfd;
		ssize_t r;

		if (strcmp(de->d_name, ".") == 0 ||
		    strcmp(de->d_name, "..") == 0)
			continue;

		snprintf(src, sizeof(src), "/pl2_modules/%s", de->d_name);
		if (stat(src, &st) != 0 || !S_ISREG(st.st_mode))
			continue;

		snprintf(dst, sizeof(dst), "/mnt/pl2_modules/%s", de->d_name);
		sfd = open(src, O_RDONLY | O_CLOEXEC);
		if (sfd < 0)
			continue;
		dfd = open(dst, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
		if (dfd < 0) {
			close(sfd);
			continue;
		}
		while ((r = read(sfd, buf, sizeof(buf))) != 0) {
			if (r < 0) {
				if (errno == EINTR)
					continue;
				break;
			}
			if (write_all(dfd, buf, (size_t)r) != 0)
				break;
		}
		close(dfd);
		close(sfd);
		copied++;
	}

	closedir(dir);
	kmsg_diag_print("staged %d files into /mnt/pl2_modules", copied);
}

static int try_load_pl2_modules(uint64_t elapsed_ms)
{
	int mod_dir_fd;
	int load_fd;
	pid_t pid;
	int wstatus = 0;

	if (access("/mnt/pl2_modules/modules.load", R_OK) != 0)
		return 1;

	if (!find_pid1_mount_any("/vendor/firmware_mnt") &&
	    !(find_pid1_mount_any("/vendor") && elapsed_ms >= 8000))
		return 0;

	mod_dir_fd = open("/mnt/pl2_modules", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (mod_dir_fd < 0) {
		kmsg_diag_print("open /mnt/pl2_modules failed: %d", errno);
		return 1;
	}

	load_fd = openat(mod_dir_fd, "modules.load", O_RDONLY | O_CLOEXEC);
	if (load_fd < 0) {
		kmsg_diag_print("openat modules.load failed: %d", errno);
		close(mod_dir_fd);
		return 1;
	}

	pid = fork();
	if (pid < 0) {
		kmsg_diag_print("fork for pl2_modules failed: %d", errno);
		close(load_fd);
		close(mod_dir_fd);
		return 1;
	}

	if (pid == 0) {
		int ns_fd;
		int root_fd;
		FILE *fp;
		char line[256];
		int loaded = 0;
		int failed = 0;

		ns_fd = open("/proc/1/ns/mnt", O_RDONLY | O_CLOEXEC);
		if (ns_fd < 0) {
			kmsg_diag_print("open /proc/1/ns/mnt failed: %d",
					errno);
			close(load_fd);
			close(mod_dir_fd);
			_exit(126);
		}
		root_fd = open("/proc/1/root",
			       O_RDONLY | O_DIRECTORY | O_CLOEXEC);
		if (root_fd < 0) {
			kmsg_diag_print("open /proc/1/root failed: %d", errno);
			close(ns_fd);
			close(load_fd);
			close(mod_dir_fd);
			_exit(126);
		}

		if (setns(ns_fd, CLONE_NEWNS) != 0) {
			kmsg_diag_print("setns /proc/1/ns/mnt failed: %d",
					errno);
			close(root_fd);
			close(ns_fd);
			close(load_fd);
			close(mod_dir_fd);
			_exit(126);
		}
		close(ns_fd);

		if (fchdir(root_fd) != 0 || chroot(".") != 0 ||
		    chdir("/") != 0) {
			kmsg_diag_print("chroot to /proc/1/root failed: %d",
					errno);
			close(root_fd);
			close(load_fd);
			close(mod_dir_fd);
			_exit(126);
		}
		close(root_fd);

		fp = fdopen(load_fd, "r");
		if (!fp) {
			kmsg_diag_print("fdopen modules.load failed: %d",
					errno);
			close(load_fd);
			close(mod_dir_fd);
			_exit(125);
		}

		while (fgets(line, sizeof(line), fp) != NULL) {
			const char *p = line;
			const char *mod_name;
			const char *slash;
			size_t len = strlen(line);
			int fd;
			long rc;

			while (len > 0 && (line[len - 1] == '\n' ||
					   line[len - 1] == '\r' ||
					   line[len - 1] == ' ' ||
					   line[len - 1] == '\t'))
				line[--len] = '\0';

			while (*p == ' ' || *p == '\t')
				p++;

			if (*p == '\0' || *p == '#')
				continue;

			slash = strrchr(p, '/');
			mod_name = slash ? (slash + 1) : p;
			if (*mod_name == '\0')
				continue;

			fd = openat(mod_dir_fd, mod_name, O_RDONLY | O_CLOEXEC);
			if (fd < 0) {
				kmsg_diag_print("module openat(%s) failed: %d",
						mod_name, errno);
				failed++;
				continue;
			}
			rc = syscall(__NR_finit_module, fd, "", 0);
			if (rc != 0 && errno != EEXIST) {
				kmsg_diag_print("finit_module(%s) failed: %d",
						mod_name, errno);
				failed++;
			} else {
				loaded++;
			}
			close(fd);
		}

		fclose(fp);
		close(mod_dir_fd);
		kmsg_diag_print("loaded %d pl2_modules (%d failed)",
				loaded, failed);
		_exit(0);
	}

	close(load_fd);
	close(mod_dir_fd);
	while (waitpid(pid, &wstatus, 0) < 0) {
		if (errno != EINTR) {
			kmsg_diag_print("waitpid pl2_modules failed: %d",
					errno);
			return 1;
		}
	}
	if (!WIFEXITED(wstatus) || WEXITSTATUS(wstatus) != 0) {
		kmsg_diag_print("pl2_modules loader child status=0x%x",
				wstatus);
	}
	return 1;
}

static int format_kmsg_record(const char *raw, size_t raw_len,
			      char *out, size_t out_sz)
{
	char tmp[8192];
	char *semi;
	unsigned long long seq = 0, ts_us = 0;
	int level = 6;
	size_t copy_len = raw_len < sizeof(tmp) - 1 ? raw_len : sizeof(tmp) - 1;
	size_t i;
	int prefix_len;
	char *msg;
	size_t msg_len;
	size_t out_pos;

	for (i = 0; i < copy_len; i++)
		tmp[i] = (raw[i] == '\0') ? ' ' : raw[i];
	tmp[copy_len] = '\0';

	semi = strchr(tmp, ';');
	if (semi && sscanf(tmp, "%d,%llu,%llu", &level, &seq, &ts_us) >= 3) {
		msg = semi + 1;
		while (*msg == '\n' || *msg == '\r')
			msg++;
		msg_len = strlen(msg);
		while (msg_len > 0 && (msg[msg_len - 1] == '\n' ||
				       msg[msg_len - 1] == '\r'))
			msg[--msg_len] = '\0';

		prefix_len = snprintf(out, out_sz, "[%5llu.%06llu] <%d> ",
				      ts_us / 1000000ULL,
				      ts_us % 1000000ULL,
				      level);
	} else {
		msg = tmp;
		msg_len = strlen(msg);
		while (msg_len > 0 && (msg[msg_len - 1] == '\n' ||
				       msg[msg_len - 1] == '\r'))
			msg[--msg_len] = '\0';
		prefix_len = 0;
	}

	if (prefix_len < 0 || (size_t)prefix_len >= out_sz - 2)
		return 0;

	out_pos = (size_t)prefix_len;
	for (i = 0; i < msg_len && out_pos < out_sz - 2; i++) {
		char ch = msg[i];

		if (ch == '\r')
			continue;
		if (ch == '\n') {
			out[out_pos++] = ' ';
			continue;
		}
		out[out_pos++] = ch;
	}
	out[out_pos++] = '\n';
	out[out_pos] = '\0';
	return (int)out_pos;
}

/*
 * Drains available records from kmsg_fd into file_fd up to KMSG_LOG_MAX_BYTES.
 * Returns 1 if any bytes were written, 0 on EAGAIN/cap, -1 on write error.
 */
static int drain_kmsg_to_file(int kmsg_fd, int file_fd, size_t *bytes_written,
			      int *capped)
{
	char raw[8192];
	char fmt[8400];
	int wrote_any = 0;

	if (kmsg_fd < 0 || file_fd < 0 || *capped)
		return 0;

	for (;;) {
		ssize_t n = read(kmsg_fd, raw, sizeof(raw) - 1);
		int flen;

		if (n < 0) {
			if (errno == EINTR)
				continue;
			if (errno == EPIPE)
				continue;
			if (errno == EAGAIN)
				break;
			break;
		}
		if (n == 0)
			break;

		flen = format_kmsg_record(raw, (size_t)n, fmt, sizeof(fmt));
		if (flen <= 0)
			continue;

		if (*bytes_written + (size_t)flen > KMSG_LOG_MAX_BYTES) {
			static const char trunc_msg[] =
				"[pl2_diag_init] log capped at 4 MiB\n";
			(void)write_all(file_fd, trunc_msg,
					sizeof(trunc_msg) - 1);
			*capped = 1;
			wrote_any = 1;
			break;
		}

		if (write_all(file_fd, fmt, (size_t)flen) != 0)
			return -1;
		*bytes_written += (size_t)flen;
		wrote_any = 1;
	}

	return wrote_any;
}

static int find_partname_dev(const char *partname, unsigned int *maj_out,
			     unsigned int *min_out)
{
	DIR *dir = opendir("/sys/class/block");
	struct dirent *de;
	int found = 0;

	if (!dir)
		return 0;

	while ((de = readdir(dir)) != NULL) {
		char path[PATH_MAX];
		FILE *fp;
		char line[256];
		unsigned int maj = 0, min = 0;
		int has_maj = 0, has_min = 0, match = 0;

		if (de->d_name[0] == '.')
			continue;

		snprintf(path, sizeof(path), "/sys/class/block/%s/uevent",
			 de->d_name);
		fp = fopen(path, "re");
		if (!fp)
			continue;

		while (fgets(line, sizeof(line), fp) != NULL) {
			size_t len = strlen(line);

			while (len > 0 && (line[len - 1] == '\n' ||
					   line[len - 1] == '\r'))
				line[--len] = '\0';

			if (strncmp(line, "MAJOR=", 6) == 0) {
				maj = (unsigned int)strtoul(line + 6, NULL, 10);
				has_maj = 1;
			} else if (strncmp(line, "MINOR=", 6) == 0) {
				min = (unsigned int)strtoul(line + 6, NULL, 10);
				has_min = 1;
			} else if (strncmp(line, "PARTNAME=", 9) == 0) {
				if (strcmp(line + 9, partname) == 0)
					match = 1;
			}
		}
		fclose(fp);

		if (match && has_maj && has_min) {
			*maj_out = maj;
			*min_out = min;
			found = 1;
			break;
		}
	}

	closedir(dir);
	return found;
}

static int open_metadata_kmsg_file(int dir_fd, int append_only)
{
	int flags = O_WRONLY | O_CREAT | O_CLOEXEC;

	if (append_only) {
		flags |= O_APPEND;
	} else {
		(void)renameat(dir_fd, "pl2_kmsg.log",
			       dir_fd, "pl2_kmsg.prev.log");
		flags |= O_TRUNC;
	}
	return openat(dir_fd, "pl2_kmsg.log", flags, 0644);
}

static void run_metadata_fallback(int kmsg_fd, size_t *bytes_written,
				  int *capped, int *wrote_fallback)
{
	unsigned int maj = 0, min = 0;
	int dir_fd = -1;
	int out_fd = -1;

	if (!find_partname_dev("logdump", &maj, &min)) {
		kmsg_diag_print("fallback: PARTNAME=logdump not found");
		return;
	}

	unlink("/mnt/logdump_blk");
	if (mknod("/mnt/logdump_blk", S_IFBLK | 0600, makedev(maj, min)) != 0) {
		kmsg_diag_print("fallback: mknod(%u:%u) failed: %d",
				maj, min, errno);
		return;
	}
	(void)mkdir("/mnt/logdump", 0755);

	if (mount("/mnt/logdump_blk", "/mnt/logdump", "ext4",
		  MS_NOATIME | MS_NODEV | MS_NOSUID, "discard") != 0) {
		if (errno != EINVAL ||
		    mount("/mnt/logdump_blk", "/mnt/logdump", "ext4",
			  MS_NOATIME | MS_NODEV | MS_NOSUID, NULL) != 0) {
			kmsg_diag_print("fallback: mount logdump failed: %d",
					errno);
			return;
		}
	}

	dir_fd = open("/mnt/logdump", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (dir_fd >= 0) {
		out_fd = open_metadata_kmsg_file(dir_fd, 0);
		if (out_fd >= 0) {
			(void)drain_kmsg_to_file(kmsg_fd, out_fd,
						 bytes_written, capped);
			(void)fsync(out_fd);
			close(out_fd);
			*wrote_fallback = 1;
			kmsg_diag_print("fallback: wrote %zu bytes to logdump",
					*bytes_written);
		}
		close(dir_fd);
	}

	if (umount("/mnt/logdump") != 0)
		(void)umount2("/mnt/logdump", MNT_DETACH);
}

static pid_t spawn_logcat(void)
{
	pid_t pid;
	int ns_fd;
	int root_fd;
	char *const argv[] = {
		"/system/bin/logcat",
		"-b", "all",
		"-v", "threadtime",
		"-f", "/metadata/pl2_logcat.log",
		"-r", "1024",
		"-n", "1",
		NULL
	};

	if (access("/proc/1/root/dev/socket/logd", F_OK) != 0)
		return -1;
	if (access("/proc/1/root/system/bin/logcat", X_OK) != 0)
		return -1;

	pid = fork();
	if (pid != 0)
		return pid;

	ns_fd = open("/proc/1/ns/mnt", O_RDONLY | O_CLOEXEC);
	if (ns_fd < 0)
		_exit(126);
	root_fd = open("/proc/1/root", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (root_fd < 0) {
		close(ns_fd);
		_exit(126);
	}
	if (setns(ns_fd, CLONE_NEWNS) != 0) {
		close(root_fd);
		close(ns_fd);
		_exit(126);
	}
	close(ns_fd);

	if (fchdir(root_fd) != 0 || chroot(".") != 0 || chdir("/") != 0) {
		close(root_fd);
		_exit(126);
	}
	close(root_fd);

	{
		int null_fd = open("/dev/null", O_RDWR | O_CLOEXEC);

		if (null_fd >= 0) {
			(void)dup2(null_fd, STDIN_FILENO);
			(void)dup2(null_fd, STDOUT_FILENO);
			(void)dup2(null_fd, STDERR_FILENO);
			if (null_fd > STDERR_FILENO)
				close(null_fd);
		}
	}

	execv("/system/bin/logcat", argv);
	_exit(127);
}

static int udc_is_configured(void)
{
	char state[64];

	if (read_str_file(UDC_STATE_PATH, state, sizeof(state)) != 0)
		return 0;
	return strcmp(state, "configured") == 0;
}

static void mkdir_ignore_exists(const char *path, mode_t mode)
{
	if (mkdir(path, mode) != 0 && errno != EEXIST)
		kmsg_diag_print("mkdir %s failed: %d", path, errno);
}

static void unbind_existing_gadgets(void)
{
	DIR *dir = opendir(CONFIGFS_MNT "/usb_gadget");
	struct dirent *de;

	if (!dir)
		return;

	while ((de = readdir(dir)) != NULL) {
		char udc_path[PATH_MAX];
		char cur_udc[128];

		if (de->d_name[0] == '.' ||
		    strcmp(de->d_name, "pl2_diag") == 0)
			continue;

		snprintf(udc_path, sizeof(udc_path),
			 CONFIGFS_MNT "/usb_gadget/%s/UDC", de->d_name);
		if (read_str_file(udc_path, cur_udc, sizeof(cur_udc)) == 0 &&
		    strcmp(cur_udc, UDC_NAME) == 0) {
			kmsg_diag_print("unbinding existing %s UDC (%s)",
					de->d_name, cur_udc);
			(void)write_str_file(udc_path, "\n");
		}
	}

	closedir(dir);
}

static int setup_usb_acm_gadget(unsigned int *port_num_out)
{
	char port_buf[32];

	(void)mkdir(CONFIGFS_MNT, 0755);
	(void)mount("none", CONFIGFS_MNT, "configfs",
		    MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL);

	unbind_existing_gadgets();

	mkdir_ignore_exists(CONFIGFS_MNT "/usb_gadget", 0755);
	mkdir_ignore_exists(GADGET_BASE, 0755);

	(void)write_str_file(GADGET_BASE "/idVendor", "0x0525\n");
	(void)write_str_file(GADGET_BASE "/idProduct", "0xa4a7\n");
	(void)write_str_file(GADGET_BASE "/bcdDevice", "0x0100\n");
	(void)write_str_file(GADGET_BASE "/bcdUSB", "0x0200\n");
	(void)write_str_file(GADGET_BASE "/bDeviceClass", "0x02\n");
	(void)write_str_file(GADGET_BASE "/bDeviceSubClass", "0x00\n");
	(void)write_str_file(GADGET_BASE "/bDeviceProtocol", "0x00\n");

	mkdir_ignore_exists(GADGET_BASE "/strings", 0755);
	mkdir_ignore_exists(GADGET_BASE "/strings/0x409", 0755);
	(void)write_str_file(GADGET_BASE "/strings/0x409/serialnumber",
			     "PL2DIAG01\n");
	(void)write_str_file(GADGET_BASE "/strings/0x409/manufacturer",
			     "Nokia\n");
	(void)write_str_file(GADGET_BASE "/strings/0x409/product",
			     "PL2 Diag Serial\n");

	mkdir_ignore_exists(GADGET_BASE "/functions", 0755);
	mkdir_ignore_exists(GADGET_BASE "/functions/acm.gs0", 0755);

	mkdir_ignore_exists(GADGET_BASE "/configs", 0755);
	mkdir_ignore_exists(GADGET_BASE "/configs/c.2", 0755);
	(void)write_str_file(GADGET_BASE "/configs/c.2/MaxPower", "500\n");
	(void)write_str_file(GADGET_BASE "/configs/c.2/bmAttributes", "0x80\n");
	mkdir_ignore_exists(GADGET_BASE "/configs/c.2/strings", 0755);
	mkdir_ignore_exists(GADGET_BASE "/configs/c.2/strings/0x409", 0755);
	(void)write_str_file(GADGET_BASE
			     "/configs/c.2/strings/0x409/configuration",
			     "CDC ACM\n");

	if (symlink(GADGET_BASE "/functions/acm.gs0",
		    GADGET_BASE "/configs/c.2/acm.gs0") != 0 &&
	    errno != EEXIST) {
		kmsg_diag_print("symlink acm.gs0 failed: %d", errno);
		return -1;
	}

	*port_num_out = 0;
	if (read_str_file(GADGET_BASE "/functions/acm.gs0/port_num",
			  port_buf, sizeof(port_buf)) == 0) {
		*port_num_out = (unsigned int)strtoul(port_buf, NULL, 10);
	}

	if (write_str_file(GADGET_BASE "/UDC", UDC_NAME "\n") != 0) {
		kmsg_diag_print("bind UDC %s failed: %d", UDC_NAME, errno);
		return -1;
	}

	kmsg_diag_print("bound acm.gs0 (ttyGS%u) to %s",
			*port_num_out, UDC_NAME);
	return 0;
}

static int open_ttygs(unsigned int port_num)
{
	char dev_path[64];
	char sys_dev_path[128];
	char dev_str[32];
	struct termios tio;
	int fd;
	unsigned int maj, min;

	snprintf(dev_path, sizeof(dev_path), "/dev/ttyGS%u", port_num);
	fd = open(dev_path, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0 && errno == ENOENT) {
		snprintf(sys_dev_path, sizeof(sys_dev_path),
			 "/sys/class/tty/ttyGS%u/dev", port_num);
		if (read_str_file(sys_dev_path, dev_str,
				  sizeof(dev_str)) == 0 &&
		    sscanf(dev_str, "%u:%u", &maj, &min) == 2) {
			unlink("/mnt/ttyGS");
			if (mknod("/mnt/ttyGS", S_IFCHR | 0600,
				  makedev(maj, min)) == 0) {
				fd = open("/mnt/ttyGS",
					  O_RDWR | O_NOCTTY | O_NONBLOCK |
					  O_CLOEXEC);
			}
		}
	}
	if (fd < 0)
		return -1;

	if (tcgetattr(fd, &tio) == 0) {
		cfmakeraw(&tio);
		tio.c_oflag |= (OPOST | ONLCR);
		cfsetispeed(&tio, B115200);
		cfsetospeed(&tio, B115200);
		(void)tcsetattr(fd, TCSANOW, &tio);
	}

	return fd;
}

/*
 * Streams kmsg_fd records to tty_fd while UDC is configured.
 * Returns 0 on normal progress/EAGAIN, -1 if tty_fd hit a fatal write error.
 */
static int pump_kmsg_to_usb(int kmsg_fd, int tty_fd,
			    char *pending, size_t *pending_len,
			    size_t *pending_off, size_t pending_cap)
{
	char raw[8192];

	if (kmsg_fd < 0 || tty_fd < 0 || !udc_is_configured())
		return 0;

	for (;;) {
		if (*pending_off < *pending_len) {
			ssize_t n = write(tty_fd, pending + *pending_off,
					  *pending_len - *pending_off);
			if (n < 0) {
				if (errno == EINTR)
					continue;
				if (errno == EAGAIN || errno == EWOULDBLOCK)
					return 0;
				return -1;
			}
			if (n == 0)
				return 0;
			*pending_off += (size_t)n;
			if (*pending_off < *pending_len)
				return 0;
			*pending_len = 0;
			*pending_off = 0;
		}

		for (;;) {
			ssize_t r = read(kmsg_fd, raw, sizeof(raw) - 1);
			int flen;

			if (r < 0) {
				if (errno == EINTR || errno == EPIPE)
					continue;
				return 0;
			}
			if (r == 0)
				return 0;

			flen = format_kmsg_record(raw, (size_t)r,
						  pending, pending_cap);
			if (flen > 0) {
				*pending_len = (size_t)flen;
				*pending_off = 0;
				break;
			}
		}
	}
}

static int try_install_adbkey(void)
{
	char data_mp[128];
	int data_fd;
	int keys_fd;
	char existing[16384];
	ssize_t n;
	int already = 0;

	int need_leading_nl = 0;

	if (g_adbkey_len == 0)
		return 1;
	if (!find_pid1_mount("/data", NULL, data_mp, sizeof(data_mp)))
		return 0;

	data_fd = open("/proc/1/root/data", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (data_fd < 0)
		return 0;
	if (!verify_blk_mount_fd(data_fd)) {
		close(data_fd);
		return 0;
	}
	close(data_fd);

	(void)mkdir("/proc/1/root/data/misc", 01771);
	(void)mkdir("/proc/1/root/data/misc/adb", 02750);
	if (chown("/proc/1/root/data/misc/adb", 1000, 2000) != 0) {
		/* best-effort ownership fixup */
	}

	keys_fd = open("/proc/1/root/data/misc/adb/adb_keys",
		       O_RDONLY | O_CLOEXEC);
	if (keys_fd >= 0) {
		n = read(keys_fd, existing, sizeof(existing) - 1);
		if (n > 0) {
			existing[n] = '\0';
			if (strstr(existing, g_adbkey) != NULL)
				already = 1;
			else if (existing[n - 1] != '\n')
				need_leading_nl = 1;
		}
		close(keys_fd);
	}

	if (!already) {
		keys_fd = open("/proc/1/root/data/misc/adb/adb_keys",
			       O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0640);
		if (keys_fd < 0)
			return 0;
		if (need_leading_nl)
			(void)write_all(keys_fd, "\n", 1);
		(void)write_all(keys_fd, g_adbkey, g_adbkey_len);
		(void)write_all(keys_fd, "\n", 1);
		if (fchown(keys_fd, 1000, 2000) != 0) {
			/* best-effort ownership fixup */
		}
		(void)fchmod(keys_fd, 0640);
		(void)fsync(keys_fd);
		close(keys_fd);
		kmsg_diag_print("installed /pl2_adbkey.pub into /data/misc/adb/adb_keys");
	}

	return 1;
}

static void run_diag_worker(int kmsg_meta_fd, int kmsg_usb_fd, int sync_write_fd)
{
	char cmdline[4096];
	int force_usb = 0;
	uint64_t start_ms;
	uint64_t last_sync_ms;
	uint64_t last_logcat_try_ms = 0;
	int meta_dir_fd = -1;
	int kmsg_out_fd = -1;
	size_t meta_bytes = 0;
	int meta_capped = 0;
	int meta_fallback_done = 0;
	int wrote_fallback = 0;
	int dirty_since_sync = 0;
	pid_t logcat_pid = -1;
	int logcat_retries = 0;
	int usb_attempted = 0;
	int usb_gadget_ready = 0;
	int tty_fd = -1;
	unsigned int tty_port = 0;
	char usb_pending[8400];
	size_t usb_pending_len = 0;
	size_t usb_pending_off = 0;
	int adbkey_done = (g_adbkey_len == 0);
	int modules_done = 0;

	(void)setsid();
	(void)signal(SIGPIPE, SIG_IGN);

	if (unshare(CLONE_NEWNS) == 0)
		(void)mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL);

	(void)mount("proc", "/proc", "proc",
		    MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL);
	(void)mount("sysfs", "/sys", "sysfs",
		    MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL);
	(void)mount("tmpfs", "/mnt", "tmpfs",
		    MS_NOSUID | MS_NODEV, "size=64M,mode=0755");

	preserve_pl2_modules();
	if (sync_write_fd >= 0)
		close(sync_write_fd);

	if (read_str_file("/proc/cmdline", cmdline, sizeof(cmdline)) == 0)
		force_usb = cmdline_has_token(cmdline, "pl2.diag_usb=1");

	start_ms = monotonic_ms();
	last_sync_ms = start_ms;

	for (;;) {
		uint64_t now_ms = monotonic_ms();
		uint64_t elapsed_ms = now_ms - start_ms;
		char meta_mp[128];
		int wstatus;

		if (kmsg_out_fd < 0 &&
		    find_pid1_mount("/metadata", "/system/metadata",
				    meta_mp, sizeof(meta_mp))) {
			char proc_meta_path[256];

			snprintf(proc_meta_path, sizeof(proc_meta_path),
				 "/proc/1/root%s", meta_mp);
			meta_dir_fd = open(proc_meta_path,
					   O_RDONLY | O_DIRECTORY | O_CLOEXEC);
			if (meta_dir_fd >= 0 &&
			    verify_blk_mount_fd(meta_dir_fd)) {
				kmsg_out_fd = open_metadata_kmsg_file(
					meta_dir_fd, wrote_fallback);
				if (kmsg_out_fd >= 0) {
					wrote_fallback = 1;
					kmsg_diag_print(
						"logging kmsg to %s/pl2_kmsg.log",
						meta_mp);
				}
			} else if (meta_dir_fd >= 0) {
				close(meta_dir_fd);
				meta_dir_fd = -1;
			}
		}

		if (kmsg_out_fd >= 0) {
			int rc = drain_kmsg_to_file(kmsg_meta_fd, kmsg_out_fd,
						    &meta_bytes, &meta_capped);
			if (rc > 0)
				dirty_since_sync = 1;
			else if (rc < 0) {
				close(kmsg_out_fd);
				kmsg_out_fd = -1;
			}
			if (kmsg_out_fd >= 0 && dirty_since_sync &&
			    (now_ms - last_sync_ms >= 500 || meta_capped)) {
				(void)fsync(kmsg_out_fd);
				last_sync_ms = now_ms;
				dirty_since_sync = 0;
			}
		} else if (!meta_fallback_done &&
			   elapsed_ms >= META_WAIT_TIMEOUT_MS) {
			meta_fallback_done = 1;
			run_metadata_fallback(kmsg_meta_fd, &meta_bytes,
					      &meta_capped, &wrote_fallback);
		}

		if (logcat_pid > 0) {
			pid_t r = waitpid(logcat_pid, &wstatus, WNOHANG);

			if (r == logcat_pid)
				logcat_pid = -1;
		}
		if (meta_dir_fd >= 0 && logcat_pid < 0 &&
		    logcat_retries < 6 &&
		    (now_ms - last_logcat_try_ms >= 2000)) {
			last_logcat_try_ms = now_ms;
			logcat_pid = spawn_logcat();
			if (logcat_pid > 0) {
				logcat_retries++;
				kmsg_diag_print("started logcat pid=%d",
						(int)logcat_pid);
			}
		}

		if (!adbkey_done && elapsed_ms >= 3000)
			adbkey_done = try_install_adbkey();

		if (!modules_done && elapsed_ms >= 2000)
			modules_done = try_load_pl2_modules(elapsed_ms);

		if (!usb_attempted &&
		    (force_usb ||
		     (elapsed_ms >= USB_WAIT_TIMEOUT_MS &&
		      !udc_is_configured()))) {
			usb_attempted = 1;
			if (setup_usb_acm_gadget(&tty_port) == 0) {
				usb_gadget_ready = 1;
				tty_fd = open_ttygs(tty_port);
			}
		}

		if (usb_gadget_ready && tty_fd < 0)
			tty_fd = open_ttygs(tty_port);

		if (tty_fd >= 0) {
			if (pump_kmsg_to_usb(kmsg_usb_fd, tty_fd,
					     usb_pending, &usb_pending_len,
					     &usb_pending_off,
					     sizeof(usb_pending)) < 0) {
				close(tty_fd);
				tty_fd = -1;
				usb_pending_len = 0;
				usb_pending_off = 0;
			}
		}

		{
			struct pollfd pfds[2];
			nfds_t nfds = 0;

			if (kmsg_out_fd >= 0 && !meta_capped &&
			    kmsg_meta_fd >= 0) {
				pfds[nfds].fd = kmsg_meta_fd;
				pfds[nfds].events = POLLIN;
				pfds[nfds].revents = 0;
				nfds++;
			}
			if (tty_fd >= 0 && udc_is_configured()) {
				if (usb_pending_off < usb_pending_len) {
					pfds[nfds].fd = tty_fd;
					pfds[nfds].events = POLLOUT;
					pfds[nfds].revents = 0;
					nfds++;
				} else if (kmsg_usb_fd >= 0) {
					pfds[nfds].fd = kmsg_usb_fd;
					pfds[nfds].events = POLLIN;
					pfds[nfds].revents = 0;
					nfds++;
				}
			}

			if (nfds > 0)
				(void)poll(pfds, nfds, LOOP_TICK_MS);
			else
				(void)poll(NULL, 0, LOOP_TICK_MS);
		}
	}
}

static void preload_adbkey(void)
{
	int fd = open("/pl2_adbkey.pub", O_RDONLY | O_CLOEXEC);
	ssize_t n;

	if (fd < 0)
		return;
	n = read(fd, g_adbkey, sizeof(g_adbkey) - 1);
	close(fd);
	if (n > 0) {
		while (n > 0 && (g_adbkey[n - 1] == '\n' ||
				 g_adbkey[n - 1] == '\r' ||
				 g_adbkey[n - 1] == ' ' ||
				 g_adbkey[n - 1] == '\t'))
			n--;
		g_adbkey[n] = '\0';
		g_adbkey_len = (size_t)n;
	}
}

int main(int argc, char *argv[])
{
	int kmsg_meta_fd;
	int kmsg_usb_fd;
	int sync_pipe[2] = { -1, -1 };
	pid_t pid;

	(void)argc;

	if (getpid() != 1) {
		fprintf(stderr, "pl2_diag_init: must run as PID 1 (/init)\n");
		return 1;
	}

	preload_adbkey();

	kmsg_meta_fd = open("/dev/kmsg", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (kmsg_meta_fd < 0 && errno == ENOENT) {
		(void)mknod("/dev/kmsg", S_IFCHR | 0600, makedev(1, 11));
		kmsg_meta_fd = open("/dev/kmsg",
				    O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	}
	kmsg_usb_fd = open("/dev/kmsg", O_RDONLY | O_NONBLOCK | O_CLOEXEC);

	if (pipe2(sync_pipe, O_CLOEXEC) != 0) {
		sync_pipe[0] = -1;
		sync_pipe[1] = -1;
	}

	pid = fork();
	if (pid == 0) {
		if (sync_pipe[0] >= 0)
			close(sync_pipe[0]);
		run_diag_worker(kmsg_meta_fd, kmsg_usb_fd, sync_pipe[1]);
		_exit(0);
	}

	if (sync_pipe[1] >= 0)
		close(sync_pipe[1]);
	if (sync_pipe[0] >= 0) {
		if (pid > 0) {
			char ch;

			for (;;) {
				ssize_t r = read(sync_pipe[0], &ch, 1);

				if (r == 0 || (r < 0 && errno != EINTR))
					break;
			}
		}
		close(sync_pipe[0]);
	}

	if (kmsg_meta_fd >= 0)
		close(kmsg_meta_fd);
	if (kmsg_usb_fd >= 0)
		close(kmsg_usb_fd);

	execv("/system/bin/init", argv);

	kmsg_diag_print("execv(/system/bin/init) failed: %d", errno);
	for (;;)
		pause();
	return 1;
}
