#ifndef LINUX_GUARDED_WRITE_H
#define LINUX_GUARDED_WRITE_H

#include <stdint.h>
#include <sys/uio.h>

long sys_guarded_write_np(int fd, const uint64_t* guardid, const void* buf, unsigned long nbyte);
long sys_guarded_pwrite_np(int fd, const uint64_t* guardid, const void* buf, unsigned long nbyte, long long offset);
long sys_guarded_writev_np(int fd, const uint64_t* guardid, struct iovec* iovp, int iovcnt);

#endif // LINUX_GUARDED_WRITE_H
