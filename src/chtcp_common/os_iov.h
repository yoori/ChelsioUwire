#ifndef __OS_IOV_H__
#define __OS_IOV_H__

#include <uapi/linux/uio.h>

typedef struct iovec os_iov;

// universal vfs_writev, that use vfs_writev or vfs_iter_write depends on kernel version
ssize_t os_vfs_writev(struct file *file, os_iov* iov, unsigned long vlen, loff_t *ppos,
  rwf_t flags);

ssize_t os_vfs_readv(struct file *file, os_iov* iov, unsigned long vlen, loff_t *ppos,
  rwf_t flags);

#endif /* ifndef __OS_IOV_H__ */
