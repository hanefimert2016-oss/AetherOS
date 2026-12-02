#ifndef FALCON_RTL8723BE_RFCAL_H
#define FALCON_RTL8723BE_RFCAL_H
#include "falcon_wire_types.h"
#include "rtl8723be_antenna.h"
/* The BSD RTL8723B common PHY algorithm is adapted for a single, proven
 * S0 or S1 antenna. Requires powered MAC/BB, loaded firmware, and stopped DMA.
 * No unverified board or antenna configuration is accepted. */
struct falcon_rtl_cal_io {
 void *ctx;
 int (*read8)(void *,falcon_u32,falcon_u8 *);
 int (*write8)(void *,falcon_u32,falcon_u8);
 int (*read32)(void *,falcon_u32,falcon_u32 *);
 int (*write32)(void *,falcon_u32,falcon_u32);
 int (*rf_read)(void *,unsigned,unsigned,falcon_u32 *);
 int (*rf_write)(void *,unsigned,unsigned,falcon_u32);
 void (*delay_us)(void *,falcon_u32);
 int (*firmware_calibration)(void *,int);
 unsigned exclusive,powered,bb_initialized,firmware_running,dma_stopped,antenna;
};
struct falcon_rtl_iq_result { falcon_u16 tx_i,tx_q,rx_i,rx_q; };
enum falcon_rtl_cal_status { RTL_CAL_OK=1,RTL_CAL_UNAVAILABLE=0,RTL_CAL_IO_ERROR=-1,RTL_CAL_UNSTABLE=-2,RTL_CAL_RESTORE_FAILED=-3 };
int falcon_rtl_lc_calibrate(struct falcon_rtl_cal_io *);
int falcon_rtl_iq_calibrate_s1(struct falcon_rtl_cal_io *,struct falcon_rtl_iq_result *);
int falcon_rtl_iq_calibrate_s0(struct falcon_rtl_cal_io *,struct falcon_rtl_iq_result *);
#endif
