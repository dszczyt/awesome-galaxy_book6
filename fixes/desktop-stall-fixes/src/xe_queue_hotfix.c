// SPDX-License-Identifier: GPL-2.0
/*
 * Keep a GPU queue being created or destroyed from stalling the compositor.
 *
 * xe_exec_ioctl() holds the engine group's mode_sem for reading during the
 * whole call, including while it restores evicted memory, which can take
 * hundreds of milliseconds. Adding or removing a queue takes mode_sem for
 * writing. While that writer waits for the slow reader, the rwsem makes every
 * new reader wait behind it, the compositor included.
 *
 * This module makes the writer wait for its turn without queueing: it polls
 * until mode_sem is free, then runs the original function. After max_wait_ms
 * it runs the original function anyway, which then waits as before, and logs
 * how long that took.
 *
 * Unloading the module restores the original functions.
 */
#include <linux/atomic.h>
#include <linux/delay.h>
#include <linux/ftrace.h>
#include <linux/kprobes.h>
#include <linux/ktime.h>
#include <linux/module.h>
#include <linux/rcupdate.h>
#include <linux/rwsem.h>
#include <linux/sched/signal.h>
#include <linux/static_call.h>
#include <linux/unaligned.h>

struct xe_hw_engine_group;
struct xe_exec_queue;

static unsigned int max_wait_ms = 3000;
module_param(max_wait_ms, uint, 0444);
MODULE_PARM_DESC(max_wait_ms, "Longest wait before queueing like the original code");

/* Statistics. Racy updates may lose a count, which is harmless. */
static unsigned long waits, gave_up, longest_us;
module_param(waits, ulong, 0444);
MODULE_PARM_DESC(waits, "Times a queue change waited without blocking others");
module_param(gave_up, ulong, 0444);
MODULE_PARM_DESC(gave_up, "Times max_wait_ms was reached");
module_param(longest_us, ulong, 0444);
MODULE_PARM_DESC(longest_us, "Longest such wait, in microseconds");

static int stub_add(struct xe_hw_engine_group *group, struct xe_exec_queue *q)
{
	return -ENODEV;
}

static void stub_del(struct xe_hw_engine_group *group, struct xe_exec_queue *q)
{
}

/*
 * Static calls, because the original functions are never called indirectly:
 * the kernel seals them, so with IBT a function pointer to them would fault.
 */
DEFINE_STATIC_CALL(orig_add, stub_add);
DEFINE_STATIC_CALL(orig_del, stub_del);

static unsigned long add_ip, del_ip;	/* ftrace locations */
static unsigned int sem_offset;		/* of mode_sem in xe_hw_engine_group */

/* Calls currently inside the replacements, which may sleep. */
static atomic_t in_flight = ATOMIC_INIT(0);

/* Returns when it gave up, or 0 if it did not. */
static ktime_t wait_until_free(struct xe_hw_engine_group *group)
{
	struct rw_semaphore *sem = (void *)group + sem_offset;
	ktime_t start = ktime_get(), limit, gave_up_at = 0;
	unsigned long us;

	if (!rwsem_is_locked(sem))
		return 0;

	limit = ktime_add_ms(start, max_wait_ms);
	waits++;
	/*
	 * A reader may slip in between this check and the original function's
	 * down_write(). That only brings back the original behaviour once.
	 */
	while (rwsem_is_locked(sem)) {
		if (fatal_signal_pending(current))
			break;
		if (ktime_after(ktime_get(), limit)) {
			gave_up++;
			gave_up_at = ktime_get();
			break;
		}
		usleep_range(50, 150);
	}

	us = ktime_us_delta(ktime_get(), start);
	if (us > longest_us)
		longest_us = us;

	return gave_up_at;
}

/*
 * The time spent in the original function is about how long the other GPU
 * clients were blocked. Long: one reader kept mode_sem all along, so a higher
 * max_wait_ms would help. Short: many readers overlapped, so it would not.
 */
static void report(ktime_t gave_up_at, const char *what)
{
	if (gave_up_at)
		pr_warn_ratelimited("xe_queue_hotfix: gave up after %u ms %s a queue, then blocked others for %lld ms: %s (%s, pid %d)\n",
				    max_wait_ms, what,
				    ktime_ms_delta(ktime_get(), gave_up_at),
				    current->comm, current->group_leader->comm,
				    task_tgid_nr(current));
}

static noinline int hotfix_add(struct xe_hw_engine_group *group,
			       struct xe_exec_queue *q)
{
	ktime_t gave_up_at;
	int ret;

	atomic_inc(&in_flight);
	gave_up_at = wait_until_free(group);
	ret = static_call(orig_add)(group, q);
	report(gave_up_at, "adding");
	atomic_dec(&in_flight);

	return ret;
}

