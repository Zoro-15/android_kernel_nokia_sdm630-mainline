// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2012-2020, The Linux Foundation. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 and
 * only version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */
/*
 * Copyright (c) 2026 duckyduckg <duckyduckg65@gmail.com>
 * Linux 6.18 DMA-BUF & DMA-API migration (removed legacy ION dependency).
 */

#include <linux/dma-buf.h>
#include <linux/dma-direction.h>
#include <linux/dma-mapping.h>
#include <linux/iommu.h>
#include <linux/scatterlist.h>
#include <linux/sizes.h>
#include <linux/slab.h>
#include <linux/types.h>
#include <media/msm_vidc.h>
#include "msm_vidc_debug.h"
#include "msm_vidc_resources.h"

static int msm_dma_get_device_address(struct dma_buf *dbuf, unsigned long align,
	dma_addr_t *iova, unsigned long *buffer_size,
	unsigned long flags, enum hal_buffer buffer_type,
	unsigned long session_type, struct msm_vidc_platform_resources *res,
	struct dma_mapping_info *mapping_info)
{
	int rc = 0;
	struct dma_buf_attachment *attach;
	struct sg_table *table = NULL;
	struct context_bank_info *cb = NULL;

	if (!dbuf || !iova || !buffer_size || !mapping_info) {
		dprintk(VIDC_ERR, "Invalid params: %pK, %pK, %pK, %pK\n",
			dbuf, iova, buffer_size, mapping_info);
		return -EINVAL;
	}

	if (!is_iommu_present(res)) {
		dprintk(VIDC_ERR, "IOMMU context banks required on 6.18\n");
		return -ENODEV;
	}

	cb = msm_smem_get_context_bank(session_type, (flags & SMEM_SECURE),
			res, buffer_type);
	if (!cb || !cb->dev) {
		dprintk(VIDC_ERR, "%s: Failed to get context bank device\n",
			__func__);
		return -EIO;
	}

	if (dbuf->size < *buffer_size) {
		dprintk(VIDC_ERR,
			"Size mismatch: dmabuf size: %zu expected: %lu\n",
			dbuf->size, *buffer_size);
		return -EINVAL;
	}

	attach = dma_buf_attach(dbuf, cb->dev);
	if (IS_ERR_OR_NULL(attach)) {
		rc = IS_ERR(attach) ? PTR_ERR(attach) : -ENOMEM;
		dprintk(VIDC_ERR, "Failed to attach dmabuf: %d\n", rc);
		return rc;
	}

	attach->dma_map_attrs |= DMA_ATTR_SKIP_CPU_SYNC;

	table = dma_buf_map_attachment_unlocked(attach, DMA_BIDIRECTIONAL);
	if (IS_ERR_OR_NULL(table)) {
		rc = IS_ERR(table) ? PTR_ERR(table) : -ENOMEM;
		dprintk(VIDC_ERR, "Failed to map dmabuf attachment: %d\n", rc);
		goto mem_map_table_failed;
	}

	if (!table->sgl) {
		dprintk(VIDC_ERR, "Mapped sg_table has NULL sgl\n");
		rc = -ENOMEM;
		goto mem_map_sg_failed;
	}

	*iova = sg_dma_address(table->sgl);
	*buffer_size = sg_dma_len(table->sgl);

	mapping_info->dev = cb->dev;
	mapping_info->domain = cb->domain;
	mapping_info->table = table;
	mapping_info->attach = attach;
	mapping_info->buf = dbuf;
	mapping_info->cb_info = (void *)cb;

	return 0;

mem_map_sg_failed:
	dma_buf_unmap_attachment_unlocked(attach, table, DMA_BIDIRECTIONAL);
mem_map_table_failed:
	dma_buf_detach(dbuf, attach);
	return rc;
}

static int msm_dma_put_device_address(u32 flags,
	struct dma_mapping_info *mapping_info,
	enum hal_buffer buffer_type)
{
	if (!mapping_info || !mapping_info->dev || !mapping_info->table ||
	    !mapping_info->buf || !mapping_info->attach) {
		dprintk(VIDC_WARN, "Invalid mapping_info\n");
		return -EINVAL;
	}

