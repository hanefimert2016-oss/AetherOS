/* FalconOS native RTL8723BE PCIe experimental driver.
 * Original PCI/MMIO/EFUSE/LLT/queue code, common PHY tables from BSD rtwn.
 * Restricted identity-DMA x86_64, S0/S1 single antenna and legacy 2.4GHz WPA2 only.
 * No Linux source linked. No automatic hardware activation at boot.
 */
#include "falcon.h"
#include "rtl8723be_native.h"
#include "rtl8723be_efuse.h"
#include "rtl8723be_boot_record.h"
#include "rtl8723be_packet.h"
#include "rtl8723be_rfcal.h"
#include "rtl8723be_rxbringup.h"
#include "wpa2_psk.h"
typedef falcon_size sz;
struct regval {u32 reg,val;};
#include "rtl8723be_bsd_tables.inc"
#define NELEM(a) (sizeof(a)/sizeof((a)[0]))
#define OWN 0x80000000u
#define ARENA_BYTES (448u*1024u)
_Static_assert(7u*FALCON_RTL_DMA_COUNT*(sizeof(struct falcon_rtl_tx_desc)+FALCON_RTL_DMA_BUFSIZE)+FALCON_RTL_RX_COUNT*(sizeof(struct falcon_rtl_rx_desc)+FALCON_RTL_DMA_BUFSIZE)+16u*256u<=ARENA_BYTES,"DMA bank too small");
#define DMA_BANKS 3u
/* Never recycle previously published DMA buffers during a boot. */
static u8 dma_arena[DMA_BANKS][ARENA_BYTES] __attribute__((aligned(4096)));
static unsigned dma_banks_used;
struct card {
 struct falcon_rtl8723be_pci pci;
 struct falcon_rtl_io io;
 struct falcon_rtl_dma_pool pool;
 struct falcon_rtl_packets packets;
 struct falcon_wifi_station station;
 volatile u8 *bar;
 u32 bar_len,arena_used,mailbox;
 u16 original_cmd,original_linkctl;
 bool linkctl_saved;
 unsigned dma_reset;
 u8 mac[6],rom[512],channel,antenna;
 bool configured,live,owns,failed,bound,scanning,dma_exposed,unsafe_stop;
 unsigned bank,tx_blocked_q,tx_blocked_slot;
 unsigned tx_submitted,tx_completed,rx_rdu,auth_rx;
 const char *status;
};
static struct card C;
static char dma_stop_detail[96];
const char *falcon_rtl_native_stop_detail(void){return dma_stop_detail;}
static u32 cfg_addr(u32 bdf,u32 off){return 0x80000000u|(bdf&0xff0000u)|((bdf&0x1f00u)<<3)|((bdf&7u)<<8)|(off&0xfcu);}
static void io32out(u16 port,u32 v){__asm__ volatile("outl %0,%1"::"a"(v),"Nd"(port):"memory");}
static u32 io32in(u16 port){u32 v;__asm__ volatile("inl %1,%0":"=a"(v):"Nd"(port):"memory");return v;}
static u64 irq_save(void){u64 f;__asm__ volatile("pushfq; popq %0; cli":"=r"(f)::"memory");return f;}
static void irq_restore(u64 f){if(f&(1u<<9))__asm__ volatile("sti":::"memory");}
static u32 config(u32 bus,u32 dev,u32 fn,u32 off){
 u64 f=irq_save();io32out(0xcf8,cfg_addr((bus<<16)|(dev<<8)|fn,off));u32 v=io32in(0xcfc);irq_restore(f);return v;
}
static int pci_read16(void*ctx,u32 bdf,u32 off,falcon_u16*v){
 (void)ctx;if(!v||off>254||(off&1))return 0;
 u64 f=irq_save();io32out(0xcf8,cfg_addr(bdf,off));*v=inw((u16)(0xcfc+(off&2)));irq_restore(f);return *v!=0xffffu;
}
static int pci_write16(void*ctx,u32 bdf,u32 off,falcon_u16 v){
 (void)ctx;if(off>254||(off&1))return 0;
 u64 f=irq_save();io32out(0xcf8,cfg_addr(bdf,off));outw((u16)(0xcfc+(off&2)),v);irq_restore(f);return 1;
}
/* PIT ticks are 10 ms; use a measured TSC for short hardware delays,
 * and a wrap-safe tick wait for long ones. Never reprogram PIT0 or PIT2. */
