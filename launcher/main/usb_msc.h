#pragma once

#include <stdbool.h>

// Shows the 8-bit Astro-Go "USB Connecte" popup offering USB Mass Storage (SD) or Ignore.
// Returns true if the user entered USB MSC mode and storage was remounted (caller should refresh tabs/GUI).
bool usb_msc_prompt_and_run(void);

// Enters USB Mass Storage (SD Card) mode immediately without the confirmation prompt.
// Returns true if storage was modified/remounted (caller should refresh tabs/GUI).
bool usb_msc_run_session(void);
