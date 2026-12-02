#ifndef FALCON_RTL8723BE_PACKET_H
#define FALCON_RTL8723BE_PACKET_H
#include "rtl8723be_platform.h"
/* Actual ring memory data path. Backend owns live DMA mapping, hardware
 * start/stop, queue doorbell, cache coherence and IRQ serialization.
 * A successful submit means descriptor ownership passed to the device, NOT
 * proof that the peer received it. Never free memory until stopped. */
struct falcon_rtl_packets {
 struct falcon_rtl_dma_pool *pool;
 void *ctx;
 int (*live)(void *);
 int (*kick)(void *,unsigned);
 unsigned tx[7],rx,attached,failed;
 unsigned rx_completed,rx_good,rx_dropped,rx_crc,rx_reports,rx_last_desc;
};
int falcon_rtl_packets_attach(struct falcon_rtl_packets *,struct falcon_rtl_dma_pool *,void *,int (*)(void *),int (*)(void *,unsigned));
int falcon_rtl_packets_tx(struct falcon_rtl_packets *,const falcon_u8 *,falcon_size);
int falcon_rtl_packets_rx(struct falcon_rtl_packets *,falcon_u8 *,falcon_size,falcon_size *,falcon_i16 *);
#endif
