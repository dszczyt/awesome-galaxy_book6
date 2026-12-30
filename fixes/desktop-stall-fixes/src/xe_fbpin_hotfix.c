// SPDX-License-Identifier: GPL-2.0
/*
 * Keep a fragmented framebuffer from delaying every screen update.
 *
 * Each time the compositor shows another buffer, __xe_pin_fb_vma() writes the
 * address of all its pages, about 5000, into a new display page table. It asks
 * __xe_bo_addr() for each page, which walks the scatter list from its start
 * every time. When the buffer is made of many small chunks, this takes 10 to
 * 30 ms of CPU time per screen update, so the pointer visibly stutters.
 *
 * This module remembers the position in the scatter list for the duration of
 * one __xe_pin_fb_vma() call, for the framebuffer being pinned and the calling
 * task only. The addresses are the same. Any other call, and any case which was
 * not reviewed, runs the original __xe_bo_addr().
 *
 * Unloading the module restores the original functions.
 */
#include <linux/atomic.h>
#include <linux/delay.h>
#include <linux/ftrace.h>
#include <linux/kprobes.h>
#include <linux/ktime.h>
#include <linux/module.h>
#include <linux/preempt.h>
#include <linux/rcupdate.h>
#include <linux/scatterlist.h>
#include <linux/static_call.h>
#include <linux/unaligned.h>
#include <drm/drm_gem.h>
#include <drm/ttm/ttm_bo.h>
#include <drm/ttm/ttm_placement.h>
#include <drm/ttm/ttm_resource.h>
#include <drm/ttm/ttm_tt.h>

/* The test bench replaces this one. */
#ifndef PIN_SYMBOL
#define PIN_SYMBOL "xe:__xe_pin_fb_vma"
#endif

struct i915_vma;
struct intel_fb_pin_params;

/* Start of the private struct xe_ttm_tt, checked by layout_is_known(). */
struct xe_ttm_tt_head {
	struct ttm_tt ttm;
	struct sg_table sgt;
	struct sg_table *sg;
};

/* struct xe_bo starts with its ttm_buffer_object, which starts with the GEM. */
static_assert(offsetof(struct ttm_buffer_object, base) == 0);

/* Statistics. Racy updates may lose a count, which is harmless. */
static unsigned long pins, longest_us;
module_param(pins, ulong, 0444);
MODULE_PARM_DESC(pins, "Framebuffers pinned");
module_param(longest_us, ulong, 0644);
MODULE_PARM_DESC(longest_us, "Longest pin, in microseconds. Write 0 to reset");

/*
 * Position in the scatter list of the framebuffer being pinned. One is enough:
 * a task which finds it taken runs the original code. Only the owner uses the
 * other fields.
 */
static struct {
	struct task_struct *owner;
	struct ttm_buffer_object *bo;
	struct sg_table *sg;
	struct scatterlist *sgl;
	u64 base;		/* offset of sgl in the buffer */
} pos;

static struct i915_vma *stub_pin(struct drm_gem_object *obj, bool is_dpt,
				 const struct intel_fb_pin_params *params)
{
	return ERR_PTR(-ENODEV);
}

static dma_addr_t stub_addr(struct ttm_buffer_object *bo, u64 offset,
			    size_t page_size)
{
	return 0;
}

/*
 * Static calls, because the original functions are never called indirectly:
 * the kernel seals them, so with IBT a function pointer to them would fault.
 */
DEFINE_STATIC_CALL(orig_pin, stub_pin);
DEFINE_STATIC_CALL(orig_addr, stub_addr);

static unsigned long pin_ip, addr_ip;	/* ftrace locations */

/* Calls currently inside hotfix_pin(), which may sleep. */
static atomic_t in_flight = ATOMIC_INIT(0);

/* Only runs inside hotfix_pin(), in the task which owns pos. */
static noinline dma_addr_t hotfix_addr(struct ttm_buffer_object *bo, u64 offset,
				       size_t page_size)
{
	struct scatterlist *sgl;
	struct sg_table *sg;
	dma_addr_t addr;
	u64 base;

	/* Another buffer, or not in system memory. */
	if (bo != pos.bo || !bo->ttm || !bo->resource ||
	    bo->resource->mem_type > TTM_PL_TT)
		goto original;

	sg = container_of(bo->ttm, struct xe_ttm_tt_head, ttm)->sg;
	if (!sg)
		goto original;

	if (sg != pos.sg || offset < pos.base) {
		pos.sg = sg;
		pos.sgl = sg->sgl;
		pos.base = 0;
	}

	sgl = pos.sgl;
	base = pos.base;
	while (offset - base >= sg_dma_len(sgl)) {
		base += sg_dma_len(sgl);
		sgl = sg_next(sgl);
		if (!sgl)
			goto original;
	}
	pos.sgl = sgl;
	pos.base = base;

	return sg_dma_address(sgl) + (offset - base);

original:
	addr = static_call(orig_addr)(bo, offset, page_size);
	/*
	 * No tail call: redirect() recognises our calls by their return address
	 * and would send this one back here forever.
	 */
	barrier();
	return addr;
}

