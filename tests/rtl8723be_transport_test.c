#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "rtl8723be_transport.h"
struct model {
 unsigned char reg[256],ram[32768];
 unsigned page,writes,delay,fail_at,checksum,ready,rf_writes;
 falcon_u32 rf,queue[8];
};
static int read8(void *p,falcon_u32 a,falcon_u8 *v){struct model*m=p;if(a>=256)return 0;*v=m->reg[a];return 1;}
static int write8(void *p,falcon_u32 a,falcon_u8 v){
 struct model*m=p;if(a>=256)return 0;
 if(a==0x80){unsigned old=m->reg[a];m->reg[a]=(v&~4u)|(old&4u&~v);if((old&1)&&!(v&1)&&m->checksum&&m->writes==7933)m->reg[a]|=4;}
 else if(a==0x82){m->page=v&7;m->reg[a]=v;}
 else {unsigned old=m->reg[a];m->reg[a]=v;if(a==3&&!(old&4)&&(v&4)&&(m->reg[0x80]&2)&&m->ready)m->reg[0x80]|=64;}
 return 1;
}
static int write32(void*p,falcon_u32 a,falcon_u32 v){
 struct model*m=p;
 if(a>=0x1000&&a<=0x1ffc&&(m->reg[0x80]&1)){if(m->fail_at&&m->writes==m->fail_at)return 0;unsigned pos=m->page*4096+a-0x1000;for(unsigned i=0;i<4;i++)m->ram[pos+i]=v>>(8*i);m->writes++;return 1;}
 if(a==0x840||a==0x844){assert(v>>20==0x18);m->rf=v&0xfffff;m->rf_writes++;return 1;}
 if(a>=0x308&&a<=0x340&&!(a&7)){m->queue[(a-0x308)/8]=v;return 1;}
 return 0;
}
static void delay(void*p,falcon_u32 us){((struct model*)p)->delay+=us;}
static int rfread(void*p,unsigned path,unsigned reg,falcon_u32*v){assert(path<2&&reg==0x18);*v=((struct model*)p)->rf;return 1;}
static struct falcon_rtl_io io_for(struct model*m){struct falcon_rtl_io i={m,read8,write8,write32,delay,rfread,1,1,0};return i;}
int main(void){
 falcon_size n=0;const falcon_u8*fw=falcon_rtl_firmware_image(&n);
 assert(n==31762&&falcon_rtl_fw_validate(fw,n));
 assert(!falcon_rtl_fw_validate(fw,n-1));assert(!falcon_rtl_fw_validate(0,n));
 struct model m={0};m.checksum=1;m.ready=1;struct falcon_rtl_io i=io_for(&m);
 i.prepared=0;assert(falcon_rtl_fw_upload(&i,fw,n)==FALCON_RTL_FW_NOT_PREPARED);assert(m.writes==0);i.prepared=1;
 assert(falcon_rtl_fw_upload(&i,fw,n)==FALCON_RTL_FW_OK);
 assert(m.writes==7933&&m.page==7&&memcmp(m.ram,fw+32,n-32)==0);
 assert(m.ram[n-32]==0&&m.ram[n-31]==0);
 memset(&m,0,sizeof m);i=io_for(&m);assert(falcon_rtl_fw_upload(&i,fw,n)==FALCON_RTL_FW_CHECKSUM);assert(!i.prepared);
 memset(&m,0,sizeof m);i=io_for(&m);m.checksum=1;assert(falcon_rtl_fw_upload(&i,fw,n)==FALCON_RTL_FW_TIMEOUT);assert(!i.prepared);
 memset(&m,0,sizeof m);i=io_for(&m);m.fail_at=100;assert(falcon_rtl_fw_upload(&i,fw,n)==FALCON_RTL_FW_IO);assert(!i.prepared);
 memset(&m,0,sizeof m);i=io_for(&m);m.rf=0xabc01;
 assert(!falcon_rtl_rf_channel(&i,0,6,0x7ff));assert(!m.rf_writes);
 i.rf_calibrated=1;assert(!falcon_rtl_rf_channel(&i,0,13,0x7ff));assert(falcon_rtl_rf_channel(&i,0,6,0x7ff));assert(m.rf==0xabc06);
 struct falcon_rtl_tx_desc tx[4];struct falcon_rtl_rx_desc rx[4];assert(sizeof tx[0]==64&&sizeof rx[0]==32);
 assert(!falcon_rtl_tx_ring(tx,0xfffffff0,4));assert(falcon_rtl_tx_ring(tx,0x200000,4));
 assert(tx[0].w[12]==0x200040&&tx[3].w[12]==0x200000);
 assert(!falcon_rtl_tx_prepare(&tx[0],0xffffffff,100,0,0,0));assert(falcon_rtl_tx_prepare(&tx[0],0x300000,100,0,0,0));
 assert(falcon_rtl_tx_publish(&tx[0]));assert(!falcon_rtl_tx_prepare(&tx[0],0x300000,100,0,0,0));
 assert(!falcon_rtl_rx_ring(rx,0x400000,4,0x400040,2048));
 assert(falcon_rtl_rx_ring(rx,0x400000,4,0x500000,2048));assert(rx[3].w[0]==0xc0000800);
 unsigned off,len;assert(falcon_rtl_rx_result(&rx[0],2048,&off,&len)==0);
 rx[0].w[0]=0x30010064;assert(falcon_rtl_rx_result(&rx[0],2048,&off,&len)==1&&off==8&&len==96);
 rx[0].w[2]=1u<<28;assert(falcon_rtl_rx_result(&rx[0],2048,&off,&len)==-1);rx[0].w[2]=0;
 assert(falcon_rtl_rx_result(&rx[0],100,&off,&len)==-1);rx[0].w[0]|=0x4000;assert(falcon_rtl_rx_result(&rx[0],2048,&off,&len)==-1);
 const falcon_u64 bases[]={0x200000,0x210000,0x220000,0x230000,0x240000,0x250000,0x260000};
 assert(falcon_rtl_dma_set_bases(&i,bases,0x400000));assert(m.queue[7]==0x400000);i.dma_stopped=0;assert(!falcon_rtl_dma_set_bases(&i,bases,0x400000));
 puts("PASS: firmware bytes/pages, timeout/IO failures, RF gate and DMA descriptors (mock hardware only)");
 return 0;
}
