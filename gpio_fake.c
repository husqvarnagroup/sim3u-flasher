/*
 * SPDX-FileCopyrightText: GARDENA GmbH
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

/* GPIO backend of a test build, wired to the SWD target in fake_target.c
 * rather than to a GPIO block.
 *
 * It implements the pin accessors that gpio.h takes out of line in a GPIO_FAKE
 * build.
 *
 * The fake SoC is the only one a test build knows. It is never auto-detected,
 * so SWD_SOC has to select it. */

#include "fake_target.h"
#include "gpio_soc.h"

#include <stddef.h>

static const gpio_t *wire;
static int clk_high;
static int dio_level; /* level the host drives, meaningless while it reads */
static int dio_is_output;

void gpio_set(const gpio_pin_t *p)
{
    gpio_put(p, 1);
}

void gpio_clr(const gpio_pin_t *p)
{
    gpio_put(p, 0);
}

void gpio_put(const gpio_pin_t *p, int high)
{
    if (p != &wire->clk) {
        dio_level = high;
        return;
    }
    if (high && !clk_high && dio_is_output) {
        fake_target_sample(dio_level);
    }
    clk_high = high;
}

void gpio_sync(const gpio_pin_t *p)
{
    (void)p;
}

int gpio_get(const gpio_pin_t *p)
{
    if (p == &wire->clk) {
        return clk_high;
    }
    return fake_target_drive();
}

void gpio_dir(const gpio_pin_t *p, int output)
{
    if (p == &wire->dio) {
        dio_is_output = output;
    }
}

static int fake_open(gpio_t *g, int cb, int cbit, int db, int dbit)
{
    (void)cb;
    (void)cbit;
    (void)db;
    (void)dbit;

    wire = g;
    clk_high = 0;
    dio_level = 0;
    dio_is_output = 0;
    fake_target_reset();
    return 0;
}

static void fake_close(gpio_t *g)
{
    (void)g;
    wire = NULL;
}

static const char *const fake_ids[] = {NULL};

const struct gpio_soc gpio_soc_fake = {
    "fake", fake_ids, 1, 1, "PA0", "PA1", fake_open, fake_close,
};
