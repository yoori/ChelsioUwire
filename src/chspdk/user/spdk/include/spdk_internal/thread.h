/*   SPDX-License-Identifier: BSD-3-Clause
 *   Copyright (C) 2018 Intel Corporation. All rights reserved.
 *   Copyright (c) 2020 Mellanox Technologies LTD. All rights reserved.
 */

#ifndef SPDK_INTERNAL_THREAD_H_
#define SPDK_INTERNAL_THREAD_H_

#include "spdk/stdinc.h"
#include "spdk/thread.h"
#include "spdk/queue.h"
#include "spdk/bdev.h"
#include "spdk/tree.h"

#define SPDK_MAX_POLLER_NAME_LEN        256
#define SPDK_MAX_THREAD_NAME_LEN        256

enum spdk_poller_state {
	/* The poller is registered with a thread but not currently executing its fn. */
	SPDK_POLLER_STATE_WAITING,

	/* The poller is currently running its fn. */
	SPDK_POLLER_STATE_RUNNING,

	/* The poller was unregistered during the execution of its fn. */
	SPDK_POLLER_STATE_UNREGISTERED,

	/* The poller is in the process of being paused.  It will be paused
	 * during the next time it's supposed to be executed.
	 */
	SPDK_POLLER_STATE_PAUSING,

	/* The poller is registered but currently paused.  It's on the
	 * paused_pollers list.
	 */
	SPDK_POLLER_STATE_PAUSED,
};

struct spdk_poller {
	TAILQ_ENTRY(spdk_poller)        tailq;
	RB_ENTRY(spdk_poller)           node;

	/* Current state of the poller; should only be accessed from the poller's thread. */
	enum spdk_poller_state          state;

	uint64_t                        period_ticks;
	uint64_t                        next_run_tick;
	uint64_t                        run_count;
	uint64_t                        busy_count;
	uint64_t                        id;
	spdk_poller_fn                  fn;
	void                            *arg;
	struct spdk_thread              *thread;
	/* Native interruptfd for period or busy poller */
	int                             interruptfd;
	spdk_poller_set_interrupt_mode_cb set_intr_cb_fn;
	void                            *set_intr_cb_arg;

	char                            name[SPDK_MAX_POLLER_NAME_LEN + 1];
};

enum spdk_thread_state {
	/* The thread is processing poller and message by spdk_thread_poll(). */
	SPDK_THREAD_STATE_RUNNING,

	/* The thread is in the process of termination. It reaps unregistering
	 * poller are releasing I/O channel.
	 */
	SPDK_THREAD_STATE_EXITING,

	/* The thread is exited. It is ready to call spdk_thread_destroy(). */
	SPDK_THREAD_STATE_EXITED,
};

struct spdk_thread {
	uint64_t                        tsc_last;
	struct spdk_thread_stats        stats;
	/*
	 * Contains pollers actively running on this thread.  Pollers
	 *  are run round-robin. The thread takes one poller from the head
	 *  of the ring, executes it, then puts it back at the tail of
	 *  the ring.
	 */
	TAILQ_HEAD(active_pollers_head, spdk_poller)    active_pollers;
	/**
	 * Contains pollers running on this thread with a periodic timer.
	 */
	RB_HEAD(timed_pollers_tree, spdk_poller)        timed_pollers;
	struct spdk_poller                              *first_timed_poller;
	/*
	 * Contains paused pollers.  Pollers on this queue are waiting until
	 * they are resumed (in which case they're put onto the active/timer
	 * queues) or unregistered.
	 */
	TAILQ_HEAD(paused_pollers_head, spdk_poller)    paused_pollers;
	struct spdk_ring                *messages;
	int                             msg_fd;
	SLIST_HEAD(, spdk_msg)          msg_cache;
	size_t                          msg_cache_count;
	spdk_msg_fn                     critical_msg;
	uint64_t                        id;
	uint64_t                        next_poller_id;
	enum spdk_thread_state          state;
	int                             pending_unregister_count;

	RB_HEAD(io_channel_tree, spdk_io_channel)       io_channels;
	TAILQ_ENTRY(spdk_thread)                        tailq;

	char                            name[SPDK_MAX_THREAD_NAME_LEN + 1];
	struct spdk_cpuset              cpumask;
	uint64_t                        exit_timeout_tsc;

	int32_t                         lock_count;

	/* Indicates whether this spdk_thread currently runs in interrupt. */
	bool                            in_interrupt;
	bool                            poller_unregistered;
	struct spdk_fd_group            *fgrp;
	struct spdk_reactor		*reactor;

	/* User context allocated at the end */
	uint8_t                         ctx[0];
};

struct spdk_poller_stats {
	uint64_t	run_count;
	uint64_t	busy_count;
};

struct io_device;

const char *spdk_poller_get_name(struct spdk_poller *poller);
uint64_t spdk_poller_get_id(struct spdk_poller *poller);
const char *spdk_poller_get_state_str(struct spdk_poller *poller);
uint64_t spdk_poller_get_period_ticks(struct spdk_poller *poller);
void spdk_poller_get_stats(struct spdk_poller *poller, struct spdk_poller_stats *stats);

const char *spdk_io_channel_get_io_device_name(struct spdk_io_channel *ch);
int spdk_io_channel_get_ref_count(struct spdk_io_channel *ch);

const char *spdk_io_device_get_name(struct io_device *dev);

struct spdk_poller *spdk_thread_get_first_active_poller(struct spdk_thread *thread);
struct spdk_poller *spdk_thread_get_next_active_poller(struct spdk_poller *prev);
struct spdk_poller *spdk_thread_get_first_timed_poller(struct spdk_thread *thread);
struct spdk_poller *spdk_thread_get_next_timed_poller(struct spdk_poller *prev);
struct spdk_poller *spdk_thread_get_first_paused_poller(struct spdk_thread *thread);
struct spdk_poller *spdk_thread_get_next_paused_poller(struct spdk_poller *prev);

struct spdk_io_channel *spdk_thread_get_first_io_channel(struct spdk_thread *thread);
struct spdk_io_channel *spdk_thread_get_next_io_channel(struct spdk_io_channel *prev);

#endif /* SPDK_INTERNAL_THREAD_H_ */