static noinline struct i915_vma *
hotfix_pin(struct drm_gem_object *obj, bool is_dpt,
	   const struct intel_fb_pin_params *params)
{
	ktime_t start = ktime_get();
	struct i915_vma *vma;
	unsigned long us;
	bool owner;

	atomic_inc(&in_flight);

	owner = !cmpxchg(&pos.owner, NULL, current);
	if (owner) {
		pos.bo = container_of(obj, struct ttm_buffer_object, base);
		pos.sg = NULL;
	}

	vma = static_call(orig_pin)(obj, is_dpt, params);

	if (owner)
		smp_store_release(&pos.owner, NULL);

	pins++;
	us = ktime_us_delta(ktime_get(), start);
	if (us > longest_us)
		longest_us = us;

	atomic_dec(&in_flight);

	return vma;
}

static void notrace redirect(unsigned long ip, unsigned long parent_ip,
			     struct ftrace_ops *ops, struct ftrace_regs *fregs)
{
	/* Let our own calls reach the original functions. */
	if (within_module(parent_ip, THIS_MODULE))
		return;

	if (ip == pin_ip)
		ftrace_regs_set_instruction_pointer(fregs,
						    (unsigned long)hotfix_pin);
	else if (ip == addr_ip && in_task() && READ_ONCE(pos.owner) == current)
		ftrace_regs_set_instruction_pointer(fregs,
						    (unsigned long)hotfix_addr);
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
 * struct xe_ttm_tt is private to xe. __xe_bo_addr() has to read bo->ttm and
 * then its sg table where struct xe_ttm_tt_head has them:
 *	mov  ttm(%rdi or %r9),%rax
 *	mov  sg(%rax),%rax
 *	test %rax,%rax
 */
static bool __init layout_is_known(void)
{
	const u8 *p = (const u8 *)addr_ip + MCOUNT_INSN_SIZE;
	/* xe_bo_addr() follows, 0x240 bytes after the start in all of them. */
	const u8 *end = p + 0x200;

	for (; p < end; p++)
		if ((p[0] == 0x48 || p[0] == 0x49) && p[1] == 0x8b &&
		    p[2] == (p[0] == 0x48 ? 0x87 : 0x81) &&
		    get_unaligned((u32 *)(p + 3)) ==
			    offsetof(struct ttm_buffer_object, ttm) &&
		    p[7] == 0x48 && p[8] == 0x8b && p[9] == 0x40 &&
		    p[10] == offsetof(struct xe_ttm_tt_head, sg) &&
		    p[11] == 0x48 && p[12] == 0x85 && p[13] == 0xc0)
			return true;

	return false;
}

static int __init xe_fbpin_hotfix_init(void)
{
	unsigned long ips[2];
	int ret;

	pin_ip = find(PIN_SYMBOL);
	addr_ip = find("xe:__xe_bo_addr");
	if (!pin_ip || !addr_ip) {
		pr_err("xe_fbpin_hotfix: functions not found, is xe loaded?\n");
		return -ENOENT;
	}

	if (!layout_is_known()) {
		pr_err("xe_fbpin_hotfix: xe differs from the reviewed code, not loading\n");
		return -EINVAL;
	}

	static_call_update(orig_pin, (typeof(&stub_pin))pin_ip);
	static_call_update(orig_addr, (typeof(&stub_addr))addr_ip);

	ips[0] = pin_ip;
	ips[1] = addr_ip;
	ret = ftrace_set_filter_ips(&hotfix_ops, ips, ARRAY_SIZE(ips), 0, 0);
	if (ret)
		return ret;

	ret = register_ftrace_function(&hotfix_ops);
	if (ret) {
		ftrace_free_filter(&hotfix_ops);
		return ret;
	}

	pr_info("xe_fbpin_hotfix: active\n");
	return 0;
}

static void __exit xe_fbpin_hotfix_exit(void)
{
	/* Also waits for tasks which are about to enter a replacement. */
	unregister_ftrace_function(&hotfix_ops);

	while (atomic_read(&in_flight))
		msleep(20);
	/* Let the last callers execute the final return instructions. */
	synchronize_rcu_tasks();
	ftrace_free_filter(&hotfix_ops);

	pr_info("xe_fbpin_hotfix: removed\n");
}

module_init(xe_fbpin_hotfix_init);
module_exit(xe_fbpin_hotfix_exit);

MODULE_DESCRIPTION("Pin fragmented framebuffers without walking their pages again and again");
MODULE_LICENSE("GPL");
MODULE_VERSION("1.0");
MODULE_SOFTDEP("pre: xe");
