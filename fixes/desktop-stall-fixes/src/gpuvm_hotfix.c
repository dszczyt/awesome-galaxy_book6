// SPDX-License-Identifier: GPL-2.0
/*
 * Keep a GPU client from stalling the compositor while it restores its own
 * evicted buffers.
 *
 * drm_gpuvm_exec_lock() locks every buffer mapped in a VM, shared ones
 * included, and only then restores the evicted ones. Restoring can take
 * hundreds of milliseconds, during which the compositor waits for the lock of
 * the buffer it shares with that client.
 *
 * This module redirects drm_gpuvm_exec_lock() to a copy which restores the
 * private evicted buffers right after taking the VM lock, before any shared
 * buffer is locked. Everything after that is unchanged: the driver callback
 * still validates whatever is left, with every lock held.
 *
 * It is a reduced form of upstream commits bdb1dfac34bd ("drm/gpuvm: allow
 * locking external objects in two passes") and d420ec95e4b8 ("drm/xe: lock the
 * resident BOs of an exec last"). Unlike upstream, evicted shared buffers are
 * still restored with every lock held.
 *
 * Unloading the module restores the original function.
 */
#include <linux/atomic.h>
#include <linux/delay.h>
#include <linux/ftrace.h>
#include <linux/list.h>
#include <linux/module.h>
#include <linux/rcupdate.h>
#include <drm/drm_exec.h>
#include <drm/drm_gem.h>
#include <drm/drm_gpuvm.h>

/* Calls currently inside hotfix_exec_lock(), which may sleep. */
static atomic_t in_flight = ATOMIC_INIT(0);

/* Same as drm_gpuvm_validate_locked(), restricted to private buffers. */
static int validate_private(struct drm_gpuvm *gpuvm, struct drm_exec *exec)
{
	struct drm_gpuvm_bo *vm_bo, *next;
	int ret;

	list_for_each_entry_safe(vm_bo, next, &gpuvm->evict.list,
				 list.entry.evict) {
		/* Being destroyed. */
		if (!kref_read(&vm_bo->kref))
			continue;
		/* Shared: its lock is not held yet. */
		if (drm_gpuvm_is_extobj(gpuvm, vm_bo->obj))
			continue;

		ret = gpuvm->ops->vm_bo_validate(vm_bo, exec);
		if (ret)
			return ret;

		if (!vm_bo->evicted)
			list_del_init(&vm_bo->list.entry.evict);
	}

	return 0;
}

static int exec_lock(struct drm_gpuvm_exec *vm_exec)
{
	struct drm_gpuvm *gpuvm = vm_exec->vm;
	struct drm_exec *exec = &vm_exec->exec;
	unsigned int num_fences = vm_exec->num_fences;
	/* Without a callback, the caller does not expect any validation. */
	bool early = vm_exec->extra.fn && drm_gpuvm_resv_protected(gpuvm) &&
		     gpuvm->ops && gpuvm->ops->vm_bo_validate;
	int ret;

	drm_exec_init(exec, vm_exec->flags, 0);

	drm_exec_until_all_locked(exec) {
		ret = drm_gpuvm_prepare_vm(gpuvm, exec, num_fences);
		drm_exec_retry_on_contention(exec);
		if (ret)
			goto err;

		if (early) {
			ret = validate_private(gpuvm, exec);
			drm_exec_retry_on_contention(exec);
			if (ret)
				goto err;
		}

		ret = drm_gpuvm_prepare_objects(gpuvm, exec, num_fences);
		drm_exec_retry_on_contention(exec);
		if (ret)
			goto err;

		if (vm_exec->extra.fn) {
			ret = vm_exec->extra.fn(vm_exec);
			drm_exec_retry_on_contention(exec);
			if (ret)
				goto err;
		}
	}

	return 0;

err:
	drm_exec_fini(exec);
	return ret;
}

static noinline int hotfix_exec_lock(struct drm_gpuvm_exec *vm_exec)
{
	int ret;

	atomic_inc(&in_flight);
	ret = exec_lock(vm_exec);
	atomic_dec(&in_flight);

	return ret;
}

static void notrace redirect(unsigned long ip, unsigned long parent_ip,
			     struct ftrace_ops *ops, struct ftrace_regs *fregs)
{
	ftrace_regs_set_instruction_pointer(fregs,
					    (unsigned long)hotfix_exec_lock);
}

static struct ftrace_ops hotfix_ops = {
	.func = redirect,
	.flags = FTRACE_OPS_FL_IPMODIFY,
};

static int __init gpuvm_hotfix_init(void)
{
	unsigned long target = (unsigned long)drm_gpuvm_exec_lock;
	int ret;

	/* The upstream fix changes struct drm_gpuvm_exec: never mix the two. */
	if (__symbol_get("drm_gpuvm_exec_pass_validate")) {
		__symbol_put("drm_gpuvm_exec_pass_validate");
		pr_err("gpuvm_hotfix: drm_gpuvm already has the upstream fix\n");
		return -EEXIST;
	}

	ret = ftrace_set_filter_ip(&hotfix_ops, target, 0, 0);
	if (ret)
		return ret;

	ret = register_ftrace_function(&hotfix_ops);
	if (ret) {
		ftrace_set_filter_ip(&hotfix_ops, target, 1, 0);
		return ret;
	}

	pr_info("gpuvm_hotfix: active\n");
	return 0;
}

static void __exit gpuvm_hotfix_exit(void)
{
	/* Also waits for tasks which are about to enter hotfix_exec_lock(). */
	unregister_ftrace_function(&hotfix_ops);

	while (atomic_read(&in_flight))
		msleep(20);
	/* Let the last callers execute the final return instructions. */
	synchronize_rcu_tasks();

	pr_info("gpuvm_hotfix: removed\n");
}

module_init(gpuvm_hotfix_init);
module_exit(gpuvm_hotfix_exit);

MODULE_DESCRIPTION("Restore private evicted GPU buffers before locking shared ones");
MODULE_LICENSE("GPL");
MODULE_VERSION("1.0");
