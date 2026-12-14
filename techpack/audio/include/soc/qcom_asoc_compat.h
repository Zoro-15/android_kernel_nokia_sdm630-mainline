/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2026, Compatibility shim for 4.19 CAF techpack/audio on 6.18.
 */

#ifndef __QCOM_ASOC_COMPAT_H
#define __QCOM_ASOC_COMPAT_H

#include <linux/slab.h>
#include <linux/string.h>
#include <sound/soc.h>
#include <sound/soc-dapm.h>
#include <sound/info.h>
#include <sound/jack.h>
#include <sound/pcm.h>

#ifndef SND_SOC_DAPM_MICBIAS_E
#define SND_SOC_DAPM_MICBIAS_E(wname, wreg, wshift, winvert, wevent, wflags) \
{	.id = snd_soc_dapm_micbias, .name = wname, \
	SND_SOC_DAPM_INIT_REG_VAL(wreg, wshift, winvert), \
	.kcontrol_news = NULL, .num_kcontrols = 0, \
	.event = wevent, .event_flags = wflags }
#endif

struct soc_multi_mixer_control {
	int min, max, platform_max, count;
	unsigned int reg, rreg, shift, rshift, invert;
};

static inline int snd_soc_info_multi_ext(struct snd_kcontrol *kcontrol,
					 struct snd_ctl_elem_info *uinfo)
{
	struct soc_multi_mixer_control *mc =
		(struct soc_multi_mixer_control *)kcontrol->private_value;
	int platform_max;

	if (!mc->platform_max)
		mc->platform_max = mc->max;
	platform_max = mc->platform_max;

	if (platform_max == 1 && !strnstr(kcontrol->id.name, " Volume", 30))
		uinfo->type = SNDRV_CTL_ELEM_TYPE_BOOLEAN;
	else
		uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER;

	uinfo->count = mc->count;
	uinfo->value.integer.min = 0;
	uinfo->value.integer.max = platform_max;
	return 0;
}

#ifndef SOC_SINGLE_MULTI_EXT
#define SOC_SINGLE_MULTI_EXT(xname, xreg, xshift, xmax, xinvert, xcount, \
	xhandler_get, xhandler_put) \
{	.iface = SNDRV_CTL_ELEM_IFACE_MIXER, .name = xname, \
	.info = snd_soc_info_multi_ext, \
	.get = xhandler_get, .put = xhandler_put, \
	.private_value = (unsigned long)&(struct soc_multi_mixer_control) \
		{.reg = xreg, .shift = xshift, .rshift = xshift, .max = xmax, \
		.count = xcount, .platform_max = xmax, .invert = xinvert} }
#endif

#ifndef SND_JACK_OC_HPHL
#define SND_JACK_OC_HPHL	0x0080
#endif
#ifndef SND_JACK_OC_HPHR
#define SND_JACK_OC_HPHR	0x0100
#endif
#ifndef SND_JACK_UNSUPPORTED
#define SND_JACK_UNSUPPORTED	0x8000
#endif

#ifndef SNDRV_HWDEP_IFACE_AUDIO_BE
#define SNDRV_HWDEP_IFACE_AUDIO_BE	(SNDRV_HWDEP_IFACE_LAST + 1)
#endif
#ifndef SNDRV_HWDEP_IFACE_AUDIO_CODEC
#define SNDRV_HWDEP_IFACE_AUDIO_CODEC	(SNDRV_HWDEP_IFACE_LAST + 2)
#endif

#ifndef PCM_RUNTIME_CHECK
#define PCM_RUNTIME_CHECK(sub) (!(sub) || !(sub)->runtime)
#endif

#define QCOM_STRING_LENGTH_OF_INT 12
#define QCOM_MAX_USR_CTRL_CNT 128

struct snd_pcm_volume_elem {
	unsigned char channels;
};

struct snd_pcm_volume {
	struct snd_pcm *pcm;
	int stream;
	struct snd_kcontrol *kctl;
	const struct snd_pcm_volume_elem *volume;
	int max_length;
};

static inline int qcom_pcm_volume_ctl_info(struct snd_kcontrol *kcontrol,
					   struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
	uinfo->count = 1;
	uinfo->value.integer.min = 0;
	uinfo->value.integer.max = 0x2000;
	return 0;
}

static inline void qcom_pcm_volume_ctl_private_free(struct snd_kcontrol *kcontrol)
{
	struct snd_pcm_volume *info = snd_kcontrol_chip(kcontrol);

	kfree(info);
}

static inline int snd_pcm_add_volume_ctls(struct snd_pcm *pcm, int stream,
					  const struct snd_pcm_volume_elem *volume,
					  int max_length,
					  unsigned long private_value,
					  struct snd_pcm_volume **info_ret)
{
	struct snd_pcm_volume *info;
	struct snd_kcontrol_new knew = {
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.access = SNDRV_CTL_ELEM_ACCESS_TLV_READ |
			SNDRV_CTL_ELEM_ACCESS_READWRITE,
		.info = qcom_pcm_volume_ctl_info,
	};
	int err;
	int size;

