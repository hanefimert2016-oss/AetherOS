#ifndef FALCON_RTL8723BE_RXBRINGUP_H
#define FALCON_RTL8723BE_RXBRINGUP_H
#include "falcon_wire_types.h"
/* Cold PCIe function recovery, only before bus mastering/descriptor setup.
 * DBI debug status bits 0/1 are TX/RX hang indications; bit 2 enables
 * status. SYS_FUNC_EN high-byte bit 0 gates the PCIe DMA block. */
struct rtl_rx_boot_io {
 void*ctx;
 int (*read)(void*,falcon_u32,falcon_u8*);
 int (*write)(void*,falcon_u32,falcon_u8);
 void (*delay)(void*,falcon_u32);
};
static inline int rtl_rx_boot_edit(struct rtl_rx_boot_io*i,falcon_u32 a,unsigned mask,unsigned value){
 falcon_u8 v;
 return i->read(i->ctx,a,&v)&&v!=255&&i->write(i->ctx,a,(falcon_u8)((v&~mask)|(value&mask)));
}
static inline int rtl_rx_cold_prepare(struct rtl_rx_boot_io*i,int exclusive,int bus_master_off,int cold,unsigned*reset){
 falcon_u8 v,fn;
 if(!i||!i->read||!i->write||!i->delay||!reset||!exclusive||!bus_master_off||!cold)return 0;
 *reset=0;
 if(!rtl_rx_boot_edit(i,0x353,4,4))return 0;
 i->delay(i->ctx,100000);
 if(!i->read(i->ctx,0x353,&v)||v==255||!i->read(i->ctx,3,&fn)||fn==255)return 0;
 if((v&3)||!(fn&1)){
  /* Keep MAC and host DMA paused throughout recovery. No device-owned
   * memory exists at this stage. Never reset a running radio. */
  if(!rtl_rx_boot_edit(i,0x1c,3,0)||!rtl_rx_boot_edit(i,0xcc,4,4))return 0;
  int ok=rtl_rx_boot_edit(i,0x286,4,4)&&i->write(i->ctx,0x301,255)&&
      rtl_rx_boot_edit(i,3,1,0);
  if(ok){i->delay(i->ctx,1000);ok=rtl_rx_boot_edit(i,3,1,1)&&rtl_rx_boot_edit(i,0xfa,2,2);}
  int locked=rtl_rx_boot_edit(i,0xcc,4,0);
  if(!ok||!locked)return 0;
  *reset=1;i->delay(i->ctx,100000);
 }
 return i->read(i->ctx,3,&fn)&&fn!=255&&(fn&1)&&
    i->read(i->ctx,0x353,&v)&&v!=255&&!(v&3);
}
#endif
