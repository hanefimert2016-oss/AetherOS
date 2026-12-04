/* =============================================================================
 *  FalconOS — PS/2 mouse driver (IRQ12)
 * -----------------------------------------------------------------------------
 *  Sets up the auxiliary device on the PS/2 controller, enables IRQ12 and
 *  reassembles 3-byte movement packets.  Tracks cursor position, left
 *  button state, and a rising-edge "click" flag the UI layer consumes
 *  with mouse_consume_click().
 * ============================================================================= */
#include "falcon.h"

#define PS2_DATA  0x60
#define PS2_STAT  0x64

static volatile i32  m_x  = 480;
static volatile i32  m_y  = 360;
static volatile bool m_l  = false;
static volatile bool m_l_edge = false;
static volatile bool m_r  = false;
static volatile bool m_r_edge = false;
static volatile bool m_l_double_edge = false;
static volatile u32  m_last_click_ms = 0;
static volatile i32 m_last_click_x,m_last_click_y;

/* Driver telemetry — surfaced in Settings ▸ Suruculer alongside the
 * keyboard / disk counters so we have one glance-able health view.    */
static volatile u32  m_pkt_count   = 0;
static volatile u32  m_pkt_dropped = 0;
static volatile u32  m_clicks      = 0;

static u8 pkt[4];
static unsigned cyc=0,packet_bytes=0;
static u8 mouse_protocol=255;
static volatile u8 mouse_buttons_state;
static i32 mouse_wheel_pending;
static void wheel_add(i32 delta){
    if(delta>8)delta=8;if(delta< -8)delta=-8;
    i32 old=__atomic_load_n(&mouse_wheel_pending,__ATOMIC_RELAXED),next;
    do{next=old+delta;if(next>32)next=32;if(next< -32)next=-32;}while(!__atomic_compare_exchange_n(&mouse_wheel_pending,&old,next,false,__ATOMIC_RELAXED,__ATOMIC_RELAXED));
}
i32 mouse_consume_wheel(void){return __atomic_exchange_n(&mouse_wheel_pending,0,__ATOMIC_ACQ_REL);}
u8 mouse_button_mask(void){return mouse_buttons_state;}
static u32 last_byte_ms;
void mouse_reset_packet(void){cyc=0;}
void mouse_set_protocol(u8 id){
    packet_bytes=id==0?3u:(id==3||id==4)?4u:0u;
    cyc=0;m_l=m_r=false;mouse_protocol=id;mouse_buttons_state=0;
    m_l_edge=m_r_edge=m_l_double_edge=false;(void)mouse_consume_wheel();
    m_x=(i32)FB.width/2;m_y=(i32)FB.height/2;
}
/* Relative mode: no acceleration. Bound the impact of a corrupted
 * packet while retaining small, precise movement. */
static i32 mouse_scale(i32 d){
    if(d>40)return 40;
    if(d< -40)return -40;
    return d;
}

#define DOUBLE_CLICK_MS  350

