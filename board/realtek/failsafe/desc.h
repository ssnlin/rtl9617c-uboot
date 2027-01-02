/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * What a board on this platform has to describe about itself.
 *
 * The status lamps, the reset key and the strings the recovery page shows are
 * the same logic on every board; only the pins, their polarity and the model
 * names differ. A board fills in struct rtk_board_desc once and returns it from
 * rtk_board_desc(); the board directory contains the rest.
 */
#ifndef __RTK_DESC_H
#define __RTK_DESC_H

#include <linux/types.h>

/* Extra pins one lamp may need besides its main pin. */
#define RTK_LED_AUX_MAX	3

/*
 * One status lamp, addressed by its global GPIO number.
 *
 * Most lamps are a single pin. A panel position may instead be wired to a
 * small group of pins that all have to be driven alike for the lamp to light
 * (for example a cathode plus its anode switch); those pins go in aux[] and
 * are counted by nr_aux. Every pin of one lamp must sit in the same bank.
 */
struct rtk_led {
	u8 pin;
	bool active_low;
	u8 aux[RTK_LED_AUX_MAX];
	u8 nr_aux;
};

/*
 * The lamp wiring and the strings the recovery page shows, fixed per image:
 * every variant is its own build. The lamps are listed in panel order; the
 * list may span GPIO banks (the driver keeps one group per bank).
 *
 * pwr is the software-controlled power lamp beaten once a second on the
 * normal boot path. Boards whose power lamp is hard-wired leave pin beyond
 * RTL9617C_GPIO_PINS (0xff) and the boot path runs the panel chase instead.
 *
 * hold lists pins that are not lamps themselves but have to stay active for
 * as long as the lamps are claimed, such as the anode gate of a lamp whose
 * cathode is the GPIO in lamp[].
 */
struct rtk_board_variant {
	const struct rtk_led *lamp;
	unsigned int nr_lamps;
	struct rtk_led pwr;			/* the power lamp, beaten at boot */
	const struct rtk_led *hold;
	unsigned int nr_hold;
	const char *ports;			/* shown by the recovery page */
};

struct rtk_board_desc {
	const char *name;			/* "TYFZA1", "PT1500" */
	const char *version;			/* port release, shown by the UI */
	const struct rtk_board_variant *variant;
	int reset_pin;				/* global pin, -1 when absent */
	bool reset_active_low;
};

/* Provided by the board. */
const struct rtk_board_desc *rtk_board_desc(void);

#endif /* __RTK_DESC_H */
