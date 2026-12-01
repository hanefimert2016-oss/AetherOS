#ifndef FALCON_RTL8723BE_TRANSPORT_H
#define FALCON_RTL8723BE_TRANSPORT_H
#include "falcon_wire_types.h"
/* Experimental register-level primitives. Caller must own an exclusive,
 * correctly mapped and powered 10ec:b723 function with TX/RX stopped.
 * A failed operation requires board reset before any further use. */
struct falcon_rtl_io {
 void *ctx;
 int (*read8)(void *,falcon_u32,falcon_u8 *);
 int (*write8)(void *,falcon_u32,falcon_u8);
 int (*write32)(void *,falcon_u32,falcon_u32);
 void (*delay_us)(void *,falcon_u32);
 int (*read_rf)(void *,unsigned,unsigned,falcon_u32 *);
 unsigned prepared, dma_stopped, rf_calibrated;
};
enum falcon_rtl_fw_result { FALCON_RTL_FW_OK=0,FALCON_RTL_FW_BAD_IMAGE=-1,FALCON_RTL_FW_NOT_PREPARED=-2,FALCON_RTL_FW_IO=-3,FALCON_RTL_FW_CHECKSUM=-4,FALCON_RTL_FW_TIMEOUT=-5 };
int falcon_rtl_fw_validate(const falcon_u8 *,falcon_size);
int falcon_rtl_fw_upload(struct falcon_rtl_io *,const falcon_u8 *,falcon_size);
const falcon_u8 *falcon_rtl_firmware_image(falcon_size *);
int falcon_rtl_rf_channel(struct falcon_rtl_io *,unsigned,unsigned,falcon_u16);
#define FALCON_RTL_TX_WORDS 16
#define FALCON_RTL_RX_WORDS 8
struct falcon_rtl_tx_desc { falcon_u32 w[FALCON_RTL_TX_WORDS]; };
struct falcon_rtl_rx_desc { falcon_u32 w[FALCON_RTL_RX_WORDS]; };
int falcon_rtl_tx_ring(struct falcon_rtl_tx_desc *,falcon_u64,unsigned);
int falcon_rtl_tx_prepare(struct falcon_rtl_tx_desc *,falcon_u64,unsigned,unsigned,unsigned,unsigned);
int falcon_rtl_tx_publish(volatile struct falcon_rtl_tx_desc *);
int falcon_rtl_rx_ring(struct falcon_rtl_rx_desc *,falcon_u64,unsigned,falcon_u64,unsigned);
int falcon_rtl_rx_rearm(volatile struct falcon_rtl_rx_desc *,falcon_u64,unsigned,int);
int falcon_rtl_rx_result(const volatile struct falcon_rtl_rx_desc *,unsigned,unsigned *,unsigned *);
int falcon_rtl_dma_set_bases(struct falcon_rtl_io *,const falcon_u64 [7],falcon_u64);
#endif
