# Build 18 physical HP follow-up
The user showed the RTL8723BE gate message "IOMMU detected; native DMA driver required".
This meant ACPI advertised a remapper, not that translation was proven active.
This build parses bounded Intel DMAR DRHD records, maps validated register regions UC,
and checks every unit's read-only GSTS.TES after kernel handoff and immediately before
bus mastering. Only the proven inactive case can proceed through the existing DMA
admission checks. Active, unknown, malformed, AMD or unsupported topologies remain
blocked. It never disables the IOMMU, edits its context tables, or uses firmware
DMA mappings after EBS. Active VT-d domain management remains unimplemented.

Native window manager: F3 opens live window overview including minimized windows.
Alt+Tab restores/cycles; Alt+Left/Right tiles, Alt+Up maximizes, Alt+Down minimizes.
Title bar double-click toggles maximization. Drag/resize clamp to desktop work area.
Background/modal app click checks are restricted to the visible client region.
Built-in apps still have one window per app. Physical UI and RF tests are pending.

Reference: Intel VT-d architecture, GSTS register offset 0x1c, TES bit 31.
https://edc.intel.com/content/www/kr/ko/design/publications/13th-generation-intel-core-processors-datasheet-volume-2-of-2/global-status-register-gsts-reg-0-0-0-vtdbar-offset-1c/
