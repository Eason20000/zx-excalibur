#ifndef ZX6K_IOCTL_H
#define ZX6K_IOCTL_H

int zx6k_ioctl_call(int fd, unsigned long request, void *arg);

#endif
