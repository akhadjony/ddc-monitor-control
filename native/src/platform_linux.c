/* Linux backend: the real file and /dev/i2c-N system calls behind linux_discovery.c and
 * linux_i2c.c, which hold all the logic (and the safety rules) and are tested on every OS.
 * Linux only. Never prints: stdout belongs to native messaging. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "display.h"
#include "linux_discovery.h"
#include "linux_i2c.h"

/* ---- sysfs ---- */

static int sys_list_dir(void *ctx, const char *path, char names[][64], int max) {
  (void)ctx;
  DIR *dir = opendir(path);
  if (!dir) return -1;
  int n = 0;
  struct dirent *e;
  while (n < max && (e = readdir(dir)) != NULL) {
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
    size_t len = strlen(e->d_name);
    if (len >= 64) continue;
    memcpy(names[n++], e->d_name, len + 1);
  }
  closedir(dir);
  return n;
}

static long sys_read_file(void *ctx, const char *path, uint8_t *buf, size_t cap) {
  (void)ctx;
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return -1;
  size_t total = 0;
  while (total < cap) {
    ssize_t n = read(fd, buf + total, cap - total);
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) {
      close(fd);
      return -1;
    }
    if (n == 0) break;
    total += (size_t)n;
  }
  close(fd);
  return (long)total;
}

static int sys_read_link_base(void *ctx, const char *path, char *out, size_t cap) {
  (void)ctx;
  char target[4096];
  ssize_t n = readlink(path, target, sizeof target - 1);
  if (n < 0) return -1;
  target[n] = '\0';
  const char *base = strrchr(target, '/');
  base = base ? base + 1 : target;
  size_t len = strlen(base);
  if (len + 1 > cap) return -1;
  memcpy(out, base, len + 1);
  return 0;
}

static int sys_exists(void *ctx, const char *path) {
  (void)ctx;
  return access(path, F_OK) == 0;
}

/* ---- /dev/i2c-N ---- */

static linux_open_result sys_open_bus(void *ctx, int bus, int *handle) {
  (void)ctx;
  char path[32];
  snprintf(path, sizeof path, "/dev/i2c-%d", bus);
  int fd;
  do fd = open(path, O_RDWR | O_CLOEXEC);
  while (fd < 0 && errno == EINTR);
  if (fd >= 0) {
    *handle = fd;
    return LINUX_OPEN_OK;
  }
  /* ENODEV/ENXIO: a static node with no i2c-dev driver behind it. */
  if (errno == ENOENT || errno == ENODEV || errno == ENXIO) return LINUX_OPEN_MISSING;
  if (errno == EACCES || errno == EPERM) return LINUX_OPEN_DENIED;
  return LINUX_OPEN_ERROR;
}

static int sys_set_address(void *ctx, int handle, uint8_t addr, int *busy) {
  (void)ctx;
  *busy = 0;
  /* I2C_SLAVE, never I2C_SLAVE_FORCE: an address a kernel driver owns is left alone. */
  if (ioctl(handle, I2C_SLAVE, (long)addr) == 0) return 0;
  if (errno == EBUSY) *busy = 1;
  return -1;
}

/* One write() or read() is one I2C transaction, so a short transfer is an error, not
 * something to continue. */
static int sys_write(void *ctx, int handle, const uint8_t *buf, size_t n) {
  (void)ctx;
  ssize_t r;
  do r = write(handle, buf, n);
  while (r < 0 && errno == EINTR);
  return r >= 0 && (size_t)r == n ? 0 : -1;
}

static int sys_read(void *ctx, int handle, uint8_t *buf, size_t n) {
  (void)ctx;
  ssize_t r;
  do r = read(handle, buf, n);
  while (r < 0 && errno == EINTR);
  return r >= 0 && (size_t)r == n ? 0 : -1;
}

static void sys_close_bus(void *ctx, int handle) {
  (void)ctx;
  close(handle);
}

static void sys_sleep_us(void *ctx, unsigned us) {
  (void)ctx;
  struct timespec ts = {(time_t)(us / 1000000u), (long)(us % 1000000u) * 1000L};
  while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {
  }
}

/* ---- platform entry points ---- */

const char *ddc_platform_name(void) { return "linux"; }

int ddc_platform_enumerate(ddc_display *out, int max) {
  static const linux_fs fs = {sys_list_dir, sys_read_file, sys_read_link_base, sys_exists, NULL};
  static const linux_io io = {sys_open_bus, sys_set_address, sys_write, sys_read,
                              sys_close_bus, sys_sleep_us, NULL};
  return linux_enumerate_with(&fs, &io, "/sys", out, max);
}