static u64 ticks_per_us;
static int timer_calibrate(void){
 u32 a=0x80000000u,b,c,d;
 __asm__ volatile("cpuid":"+a"(a),"=b"(b),"=c"(c),"=d"(d));
 if(a<0x80000007u)return 0;
 a=0x80000007u;__asm__ volatile("cpuid":"+a"(a),"=b"(b),"=c"(c),"=d"(d));
 if(!(d&(1u<<8)))return 0;
 u32 t=g_ticks;while(g_ticks==t)__asm__ volatile("hlt");
 t=g_ticks;u64 begin=rdtsc();
 while((u32)(g_ticks-t)<5u)__asm__ volatile("hlt");
 u64 end=rdtsc();ticks_per_us=(end-begin)/50000u;
 return ticks_per_us>=100&&ticks_per_us<=100000;
}
static void delay(void*ctx,u32 us){
 (void)ctx;if(!us)return;
 if(ticks_per_us){
  u64 begin=rdtsc(),span=ticks_per_us*us;
  while(rdtsc()-begin<span)__asm__ volatile("pause");
 }else pit_sleep((us+999u)/1000u);
}
static int mmio_valid(struct card*c,u32 a,unsigned n){return c&&c->owns&&c->bar&&a<c->bar_len&&n<=c->bar_len-a&&!(a&(n-1));}
static int r8(void*p,u32 a,falcon_u8*v){struct card*c=p;if(!v||!mmio_valid(c,a,1))return 0;*v=c->bar[a];return 1;}
static int w8(void*p,u32 a,falcon_u8 v){struct card*c=p;if(!mmio_valid(c,a,1))return 0;c->bar[a]=v;__atomic_thread_fence(__ATOMIC_SEQ_CST);return 1;}
static int r32(void*p,u32 a,u32*v){struct card*c=p;if(!v||!mmio_valid(c,a,4))return 0;*v=*(volatile u32*)(c->bar+a);return *v!=0xffffffffu;}
static int w32(void*p,u32 a,u32 v){struct card*c=p;if(!mmio_valid(c,a,4))return 0;*(volatile u32*)(c->bar+a)=v;__atomic_thread_fence(__ATOMIC_SEQ_CST);return 1;}
static int w16(struct card*c,u32 a,u16 v){if(!mmio_valid(c,a,2))return 0;*(volatile u16*)(c->bar+a)=v;__atomic_thread_fence(__ATOMIC_SEQ_CST);return 1;}
static int b8(struct card*c,u32 a,u8 mask,u8 v){u8 old;return r8(c,a,&old)&&w8(c,a,(u8)((old&~mask)|(v&mask)));}
static int b32(struct card*c,u32 a,u32 mask,u32 v){u32 old;return r32(c,a,&old)&&w32(c,a,(old&~mask)|(v&mask));}
static int wait8(struct card*c,u32 a,u8 mask,u8 expected,unsigned loops){while(loops--){u8 v;if(!r8(c,a,&v)||v==255)return 0;if((v&mask)==expected)return 1;delay(c,1000);}return 0;}
static int rf_read(void*p,unsigned path,unsigned addr,u32*v){
 struct card*c=p;if(path||addr>255||!v)return 0;u32 hssi,pi,raw;
 if(!r32(c,0x824,&hssi)||!w32(c,0x824,(hssi&~0xff800000u)|(addr<<23)))return 0;
 delay(c,10);if(!b32(c,0x824,0x80000000u,0))return 0;delay(c,100);
 if(!b32(c,0x824,0x80000000u,0x80000000u))return 0;delay(c,20);
 if(!r32(c,0x820,&pi)||!r32(c,(pi&0x100u)?0x8b8:0x8a0,&raw))return 0;
 *v=raw&0xfffffu;return 1;
}
static int rf_write(void*p,unsigned path,unsigned addr,u32 v){
 struct card*c=p;if(path||addr>255||v>0xfffffu)return 0;
 return w32(c,0x840,(addr<<20)|v);
}
static int mailbox(struct card*c,u8 id,const u8*args,unsigned n){
 if(n>7||(!args&&n))return 0;unsigned slot=c->mailbox&3u;
 if(!wait8(c,0x1cc,(u8)(1u<<slot),0,100))return 0;
 u32 low=id,high=0;
 for(unsigned k=0;k<n;k++){if(k<3)low|=(u32)args[k]<<(8*(k+1));else high|=(u32)args[k]<<(8*(k-3));}
 if(!w32(c,0x1f0+4*slot,high)||!w32(c,0x1d0+4*slot,low))return 0;
 c->mailbox++;return 1;
}
static int calibration_fw(void*p,int begin){u8 v=begin?1:0;struct card*c=p;if(!mailbox(c,0x6d,&v,1))return 0;delay(c,10000);return 1;}
static int efuse_byte(void*ctx,unsigned addr,u8*v){
 struct card*c=ctx;
 if(addr>=256||!w8(c,0x31,(u8)addr)||!b8(c,0x32,3,0)||!w8(c,0x33,0x72))return 0;
 return wait8(c,0x33,0x80,0x80,50)&&r8(c,0x30,v);
}
static char board_error[96];
static const char*board_reason(const char*label,unsigned offset,unsigned val){
 const char*hex="0123456789ABCDEF";unsigned n=0;
 while(*label&&n<72)board_error[n++]=*label++;
 board_error[n++]=' ';board_error[n++]='[';
 board_error[n++]=hex[(offset>>8)&15];board_error[n++]=hex[(offset>>4)&15];board_error[n++]=hex[offset&15];
 board_error[n++]=']';board_error[n++]='=';board_error[n++]=hex[(val>>8)&15];
 board_error[n++]=hex[(val>>4)&15];board_error[n++]=hex[val&15];board_error[n]=0;
 for(unsigned j=0;j<n;j++)outb(0xe9,(u8)board_error[j]);outb(0xe9,'\n');
 return board_error;
}
static const char*board_read(struct card*c){
 u8 bank,ldo,clk,func,autoload,access;
 if(!r8(c,0x35,&bank)||!r8(c,0x37,&ldo)||!r8(c,0x0a,&autoload)||
    !r8(c,0xcf,&access)||!r8(c,3,&func)||!r8(c,8,&clk))
     return "eFuse controller register read failed";
 /* LDOE25_EN is bit 31 of EFUSE_TEST, not bit 11. Never read while
  * programming voltage or a previous owner's access session is active. */
 if(ldo&0x80u)return board_reason("eFuse programming voltage active",0x37,ldo);
 if(access==0x69||access==0xff)return board_reason("eFuse access already active/invalid",0xcf,access);
 if(autoload&0x10u)return board_reason("External EEPROM boot unsupported",0x0a,autoload);
 /* Autoload failure is not proof of unreadable eFuse. Read and verify
  * the actual logical map even when the firmware did not autoload it.
  * Only select Wi-Fi bank bits 9:8; preserve other test fields. Never
  * enable the programming LDO. Restore every modified register. */
 int ok=w8(c,0xcf,0x69)&&w8(c,0x35,bank&~3u)&&w8(c,3,func|0x10u)&&w8(c,8,clk|0x22u);
 unsigned pos=0;int result=RE_IO;
 if(ok){delay(c,1000);result=rtl_efuse_decode(efuse_byte,c,c->rom,&pos);}
 int restored=w8(c,0xcf,0);
 restored=w8(c,0x35,bank)&&restored;
 restored=w8(c,3,func)&&restored;restored=w8(c,8,clk)&&restored;
 if(!restored)return "eFuse controller restore failed";
 if(!ok)return "eFuse read setup failed";
 if(result!=RE_OK)return board_reason("eFuse read/decode failure at",pos,(unsigned)result);
 if(c->rom[0]!=0x29||c->rom[1]!=0x81)
    return board_reason("Invalid eFuse logical signature",0,c->rom[0]|((unsigned)c->rom[1]<<8));
 /* Use the actual single-antenna board selection, never guess a path. */
 u8 bt=c->rom[0xc3],plan=c->rom[0xb8]&0x7fu;
 c->antenna=(u8)rtl_antenna_from_efuse(bt);
 if(!c->antenna)return board_reason("Unknown/multiple antenna board",0xc3,bt);
 if(c->rom[0xb9]==255)return board_reason("Crystal calibration missing",0xb9,c->rom[0xb9]);
 if(c->rom[0xba]==255)return board_reason("Thermal calibration missing",0xba,c->rom[0xba]);
 if(plan!=0x20&&plan!=0x21&&plan!=0x22&&plan!=0x25&&plan!=0x32&&plan!=0x41&&plan!=0x7f)
    return board_reason("Unsupported eFuse channel plan",0xb8,c->rom[0xb8]);
 for(unsigned j=0;j<4;j++){
  if(c->rom[0x10+j]>63)return board_reason("Invalid CCK TX power",0x10+j,c->rom[0x10+j]);
  if(c->rom[0x16+j]>63)return board_reason("Invalid OFDM base power",0x16+j,c->rom[0x16+j]);
 }
 unsigned nz=0;for(unsigned j=0;j<6;j++){c->mac[j]=c->rom[0xd0+j];nz|=c->mac[j];}
 if(!nz||(c->mac[0]&1u))return "Invalid eFuse MAC address";
 return 0;
}

