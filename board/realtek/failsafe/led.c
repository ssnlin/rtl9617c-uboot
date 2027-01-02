// SPDX-License-Identifier: GPL-2.0-only
/*
 * Status lamps and the reset key, shared by the boards on this platform.
 *
 * A board lists its lamps once, in the order they sit on the front panel. What
 * they show is the same everywhere and runs along that order: a runner while
 * the recovery page waits or the normal boot runs, a progress bar while Flash
 * is written, and a result that stays until the next operation. Only the number
 * of lamps differs.
 *
 * A lamp is one logical panel position, but may need several pins driven
 * together (struct rtk_led.aux), and the lamps of one board may span several
 * GPIO banks: the driver keeps one group per bank and writes them as one
 * pattern. Pins listed in variant->hold are kept active while the lamps are
 * claimed, for lights whose anode gate is not part of the lamp pin itself.
 *
 * The power lamp sits outside that array: while u-boot runs it beats once a
 * second from the cyclic tick, and the preboot hook hands it back before the
 * OS runs. Boards whose power lamp has no GPIO run the panel runner on the
 * boot path instead, so every lamp they declare is alive while u-boot owns
 * them. Everywhere else the lamps stay with their previous owner.
 */
#include <config.h>
#include <cyclic.h>
#include <time.h>
#include <string.h>
#include <cortina_nand.h>
#include "desc.h"
#include "led.h"
#include <asm/arch/soc.h>
#include <asm/io.h>
#include <linux/delay.h>
#include <linux/kernel.h>

#define BOOT_SWEEP_MS	600
#define LAMP_MAX	RTL9617C_GPIO_BANK_PINS
#define LAMP_TICK_US	(50 * 1000)

/* One group per GPIO bank, so a lamp list may span banks. */
static struct rtl9617c_gpio_group lamp_grp[RTL9617C_GPIO_BANKS];
static bool lamp_bank_used[RTL9617C_GPIO_BANKS];
static u32 lamp_bank_inv[RTL9617C_GPIO_BANKS];
static u32 lamp_bank_hold[RTL9617C_GPIO_BANKS];
static u8 lamp_bank_of[LAMP_MAX];
static u32 lamp_pin_mask[LAMP_MAX];
static unsigned int lamp_nr;
static u32 lamp_all;
static enum rtk_led_state lamp_state;
static ulong lamp_since;
static size_t lamp_done, lamp_total;
static u32 lamp_lit;

static struct rtl9617c_gpio_group pwr;
static u32 pwr_bit, pwr_inverted;
static bool pwr_claimed, pwr_on;
static ulong pwr_since;
static struct cyclic_info pwr_cyclic;
static bool pwr_cyclic_on;

static struct cyclic_info lamp_cyclic;
static bool lamp_cyclic_on;

static void lamp_cyclic_run(struct cyclic_info *cyclic)
{
	rtk_board_leds_poll();
}

static void lamp_cyclic_start(void)
{
	if (lamp_cyclic_on)
		return;
	cyclic_register(&lamp_cyclic, lamp_cyclic_run, LAMP_TICK_US, "rtk_led");
	lamp_cyclic_on = true;
}

static int lamp_select(void)
{
	const struct rtk_board_variant *variant = rtk_board_desc()->variant;
	u32 bank_pins[RTL9617C_GPIO_BANKS] = { 0 };
	unsigned int pins[RTL9617C_GPIO_BANK_PINS];
	unsigned int i, b, bit;

	if (!variant || !variant->nr_lamps || variant->nr_lamps > LAMP_MAX)
		return -1;

	lamp_nr = variant->nr_lamps;
	lamp_all = lamp_nr >= LAMP_MAX ? ~0u : BIT(lamp_nr) - 1;
	memset(lamp_bank_used, 0, sizeof(lamp_bank_used));
	memset(lamp_bank_inv, 0, sizeof(lamp_bank_inv));
	memset(lamp_bank_hold, 0, sizeof(lamp_bank_hold));

	rtl9617c_led_release();

	for (i = 0; i < lamp_nr; i++) {
		const struct rtk_led *l = &variant->lamp[i];
		u32 mask = 0;
		unsigned int k;

		if (l->nr_aux > RTK_LED_AUX_MAX)
			return -1;
		b = l->pin / RTL9617C_GPIO_BANK_PINS;
		for (k = 0; k <= l->nr_aux; k++) {
			unsigned int p = k ? l->aux[k - 1] : l->pin;

			if (p >= RTL9617C_GPIO_PINS ||
			    p / RTL9617C_GPIO_BANK_PINS != b)
				return -1;
			mask |= BIT(p % RTL9617C_GPIO_BANK_PINS);
		}
		lamp_bank_of[i] = b;
		lamp_pin_mask[i] = mask;
		lamp_bank_used[b] = true;
		bank_pins[b] |= mask;
		if (l->active_low)
			lamp_bank_inv[b] |= mask;
	}

	for (i = 0; i < variant->nr_hold; i++) {
		const struct rtk_led *l = &variant->hold[i];

		if (l->pin >= RTL9617C_GPIO_PINS)
			return -1;
		b = l->pin / RTL9617C_GPIO_BANK_PINS;
		bit = BIT(l->pin % RTL9617C_GPIO_BANK_PINS);
		lamp_bank_used[b] = true;
		bank_pins[b] |= bit;
		lamp_bank_hold[b] |= bit;
		if (l->active_low)
			lamp_bank_inv[b] |= bit;
	}

	for (b = 0; b < RTL9617C_GPIO_BANKS; b++) {
		unsigned int n = 0;

		if (!lamp_bank_used[b])
			continue;
		for (bit = 0; bit < RTL9617C_GPIO_BANK_PINS; bit++) {
			if (bank_pins[b] & BIT(bit))
				pins[n++] = b * RTL9617C_GPIO_BANK_PINS + bit;
		}
		if (rtl9617c_gpio_group_select(&lamp_grp[b], pins, n))
			return -1;
	}

	return 0;
}

