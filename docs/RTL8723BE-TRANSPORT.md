# Experimental RTL8723BE transport: not operational Wi-Fi
This commit adds the exact vendor firmware, build-time identity verification,
a bounded firmware upload algorithm, register-level RF channel changes,
32-bit PCIe DMA descriptor construction/ownership and RX completion checking.
The transport functions require an exclusive powered controller, an MMIO
adapter, calibrated radio and correctly mapped coherent DMA memory from the
caller. They do not by themselves power the chip, calibrate RF, set regulatory
TX power, allocate/map DMA, start PCI bus mastering or bind to the IP stack.
They are intentionally NOT invoked on real hardware from the current boot
path. The PCI inventory still reports driver incomplete. No physical test.
The actual product description is public but not a register programming
manual: https://www.realtek.com/Product/Index?id=609 .
For experimental numeric register/descriptor facts (not source code copied
into FalconOS), reviewed the published Realtek reference implementations:
https://codebrowser.dev/linux/linux/drivers/net/wireless/realtek/rtlwifi/rtl8723com/fw_common.h.html
https://codebrowser.dev/linux/linux/drivers/net/wireless/realtek/rtlwifi/rtl8723com/fw_common.c.html
https://codebrowser.dev/linux/linux/drivers/net/wireless/realtek/rtlwifi/rtl8723be/reg.h.html
https://codebrowser.dev/linux/linux/drivers/net/wireless/realtek/rtlwifi/rtl8723be/trx.h.html
https://codebrowser.dev/linux/linux/drivers/net/wireless/realtek/rtlwifi/pci.h.html
These are not a substitute for vendor documentation or hardware validation.
The new functions and test model are independently authored and do not
import Linux types, functions, source files, or register headers.
