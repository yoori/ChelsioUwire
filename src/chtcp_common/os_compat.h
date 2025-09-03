#ifndef __OS_COMPAT_H__
#define __OS_COMPAT_H__

#include <linux/version.h>
#include <linux/types.h>
#include <linux/uaccess.h>

#include <linux/compat.h>

// make u64_to_user_ptr available for old kernels
#ifndef u64_to_user_ptr
#define u64_to_user_ptr(x) ((void __user *)(uintptr_t)(x))
#endif /* ifndef u64_to_user_ptr */

// make compat_ptr available
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 11, 0) || !defined(CONFIG_COMPAT)

typedef u32 compat_uptr_t;
/*
 A pointer passed in from user mode. This should not
 * be used for syscall parameters, just declare them
 * as pointers because the syscall entry code will have
 * appropriately converted them already.
 */
static inline void __user *compat_ptr(compat_uptr_t uptr)
{
        return (void __user *)(unsigned long)uptr;
}

#endif

static inline unsigned long check_that_compat_ptr_is_available(void)
{
        return (unsigned long)compat_ptr(0);
}

#endif /* ifndef __OS_COMPAT_H__ */
