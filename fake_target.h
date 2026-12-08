/*
 * SPDX-FileCopyrightText: GARDENA GmbH
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef FAKE_TARGET_H
#define FAKE_TARGET_H

/* The SWD target of a test build, as seen from the pins. See fake_target.c. */

/* Puts the target into its power-on state */
void fake_target_reset(void);

/* Hands over the bit the host drives on SWDIO, at the rising edge of SWCLK */
void fake_target_sample(int bit);

/* Checks the SWDIO ownership at a rising edge of SWCLK, before
   fake_target_sample(). Exits if both ends drive SWDIO. */
void fake_target_clock(int host_drives);

/* Returns the bit the target drives, when the host reads SWDIO */
int fake_target_drive(void);

#endif /* FAKE_TARGET_H */
