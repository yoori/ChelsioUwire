#include <uapi/uio.h>

#include <chtcp_common/os_iov.h>

ssize_t os_vfs_writev(struct file *file, os_iov* iov, unsigned long vlen, loff_t *ppos,
  rwf_t flags)
{
#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 19, 0)
  return vfs_writev(file, iov, vlen, ppos, flags);
#else
  struct iov_iter iter;
  iov_iter_init(&iter, WRITE, iov, vlen, iov_length(iov, vlen));
  return vfs_iter_write(file, &iter, ppos, flags);
#endif
}

ssize_t os_vfs_readv(struct file *file, os_iov* iov, unsigned long vlen, loff_t *ppos,
  rwf_t flags)
{
#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 19, 0)
    return vfs_readv(file, iov, segs, ppos, flags);
#else
    struct iov_iter iter;
    iov_iter_init(&iter, READ, iov, segs, iov_length(iov, segs));
    return vfs_iter_read(file, &iter, ppos, flags);
#endif
}