	info = kzalloc(sizeof(*info), GFP_KERNEL);
	if (!info)
		return -ENOMEM;
	info->pcm = pcm;
	info->stream = stream;
	info->volume = volume;
	info->max_length = max_length;
	size = sizeof("Playback ") + sizeof(" Volume") +
		QCOM_STRING_LENGTH_OF_INT * sizeof(char) + 1;
	knew.name = kzalloc(size, GFP_KERNEL);
	if (!knew.name) {
		kfree(info);
		return -ENOMEM;
	}
	if (stream == SNDRV_PCM_STREAM_PLAYBACK)
		snprintf((char *)knew.name, size, "%s %d %s",
			"Playback", pcm->device, "Volume");
	else
		snprintf((char *)knew.name, size, "%s %d %s",
			"Capture", pcm->device, "Volume");
	knew.device = pcm->device;
	knew.count = pcm->streams[stream].substream_count;
	knew.private_value = private_value;
	info->kctl = snd_ctl_new1(&knew, info);
	if (!info->kctl) {
		kfree(info);
		kfree(knew.name);
		return -ENOMEM;
	}
	info->kctl->private_free = qcom_pcm_volume_ctl_private_free;
	err = snd_ctl_add(pcm->card, info->kctl);
	if (err < 0) {
		kfree(knew.name);
		return err;
	}
	if (info_ret)
		*info_ret = info;
	kfree(knew.name);
	return 0;
}

struct snd_pcm_usr_elem {
	unsigned char channels;
};

struct snd_pcm_usr {
	struct snd_pcm *pcm;
	int stream;
	struct snd_kcontrol *kctl;
	const struct snd_pcm_usr_elem *usr;
	int max_length;
};

static inline int qcom_pcm_usr_ctl_info(struct snd_kcontrol *kcontrol,
					struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
	uinfo->count = QCOM_MAX_USR_CTRL_CNT;
	uinfo->value.integer.min = 0;
	uinfo->value.integer.max = INT_MAX;
	return 0;
}

static inline void qcom_pcm_usr_ctl_private_free(struct snd_kcontrol *kcontrol)
{
	struct snd_pcm_usr *info = snd_kcontrol_chip(kcontrol);

	kfree(info);
}

static inline int snd_pcm_add_usr_ctls(struct snd_pcm *pcm, int stream,
				       const struct snd_pcm_usr_elem *usr,
				       int max_length, int max_kctrl_str_len,
				       unsigned long private_value,
				       struct snd_pcm_usr **info_ret)
{
	struct snd_pcm_usr *info;
	struct snd_kcontrol_new knew = {
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.access = SNDRV_CTL_ELEM_ACCESS_READWRITE,
		.info = qcom_pcm_usr_ctl_info,
	};
	int err;
	char *buf;

	info = kzalloc(sizeof(*info), GFP_KERNEL);
	if (!info)
		return -ENOMEM;
	info->pcm = pcm;
	info->stream = stream;
	info->usr = usr;
	info->max_length = max_length;
	buf = kzalloc(max_kctrl_str_len, GFP_KERNEL);
	if (!buf) {
		kfree(info);
		return -ENOMEM;
	}
	knew.name = buf;
	if (stream == SNDRV_PCM_STREAM_PLAYBACK)
		snprintf(buf, max_kctrl_str_len, "%s %d %s",
			"Playback", pcm->device, "User kcontrol");
	else
		snprintf(buf, max_kctrl_str_len, "%s %d %s",
			"Capture", pcm->device, "User kcontrol");
	knew.device = pcm->device;
	knew.count = pcm->streams[stream].substream_count;
	knew.private_value = private_value;
	info->kctl = snd_ctl_new1(&knew, info);
	if (!info->kctl) {
		kfree(info);
		kfree(knew.name);
		return -ENOMEM;
	}
	info->kctl->private_free = qcom_pcm_usr_ctl_private_free;
	err = snd_ctl_add(pcm->card, info->kctl);
	if (err < 0) {
		kfree(knew.name);
		return err;
	}
	if (info_ret)
		*info_ret = info;
	kfree(knew.name);
	return 0;
}

static inline struct snd_info_entry *
snd_info_create_subdir(struct module *mod, const char *name,
		       struct snd_info_entry *parent)
{
	struct snd_info_entry *entry;

	entry = snd_info_create_module_entry(mod, name, parent);
	if (entry)
		entry->mode = S_IFDIR | 0555;
	return entry;
}

static inline void snd_soc_card_change_online_state(struct snd_soc_card *soc_card,
						    int online)
{
}

static inline struct snd_soc_pcm_runtime *
qcom_snd_soc_get_pcm_runtime_by_name(struct snd_soc_card *card, const char *name)
{
	struct snd_soc_pcm_runtime *rtd;

	for_each_card_rtds(card, rtd) {
		if (rtd->dai_link && rtd->dai_link->name &&
		    !strcmp(rtd->dai_link->name, name))
			return rtd;
	}
	return NULL;
}

#endif /* __QCOM_ASOC_COMPAT_H */
