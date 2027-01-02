// SPDX-License-Identifier: GPL-2.0-only
/*
 * Raisecom MSG2600C-XUS-4E4V (RTL9617C).
 *
 * Board policy, environment, lamps and the reset key come from
 * board/realtek; the flash layout is in layout.c. The Linux board DTS wires
 * three GE ports (lan4/lan3/lan2) to the SoC internal GPHY wrapper and the
 * 2.5G lan1 port to an RTL8221B behind SerDes p6. U-Boot only describes and
 * drives the internal GPHYs, so the shared GPHY initialisation still runs in
 * board_init().
 */
#include <config.h>
#include <init.h>
#include <asm/global_data.h>
#include <asm/arch/soc.h>
#include <rtk_board.h>
#ifdef CONFIG_RTK_WEB_FAILSAFE
#include <failsafe/failsafe.h>
#endif
#include <linux/errno.h>
#include <rtl9617c_gphy.h>

DECLARE_GLOBAL_DATA_PTR;

int board_init(void)
{
	rtl9617c_early_init();
#ifdef CONFIG_RTK_WEB_FAILSAFE
	rtk_board_reset_latch();
#endif

	rtl9617c_gphy_init();

	return 0;
}

void board_preboot_os(void)
{
	rtk_board_preboot();
}

int board_late_init(void)
{
	rtk_board_late_env();
#ifdef CONFIG_RTK_WEB_FAILSAFE
	rtk_board_failsafe_spy();
#endif

	return 0;
}
