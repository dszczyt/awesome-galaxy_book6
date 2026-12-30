// SPDX-License-Identifier: GPL-2.0
/*
 * Stop the xe driver from stalling on 2 MiB page allocations.
 *
 * xe declares 2 MiB (order 9) as its TTM "beneficial order". For that order,
 * ttm_pool_alloc_page() enters direct reclaim and compaction with
 * __GFP_RETRY_MAYFAIL. When memory is fragmented this stalls every GPU client,
 * including the Wayland compositor, although gigabytes are free.
 *
 * TTM strips __GFP_RECLAIM from every order > 0 that differs from the
 * beneficial order. Setting the beneficial order to 0xff, which no allocation
 * can have, therefore makes 2 MiB attempts fail fast and fall back to smaller
 * pages. Order 0 still reclaims normally.
 *
 * Unloading the module restores the original value.
 */
#include <linux/device.h>
#include <linux/list.h>
#include <linux/module.h>
#include <linux/sizes.h>
#include <linux/string.h>
#include <drm/ttm/ttm_allocation.h>
#include <drm/ttm/ttm_device.h>

#define ORDER_MASK	0xffU
#define ORDER_2M	((unsigned int)get_order(SZ_2M))
#define ORDER_NONE	0xffU

/*
 * ttm_global_mutex is private to ttm, so the list is walked without it. It
 * only changes when a GPU is bound or unbound, or in ttm_global_swapout().
 * Do not load or unload this module while binding or unbinding a GPU.
 */
static int swap_beneficial_order(unsigned int from, unsigned int to)
{
	struct ttm_device *bdev;
	int changed = 0;

	/* The list head is only initialised once a first device exists. */
	if (!READ_ONCE(ttm_glob.device_list.next))
		return 0;

	list_for_each_entry(bdev, &ttm_glob.device_list, device_list) {
		struct device *dev = bdev->pool.dev;
		unsigned int flags = READ_ONCE(bdev->pool.alloc_flags);

		if (!dev || strcmp(dev_driver_string(dev), "xe"))
			continue;
		if ((flags & ORDER_MASK) != from)
			continue;

		WRITE_ONCE(bdev->pool.alloc_flags, (flags & ~ORDER_MASK) | to);
		dev_info(dev, "ttm_noreclaim: beneficial order %u -> %u\n",
			 from, to);
		changed++;
	}

	return changed;
}

static int __init ttm_noreclaim_init(void)
{
	if (!swap_beneficial_order(ORDER_2M, ORDER_NONE)) {
		pr_err("ttm_noreclaim: no xe device with a 2 MiB beneficial order\n");
		return -ENODEV;
	}
	return 0;
}

static void __exit ttm_noreclaim_exit(void)
{
	swap_beneficial_order(ORDER_NONE, ORDER_2M);
}

module_init(ttm_noreclaim_init);
module_exit(ttm_noreclaim_exit);

MODULE_DESCRIPTION("Disable direct reclaim for 2 MiB TTM allocations on xe");
MODULE_LICENSE("GPL");
MODULE_VERSION("1.0");
MODULE_SOFTDEP("pre: xe");