	dma_buf_unmap_attachment_unlocked(mapping_info->attach,
		mapping_info->table, DMA_BIDIRECTIONAL);
	dma_buf_detach(mapping_info->buf, mapping_info->attach);

	mapping_info->dev = NULL;
	mapping_info->domain = NULL;
	mapping_info->table = NULL;
	mapping_info->attach = NULL;
	mapping_info->buf = NULL;
	mapping_info->cb_info = NULL;

	return 0;
}

struct dma_buf *msm_smem_get_dma_buf(int fd)
{
	struct dma_buf *dma_buf;

	dma_buf = dma_buf_get(fd);
	if (IS_ERR_OR_NULL(dma_buf)) {
		dprintk(VIDC_ERR, "Failed to get dma_buf for fd %d: %ld\n",
			fd, PTR_ERR(dma_buf));
		return NULL;
	}

	return dma_buf;
}

void msm_smem_put_dma_buf(void *dma_buf)
{
	if (!dma_buf) {
		dprintk(VIDC_ERR, "%s: NULL dma_buf\n", __func__);
		return;
	}

	dma_buf_put((struct dma_buf *)dma_buf);
}

bool msm_smem_compare_buffers(int fd, void *dma_buf)
{
	struct dma_buf *dbuf = msm_smem_get_dma_buf(fd);
	bool match;

	if (!dbuf)
		return false;

	match = (dbuf == (struct dma_buf *)dma_buf);
	dma_buf_put(dbuf);
	return match;
}

int msm_smem_map_dma_buf(struct msm_vidc_inst *inst, struct msm_smem *smem)
{
	int rc = 0;
	dma_addr_t iova = 0;
	u32 temp = 0;
	unsigned long buffer_size = 0;
	unsigned long align = SZ_4K;
	struct dma_buf *dbuf;

	if (!inst || !smem) {
		dprintk(VIDC_ERR, "%s: Invalid params: %pK %pK\n",
			__func__, inst, smem);
		return -EINVAL;
	}

	if (smem->refcount) {
		smem->refcount++;
		return 0;
	}

	dbuf = msm_smem_get_dma_buf(smem->fd);
	if (!dbuf)
		return -EINVAL;

	smem->dma_buf = dbuf;
	/* Standard Linux 6.18 DMA-BUF system heap buffers are cached */
	smem->flags |= SMEM_CACHED;
	buffer_size = smem->size;

	rc = msm_dma_get_device_address(dbuf, align, &iova, &buffer_size,
			smem->flags, smem->buffer_type, inst->session_type,
			&inst->core->resources, &smem->mapping_info);
	if (rc) {
		dprintk(VIDC_ERR, "Failed to get device address: %d\n", rc);
		dma_buf_put(dbuf);
		smem->dma_buf = NULL;
		return rc;
	}

	temp = (u32)iova;
	if ((dma_addr_t)temp != iova) {
		dprintk(VIDC_ERR, "iova(%pad) truncated to %#x\n", &iova, temp);
		msm_dma_put_device_address(smem->flags, &smem->mapping_info,
			smem->buffer_type);
		dma_buf_put(dbuf);
		smem->dma_buf = NULL;
		return -EINVAL;
	}

	smem->device_addr = temp;
	smem->refcount++;
	return 0;
}

int msm_smem_unmap_dma_buf(struct msm_vidc_inst *inst, struct msm_smem *smem)
{
	int rc = 0;

	if (!inst || !smem) {
		dprintk(VIDC_ERR, "%s: Invalid params: %pK %pK\n",
			__func__, inst, smem);
		return -EINVAL;
	}

	if (!smem->refcount) {
		dprintk(VIDC_WARN,
			"unmap called while refcount is zero already\n");
		return -EINVAL;
	}

	smem->refcount--;
	if (smem->refcount)
		return 0;

	rc = msm_dma_put_device_address(smem->flags, &smem->mapping_info,
		smem->buffer_type);
	if (rc) {
		dprintk(VIDC_ERR, "Failed to put device address: %d\n", rc);
		return rc;
	}

	msm_smem_put_dma_buf(smem->dma_buf);
	smem->device_addr = 0;
	smem->dma_buf = NULL;
	return 0;
}

