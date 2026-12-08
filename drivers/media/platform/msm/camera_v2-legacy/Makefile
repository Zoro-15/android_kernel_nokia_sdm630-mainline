# SPDX-License-Identifier: GPL-2.0-only
subdir-ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera_v2-legacy
subdir-ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera_v2-legacy/sensor
subdir-ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera_v2-legacy/codecs
subdir-ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera_v2-legacy/isps
subdir-ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera_v2-legacy/pproc
subdir-ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera_v2-legacy/msm_vb2
subdir-ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera_v2-legacy/camera
subdir-ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera_v2-legacy/jpeg_10
subdir-ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera_v2-legacy/jpeg_dma
subdir-ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera_v2-legacy/fd
subdir-ccflags-y += -I$(srctree)/drivers/media/platform/msm/camera_v2-legacy/common
subdir-ccflags-y += -I$(srctree)/drivers/misc
subdir-ccflags-y += -Wno-missing-prototypes -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unused-function

obj-$(CONFIG_MSMB_CAMERA) += common/
obj-$(CONFIG_MSMB_CAMERA) += msm.o
obj-$(CONFIG_MSMB_CAMERA) += camera/
obj-$(CONFIG_MSMB_CAMERA) += msm_vb2/
obj-$(CONFIG_MSMB_CAMERA) += sensor/
obj-$(CONFIG_MSMB_CAMERA) += pproc/
obj-$(CONFIG_MSMB_CAMERA) += isp/
obj-$(CONFIG_MSMB_CAMERA) += ispif/
obj-$(CONFIG_MSMB_JPEG) += jpeg_10/
obj-$(CONFIG_MSM_JPEGDMA) += jpeg_dma/
obj-$(CONFIG_MSMB_CAMERA) += msm_buf_mgr/
obj-$(CONFIG_MSM_FD) += fd/
