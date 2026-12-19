// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* Felucca skin root, selected by CONFIG_UI_SKIN_FELUCCA.
 *
 * The same shared page code as the modd shell (page_*.c in shells/modd/),
 * rendered with the upstream Felucca palettes (GREY default).
 * Included from modd.c after ui_nav.c and ui_elements.c. */

#include "ui/canvas.h"
#include "cv_font_10.h"
#include "cv_font_14.h"
#include "cv_font_20.h"

#include "ui/canvas.c"
#include "ui/shells/modd/rt64.c"
#include "ui/shells/modd/port.c"
#include "felucca/shell/palette.c"
#include "ui/shells/modd/chrome.c"
#include "felucca/shell/controls.c"
#include "ui/shells/modd/list.c"
#include "ui/shells/modd/leds.c"
#include "ui/shells/modd/kbd_text.c"
#include "ui/shells/modd/shell.c"
#include "felucca/shell/pages.c"