static int prepare_pcie(struct card*c){
 u16 cmd,link;
 u8 cr;
 if(!pci_read16(c,c->pci.bdf,4,&cmd)||(cmd&4)||
    !r8(c,0x100,&cr)||(cr!=0&&cr!=0xea))return 0;
 if(!c->pci.pcie_cap||c->pci.pcie_cap>0xec||
    !pci_read16(c,c->pci.bdf,c->pci.pcie_cap+0x10,&link))return 0;
 /* Standard endpoint Link Control: keep the link in active operation
  * while the experimental driver runs. Restore original on stop. */
 c->original_linkctl=link;c->linkctl_saved=true;
 if(!pci_write16(c,c->pci.bdf,c->pci.pcie_cap+0x10,(u16)(link&~0x103u))||
    !pci_read16(c,c->pci.bdf,c->pci.pcie_cap+0x10,&link)||(link&0x103u))return 0;
 struct rtl_rx_boot_io io={c,r8,w8,delay};
 return rtl_rx_cold_prepare(&io,1,1,1,&c->dma_reset);
}
static int chip_power(struct card*c){
 u8 cr;
 if(!r8(c,0x100,&cr)||(cr!=0&&cr!=0xea))return 0; /* don't reset a live owner */
 c->configured=true;
 if(!w8(c,0x1c,0)||!w32(c,0xb0,0)||!w32(c,0xb8,0)||!w8(c,0x301,0xff)||!w8(c,0x522,0xff)||!b8(c,0x286,4,4))return 0;
 if(!b8(c,5,0x9c,0)||!b8(c,0x75,1,1)||!wait8(c,6,2,2,100)||!b8(c,0x75,1,0))return 0;
 if(!b8(c,6,1,1)||!b8(c,5,1,1)||!wait8(c,5,1,0,100))return 0;
 if(!b8(c,0x10,0x40,0x40)||!b8(c,0x68,8,8)||!b8(c,4,0x10,0x10)||!b8(c,8,8,8)||
    !b8(c,3,1,1)||!b8(c,0x41,0x10,0)||!b8(c,0xf0,0x80,0))return 0;
 u8 sys;if(!r8(c,0xf3,&sys)||((sys&1u)&&!b8(c,0x7c,0x40,0x40)))return 0;
 if(!w16(c,0x100,0x023f))return 0; /* MAC TX/RX remain off */
 delay(c,2000);c->configured=true;return 1;
}
static int llt(struct card*c,unsigned page,unsigned next){
 if(!w32(c,0x1e0,0x40000000u|(page<<8)|next))return 0;
 for(unsigned k=0;k<100;k++){u32 v;if(!r32(c,0x1e0,&v))return 0;if(!(v>>30))return 1;delay(c,10);}return 0;
}
static int mac_init(struct card*c){
 /* Packet buffer geometry is PCIe-specific; the BSD common MAC table
  * supplies shared RTL8723B timing and filter defaults only. */
 for(unsigned j=0;j<NELEM(mac_table);j++)if(!w8(c,mac_table[j].reg,(u8)mac_table[j].val))return 0;
 if(!w32(c,0x114,0x27ff00f5)||!w8(c,0x209,245)||!w8(c,0x424,245)||!w8(c,0x425,245)||!w8(c,0x45d,245)||!w8(c,0x104,0x31)||!w8(c,0x60f,4))return 0;
 for(unsigned j=0;j<256;j++){unsigned next=j==244?255:j==255?245:j+1;if(!llt(c,j,next))return 0;}
 if(!w8(c,0x214,0)||!w32(c,0x200,0x80e40808)||!w16(c,0x10c,0xf5b1)||!w8(c,0x421,0x1f)||
    !w32(c,0x604,0x03008200)||!w32(c,0x608,0x9000280fu)||
    !w16(c,0x6a0,0xffff)||!w16(c,0x6a2,0xffff)||!w16(c,0x6a4,0xffff)||
    !w32(c,0x304,0)||!w32(c,0xb4,0xffffffffu)||!w32(c,0xbc,0xffffffffu)||
    !w8(c,0x680,0)||!w8(c,0x681,0)||!w16(c,0x42a,0x0707)||!w32(c,0x440,0xfff)||
    !w8(c,0x603,4)||!w8(c,0x423,0x7f)||!b8(c,0x102,3,0)||!w8(c,0x522,0xff))return 0;
 for(unsigned j=0;j<6;j++)if(!w8(c,0x610+j,c->mac[j]))return 0;
 return 1;
}
/* Explicit unassociated receive mode: accept real beacons/probe replies
 * independently of any BSSID. FCS is appended, PHY info present.
 * No CRC/ICV-error acceptance; software filters and CCMP still apply. */
