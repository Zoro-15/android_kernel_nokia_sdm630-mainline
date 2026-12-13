/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ADSPRPC_K618_COMPAT_H
#define _ADSPRPC_K618_COMPAT_H

#include <linux/dma-mapping.h>
#include <linux/pm_qos.h>

#ifndef PM_QOS_CPU_DMA_LATENCY
#define PM_QOS_CPU_DMA_LATENCY	0
#endif

#define pm_qos_add_request(req, class, value)	cpu_latency_qos_add_request(req, value)
#define pm_qos_update_request(req, value)	cpu_latency_qos_update_request(req, value)
#define pm_qos_remove_request(req)		cpu_latency_qos_remove_request(req)
#define pm_qos_request_active(req)		cpu_latency_qos_request_active(req)

#ifndef DMA_ATTR_EXEC_MAPPING
#define DMA_ATTR_EXEC_MAPPING		0
#endif
#ifndef DMA_ATTR_FORCE_NON_COHERENT
#define DMA_ATTR_FORCE_NON_COHERENT	0
#endif
#ifndef DMA_ATTR_DELAYED_UNMAP
#define DMA_ATTR_DELAYED_UNMAP		0
#endif
#ifndef DMA_ATTR_SKIP_ZEROING
#define DMA_ATTR_SKIP_ZEROING		0
#endif
#ifndef DMA_ATTR_IOMMU_USE_UPSTREAM_HINT
#define DMA_ATTR_IOMMU_USE_UPSTREAM_HINT	0
#endif
#ifndef DMA_ATTR_FORCE_COHERENT
#define DMA_ATTR_FORCE_COHERENT		0
#endif

#endif /* _ADSPRPC_K618_COMPAT_H */
