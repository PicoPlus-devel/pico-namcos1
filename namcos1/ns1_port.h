/*
 * Build glue shared by the Namco System 1 core. The core has no Pico
 * dependencies, so the same sources build for the board and for the host
 * harness in hosttest/. On the board the hot paths go to SRAM, and so do
 * the tables they read (NS1_RAM_DATA, NS1_RAM_CONST): flash is read through
 * the XIP cache, which the ROMs in PSRAM and core 1's sound code compete
 * for.
 *
 * From pico-toaplan's tp_port.h (from pico-bublbobl's and pico-robocop2's).
 */
#ifndef NS1_PORT_H
#define NS1_PORT_H

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#include "pico.h"
#define NS1_HOT(f) __not_in_flash_func(f)
#define NS1_RAM_DATA __not_in_flash("ns1")
#define NS1_RAM_CONST __not_in_flash("ns1ro")
#else
#define NS1_HOT(f) f
#define NS1_RAM_DATA
#define NS1_RAM_CONST
#endif

#endif
