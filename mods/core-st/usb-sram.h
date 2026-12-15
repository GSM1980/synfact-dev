/* SPDX-License-Identifier: GPL-2.0-or-later
 * The USB SRAM lender's counters (usb-sram.c); host API 27 publishes lent. */
#ifndef CORE_USB_SRAM_H
#define CORE_USB_SRAM_H
struct core_usb_sram_status {
    volatile unsigned int lent;
    unsigned int lends, reclaims, rechecks, sites, bytes, raw, refused;
};
extern struct core_usb_sram_status core_usb_sram_status;
#endif
