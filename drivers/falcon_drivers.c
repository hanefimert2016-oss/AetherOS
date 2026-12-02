/* FalconOS native driver startup and bounded status reporting. */
#include "falcon.h"

void falcon_drivers_init(void)
{
    ata_init();
    hid_keymap_init();
    /* Network devices need completed PCI discovery and timer interrupts. */
    usb_init();
}

static void status_append(char *out, u32 capacity, u32 *pos, const char *s)
{
    if (!s) return;
    while (*s && *pos + 1 < capacity) out[(*pos)++] = *s++;
    out[*pos] = 0;
}

const char *falcon_drivers_summary(void)
{
    static char out[64];
    u32 pos = 0;
    char count[16];
    i32 n = ata_probe_count();
    out[0] = 0;
    status_append(out, sizeof out, &pos, "ATA ");
    k_itoa(n > 0 ? (u32)n : 0u, count, 10);
    status_append(out, sizeof out, &pos, count);
    status_append(out, sizeof out, &pos, " | ");
    if (!net_present()) status_append(out, sizeof out, &pos, "net unavailable");
    else if (!net_connected()) status_append(out, sizeof out, &pos, "net disconnected");
    else {
        status_append(out, sizeof out, &pos, "net ");
        status_append(out, sizeof out, &pos, net_ip_addr());
    }
    return out;
}
