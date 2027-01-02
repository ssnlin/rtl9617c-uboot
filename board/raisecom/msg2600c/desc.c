// SPDX-License-Identifier: GPL-2.0+
/*
 * Raisecom MSG2600C-XUS-4E4V board description.
 *
 * Status lamps in FRONT-PANEL PHYSICAL ORDER (left -> right, top -> bottom
 * inside each column), following the GPIO map of the Linux board DTS
 * rtl9617c-raisecom-msg2600c-xus-4e4v.dts:
 *
 *   #   lamp          OEM DT node  GPIO (U-Boot pin)  active
 *   --  ------------  -----------  -----------------  ------
 *    1  1-2.5GE/外网  LED_EPHY0    gpio_bank0 7 (7)   high
 *    2  2-千兆        LED_EPHY1    gpio_bank0 3 (3)   low
 *    3  3-千兆        LED_EPHY2    gpio_bank0 1 (1)   low
 *    4  4-千兆        LED_EPHY3    gpio_bank0 0 (0)   low
 *    5  USB           LED_USB0     gpio_bank2 6 (70)  low
 *    6  VPN           LED_VPN      gpio_bank0 11 (11) high
 *    7  网管          LED_MGMT     gpio_bank2 7 (71)  high
 *    8  上网          LED_PPP_G    gpio_bank4 8 (136) low
 *    9  注册          LED_PON      gpio_bank0 9 (9)   low
 *   10  光信号        LED_LOS      gpio_bank0 10 (10) low
 *   11  系统          LED_PWR_R    gpio_bank3 4 (100) high
 *   12  电源          LED_PWR_G    gpio_bank0 2 (2)   high
 *
 * U-Boot addresses the five 32-pin banks linearly, so the global pin number
 * is bank * 32 + bit (bank 2 pin 6 = 70, bank 3 pin 4 = 100, bank 4 pin 8 =
 * 136). The lamp list therefore spans banks 0, 2, 3 and 4; failsafe/led.c
 * keeps one GPIO group per bank and writes all groups as one pattern.
 *
 * Notes:
 *   - The OEM DT makes LED_PWR_G default-on (the panel power lamp) and
 *     LED_PWR_R default-off (the system lamp above it).
 *   - LED_PON (注册) still needs gpio0 13 low as its anode gate on this
 *     board (on-board probing, 2027-01-02); 13 is held low through
 *     variant.hold and is not a lamp of its own.
 *   - LED_USB0 follows the USB port in Linux via the usbport trigger; here
 *     it takes part in the lamp runner like every other lamp.
 *   - All twelve panel positions are in the array, so the power lamp stays
 *     out of the pwr slot (pwr.pin out of range) and
 *     rtk_board_boot_beat() runs the panel runner on the normal boot path.
 *
 * Reset key: OEM DT gpio-keys reset = <gpio0 8 GPIO_ACTIVE_LOW>.
 */
#include <config.h>
#include <linux/kernel.h>
#include <failsafe/desc.h>

static const struct rtk_led msg2600c_lamps[] = {
	{ .pin = 7 },					/*  1 1-2.5GE/外网 (bank0 7, high) */
	{ .pin = 3,  .active_low = true },		/*  2 千兆 2       (bank0 3, low)  */
	{ .pin = 1,  .active_low = true },		/*  3 千兆 3       (bank0 1, low)  */
	{ .pin = 0,  .active_low = true },		/*  4 千兆 4       (bank0 0, low)  */
	{ .pin = 70, .active_low = true },		/*  5 USB          (bank2 6, low)  */
	{ .pin = 11 },					/*  6 VPN          (bank0 11, high) */
	{ .pin = 71 },					/*  7 网管         (bank2 7, high) */
	{ .pin = 136, .active_low = true },		/*  8 上网         (bank4 8, low)  */
	{ .pin = 9,  .active_low = true },		/*  9 注册         (bank0 9, low)  */
	{ .pin = 10, .active_low = true },		/* 10 光信号       (bank0 10, low) */
	{ .pin = 100 },					/* 11 系统         (bank3 4, high) */
	{ .pin = 2 },					/* 12 电源         (bank0 2, high) */
};

/* Anode gate of the 注册 lamp: held low whenever the array is claimed. */
static const struct rtk_led msg2600c_hold[] = {
	{ .pin = 13, .active_low = true },
};

static const struct rtk_board_variant msg2600c_variant = {
	.lamp = msg2600c_lamps,
	.nr_lamps = ARRAY_SIZE(msg2600c_lamps),
	/* Every panel lamp is in the array; 0xff is outside the GPIO range. */
	.pwr = { .pin = 0xff },
	.hold = msg2600c_hold,
	.nr_hold = ARRAY_SIZE(msg2600c_hold),
	.ports = "3xGE + 2.5GE",
};

static const struct rtk_board_desc msg2600c_desc = {
	.name = "Raisecom MSG2600C-XUS-4E4V",
	.version = "2026.07",
	.variant = &msg2600c_variant,
	.reset_pin = 8,
	.reset_active_low = true,
};

const struct rtk_board_desc *rtk_board_desc(void)
{
	return &msg2600c_desc;
}
