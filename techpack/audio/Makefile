# SPDX-License-Identifier: GPL-2.0-only

subdir-ccflags-y += \
	-I$(srctree)/techpack/audio/include/uapi-kernel \
	-I$(srctree)/techpack/audio/include \
	-I$(srctree)/include/uapi \
	-include $(srctree)/techpack/audio/config/sdm660autoconf.h \
	-include $(srctree)/techpack/audio/config/drg_pl2.h \
	-DANI_LITTLE_BYTE_ENDIAN \
	-DANI_LITTLE_BIT_ENDIAN \
	-DDOT11F_LITTLE_ENDIAN_HOST \
	-DANI_COMPILER_TYPE_GCC \
	-DANI_OS_TYPE_ANDROID=6 \
	-DPTT_SOCK_SVC_ENABLE \
	-D__linux__ \
	-Wno-unused-but-set-variable \
	-Wno-unused-variable \
	-Wno-unused-but-set-parameter \
	-Wno-unused-parameter \
	-Wno-unused-function \
	-Wno-unused-const-variable \
	-Wno-missing-prototypes \
	-Wno-enum-conversion

obj-y += soc/
obj-y += dsp/
obj-y += ipc/
obj-y += asoc/