static void lamp_claim(void)
{
	unsigned int b;

	for (b = 0; b < RTL9617C_GPIO_BANKS; b++) {
		if (lamp_bank_used[b])
			rtl9617c_gpio_group_claim(&lamp_grp[b],
						  lamp_bank_hold[b] ^
						  lamp_bank_inv[b]);
	}
	lamp_lit = 0;
	lamp_cyclic_start();
}

static void lamp_release(void)
{
	unsigned int b;

	for (b = 0; b < RTL9617C_GPIO_BANKS; b++) {
		if (lamp_bank_used[b])
			rtl9617c_gpio_group_release(&lamp_grp[b]);
	}
}

/* Polled on every NAND page, so touch GPIO only when the pattern changes. */
static void lamp_show(u32 lit)
{
	u32 on[RTL9617C_GPIO_BANKS];
	unsigned int i, b;

	if (lit == lamp_lit)
		return;
	lamp_lit = lit;
	for (b = 0; b < RTL9617C_GPIO_BANKS; b++)
		on[b] = lamp_bank_hold[b];
	for (i = 0; i < lamp_nr; i++) {
		if (lit & BIT(i))
			on[lamp_bank_of[i]] |= lamp_pin_mask[i];
	}
	for (b = 0; b < RTL9617C_GPIO_BANKS; b++) {
		if (lamp_bank_used[b])
			rtl9617c_gpio_group_write(&lamp_grp[b],
						  on[b] ^ lamp_bank_inv[b]);
	}
}

/*
 * The power lamp: claimed by rtk_board_boot_beat() for the normal boot path,
 * released again by RTK_LEDS_OFF or by the first panel claim. The cyclic
 * tick below keeps it blinking without a dedicated poll site.
 */
static void pwr_release(void)
{
	if (!pwr_claimed)
		return;
	rtl9617c_gpio_group_release(&pwr);
	pwr_claimed = false;
}

static void pwr_tick(void)
{
	bool on;

	if (!pwr_claimed)
		return;
	on = get_timer(pwr_since) % 1000 < 500;
	if (on == pwr_on)
		return;
	pwr_on = on;
	rtl9617c_gpio_group_write(&pwr, (on ? pwr_bit : 0) ^ pwr_inverted);
}

static void pwr_cyclic_run(struct cyclic_info *cyclic)
{
	pwr_tick();
}

static int pwr_claim(void)
{
	const struct rtk_board_variant *variant = rtk_board_desc()->variant;
	unsigned int pin;

	if (pwr_claimed)
		return 0;
	if (!variant || variant->pwr.pin >= RTL9617C_GPIO_PINS)
		return -1;
	pin = variant->pwr.pin;
	rtl9617c_led_release();
	if (rtl9617c_gpio_group_select(&pwr, &pin, 1))
		return -1;
	pwr_bit = BIT(pin % RTL9617C_GPIO_BANK_PINS);
	pwr_inverted = variant->pwr.active_low ? pwr_bit : 0;
	rtl9617c_gpio_group_claim(&pwr, pwr_inverted);
	pwr_claimed = true;
	pwr_on = false;
	pwr_since = get_timer(0);
	if (!pwr_cyclic_on) {
		cyclic_register(&pwr_cyclic, pwr_cyclic_run, 50 * 1000, "rtk_pwr");
		pwr_cyclic_on = true;
	}

	return 0;
}

