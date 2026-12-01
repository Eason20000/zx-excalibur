#include "ioctl.h"

#include <errno.h>
#include <sys/ioctl.h>

int zx6k_ioctl_call(int fd, unsigned long request, void *arg)
{
  if (ioctl(fd, request, arg) < 0)
    return -errno;
  return 0;
}