struct msm_smem *msm_smem_user_to_kernel(struct msm_vidc_inst *inst, int fd,
					u32 offset, u32 size,
					enum hal_buffer buffer_type)
{
	int rc;
	struct msm_smem *mem;

	if (fd < 0 || !inst) {
		dprintk(VIDC_ERR, "Invalid fd: %d\n", fd);
		return NULL;
	}

	mem = kzalloc(sizeof(*mem), GFP_KERNEL);
	if (!mem)
		return NULL;

	mem->fd = fd;
	mem->size = size;
	mem->buffer_type = buffer_type;
	mem->offset = offset;

	rc = msm_smem_map_dma_buf(inst, mem);
	if (rc) {
		dprintk(VIDC_ERR, "Failed to map user dma_buf fd %d: %d\n",
			fd, rc);
		kfree(mem);
		return NULL;
	}
	return mem;
}

/*
 * Internal kernel buffer allocation (HFI command/msg queues, scratch, persist)
 * using standard Linux 6.18 DMA coherent API on the SMMU context bank device.
 */
static int alloc_dma_mem(size_t size, u32 align, u32 flags,
	enum hal_buffer buffer_type, int map_kernel,
	struct msm_vidc_platform_resources *res, u32 session_type,
	struct msm_smem *mem)
{
	struct context_bank_info *cb;
	dma_addr_t iova = 0;
	void *kvaddr;

	if (!res) {
		dprintk(VIDC_ERR, "%s: NULL res\n", __func__);
		return -EINVAL;
	}

	size = ALIGN(size, SZ_4K);
	cb = msm_smem_get_context_bank(session_type, (flags & SMEM_SECURE),
			res, buffer_type);
	if (!cb || !cb->dev) {
		/* Fallback to non-secure context bank for internal buffers */
		cb = msm_smem_get_context_bank(session_type, false,
				res, buffer_type);
		if (!cb || !cb->dev) {
			dprintk(VIDC_ERR, "%s: No context bank for type %#x\n",
				__func__, buffer_type);
			return -ENODEV;
		}
		flags &= ~SMEM_SECURE;
	}

	kvaddr = dma_alloc_coherent(cb->dev, size, &iova, GFP_KERNEL);
	if (!kvaddr) {
		dprintk(VIDC_ERR,
			"dma_alloc_coherent failed: size=%zx type=%#x\n",
			size, buffer_type);
		return -ENOMEM;
	}

	if ((dma_addr_t)(u32)iova != iova) {
		dprintk(VIDC_ERR, "dma_alloc iova(%pad) exceeds 32-bit\n",
			&iova);
		dma_free_coherent(cb->dev, size, kvaddr, iova);
		return -EINVAL;
	}

	mem->flags = flags;
	mem->buffer_type = buffer_type;
	mem->offset = 0;
	mem->size = size;
	mem->dma_buf = NULL;
	mem->kvaddr = kvaddr;
	mem->device_addr = (u32)iova;
	mem->mapping_info.dev = cb->dev;
	mem->mapping_info.domain = cb->domain;
	mem->mapping_info.cb_info = cb;
	mem->mapping_info.table = NULL;
	mem->mapping_info.attach = NULL;
	mem->mapping_info.buf = NULL;

	dprintk(VIDC_DBG,
		"%s: dev=%s device_addr=%#x size=%u kvaddr=%pK type=%#x\n",
		__func__, dev_name(cb->dev), mem->device_addr, mem->size,
		mem->kvaddr, mem->buffer_type);
	return 0;
}