static int scan_rx_config(struct card*c){
 u32 rcr,base;u8 cr,pause,pcie;
 const u32 policy=(1u<<31)|(1u<<28)|(1u<<13)|(1u<<11)|0x0fu;
 if(!b8(c,0x102,3,0)||!w32(c,0x608,policy)||
    !w16(c,0x6a0,0xffffu)||!w16(c,0x6a2,0)||!w16(c,0x6a4,0xffffu)||
    !b8(c,0x550,0x1fu,0x1du)||!w8(c,0x60c,0x20)||!w8(c,0x577,3)||
    !r32(c,0x608,&rcr)||rcr!=policy)return 0;
 if(!r8(c,0x100,&cr)||(cr&0x8fu)!=0x8fu||
    !r8(c,0x286,&pause)||(pause&4u)||
    !r8(c,0x301,&pcie)||pcie||
    !r32(c,0x340,&base)||base!=(u32)c->pool.regions[7].bus)return 0;
 return 1;
}
static int select_antenna(struct card*c){
 u32 route=rtl_antenna_route(c->antenna),readback;u8 local;
 if(route==0xffffffffu)return 0;
 /* Firmware local antenna descriptor: one internal switch, one antenna;
  * bit zero records board inversion. Preserve unrelated bits. */
 if(!b8(c,0x384,7u,(u8)rtl_antenna_inverse(c->antenna))||
    !w32(c,0x948,route)||!r32(c,0x948,&readback)||readback!=route||
    !r8(c,0x384,&local)||(local&7u)!=rtl_antenna_inverse(c->antenna))return 0;
 return 1;
}
/* Only after LC/IQK and before bus mastering: switch the board's
 * calibrated antenna from the calibration mux to the Wi-Fi data mux.
 * This firmware notification describes the internal switch; it is not
 * an eFuse write or a command to disable Bluetooth hardware. */
