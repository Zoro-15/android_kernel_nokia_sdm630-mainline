// SPDX-License-Identifier: GPL-2.0
/*
 * Minimal no-op schedtune cgroup v1 stub for legacy Android userspace.
 */
#include <linux/cgroup.h>
#include <linux/slab.h>

struct schedtune_stub {
	struct cgroup_subsys_state css;
	s64 boost;
	u64 prefer_idle;
	u64 colocate;
};

static inline struct schedtune_stub *css_st(struct cgroup_subsys_state *css)
{
	return container_of(css, struct schedtune_stub, css);
}

static struct cgroup_subsys_state *
schedtune_css_alloc(struct cgroup_subsys_state *parent_css)
{
	struct schedtune_stub *st = kzalloc(sizeof(*st), GFP_KERNEL);

	if (!st)
		return ERR_PTR(-ENOMEM);

	return &st->css;
}

static void schedtune_css_free(struct cgroup_subsys_state *css)
{
	kfree(css_st(css));
}

static s64 schedtune_boost_read(struct cgroup_subsys_state *css,
				struct cftype *cft)
{
	return css_st(css)->boost;
}

static int schedtune_boost_write(struct cgroup_subsys_state *css,
				 struct cftype *cft, s64 boost)
{
	if (boost < -100 || boost > 100)
		return -EINVAL;

	css_st(css)->boost = boost;
	return 0;
}

static u64 schedtune_prefer_idle_read(struct cgroup_subsys_state *css,
				      struct cftype *cft)
{
	return css_st(css)->prefer_idle;
}

static int schedtune_prefer_idle_write(struct cgroup_subsys_state *css,
				       struct cftype *cft, u64 prefer_idle)
{
	css_st(css)->prefer_idle = !!prefer_idle;
	return 0;
}

static u64 schedtune_colocate_read(struct cgroup_subsys_state *css,
				   struct cftype *cft)
{
	return css_st(css)->colocate;
}

static int schedtune_colocate_write(struct cgroup_subsys_state *css,
				    struct cftype *cft, u64 colocate)
{
	css_st(css)->colocate = !!colocate;
	return 0;
}

static struct cftype schedtune_legacy_files[] = {
	{
		.name = "boost",
		.read_s64 = schedtune_boost_read,
		.write_s64 = schedtune_boost_write,
	},
	{
		.name = "prefer_idle",
		.read_u64 = schedtune_prefer_idle_read,
		.write_u64 = schedtune_prefer_idle_write,
	},
	{
		.name = "colocate",
		.read_u64 = schedtune_colocate_read,
		.write_u64 = schedtune_colocate_write,
	},
	{ }	/* terminate */
};

struct cgroup_subsys schedtune_cgrp_subsys = {
	.css_alloc	= schedtune_css_alloc,
	.css_free	= schedtune_css_free,
	.legacy_cftypes	= schedtune_legacy_files,
};
