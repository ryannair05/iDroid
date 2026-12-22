// SPDX-License-Identifier: GPL-3.0-or-later

// Positioned vector writes, and that no positioned read or write, seek or mapping reaches the
// descriptors ikernel holds in the process: its log (1000, kernel/log.h) and the running program's
// file (one from 2000 on, kernel/fileport.h).
#include <errno.h>
#include <fcntl.h>
#include <mach-o/dyld.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <unistd.h>

extern ssize_t __pwritev_nocancel(int, const struct iovec *, int, off_t);

static int private_fds(void) {
  enum { kLog = 1000, kFirst = 2000, kLast = 2300 };
  char b[64] = "";
  struct iovec v = {b, 1};
  uint64_t guard = 1;
#define REFUSED(call) \
  do { \
    errno = 0; \
    if ((call) != -1 || errno != EBADF) { printf("%s: errno %d\n", #call, errno); return 0; } \
  } while (0)
  REFUSED(pread(kLog, b, 1, 0));
  REFUSED(preadv(kLog, &v, 1, 0));
  REFUSED(pwrite(kLog, b, 0, 0));
  REFUSED(pwritev(kLog, &v, 0, 0));
  REFUSED(lseek(kLog, 0, SEEK_CUR));
  REFUSED(fcntl(kLog, F_GETFD));
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  REFUSED(syscall(SYS_guarded_pwrite_np, kLog, &guard, b, 0L, 0L));
#pragma clang diagnostic pop
  if (mmap(NULL, 1, PROT_READ, MAP_PRIVATE, kLog, 0) != MAP_FAILED || errno != EBADF) return 0;

  char path[1024], self[64];
  uint32_t size = sizeof path;
  if (_NSGetExecutablePath(path, &size)) return 0;
  int fd = open(path, O_RDONLY);
  if (fd < 0 || pread(fd, self, sizeof self, 0) != sizeof self) return 0;
  close(fd);
  for (int i = kFirst; i < kLast; ++i) {
    if (pread(i, b, sizeof b, 0) == sizeof b && !memcmp(b, self, sizeof b)) {
      printf("pread reads the program's file at %d\n", i);
      return 0;
    }
    void *p = mmap(NULL, sizeof self, PROT_READ, MAP_PRIVATE, i, 0);
    if (p == MAP_FAILED) continue;
    int same = !memcmp(p, self, sizeof self);
    munmap(p, sizeof self);
    if (same) { printf("mmap maps the program's file at %d\n", i); return 0; }
  }
  return 1;
}

int main(void) {
  char name[] = "/tmp/idroid_pwritev_XXXXXX";
  int fd = mkstemp(name);
  if (fd < 0 || unlink(name) || write(fd, "abcdefgh", 8) != 8) return 1;
  struct iovec pieces[] = {{"X", 1}, {"", 0}, {"YZ", 2}};
  char result[8];
  if (pwritev(fd, pieces, 3, 1) != 3 || __pwritev_nocancel(fd, pieces, 3, 5) != 3 ||
      lseek(fd, 0, SEEK_CUR) != 8 || pread(fd, result, sizeof result, 0) != sizeof result ||
      memcmp(result, "aXYZeXYZ", sizeof result)) return 1;
  if (pwritev(-1, pieces, 3, 0) != -1 || errno != EBADF) return 1;
  close(fd);
  if (!private_fds()) return 1;
  puts("done");
  return 0;
}
