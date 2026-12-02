# Build36: device startup ordering

Build35 compiled and booted but failed the F7 test before exercising PCM. The original driver startup invoked net_init before PCI inventory and before timer IRQs. That cached an absent e1000e. Move initialization after PCI discovery and STI, allow an explicit wired connection to refresh backend state, and make the installer test report both device failures independently. Log real PCI BARs and status registers, DHCP result, and TX/RX counters without disabling the TCG-only gate. Physical HP Ethernet/HDA remain unverified.
