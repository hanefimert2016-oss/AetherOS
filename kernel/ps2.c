/* Native i8042 input ownership after UEFI ExitBootServices.
 * Bounded controller transactions, explicit keyboard Set-2 -> Set-1
 * translation, standard auxiliary relative packets, one receive path.
 * Poll from PIT as well as IRQ1/12 so firmware IRQ routing is not required.
 * All calls execute with maskable interrupts disabled (startup or IRQ).
 * No USB/I2C emulation or persistent storage access. */
#include "falcon.h"
#define DATA 0x60
#define STATUS 0x64
#define OBF 1u
#define IBF 2u
#define AUX 0x20u
#define BAD 0xc0u
#define TIMEOUT 30000u
static bool controller, keyboard_ok, mouse_ok;
static volatile u32 keyboard_bytes,mouse_bytes,errors;
static const char *init_state="not initialized";

static bool ready_write(void){
    for(u32 i=0;i<TIMEOUT;i++){
        u8 s=inb(STATUS);
        if(s==0xff)return false;
        if(!(s&IBF))return true;
        __asm__ volatile("pause");
    }
    return false;
}
static bool command(u8 v){
    if(!ready_write())return false;
    outb(STATUS,v);return true;
}
static bool data(u8 v){
    if(!ready_write())return false;
    outb(DATA,v);return true;
}
static void flush(void){
    for(unsigned i=0;i<64;i++){
        u8 s=inb(STATUS);
        if(s==0xff||!(s&OBF))break;
        (void)inb(DATA);
    }
}
static bool reply_wait(bool aux,u8*out,u32 budget){
    for(u32 i=0;i<budget;i++){
        u8 s=inb(STATUS);
        if(s==0xff)return false;
        if(s&OBF){
            u8 b=inb(DATA);
            if(!(s&BAD)&&((s&AUX)!=0)==aux){*out=b;return true;}
        }else __asm__ volatile("pause");
    }
    return false;
}
static bool reply(bool aux,u8*out){return reply_wait(aux,out,TIMEOUT);}
static bool read_cfg(u8*out){return command(0x20)&&reply(false,out);}
static bool write_cfg(u8 v){return command(0x60)&&data(v)&&ready_write();}
static bool device_command(bool aux,u8 v){
    for(unsigned retry=0;retry<3;retry++){
        u8 b;
        if((aux&&!command(0xd4))||!data(v))return false;
        /* Ignore unrelated bytes, but never interpret them as an ACK. */
        for(unsigned i=0;i<4;i++){
            if(!reply(aux,&b))return false;
            if(b==0xfa)return true;
            if(b==0xfe)break;
            if(b==0xfc||b==0xfd)return false;
        }
    }
    return false;
}
static u8 auxiliary_id=255;
static bool auxiliary_reset(void){
    u8 bat=0,id=255;
    (void)device_command(true,0xf5);flush();
    if(device_command(true,0xff)){
        if(!reply_wait(true,&bat,600000u)||bat!=0xaa||!reply_wait(true,&id,600000u))return false;
    }
    return true;
}
static bool auxiliary_rate(u8 rate){return device_command(true,0xf3)&&device_command(true,rate);}
static bool auxiliary_get_id(u8*id){return device_command(true,0xf2)&&reply(true,id)&&(*id==0||*id==3||*id==4);}
static bool auxiliary_defaults(u8*id){
    return device_command(true,0xf6)&&device_command(true,0xea)&&device_command(true,0xe6)&&
           device_command(true,0xe8)&&device_command(true,2)&&auxiliary_rate(80)&&auxiliary_get_id(id);
}
static bool auxiliary_setup(void){
    u8 id=255;
    if(!auxiliary_reset()||!auxiliary_defaults(&id))return false;
    /* IntelliMouse/Explorer detection uses acknowledged sample-rate
     * sequences with reporting disabled, not vendor MMIO or guessed IDs.
     * A rejected optional negotiation returns to a known basic mode. */
    if(id==0){
        u8 extended=255;
        if(auxiliary_rate(200)&&auxiliary_rate(100)&&auxiliary_rate(80)&&auxiliary_get_id(&extended))id=extended;
        else if(!auxiliary_reset()||!auxiliary_defaults(&id))return false;
    }
    if(id==3){
        u8 extended=255;
        if(auxiliary_rate(200)&&auxiliary_rate(200)&&auxiliary_rate(80)&&auxiliary_get_id(&extended))id=extended;
        else{
            if(!auxiliary_reset()||!auxiliary_defaults(&id))return false;
        }
    }
    if(!device_command(true,0xf4))return false;
    auxiliary_id=id;mouse_set_protocol(id);
    return true;
}
u8 ps2_aux_id(void){return auxiliary_id;}
static void trace(const char*s){for(;*s;s++)outb(0xe9,(u8)*s);}
void ps2_init(void){
    u8 cfg=0;
    controller=keyboard_ok=mouse_ok=false;
    auxiliary_id=255;mouse_set_protocol(255);
    if(inb(STATUS)==0xff){init_state="controller absent";return;}
    /* Both clocks off, drain firmware bytes, then take the config byte. */
    if(!command(0xad)||!command(0xa7)){init_state="controller busy";return;}
    flush();
    if(!read_cfg(&cfg)){
        /* Undo our clock-disable commands even on a read failure. */
        (void)command(0xae);(void)command(0xa8);
        controller=true;init_state="config timeout; polling";
        return;
    }
    controller=true;
    /* IRQs off while issuing commands. Explicit translation ON for the
     * existing Set-1 decoder. Leave the port clocks disabled for now. */
    cfg=(u8)((cfg&~0x03u)|0x70u);
    if(!write_cfg(cfg)){
        (void)command(0xae);(void)command(0xa8);
        init_state="config write failed; polling";return;
    }
    if(command(0xae)){
        /* F5 resets keyboard defaults (and disables scan); F0 02
         * explicitly selects native Set 2; F4 starts scanning. Try F4
         * even if configuration ACKs are missing on laptop ECs. */
        bool off=device_command(false,0xf5);
        bool set=device_command(false,0xf0)&&device_command(false,0x02);
        keyboard_ok=device_command(false,0xf4);
        if(!off||!set)trace("PS2: keyboard config partial\n");
    }
    /* Keep keyboard clock inhibited during auxiliary configuration so
     * unexpected keyboard scan data cannot be mistaken for an ACK. */
    (void)command(0xad);
    flush();
    if(command(0xa8)){
        mouse_ok=auxiliary_setup();
        if(!mouse_ok){(void)device_command(true,0xf5);trace("PS2: auxiliary setup/ID failed\n");}
    }
    (void)command(0xae);
    if(mouse_ok)(void)command(0xa8);else (void)command(0xa7);
    /* Never rely on inherited firmware clock or interrupt masks.
     * Translation retained, both clocks enabled, both IRQs enabled. */
    cfg=(u8)((cfg&~0x32u)|0x41u|(mouse_ok?2u:0x20u));
    if(!write_cfg(cfg))init_state="IRQ config failed; polling";
    else init_state=keyboard_ok&&mouse_ok?"keyboard + aux ACK":
                    keyboard_ok?"keyboard ACK; aux no ACK":
                    mouse_ok?"aux ACK; keyboard no ACK":"no device ACK; polling";
    trace("PS2: ");trace(init_state);trace("\n");
}
void ps2_poll(void){
    if(!controller)return;
    /* Both IRQ handlers and PIT share this routine, not separate reads.
     * AUX bit decides origin even if IRQ1/IRQ12 is misrouted. */
    for(unsigned i=0;i<32;i++){
        u8 s=inb(STATUS);
        if(s==0xff||!(s&OBF))break;
        u8 b=inb(DATA);
        if(s&BAD){errors++;if(s&AUX)mouse_reset_packet();continue;}
        if(s&AUX){mouse_bytes++;mouse_receive_byte(b);}
        else{keyboard_bytes++;kbd_receive_byte(b);}
    }
}
const char *ps2_status(void){return init_state;}
void ps2_counts(u32*k,u32*m,u32*e){
    if(k)*k=keyboard_bytes;if(m)*m=mouse_bytes;if(e)*e=errors;
}
