/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Base Expander: official core 1.2 header plus the few firmware
 * locations this mod still supplies itself. */
#ifndef ASQ_CORE_H
#define ASQ_CORE_H

#include <stdint.h>
#include "digitakt-mk2/core.h"

#define ASQ_FW_PATTERNS 0x41776cb8u
#define ASQ_FW_PATTERN_SIZE 0x1db8cu
#define ASQ_FW_FONT ((const void *)0x44d2e70cu)
#define ASQ_FW_FONT_NARROW ((const void *)0x44d2e6f4u)
#define ASQ_FW_BRAIN ((uintptr_t (*)(void))0x40198c24u)

#endif
