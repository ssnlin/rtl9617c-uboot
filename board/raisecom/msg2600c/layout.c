// SPDX-License-Identifier: GPL-2.0+
/*
 * Raisecom MSG2600C-XUS-4E4V flash layout.
 *
 * The stock firmware used the vendor partition table (mtd0..mtd13: pondata,
 * kernel0/rootfs0, kernel1/rootfs1, wifidata, config, fwk1, fwk2, app,
 * reserve) and booted a SquashFS root from rootfs0/rootfs1. This port drops
 * that table after the first 2 MiB and keeps one UBI device for everything
 * else, matching the shared realtek platform and its recovery service:
 *
 *   0x00000000  2M    boot       FIP, the only partition this project writes
 *   0x00200000  256K  env        U-Boot env (CONFIG_ENV_OFFSET)
 *   0x00240000  256K  env2       redundant env (CONFIG_ENV_OFFSET_REDUND)
 *   0x00280000  2038 PEB ubi_device   everything up to 0x20000000
 *
 * Rebuilding the UBI erases the whole ubi_device area (all the stock
 * partitions from pondata to reserve) and creates the board data volume:
 * factory (CONFIG_RTK_FACTORY_SIZE = 8 LEB = 0x1F0000, static, an exact
 * multiple of the 248 KiB LEB) and fit (dynamic, all the space left).
 * rootfs_data is created at boot once a system image is written into
 * fit. The largest factory image that fits is 0x1F0000 bytes.
 *
 * The system volume is called "fit", never "rootfs": OpenWrt's
 * CONFIG_MTD_ROOTFS_ROOT_DEV sets ROOT_DEV to the ubiblock of a volume
 * named "rootfs", which on a FIT layout is the whole FIT image rather
 * than the SquashFS sub-image mapped by fitblk.
 */
#include <config.h>
#include <linux/kernel.h>
#include <rtk_board.h>
#ifdef CONFIG_RTK_WEB_FAILSAFE
#include <failsafe/recovery.h>
#endif

static const struct rtk_boot_layout msg2600c_boot = {
	.ubi_part = "ubi_device",
	.firmware_volume = "fit",
	.overlay_volume = "rootfs_data",
};

const struct rtk_boot_layout *rtk_boot_layout(void)
{
	return &msg2600c_boot;
}

#ifdef CONFIG_RTK_WEB_FAILSAFE
static const struct rtk_ubi_volume msg2600c_volumes[] = {
	{ "factory", RTK_VOL_DATA, CONFIG_RTK_FACTORY_SIZE, false },
	{ "fit", RTK_VOL_DATA, 0, true },
};

const struct rtk_recovery_layout *rtk_recovery_layout(void)
{
	static const struct rtk_recovery_layout layout = {
		.boot_mtd = "boot",
		.nand_dev = "nand0",
		.boot = &msg2600c_boot,
		.ubi_mtd = 4,
		.flash_size = 0x20000000,

		.volumes = msg2600c_volumes,
		.nr_volumes = ARRAY_SIZE(msg2600c_volumes),
	};

	return &layout;
}
#endif
