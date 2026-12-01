/* Native AT keyboard Set-1 scan-code inventory.
 * Active key translation remains in kernel/kbd.c, using FalconOS key values.
 * This file does not translate events through any foreign input ABI.
 */
#include "falcon.h"
static const u8 native_scan_codes[] = {
    0x01, 0x02, 0x03, 0x0E, 0x0F, 0x1C, 0x1D,
    0x2A, 0x36, 0x38, 0x39, 0x3B, 0x3C
};
void hid_keymap_init(void) { }

void hid_keymap_dump(char *buf, u32 max)
{
    if (!buf || !max) return;
    u32 pos = 0;
    char count[16];
    const char *prefix = "Keymap: ";
    const char *suffix = " native PS/2 Set-1 codes";
    k_itoa((u32)sizeof native_scan_codes, count, 10);
    while (*prefix && pos + 1 < max) buf[pos++] = *prefix++;
    for (u32 i = 0; count[i] && pos + 1 < max; ++i) buf[pos++] = count[i];
    while (*suffix && pos + 1 < max) buf[pos++] = *suffix++;
    buf[pos] = 0;
}
