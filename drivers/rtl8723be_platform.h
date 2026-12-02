#ifndef FALCON_RTL8723BE_PLATFORM_H
#define FALCON_RTL8723BE_PLATFORM_H
#include "rtl8723be_pci.h"
#include "rtl8723be_transport.h"
/* Hardware-independent PCI PM and DMA contracts. These are not a radio
 * backend. The OS must supply serialized PCI access and a verified DMA
 * mapper, including IOMMU handling if enabled. */
struct falcon_rtl_pci_pm {
 void *ctx;
 int (*read16)(void *,falcon_u32,falcon_u32,falcon_u16 *);
 int (*write16)(void *,falcon_u32,falcon_u32,falcon_u16);
 void (*wait_us)(void *,falcon_u32);
};
int falcon_rtl_pci_enter_d0(const struct falcon_rtl8723be_pci *,const struct falcon_rtl_pci_pm *);
#define FALCON_RTL_DMA_COUNT 16u /* TX per queue */
#define FALCON_RTL_RX_COUNT 64u
#define FALCON_RTL_DMA_BUFSIZE 2048u
struct falcon_rtl_dma_region { void *cpu; falcon_u64 bus; falcon_size length; };
struct falcon_rtl_dma_ops {
 void *ctx;
 /* Reserve coherent, pinned, non-aliasing DMA32 memory with requested
  * alignment. The returned bus address is NOT assumed to equal CPU VA. */
 int (*allocate)(void *,falcon_size,unsigned,struct falcon_rtl_dma_region *);
 void (*release)(void *,struct falcon_rtl_dma_region *);
};
struct falcon_rtl_dma_pool {
 struct falcon_rtl_dma_region regions[16];
 unsigned allocated, initialized;
};
int falcon_rtl_dma_allocate(struct falcon_rtl_dma_pool *,const struct falcon_rtl_dma_ops *);
int falcon_rtl_dma_program(struct falcon_rtl_dma_pool *,struct falcon_rtl_io *);
int falcon_rtl_dma_release(struct falcon_rtl_dma_pool *,const struct falcon_rtl_dma_ops *,int);
#endif
