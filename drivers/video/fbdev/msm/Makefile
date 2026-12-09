ccflags-y += -Wno-missing-prototypes
# SPDX-License-Identifier: GPL-2.0-only
# Tissot MDSS fbdev port, Phase 1. Keep composite object name mdss-mdp.o:
# KBUILD_MODNAME becomes mdss_mdp so LK mdss_mdp.panel= keeps binding.
ccflags-y += -I$(src)
ccflags-y += -Wno-implicit-fallthrough -Wno-unused-function

mdss-mdp-y := mdss_mdp.o mdss_mdp_ctl.o mdss_mdp_pipe.o mdss_mdp_util.o dsi_status_6g.o
mdss-mdp-y += mdss_mdp_pp.o mdss_mdp_pp_debug.o mdss_mdp_pp_cache_config.o mdss_sync.o
mdss-mdp-y += mdss_mdp_intf_video.o
mdss-mdp-y += mdss_mdp_intf_cmd.o
mdss-mdp-y += mdss_mdp_intf_writeback.o
mdss-mdp-y += mdss_rotator.o
mdss-mdp-y += mdss_mdp_overlay.o
mdss-mdp-y += mdss_mdp_layer.o
mdss-mdp-y += mdss_mdp_splash_logo.o
mdss-mdp-y += mdss_mdp_cdm.o
mdss-mdp-y += mdss_smmu.o
mdss-mdp-y += mdss_mdp_wfd.o
mdss-mdp-y += mdss_io_util.o
mdss-mdp-y += mdss_mdp_pp_v1_7.o
mdss-mdp-y += mdss_mdp_pp_v3.o
mdss-mdp-y += mdss_mdp_pp_common.o
mdss-mdp-y += mdss_mdp_pp_stub.o

mdss-mdp-$(CONFIG_DEBUG_FS) += mdss_debug.o mdss_debug_xlog.o mdss_mdp_debug.o

mdss-mdp-y += mdss_dsi.o mdss_dsi_host.o mdss_dsi_cmd.o mdss_dsi_status.o
mdss-mdp-y += mdss_dsi_panel.o
mdss-mdp-y += msm_mdss_io_8974.o
mdss-mdp-y += mdss_dsi_phy.o
mdss-mdp-y += mdss_dsi_phy_v3.o
mdss-mdp-y += mdss_dsi_phy_12nm.o
mdss-mdp-y += mdss_dsi_clk.o
mdss-mdp-y += mdss_panel.o

ifneq ($(CONFIG_FB_MSM_MDP3), y)
mdss-mdp-y += mdss_hdmi_util.o
mdss-mdp-y += mdss_hdmi_edid.o
mdss-mdp-y += mdss_cec_core.o
mdss-mdp-y += mdss_dba_utils.o
endif

mdss-mdp-$(CONFIG_FB_MSM_MDSS_WRITEBACK) += mdss_wb.o
mdss-mdp-y += mdss_fb.o mdss_util.o mdss_livedisplay.o

ifeq ($(CONFIG_FB_MSM_MDSS),y)
obj-$(CONFIG_FB_MSM) += mdss-mdp.o
endif
# mdss_compat_utils.o deferred: uses removed compat_alloc_user_space/
# copy_in_user; no 32-bit client identified (plan Q5).
