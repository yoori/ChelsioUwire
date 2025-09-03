/*
 * kernel timer function wrappers
 */
#include <linux/version.h>
#include <linux/jiffies.h>
#include <linux/timer.h>
#include <linux/sched.h>
#include <linux/param.h>
#include <common/iscsi_common.h>
#include <common/os_export.h>

void os_timer_stop(void *tp)
{
	struct timer_list *timer = (struct timer_list *) tp;
	del_timer(timer);
}

unsigned long os_get_timestamp(void)
{
        return jiffies;
}

#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 15, 0)

void   *os_timer_alloc(char wait)
{
	struct timer_list *timer;
	timer = os_alloc(sizeof(struct timer_list), wait, 1);
	return (void *) timer;
}

void os_timer_free(void *tp)
{
	os_free(tp);
}

int os_timer_init(void *tp, void *privdata)
{
	struct timer_list *timer = (struct timer_list *) tp;

	init_timer(timer);
	timer->data = (ulong) privdata;
	del_timer(timer);
	return 0;
}

void os_timer_start(void *tp, int tm_sec, void (*fp) (unsigned long))
{
	struct timer_list *timer = (struct timer_list *) tp;

	del_timer(timer);
	timer->function = fp;
	timer->expires = 0;
	if (tm_sec)
		timer->expires += tm_sec * HZ;
	timer->expires += jiffies;
	add_timer(timer);
}

#else

struct timer_wrap
{
	struct timer_list timer;
	void (*callback)(unsigned long);
	unsigned long data;
};

static void timer_wrap_callback(struct timer_list* tl)
{
	struct timer_wrap *timer_w = from_timer(timer_w, tl, timer);
	timer_w->callback(timer_w->data);
}

void   *os_timer_alloc(char wait)
{
	struct timer_wrap *timer_w;

	timer_w = os_alloc(sizeof(struct timer_wrap), wait, 1);
	return (void *) &timer_w->timer;
}

void os_timer_free(void *tp)
{
	struct timer_wrap *timer_w = from_timer(timer_w, tp, timer);
	os_free(timer_w);
}

int os_timer_init(void *tp, void *privdata)
{
	struct timer_wrap *timer_w;
	struct timer_list *timer = (struct timer_list *) tp;

	timer_w = from_timer(timer_w, timer, timer);
	timer_w->data = (ulong) privdata;
	timer_setup(timer, timer_wrap_callback, 0);
	del_timer(timer);
	return 0;
}

void os_timer_start(void *tp, int tm_sec, void (*fp) (unsigned long))
{
	struct timer_wrap *timer_w;
	struct timer_list *timer = (struct timer_list *) tp;

	del_timer(timer);
	timer->function = &timer_wrap_callback;
	timer_w = from_timer(timer_w, timer, timer);
	timer_w->callback = fp;
	timer->expires = 0;
	if (tm_sec)
		timer->expires += tm_sec * HZ;
	timer->expires += jiffies;
	add_timer(timer);
}

#endif