static int operational_antenna(struct card*c){
 u32 route=rtl_antenna_wifi_route(c->antenna),actual;
 u8 args[2]={(u8)rtl_antenna_inverse(c->antenna),0},grant=0,bt,wlan;
 if(route==0xffffffffu)return 0;
 /* The chip contains Bluetooth and Wi-Fi sharing one RF switch.
  * Hand arbitration back to normal PTA (not BT-only/forced grant).
  * Firmware v36 supports H2C 0x6e. No BT radio programming. */
 if(!b32(c,0x4c,0x01800000u,0x00800000u)||
    !b32(c,0x64,0x01100000u,0)||!b8(c,0x67,0x20,0x20)||
    !b8(c,0x39,8,8)||!w8(c,0x974,255)||
    !mailbox(c,0x65,args,sizeof args)||!mailbox(c,0x6e,&grant,1)||
    !w8(c,0x76e,0x0c))return 0;
 delay(c,10000);
 if(!r8(c,0x765,&bt)||bt==255||!r8(c,0x76e,&wlan)||wlan!=0x0c)return 0;
 if(!w32(c,0x948,route)||!r32(c,0x948,&actual)||actual!=route)return 0;
 return 1;
}
static int phy_init(struct card*c){
 /* Standard active-high GPIO9 RF enable. Unknown or low state is
  * treated as hardware radio disabled, not overridden. */
 u8 pin;
 if(!b8(c,0x62,2,0)||!r8(c,0x60,&pin)||!(pin&2u))return 0;
 if(!w8(c,0x1f,7)||!w8(c,2,0xe3)||!w8(c,0x25,0x80))return 0;
 delay(c,1000);
 for(unsigned j=0;j<NELEM(bb_table);j++){if(!w32(c,bb_table[j].reg,bb_table[j].val))return 0;delay(c,1);}
 for(unsigned j=0;j<NELEM(agc_table);j++){if(!w32(c,0xc78,agc_table[j]))return 0;delay(c,1);}
 u32 cap=c->rom[0xb9]&63u;
 if(!w32(c,0xc50,0x69553422)||!w32(c,0xc50,0x69553420)||!w32(c,0x824,0x00390204)||!b32(c,0x2c,0x00fff000u,(cap|(cap<<6))<<12))return 0;
 for(unsigned j=0;j<NELEM(rf_table);j++){
  u32 a=rf_table[j].reg,v=rf_table[j].val;
  if(a==0xfe){delay(c,50000);continue;}
  if(!rf_write(c,0,a,v))return 0;
  delay(c,1);
  if(a==0xb6||a==0xb2){unsigned k;for(k=0;k<7;k++){u32 read;if(!rf_read(c,0,a,&read))return 0;if((a==0xb6?(read&~255u)==(v&~255u):read==v))break;if(!rf_write(c,0,a,v))return 0;}if(k==7)return 0;}
 }
 /* Select the single antenna from eFuse. Require two agreeing full
  * measurements on that selected path before any data transmission. */
 if(!b32(c,0x40,0x18,8)||!b32(c,0x4c,0x01800000,0x00800000)||!b32(c,0x944,3,3)||
    !b32(c,0x930,255,0x77)||!b32(c,0x38,0x800,0x800)||!select_antenna(c)){c->status="Antenna route readback failed";return 0;}
 struct falcon_rtl_cal_io cal={c,r8,w8,r32,w32,rf_read,rf_write,delay,calibration_fw,1,1,1,1,1,c->antenna};
 struct falcon_rtl_iq_result iq;
 if(falcon_rtl_lc_calibrate(&cal)!=RTL_CAL_OK){c->status="LC calibration failed";return 0;}
 int measured=c->antenna==RTL_ANT_S0?falcon_rtl_iq_calibrate_s0(&cal,&iq):falcon_rtl_iq_calibrate_s1(&cal,&iq);
 if(measured!=RTL_CAL_OK){c->status=c->antenna==RTL_ANT_S0?"S0 IQ calibration failed":"S1 IQ calibration failed";return 0;}
 if(!operational_antenna(c)){c->status="Wi-Fi antenna data route failed";return 0;}
 c->io.rf_calibrated=1;return 1;
}
static int dma_alloc(void*p,sz n,unsigned align,struct falcon_rtl_dma_region*r){
 struct card*c=p;if(!r||!n||align!=256)return 0;
 u32 at=(c->arena_used+align-1u)&~(align-1u);
 if(at>ARENA_BYTES||n>ARENA_BYTES-at)return 0;
 if(c->bank>=DMA_BANKS)return 0;
 uintptr_t a=(uintptr_t)(dma_arena[c->bank]+at);
 /* FalconBoot reserved and zeroed 64MiB at 32MiB, identity mapped.
  * Admission rejects any ACPI-described DMA remapper or translated BAR. */
 extern char __falcon_kernel_base[],__falcon_kernel_end[];
 u64 lo=(u64)(uintptr_t)__falcon_kernel_base,hi=(u64)(uintptr_t)__falcon_kernel_end;
 if(a<lo||a>=hi||n>hi-a||hi>0x100000000ULL)return 0;
 r->cpu=(void*)a;r->bus=a;r->length=n;c->arena_used=at+(u32)n;return 1;
}
static void dma_release(void*p,struct falcon_rtl_dma_region*r){(void)p;if(r&&r->cpu)k_memset(r->cpu,0,r->length);}
static int live(void*p){struct card*c=p;return c->owns&&c->live&&!c->failed&&!c->packets.failed;}
static int kick(void*p,unsigned q){struct card*c=p;static const u8 bit[]={4,7,6,3,2,1,0};return q<7&&live(c)&&w16(c,0x300,(u16)(1u<<bit[q]));}
static int fault(struct card*c,const char*why){
 c->status=why;c->failed=true;
 /* Preserve the first real driver fault in the trace before stop can
  * replace its public status with a DMA safety refusal. */
 const char*tag="\nWIFI:RADIO-FAULT ";while(*tag)outb(0xe9,(u8)*tag++);for(const char*p=why;*p;p++)outb(0xe9,(u8)*p);outb(0xe9,'\n');
 if(c->owns)(void)w8(c,0x522,0xff);
 return 0;
}
static int tx(void*p,const falcon_u8*f,sz n){
 struct card*c=p;
 if(c->scanning)return 0; /* passive scan must not transmit */
 if(!live(c)||!f||n<24)return 0;
 unsigned q=(f[0]&12u)==0?2u:5u,slot=c->packets.tx[q];
 if(!falcon_rtl_packets_tx(&c->packets,f,n))return fault(c,"TX ring / doorbell failed");
 c->tx_submitted++;
 const volatile struct falcon_rtl_tx_desc*d=c->pool.regions[q].cpu;
 /* DMA ownership return does not prove an over-the-air ACK. */
 for(unsigned k=0;k<500;k++){
  if(!(d[slot].w[0]&OWN)){__atomic_thread_fence(__ATOMIC_ACQUIRE);c->tx_completed++;return 1;}
  delay(c,1000);
 }
 c->tx_blocked_q=q;c->tx_blocked_slot=slot;
 return fault(c,"TX DMA completion timeout; F5 to recover");
}
static int rx(void*p,falcon_u8*f,sz cap,sz*n,falcon_i16*rssi){
 struct card*c=p;int r=falcon_rtl_packets_rx(&c->packets,f,cap,n,rssi);
 if(r<0){fault(c,"RX ring / descriptor rearm failed");return -1;}
 /* Acknowledge only RX descriptor-unavailable W1C after descriptor handling. */
 u32 hisr;
 if(!r32(c,0xb4,&hisr)){fault(c,"RX interrupt status unreadable");return -1;}
 if(hisr&2u){
  c->rx_rdu++;
  if(!w32(c,0xb4,2u)){fault(c,"RX descriptor-unavailable clear failed");return -1;}
 }
 if(r>0&&*n>=30&&f[0]==0xb0)c->auth_rx++;
 return r;
}
/* Let already queued traffic finish before pausing TX. One bounded
 * deadline for all rings, not a separate long wait per descriptor. */