/* The normal boot path: the power lamp beats once a second while u-boot runs,
 * until the preboot hook hands the lamps back. A board without a GPIO power
 * lamp runs the panel runner for the same stretch of time instead. */
void rtk_board_boot_beat(void)
{
	if (!pwr_claim()) {
		pwr_since = get_timer(0);
		return;
	}
	rtk_board_leds(RTK_LEDS_IDLE);
}

void rtk_board_boot_leds(void)
{
	unsigned int i;

	if (lamp_state != RTK_LEDS_OFF || lamp_select())
		return;
	lamp_claim();
	for (i = 0; i < lamp_nr; i++) {
		lamp_show(BIT(i));
		mdelay(BOOT_SWEEP_MS / lamp_nr);
	}
	lamp_show(0);
	lamp_release();
	rtk_board_leds(RTK_LEDS_IDLE);
}

static u32 lamp_heartbeat(ulong t)
{
	t %= 2000;

	return t < 100 || (t >= 250 && t < 350) ? lamp_all : 0;
}

/* One lamp runs along the panel, the one it just left still glowing. */
static u32 lamp_runner(ulong t)
{
	unsigned int step = t / 150 % lamp_nr;

	return step ? BIT(step) | BIT(step - 1) : BIT(0);
}

/* The lamps before the current step stay on, the current one blinks. */
static u32 lamp_bar(ulong t)
{
	unsigned int step = lamp_total ?
		min_t(size_t, lamp_done * lamp_nr / lamp_total, lamp_nr - 1) : 0;
	u32 lit = 0;
	unsigned int i;

	for (i = 0; i < step; i++)
		lit |= BIT(i);
	if (t / 300 % 2 == 0)
		lit |= BIT(step);

	return lit;
}

/* Every other lamp, swapping places. */
static u32 lamp_alternate(ulong t)
{
	unsigned int i, phase = t / 150 % 2;
	u32 lit = 0;

	for (i = phase; i < lamp_nr; i += 2)
		lit |= BIT(i);

	return lit;
}

/* Also called from NAND page loops, so a stalled write freezes the pattern. */
void rtk_board_leds_poll(void)
{
	ulong t;
	u32 lit = 0;

	if (lamp_state == RTK_LEDS_OFF)
		return;
	t = get_timer(lamp_since);
	switch (lamp_state) {
	case RTK_LEDS_HELD:
		lit = lamp_all;
		break;
	case RTK_LEDS_IDLE:
		lit = lamp_runner(t);
		break;
	case RTK_LEDS_UPLOAD:
		if (t / 50 % 2 == 0)
			lit = BIT(0);
		break;
	case RTK_LEDS_BUSY:
		lit = lamp_bar(t);
		break;
	case RTK_LEDS_DONE:
		lit = t < 2000 ? lamp_all : lamp_heartbeat(t - 2000);
		break;
	case RTK_LEDS_FAILED:
		lit = lamp_alternate(t);
		break;
	default:
		break;
	}
	lamp_show(lit);
}

void rtk_board_leds(enum rtk_led_state state)
{
	if (state == RTK_LEDS_OFF) {
		pwr_release();
		if (lamp_state != RTK_LEDS_OFF)
			lamp_release();
		lamp_state = RTK_LEDS_OFF;
		return;
	}
	if (lamp_state == RTK_LEDS_OFF) {
		if (lamp_select())
			return;
		pwr_release();
		lamp_claim();
	} else if (state == lamp_state) {
		return;
	} else if (state == RTK_LEDS_IDLE &&
		   (lamp_state == RTK_LEDS_DONE ||
		    lamp_state == RTK_LEDS_FAILED)) {
		/* Results stay until the next upload or write replaces them. */
		return;
	}
	lamp_state = state;
	lamp_since = get_timer(0);
	rtk_board_leds_poll();
}

void rtk_board_leds_busy(size_t done, size_t total)
{
	if (lamp_state != RTK_LEDS_BUSY)
		lamp_done = lamp_total = 0;
	if (total) {
		lamp_done = min(done, total);
		lamp_total = total;
	}
	rtk_board_leds(RTK_LEDS_BUSY);
}

void rtk_board_leds_progress(size_t bytes)
{
	if (lamp_state == RTK_LEDS_BUSY)
		lamp_done += bytes;
}

/* Status lamps for long NAND operations (see include/cortina_nand.h). */
void cortina_nand_poll(void)
{
	rtk_board_leds_poll();
}

void cortina_nand_progress(size_t bytes)
{
	rtk_board_leds_progress(bytes);
}