static noinline void hotfix_del(struct xe_hw_engine_group *group,
				struct xe_exec_queue *q)
{
	ktime_t gave_up_at;

	atomic_inc(&in_flight);
	gave_up_at = wait_until_free(group);
	static_call(orig_del)(group, q);
	report(gave_up_at, "removing");
	atomic_dec(&in_flight);
}

static void notrace redirect(unsigned long ip, unsigned long parent_ip,
			     struct ftrace_ops *ops, struct ftrace_regs *fregs)
{
	/* Let our own calls reach the original functions. */
	if (within_module(parent_ip, THIS_MODULE))
		return;

	if (ip == add_ip)
		ftrace_regs_set_instruction_pointer(fregs,
						    (unsigned long)hotfix_add);
	else if (ip == del_ip)
		ftrace_regs_set_instruction_pointer(fregs,
						    (unsigned long)hotfix_del);
}

static struct ftrace_ops hotfix_ops = {
	.func = redirect,
	.flags = FTRACE_OPS_FL_IPMODIFY,
};

/*
 * Returns the address of a function which is not exported, or 0. For a probe on
 * the function entry, kprobes gives the address after ENDBR, which is also the
 * ftrace location.
 */
static unsigned long __init find(const char *symbol)
{
	struct kprobe kp = { .symbol_name = symbol };
	unsigned long addr;

	if (register_kprobe(&kp))
		return 0;
	addr = (unsigned long)kp.addr;
	unregister_kprobe(&kp);

	return addr;
}

/*
 * struct xe_hw_engine_group is private to xe. Read the offset of mode_sem from
 * the code of xe_hw_engine_group_del_exec_queue(), and refuse any code other
 * than the one reviewed: it has to start by taking that lock for writing.
 */
static int __init read_sem_offset(void)
{
	static const u8 code[] = {
		0x55,			/* push %rbp */
		0x48, 0x8d, 0x6f, 0,	/* lea  offset(%rdi),%rbp */
		0x53,			/* push %rbx */
		0x48, 0x89, 0xef,	/* mov  %rbp,%rdi */
		0x48, 0x89, 0xf3,	/* mov  %rsi,%rbx */
		0xe8,			/* call down_write */
	};
	const u8 *p = (const u8 *)del_ip + MCOUNT_INSN_SIZE;
	unsigned long callee;
	int i;

	for (i = 0; i < sizeof(code); i++)
		if (i != 4 && p[i] != code[i])
			return -EINVAL;

	callee = (unsigned long)p + sizeof(code) + 4 +
		 (long)(s32)get_unaligned((u32 *)(p + sizeof(code)));
	if (callee != (unsigned long)down_write)
		return -EINVAL;

	sem_offset = p[4];
	if (!sem_offset || sem_offset > 0x78 || sem_offset % 8)
		return -EINVAL;

	return 0;
}

static int __init xe_queue_hotfix_init(void)
{
	unsigned long ips[2];
	int ret;

	add_ip = find("xe:xe_hw_engine_group_add_exec_queue");
	del_ip = find("xe:xe_hw_engine_group_del_exec_queue");
	if (!add_ip || !del_ip) {
		pr_err("xe_queue_hotfix: functions not found, is xe loaded?\n");
		return -ENOENT;
	}

	ret = read_sem_offset();
	if (ret) {
		pr_err("xe_queue_hotfix: xe differs from the reviewed code, not loading\n");
		return ret;
	}

	static_call_update(orig_add, (typeof(&stub_add))add_ip);
	static_call_update(orig_del, (typeof(&stub_del))del_ip);

	ips[0] = add_ip;
	ips[1] = del_ip;
	ret = ftrace_set_filter_ips(&hotfix_ops, ips, ARRAY_SIZE(ips), 0, 0);
	if (ret)
		return ret;

	ret = register_ftrace_function(&hotfix_ops);
	if (ret) {
		ftrace_free_filter(&hotfix_ops);
		return ret;
	}

	pr_info("xe_queue_hotfix: active\n");
	return 0;
}

static void __exit xe_queue_hotfix_exit(void)
{
	/* Also waits for tasks which are about to enter a replacement. */
	unregister_ftrace_function(&hotfix_ops);

	while (atomic_read(&in_flight))
		msleep(20);
	/* Let the last callers execute the final return instructions. */
	synchronize_rcu_tasks();
	ftrace_free_filter(&hotfix_ops);

	pr_info("xe_queue_hotfix: removed\n");
}

module_init(xe_queue_hotfix_init);
module_exit(xe_queue_hotfix_exit);

MODULE_DESCRIPTION("Do not block GPU clients behind a queue being created or destroyed");
MODULE_LICENSE("GPL");
MODULE_VERSION("1.1");
MODULE_SOFTDEP("pre: xe");