static int free_dma_mem(struct msm_smem *mem)
{
	dprintk(VIDC_DBG,
		"%s: dma_buf=%pK device_addr=%#x size=%u kvaddr=%pK type=%#x\n",
		__func__, mem->dma_buf, mem->device_addr, mem->size,
		mem->kvaddr, mem->buffer_type);

	if (mem->dma_buf) {
		if (mem->device_addr) {
			msm_dma_put_device_address(mem->flags,
				&mem->mapping_info, mem->buffer_type);
			mem->device_addr = 0;
		}
		dma_buf_put(mem->dma_buf);
		mem->dma_buf = NULL;
		mem->kvaddr = NULL;
		return 0;
	}

	if (mem->kvaddr && mem->mapping_info.dev) {
		dma_free_coherent(mem->mapping_info.dev, mem->size,
			mem->kvaddr, (dma_addr_t)mem->device_addr);
		mem->kvaddr = NULL;
		mem->device_addr = 0;
		mem->mapping_info.dev = NULL;
		mem->mapping_info.domain = NULL;
		mem->mapping_info.cb_info = NULL;
	}

	return 0;
}

int msm_smem_alloc(size_t size, u32 align, u32 flags,
	enum hal_buffer buffer_type, int map_kernel,
	void *res, u32 session_type, struct msm_smem *smem)
{
	if (!smem || !size) {
		dprintk(VIDC_ERR, "%s: NULL smem or %zu size\n",
			__func__, size);
		return -EINVAL;
	}

	return alloc_dma_mem(size, align, flags, buffer_type, map_kernel,
			(struct msm_vidc_platform_resources *)res,
			session_type, smem);
}

int msm_smem_free(struct msm_smem *smem)
{
	if (!smem) {
		dprintk(VIDC_ERR, "NULL smem passed\n");
		return -EINVAL;
	}

	return free_dma_mem(smem);
}

int msm_smem_cache_operations(struct dma_buf *dbuf,
	enum smem_cache_ops cache_op, unsigned long offset, unsigned long size)
{
	int rc = 0;

	/* Internal dma_alloc_coherent() buffers have dbuf == NULL and are coherent */
	if (!dbuf)
		return 0;

	/*
	 * On arm64 end_cpu_access only cleans, and begin_cpu_access invalidates
	 * for DMA_FROM_DEVICE. Clean with TO_DEVICE, invalidate with FROM_DEVICE,
	 * and run both in order for CLEAN_INVALIDATE.
	 */
	switch (cache_op) {
	case SMEM_CACHE_CLEAN:
	case SMEM_CACHE_CLEAN_INVALIDATE:
		rc = dma_buf_begin_cpu_access(dbuf, DMA_TO_DEVICE);
		if (!rc)
			rc = dma_buf_end_cpu_access(dbuf, DMA_TO_DEVICE);
		if (rc || cache_op == SMEM_CACHE_CLEAN)
			break;
		fallthrough;
	case SMEM_CACHE_INVALIDATE:
		rc = dma_buf_begin_cpu_access(dbuf, DMA_FROM_DEVICE);
		if (!rc)
			rc = dma_buf_end_cpu_access(dbuf, DMA_FROM_DEVICE);
		break;
	default:
		dprintk(VIDC_ERR, "%s: cache (%d) op not supported\n",
			__func__, cache_op);
		return -EINVAL;
	}

	return rc;
}

struct context_bank_info *msm_smem_get_context_bank(u32 session_type,
	bool is_secure, struct msm_vidc_platform_resources *res,
	enum hal_buffer buffer_type)
{
	struct context_bank_info *cb = NULL, *match = NULL;

	if (is_secure && session_type == MSM_VIDC_ENCODER) {
		if (buffer_type == HAL_BUFFER_INPUT)
			buffer_type = HAL_BUFFER_OUTPUT;
		else if (buffer_type == HAL_BUFFER_OUTPUT)
			buffer_type = HAL_BUFFER_INPUT;
		else if (buffer_type == HAL_BUFFER_INTERNAL_PERSIST)
			buffer_type = HAL_BUFFER_INTERNAL_PERSIST_1;
	}

	list_for_each_entry(cb, &res->context_banks, list) {
		if (cb->is_secure == is_secure &&
		    (cb->buffer_type & buffer_type)) {
			match = cb;
			break;
		}
	}
	if (!match)
		dprintk(VIDC_ERR,
			"%s: cb not found for buffer_type %#x, is_secure %d\n",
			__func__, buffer_type, is_secure);

	return match;
}