static int tx_idle(struct card*c){
 for(unsigned k=0;k<250;k++){
  bool busy=false;
  for(unsigned q=0;q<7;q++){
   const volatile struct falcon_rtl_tx_desc*d=c->pool.regions[q].cpu;
   for(unsigned j=0;j<FALCON_RTL_DMA_COUNT;j++)if(d[j].w[0]&OWN){
    c->tx_blocked_q=q;c->tx_blocked_slot=j;busy=true;break;
   }
   if(busy)break;
  }
  if(!busy)return 1;
  delay(c,1000);
 }
 return fault(c,"TX DMA ownership timeout; rescan required");
}
static int tune(void*p,unsigned ch){
 struct card*c=p;if(!live(c)||!c->io.rf_calibrated||ch<1||ch>11)return 0;
 /* Drain outstanding transmit completions before changing channel.
  * Preserve RX hardware ring index across scans. */
 if(!tx_idle(c))return 0;
 if(!w8(c,0x522,0xff))return fault(c,"TX pause failed");
 u32 ant;
 if(!r32(c,0x948,&ant))return fault(c,"Antenna register unreadable");
 if(ant!=rtl_antenna_wifi_route(c->antenna)){
  if(!w32(c,0x948,rtl_antenna_wifi_route(c->antenna))||
     !r32(c,0x948,&ant)||ant!=rtl_antenna_wifi_route(c->antenna))return fault(c,"Antenna route changed");
 }
 u32 channel_value=0;bool already=c->channel==ch&&rf_read(c,0,0x18,&channel_value)&&(channel_value&0xfffu)==(0xc00u|ch);
 if(!already){
 unsigned group=ch<=2?0:ch<=5?1:ch<=8?2:ch<=11?3:4;
 /* Conservative legacy rate indices, never above programmed board base. */
 unsigned cck=c->rom[0x10+group],ofdm=c->rom[0x16+group];
 if(cck>32)cck=32;
 if(ofdm>32)ofdm=32;
 u32 cck3=cck*0x01010100u,ofdm4=ofdm*0x01010101u,old;
 if(!b32(c,0xe08,0xff00u,cck<<8)||!b32(c,0x86c,0xffffff00u,cck3)||!w32(c,0xe00,ofdm4)||!w32(c,0xe04,ofdm4)||
    !rf_read(c,0,0x18,&old)||!rf_write(c,0,0x18,(old&~0xfffu)|0xc00u|ch))return fault(c,"RF channel register write failed");
 delay(c,2000);}
 u32 check;if(!rf_read(c,0,0x18,&check)||(check&0xfffu)!=(0xc00u|ch))return fault(c,"RF channel readback mismatch");
 c->channel=(u8)ch;u8 discard[2048];sz got;falcon_i16 rssi;
 for(unsigned j=0;j<FALCON_RTL_RX_COUNT;j++){
  int r=rx(c,discard,sizeof discard,&got,&rssi);if(r<0)return 0;if(!r)break;
 }
 if(!w8(c,0x522,c->scanning?0xff:0))return fault(c,"TX pause state failed");
 return 1;
}
static int rng(void*p,falcon_u8*out,sz n){
 (void)p;u32 a=1,b,d,ecx;__asm__ volatile("cpuid":"+a"(a),"=b"(b),"=c"(ecx),"=d"(d));if(!(ecx&(1u<<30)))return 0;
 while(n){u32 v=0;unsigned char ok=0;for(unsigned k=0;k<10&&!ok;k++)__asm__ volatile("rdrand %0; setc %1":"=r"(v),"=qm"(ok)::"cc");if(!ok)return 0;for(unsigned j=0;j<4&&n;j++,n--)*out++=(u8)(v>>(8*j));}
 return 1;
}
static u32 ms(void*p){(void)p;return pit_ms();}
int falcon_rtl_native_admitted(void){
 const struct falcon_wifi_boot_record*r=falcon_wifi_boot_evidence();
 return r&&(r->flags&FWIFI_DIRECT)&&!(r->flags&FWIFI_MULTIPLE)&&!C.unsafe_stop;
}
const char *falcon_rtl_native_status(void){return C.status?C.status:"Not started";}
int falcon_rtl_native_rx_stats(struct falcon_rtl_rx_stats*out){
 if(!out||!C.owns||!C.live||!C.pool.initialized)return 0;
 k_memset(out,0,sizeof *out);
 out->completed=C.packets.rx_completed;out->good=C.packets.rx_good;
 out->dropped=C.packets.rx_dropped;out->crc=C.packets.rx_crc;
 out->reports=C.packets.rx_reports;out->last_desc=C.packets.rx_last_desc;
 out->slot=C.packets.rx;out->antenna=C.antenna;out->reset=C.dma_reset;
 const volatile struct falcon_rtl_rx_desc*d=C.pool.regions[7].cpu;
 for(unsigned j=0;j<FALCON_RTL_RX_COUNT;j++)if(d[j].w[0]&OWN)out->owned++;
 out->current_desc=d[out->slot].w[0];
 out->tx_q=C.tx_blocked_q;out->tx_slot=C.tx_blocked_slot;out->bank=C.bank;
 out->tx_submitted=C.tx_submitted;out->tx_completed=C.tx_completed;out->rx_rdu=C.rx_rdu;out->auth_rx=C.auth_rx;
 if(!r32(&C,0x948,&out->route)||!r32(&C,0x340,&out->ring_base)||
    !r32(&C,0x608,&out->rcr)||!r8(&C,0x286,&out->pause)||
    !r8(&C,0x287,&out->fifo)||!r8(&C,0x100,&out->cr)||
    !r8(&C,3,&out->function)||!r8(&C,0x353,&out->debug)||
    !r8(&C,0x765,&out->grant)||!r8(&C,0x76e,&out->wlan)||
    !r32(&C,0x800,&out->bb_mode)||!r32(&C,0xb4,&out->hisr))return 0;
 return 1;
}
struct falcon_wifi_station *falcon_rtl_native_station(void){return C.live&&C.station.initialized?&C.station:0;}
/* Stop only from the serialized outer caller, never from a station
 * callback. Do not reuse a DMA bank even after confirmed shutdown. */