/* Controller setup is shared with the keyboard in ps2.c. */
void mouse_init(void){ps2_init();}
void mouse_irq(void){ps2_poll();}
void mouse_receive_byte(u8 b)
{
    if(!packet_bytes)return;
    u32 now=pit_ms();
    if(cyc&&now-last_byte_ms>40u){cyc=0;m_pkt_dropped++;}
    last_byte_ms=now;
    if (cyc == 0 && (!(b & 0x08)||b==0xfa||b==0xfe||b==0xaa)) {                     /* desync — drop */
        m_pkt_dropped++;
        return;
    }
    pkt[cyc++] = b;
    if (cyc < packet_bytes) return;
    cyc = 0;

    /* Drop packets the controller marks as overflow rather than letting
     * a stale 9th bit cause the cursor to jump across the screen.       */
    if (pkt[0] & 0xC0) { m_pkt_dropped++; return; }
    m_pkt_count++;
    u8 buttons=pkt[0]&7u;
    if(mouse_protocol==3){
        i32 z=(i32)pkt[3]-((pkt[3]&0x80u)?256:0);
        wheel_add(z);
    }else if(mouse_protocol==4){
        i32 z=(i32)(pkt[3]&15u)-((pkt[3]&8u)?16:0);
        if(pkt[3]&0xc0u){m_pkt_dropped++;return;}
        buttons|=(u8)((pkt[3]&0x30u)>>1);
        wheel_add(z);
    }
    mouse_buttons_state=buttons;
    /* Proper 9-bit sign extension: byte 0 carries the sign bits for the
     * deltas, and bytes 1/2 carry the lower 8 bits. The raw cast to i8
     * worked for slow motions but flipped sign on fast ones (>127).    */
    i32 dx = (i32)pkt[1] - ((pkt[0] & 0x10) ? 0x100 : 0);
    i32 dy = (i32)pkt[2] - ((pkt[0] & 0x20) ? 0x100 : 0);

    bool ln = (pkt[0] & 1) != 0;
    bool rn = (pkt[0] & 2) != 0;
    if (ln && !m_l) {
#ifdef FALCON_QEMU_UI_GALLERY
        outb(0xE9,'m');outb(0xE9,'L'); /* raw PS/2 left press IRQ */
#endif
        m_l_edge = true;
        m_clicks++;
        u32 now = pit_ms();
        i32 x=m_x+mouse_scale(dx),y=m_y-mouse_scale(dy);
        i32 ox=x-m_last_click_x,oy=y-m_last_click_y;
        m_l_double_edge=m_clicks>1&&now-m_last_click_ms<DOUBLE_CLICK_MS&&ox>=-8&&ox<=8&&oy>=-8&&oy<=8;
        m_last_click_ms=now;m_last_click_x=x;m_last_click_y=y;
    }
    if (rn && !m_r) m_r_edge = true;
    m_l = ln;
    m_r = rn;

    m_x += mouse_scale(dx);
    m_y -= mouse_scale(dy);     /* PS/2 dy positive = up; flip for screen */
    if (m_x < 0) m_x = 0;
    if (m_y < 0) m_y = 0;
    if ((u32)m_x >= FB.width)  m_x = (i32)FB.width  - 1;
    if ((u32)m_y >= FB.height) m_y = (i32)FB.height - 1;
#ifdef FALCON_QEMU_UI_GALLERY
    /* Diagnostic PS/2 cursor samples: real input path without injecting QMP/HMP. */
    outb(0xE9, 'p');
    char sx[16], sy[16];
    k_itoa(m_x, sx, 10); k_itoa(m_y, sy, 10);
    for (i32 j=0; sx[j]; j++) outb(0xE9, (u8)sx[j]);
    outb(0xE9, ',');
    for (i32 j=0; sy[j]; j++) outb(0xE9, (u8)sy[j]);
    outb(0xE9, ';');
#endif
}

bool mouse_consume_double(void)
{
    bool e = m_l_double_edge;
    m_l_double_edge = false;
    return e;
}

void mouse_get(i32 *x, i32 *y, bool *left)
{
    *x = m_x; *y = m_y; *left = m_l;
}

bool mouse_consume_click(void)
{
    bool e = m_l_edge;
    m_l_edge = false;
    return e;
}

/* Peek at the click edge without consuming it (used by the menu-bar power
 * button so the click can fall through to the rest of the pipeline if the
 * user clicked elsewhere).                                                  */
bool mouse_peek_click(void)
{
    return m_l_edge;
}

/* Re-publish a click edge — used when an early consumer (e.g. the power
 * glyph hit-test) decides the click should still flow downstream.         */
void mouse_inject_click(void)
{
    m_l_edge = true;
}

/* Discard any pending click edges + scroll deltas so a modal transition
 * (installer→lockscreen→desktop, theme switch, sign-out) starts with no
 * stale clicks racing into the new screen.                            */
void mouse_drain(void)
{
    m_l_edge        = false;
    m_l_double_edge = false;
    m_r_edge        = false;
    (void)mouse_consume_wheel();
}

bool mouse_consume_right(void)
{
    bool e = m_r_edge;
    m_r_edge = false;
    return e;
}

/* Driver telemetry getters — settings.c renders these on the live
 * Suruculer health row.                                                */
void mouse_stats(u32 *seen, u32 *dropped, u32 *clicks)
{
    if (seen)    *seen    = m_pkt_count;
    if (dropped) *dropped = m_pkt_dropped;
    if (clicks)  *clicks  = m_clicks;
}
