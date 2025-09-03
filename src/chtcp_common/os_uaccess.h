#ifndef __OS_UACCESS_H__
#define __OS_UACCESS_H__

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0)

#include <linux/uaccess.h>

// declare dummy get_fs, get_ds, set_fs
typedef unsigned long mm_segment_t;
#define set_fs(x) do {} while (0)
#define get_fs() (0)
#define get_ds() (0)

#elif (LINUX_VERSION_CODE < KERNEL_VERSION(5, 0, 0) && LINUX_VERSION_CODE >= KERNEL_VERSION(4, 18, 0))

#include <asm/processor.h>
#include <asm/uaccess.h>

#else

#include <asm/uaccess.h>

#endif

#endif /* ifndef __OS_UACCESS_H__ */
