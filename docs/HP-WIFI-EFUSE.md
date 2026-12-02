# HP Build 19 physical Wi-Fi result
The installer displayed eFuse / S1 antenna / power data unsupported.
The VT-d gate was passed; this does not establish radio or Internet service.
The board reader incorrectly checked EFUSE_TEST bit 11 rather than the
programming LDO bit 31, and rejected a failed firmware autoload without
checking the actual readable eFuse map. The new reader checks LDO state,
changes only Wi-Fi/BT bank selection bits, restores registers, validates
the real map and reports the exact failing stage and field.
An original bounded parser is tested for extended sections, padding,
overwrites, I/O failure and truncation. No Linux source is copied.
No eFuse programming, guessed TX power, or S0 calibration bypass.
S0 and unsupported regulatory data remain blocked pending real evidence.
Hardware field references: RTL8723BE register map (0x0a, 0x34, 0xc3);
RTL8723B eFuse bank/voltage control definitions. See
https://codebrowser.dev/linux/linux/drivers/net/wireless/realtek/rtlwifi/rtl8723be/reg.h.html
and https://kernel.googlesource.com/pub/scm/linux/kernel/git/gregkh/tty/+/eafdca4d7010a0e019aaaace3dd71b432a69b54c/drivers/staging/rtl8723bs/include/hal_com_reg.h