void falcon_rtl_native_stop(void){
 if(!C.owns)return;
 falcon_station_disconnect(&C.station);
 bool idle=true;
 if(C.configured){
  /* Let the in-flight RX write finish before stopping host PCIe DMA. */
  bool tx_paused=w8(&C,0x522,0xff);
  bool rx_paused=b8(&C,0x286,4,4);
  bool rx_idle=rx_paused&&(!C.dma_exposed||wait8(&C,0x286,6,6,500));
  u8 host_pause=0;
  bool host_stopped=w8(&C,0x301,0xff)&&r8(&C,0x301,&host_pause)&&host_pause==0xff;
  idle=tx_paused&&rx_idle&&host_stopped;
  (void)w32(&C,0xb0,0);(void)w32(&C,0xb8,0);
 }
 u16 cmd,ds;
 bool off=pci_read16(&C,C.pci.bdf,4,&cmd)&&
   pci_write16(&C,C.pci.bdf,4,(u16)(cmd&~4u))&&
   pci_read16(&C,C.pci.bdf,4,&cmd)&&!(cmd&4);
 bool pending_clear=!C.dma_exposed;
 if(off&&C.dma_exposed&&C.pci.pcie_cap&&C.pci.pcie_cap<=0xf4){
  for(unsigned k=0;k<100;k++){
   if(!pci_read16(&C,C.pci.bdf,C.pci.pcie_cap+0x0a,&ds))break;
   if(!(ds&0x20u)){pending_clear=true;break;}
   delay(&C,1000);
  }
 }
 /* One bounded second observation after PCI bus mastering has been
  * disabled and the PCIe transaction-pending bit has cleared. The
  * old arena remains permanently reserved. No DMA is re-enabled here. */
 if(off&&pending_clear&&!idle&&C.configured){
  u8 host_pause=0;
  bool tx_paused=w8(&C,0x522,0xff);
  bool rx_idle=b8(&C,0x286,4,4)&&(!C.dma_exposed||wait8(&C,0x286,6,6,500));
  bool host_stopped=w8(&C,0x301,0xff)&&r8(&C,0x301,&host_pause)&&host_pause==0xff;
  idle=tx_paused&&rx_idle&&host_stopped;
 }
 C.live=false;C.failed=true;
 if(!off||!idle||!pending_clear){
  k_strcpy(dma_stop_detail,"DMA stop checks: bus master off=");k_strcat(dma_stop_detail,off?"yes":"no");
  k_strcat(dma_stop_detail," idle=");k_strcat(dma_stop_detail,idle?"yes":"no");
  k_strcat(dma_stop_detail," pending clear=");k_strcat(dma_stop_detail,pending_clear?"yes":"no");
  const char*tag="\nWIFI:DMA-STOP-FAIL off/idle/pending=";while(*tag)outb(0xe9,(u8)*tag++);
  outb(0xe9,off?'1':'0');outb(0xe9,idle?'1':'0');outb(0xe9,pending_clear?'1':'0');outb(0xe9,'\n');
  C.unsafe_stop=true;C.status="DMA stop not verified; reboot required";
  return; /* retain MMIO ownership and all permanently reserved memory */
 }
 if(C.configured){(void)w8(&C,0x1f,0);(void)w16(&C,0x100,0);}
 if(C.linkctl_saved){(void)pci_write16(&C,C.pci.bdf,C.pci.pcie_cap+0x10,C.original_linkctl);C.linkctl_saved=false;}
 (void)pci_write16(&C,C.pci.bdf,4,(u16)(C.original_cmd&~4u));
 C.owns=false;C.unsafe_stop=false;dma_stop_detail[0]=0;
}
static int stop_error(const char*s){C.status=s;falcon_rtl_native_stop();C.failed=true;return 0;}
int falcon_rtl_native_start(void){
 if(live(&C))return 1;
 /* A user-requested retry may re-observe a previous failed stop, but
  * only the full existing safety checks can clear the stop latch. */
 if(C.owns)falcon_rtl_native_stop();
 if(C.unsafe_stop||C.owns)return 0;
 if(!falcon_rtl_native_admitted()||!falcon_wifi_dma_recheck()){C.status=falcon_wifi_admission_status();return 0;}
 if(dma_banks_used>=DMA_BANKS){C.status="DMA retry limit; reboot required";return 0;}
 k_memset(&C,0,sizeof C);C.scanning=true;
 if(!timer_calibrate()){C.status="Invariant TSC timing unavailable";return 0;}
 const struct falcon_wifi_boot_record*r=falcon_wifi_boot_evidence();u32 b=r->bdf;
 if(!falcon_rtl8723be_probe(config,b>>16,(b>>8)&31u,b&7u,&C.pci)||C.pci.malformed_caps||C.pci.subsystem!=r->subsystem)return stop_error("PCI identity changed");
 u32 lo=config(b>>16,(b>>8)&31u,b&7u,0x18);u64 bar=lo&~15u;
 if((lo&6)==4)bar|=(u64)config(b>>16,(b>>8)&31u,b&7u,0x1c)<<32;
 if(!lo||(lo&1)||bar!=r->resource_min||r->resource_len<0x4000||r->resource_len>0x200000)return stop_error("BAR resource changed");
 u16 cmd,cap;
 if(!pci_read16(&C,b,4,&cmd)||(cmd&4))return stop_error("PCI function already owned");
 if(C.pci.msi_cap&&(!pci_read16(&C,b,C.pci.msi_cap+2,&cap)||(cap&1)))return stop_error("MSI already enabled");
 if(C.pci.msix_cap&&(!pci_read16(&C,b,C.pci.msix_cap+2,&cap)||(cap&0x8000)))return stop_error("MSI-X already enabled");
 struct falcon_rtl_pci_pm pm={&C,pci_read16,pci_write16,delay};
 if(!falcon_rtl_pci_enter_d0(&C.pci,&pm))return stop_error("PCI power transition failed");
 C.original_cmd=cmd;C.bar=(volatile u8*)(uintptr_t)bar;C.bar_len=(u32)r->resource_len;
 if(!pci_write16(&C,b,4,(u16)((cmd|0x402)&~4u)))return stop_error("PCI memory decoding failed");
 C.owns=true;
 if(!pci_read16(&C,b,4,&cmd)||(cmd&0x406)!=0x402)return stop_error("PCI command readback failed");
 u32 sys;if(!r32(&C,0xf0,&sys))return stop_error("MMIO SYS_CFG unavailable");
 const char*board=board_read(&C);if(board)return stop_error(board);
 if(!prepare_pcie(&C))return stop_error("PCIe DMA cold recovery / link failed");
 if(!chip_power(&C))return stop_error("Chip MAC power failed");
 C.io=(struct falcon_rtl_io){&C,r8,w8,w32,delay,rf_read,1,1,0};
 if(!mac_init(&C))return stop_error("MAC packet buffer init failed");
 sz fwlen;const u8*fw=falcon_rtl_firmware_image(&fwlen);
 if(falcon_rtl_fw_upload(&C.io,fw,fwlen)!=FALCON_RTL_FW_OK)return stop_error("Firmware MCU did not start");
 if(!phy_init(&C))return stop_error(C.status?C.status:"RF/BB initialization failed");
 /* Kernel-owned reserved memory; no firmware DMA mapping is reused. */
 C.bank=dma_banks_used++;
 struct falcon_rtl_dma_ops ops={&C,dma_alloc,dma_release};
 if(!falcon_rtl_dma_allocate(&C.pool,&ops)||!falcon_rtl_dma_program(&C.pool,&C.io)||
    !falcon_rtl_packets_attach(&C.packets,&C.pool,&C,live,kick))return stop_error("DMA ring initialization failed");
 /* Confirm the full low-address DMA layout while bus mastering is off.
  * Do not access undocumented high-half MMIO offsets. Descriptor high
  * address fields are already zeroed by the DMA allocator. */
 for(unsigned j=0;j<8;j++){
  u32 address;
  if(!r32(&C,0x308u+8u*j,&address)||address!=(u32)C.pool.regions[j].bus)
    return stop_error("DMA ring base readback failed");
 }
 __atomic_thread_fence(__ATOMIC_SEQ_CST);
 if(!b8(&C,0x303,0x77u,0x77u))return stop_error("PCIe DMA control failed");
 if(!falcon_wifi_dma_recheck())return stop_error(falcon_wifi_admission_status());
 C.dma_exposed=true;
 if(!pci_write16(&C,b,4,(u16)(cmd|4))||!pci_read16(&C,b,4,&cmd)||!(cmd&4))return stop_error("Bus mastering not enabled");
 /* Controller-specific PCIe DMA control high byte; set while
  * stopped and the rings are fully reserved. Keep software security. */
 if(!w16(&C,0x100,0x00ff)||!b8(&C,0x286,4,0)||!w8(&C,0x301,0))
     return stop_error("DMA engine start failed");
 if(!scan_rx_config(&C))return stop_error("RX engine/filter readback failed");
 C.io.dma_stopped=0;C.live=true;
 struct falcon_wifi_radio radio={&C,live,tune,tx,rx,rng,ms,{0},0x7ff};
 for(unsigned j=0;j<6;j++)radio.mac[j]=C.mac[j];
 if(!falcon_station_init(&C.station,&radio))return stop_error("Station initialization failed");
 if(!tune(&C,1))return stop_error("Initial RF channel failed");
 C.status="Radio initialized; scan or connect";return 1;
}
static int scan_once(void){
 if(C.station.polling||C.station.state==FWS_UP)return 0;
 falcon_station_disconnect(&C.station);
 if(!tx_idle(&C))return 0;
 if(!w8(&C,0x522,0xff))return fault(&C,"Rescan TX pause failed");
 C.scanning=true;
 /* Reset the association-specific BSSID and reapply verified receive
  * policy. Do not reset the live RX descriptor producer/consumer. */
 for(unsigned j=0;j<6;j++)if(!w8(&C,0x618+j,0))return fault(&C,"Rescan BSSID reset failed");
 if(!scan_rx_config(&C))return fault(&C,"Rescan receive configuration failed");
 C.status="Passive scan active";
 return falcon_station_scan(&C.station);
}
int falcon_rtl_native_scan(void){
 if(!falcon_rtl_native_start())return 0;
 if(scan_once())return 1;
 /* One bounded retry; never bypass the existing DMA safety gates. */
 if(live(&C)||C.station.polling||C.unsafe_stop)return 0;
 if(!falcon_rtl_native_start())return 0;
 return scan_once();
}
static int prepare_connect(falcon_size index){
 if(!live(&C)||C.station.state!=FWS_SCAN_DONE||index>=C.station.count)return 0;
 C.scanning=false;C.status="Authenticating";
 const falcon_u8 *ap=C.station.aps[index].ap.bssid;
 for(unsigned j=0;j<6;j++)if(!w8(&C,0x618+j,ap[j]))return 0;
 return 1;
}
int falcon_rtl_native_connect(falcon_size index,const falcon_u8 *pass,falcon_size len){
 return prepare_connect(index)&&falcon_station_connect(&C.station,index,pass,len);
}
int falcon_rtl_native_connect_pmk(falcon_size index,const falcon_u8 pmk[32]){
 return prepare_connect(index)&&falcon_station_connect_pmk(&C.station,index,pmk);
}
