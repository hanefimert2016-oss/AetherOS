/* =============================================================================
 *  FalconOS — kernel entry & dispatcher  (FalconOS 1, x86_64 long mode)
 * -----------------------------------------------------------------------------
 *  FalconBoot UEFI passes the private ABI magic in RDI and boot-info pointer
 *  in RSI (System-V AMD64) to the native long_start entry.
 *
 *  Boot sequence:
 *      1. parse FalconBoot private framebuffer and firmware memory map
 *      2. install GDT/PIC/IDT/PIT, init mouse + native driver startup
 *      3. enable interrupts (sti)
 *      4. play boot splash (~700 ms, light/dark-aware fade)
 *      5. if !SET.installed → run installer wizard
 *      6. lock screen — accept SET.password to enter desktop
 *      7. main loop @ 100 Hz pacing two kernels + Launchpad + apps
 *
 *  Hot keys:
 *      F1   toggle Personal ↔ Developer kernel  (locked → ignored)
 *      F2   open / close Launchpad in Personal kernel
 *      Esc  close active app or Launchpad
 * ============================================================================= */
#include "falcon.h"
#include "largefs.h"
#include "shfs.h"  /* RAM filesystem and persistent FalconFS mount/sync API */
#include "version.h"
#include "rtl8723be_boot_record.h"
#include "../boot/falcon_boot_abi.h"
extern void falcon_wifi_boot_record_take(const void*,u32);

volatile u32      g_tick = 0;
u32 falcon_power_hints=0;
struct falcon_boot_devices falcon_boot_devices;
struct falcon_boot_telemetry falcon_telemetry;
struct falcon_hda_dma falcon_hda;
/* One desktop only: Developer shell mode has been retired. */

volatile bool g_panic = false;
char          g_panic_msg[80];

/* --------------------------------------------------------------------------- */
static bool parse_falcon_boot(u64 magic, u64 info_ptr)
{
    if(magic!=FALCON_BOOT_MAGIC||!info_ptr||
       info_ptr>0x100000000ULL-FALCON_BOOT_MAX_BYTES)return false;
    const u8 *base=(const u8 *)(uintptr_t)info_ptr;
    if(!falcon_boot_validate(base,FALCON_BOOT_MAX_BYTES))return false;
    const struct falcon_boot_header *h=(const void*)base;
    for(u32 off=8;off<h->total;){
        const struct falcon_boot_tag *t=(const void*)(base+off);
        if(t->type==FALCON_BOOT_TAG_END)break;
        if(t->type==FALCON_BOOT_TAG_POWER){
            const struct falcon_boot_power*p=(const void*)t;
            falcon_power_hints=p->flags;
        }
        if(t->type==FALCON_BOOT_TAG_DEVICES){
            k_memcpy(&falcon_boot_devices,t,sizeof falcon_boot_devices);
            const char*m="\nFIRMWARE:DISKS ";while(*m)outb(0xe9,(u8)*m++);
            outb(0xe9,(u8)('0'+falcon_boot_devices.count));outb(0xe9,'\n');
            for(u32 i=0;i<falcon_boot_devices.count;i++){
                const char*k=falcon_boot_devices.disk[i].kind==FALCON_DISK_NVME?"FIRMWARE:DISK NVME\n":falcon_boot_devices.disk[i].kind==FALCON_DISK_SATA?"FIRMWARE:DISK SATA\n":falcon_boot_devices.disk[i].kind==FALCON_DISK_USB?"FIRMWARE:DISK USB\n":"FIRMWARE:DISK OTHER\n";
                while(*k)outb(0xe9,(u8)*k++);
            }
        }
        if(t->type==FALCON_BOOT_TAG_TELEMETRY){
            k_memcpy(&falcon_telemetry,t,sizeof falcon_telemetry);
            for(u32 i=0;i<FALCON_DISKS;i++)if(falcon_telemetry.disk_read_flags[i]&FALCON_STORAGE_READ){
              const char*m="FIRMWARE:SECTOR READ OK\n";while(*m)outb(0xe9,(u8)*m++);
            }
        }
        if(t->type==FALCON_BOOT_TAG_HDA)k_memcpy(&falcon_hda,t,sizeof falcon_hda);
        if(t->type==FALCON_WIFI_BOOT_TAG)falcon_wifi_boot_record_take(base+off+8,t->size-8);
        if(t->type==FALCON_BOOT_TAG_FB){
            const struct falcon_boot_fb *f=(const void*)t;
            gfx_init((void *)(uintptr_t)f->addr,f->width,f->height,f->pitch,f->bpp);
        }
        off+=(t->size+7u)&~7u;
    }
    mmap_parse((uptr)info_ptr);
    return FB.pixels!=0;
}

/* --------------------------------------------------------------------------- */
/* Top menu bar (full-width frosted strip with kernel name + clock).           */
static void draw_menu_bar(void){
    i32 W=(i32)FB.width,H=30;
    /* System palette is the single source of truth across Liquid/Nox/
     * Lumen/Nordic/Rose Gold. No hardcoded light background in dark mode. */
    gfx_rect_a(0,0,W,H,PAL_PANEL,SET.theme==THEME_DARK?248:238);
    gfx_rect(0,H-1,W,1,PAL_HAIRLINE);
    gfx_round_rect(13,4,22,22,8,PAL_ACCENT);
    gfx_text_centered(24,7,"F",SET.theme==THEME_DARK?0x101418u:0xFFFFFFu);
    gfx_text(45,7,"FalconOS",PAL_TEXT);
    /* Always expose the actual release channel on the V2 desktop, not only
     * inside About/Terminal; badge uses runtime theme and user accent. */
    gfx_round_rect(127,4,82,22,9,PAL_ACCENT_DIM);
    gfx_round_outline(127,4,82,22,9,PAL_ACCENT);
    gfx_text_centered(168,8,FALCON_RELEASE_BADGE,PAL_ACCENT);
    gfx_circle(226,15,3,0x2AAB91u);
    gfx_text(236,7,T("Workspace","Masaüstü"),PAL_TEXT_DIM);
    const char *hint=T("F2 Apps  |  F1 Help  |  F12 Power",
                       "F2 Uygulamalar  |  F1 Yardım  |  F12 Güç");
    i32 hw=gfx_text_width(hint)+34;
    i32 hx=(W-hw)/2;
    gfx_round_rect(hx,3,hw,24,11,PAL_PANEL_DEEP);
    gfx_round_outline(hx,3,hw,24,11,PAL_HAIRLINE);
    gfx_text(hx+17,7,hint,PAL_TEXT_DIM);

    /* Match the legacy hit test's variable-width clock geometry. */
    rtc_time_t now;rtc_local(&now);
    char clk[24],tmp[8];k_strcpy(clk,"");
    k_itoa(now.day,tmp,10);
    if(now.day<10)k_strcat(clk,"0");
    k_strcat(clk,tmp);k_strcat(clk," ");
    k_strcat(clk,loc_month_short(now.month));k_strcat(clk,"  ");
    k_itoa(now.hour,tmp,10);
    if(now.hour<10)k_strcat(clk,"0");
    k_strcat(clk,tmp);k_strcat(clk,":");
    k_itoa(now.min,tmp,10);
    if(now.min<10)k_strcat(clk,"0");
    k_strcat(clk,tmp);k_strcat(clk,":");
    k_itoa(now.sec,tmp,10);
    if(now.sec<10)k_strcat(clk,"0");
    k_strcat(clk,tmp);
    i32 cw=gfx_text_width(clk);
    gfx_text(W-cw-18,7,clk,PAL_TEXT);
    const char *codes[]={"TR","EN","DE","FR","ES"};
    const char *lang=SET.lang<LANG_COUNT?codes[SET.lang]:"EN";
    gfx_round_rect(W-cw-56,5,29,20,10,PAL_ACCENT_DIM);
    gfx_text(W-cw-49,8,lang,PAL_ACCENT);
    i32 px=W-cw-88;
    gfx_circle_outline(px,15,9,COL_ERR);
    gfx_rect(px-1,3,3,11,COL_ERR);
    i32 hpx=px-28;
    if(falcon_telemetry.battery_flags&FALCON_BAT_VALID){char bat[12];k_itoa(falcon_telemetry.battery_percent,bat,10);k_strcat(bat,"%*");gfx_text(hpx-58,8,bat,PAL_TEXT_DIM);}
    gfx_circle_outline(hpx,15,9,PAL_TEXT_DIM);
    gfx_text_centered(hpx,8,"?",PAL_TEXT_DIM);
    /* Persistent recording reminder across all first-party windows. */
    if(capture_studio_recording()){
        i32 rx=hx-76;
        gfx_round_rect(rx,4,66,22,10,PAL_PANEL_DEEP);
        gfx_round_outline(rx,4,66,22,10,COL_ERR);
        gfx_circle(rx+13,15,4,COL_ERR);
        gfx_text(rx+24,8,"REC",COL_ERR);
    }
}

/* Hit-test for the power glyph in the menu bar; returns true if (mx,my) is
 * within the small clickable circle.                                       */
static bool menu_bar_power_hit(i32 mx, i32 my)
{
    if (my < 0 || my > 30) return false;
    i32 W = (i32)FB.width;
    /* Re-derive the same x used in draw_menu_bar — must stay in sync.    */
    rtc_time_t now; rtc_local(&now);
    char clk[24]; char tmp[8];
    k_strcpy(clk, "");
    k_itoa(now.day, tmp, 10);
    if (now.day < 10) k_strcat(clk, "0");
    k_strcat(clk, tmp);
    k_strcat(clk, " ");
    k_strcat(clk, loc_month_short(now.month));
    k_strcat(clk, "  ");
    k_itoa(now.hour, tmp, 10); if (now.hour < 10) k_strcat(clk, "0"); k_strcat(clk, tmp);
    k_strcat(clk, ":");
    k_itoa(now.min,  tmp, 10); if (now.min  < 10) k_strcat(clk, "0"); k_strcat(clk, tmp);
    k_strcat(clk, ":");
    k_itoa(now.sec,  tmp, 10); if (now.sec  < 10) k_strcat(clk, "0"); k_strcat(clk, tmp);
    i32 cw = gfx_text_width(clk);
    i32 px = W - cw - 88;
    i32 py = 15;
    i32 dx = mx - px, dy = my - py;
    return (dx * dx + dy * dy) <= 16 * 16;
}

/* Same shape, 28 px to the left — the menu-bar "?" help glyph.        */
static bool main_help_glyph_hit(i32 mx, i32 my)
{
    if (my < 0 || my > 30) return false;
    i32 W = (i32)FB.width;
    rtc_time_t now; rtc_local(&now);
    char clk[24]; char tmp[8];
    k_strcpy(clk, "");
    k_itoa(now.day, tmp, 10);
    if (now.day < 10) k_strcat(clk, "0");
    k_strcat(clk, tmp);
    k_strcat(clk, " ");
    k_strcat(clk, loc_month_short(now.month));
    k_strcat(clk, "  ");
    k_itoa(now.hour, tmp, 10); if (now.hour < 10) k_strcat(clk, "0"); k_strcat(clk, tmp);
    k_strcat(clk, ":");
    k_itoa(now.min,  tmp, 10); if (now.min  < 10) k_strcat(clk, "0"); k_strcat(clk, tmp);
    k_strcat(clk, ":");
    k_itoa(now.sec,  tmp, 10); if (now.sec  < 10) k_strcat(clk, "0"); k_strcat(clk, tmp);
    i32 cw = gfx_text_width(clk);
    i32 hpx = W - cw - 88 - 28;
    i32 hpy = 15;
    i32 dx = mx - hpx, dy = my - hpy;
    return (dx * dx + dy * dy) <= 14 * 14;
}

/* --------------------------------------------------------------------------- */
static void draw_cursor(void)
{
    i32 mx, my; bool ml; mouse_get(&mx, &my, &ml);
    /* drop shadow */
    gfx_circle_a(mx + 2, my + 3, 9, COL_SHADOW, 90);
    /* outer ring */
    gfx_circle(mx, my, 9, PAL_TEXT);
    /* inner — change color on click */
    gfx_circle(mx, my, 5, ml ? PAL_ACCENT : PAL_PANEL);
}

static void draw_blue_dragon(i32 cx, i32 cy, u8 alpha)
{
    /* Professional blue dragon emblem - detailed and realistic */
    u32 deep_blue  = 0x0A1628;
    u32 body_blue  = 0x1E4A8C;
    u32 mid_blue   = 0x2A66F5;
    u32 bright_blue= 0x4A88FF;
    u32 glow_blue  = 0x5588FF;
    u32 ice_blue   = 0xBDE2FF;
    u32 white      = 0xFFFFFF;
    u32 gold       = 0xFFD700;
    u32 dark       = 0x050A14;

    /* Outer glow layers - atmosphere around dragon */
    gfx_circle_a(cx, cy, 90, dark, (u8)(alpha / 4));
    gfx_circle_a(cx, cy, 80, deep_blue, (u8)(alpha / 3));
    gfx_circle_a(cx, cy, 70, body_blue, (u8)(alpha / 2));

    /* Main body - sinuous serpentine body */
    gfx_circle_a(cx - 25, cy + 35, 28, body_blue, alpha);
    gfx_circle_a(cx - 15, cy + 25, 30, body_blue, alpha);
    gfx_circle_a(cx - 5, cy + 15, 32, mid_blue, alpha);
    gfx_circle_a(cx + 5, cy + 5, 34, mid_blue, alpha);
    gfx_circle_a(cx + 15, cy - 5, 32, mid_blue, alpha);
    gfx_circle_a(cx + 20, cy - 18, 28, bright_blue, alpha);

    /* Body scales pattern - subtle scale effect */
    gfx_circle_a(cx - 20, cy + 30, 12, body_blue, (u8)(alpha * 3 / 4));
    gfx_circle_a(cx - 10, cy + 20, 14, body_blue, (u8)(alpha * 3 / 4));
    gfx_circle_a(cx, cy + 10, 16, mid_blue, (u8)(alpha * 3 / 4));
    gfx_circle_a(cx + 10, cy, 14, mid_blue, (u8)(alpha * 3 / 4));

    /* Dragon neck and head - elegant curve */
    gfx_circle_a(cx + 25, cy - 25, 22, bright_blue, alpha);
    gfx_circle_a(cx + 30, cy - 32, 18, bright_blue, alpha);
    gfx_circle_a(cx + 35, cy - 38, 14, mid_blue, alpha);

    /* Dragon snout */
    gfx_circle_a(cx + 42, cy - 40, 10, body_blue, alpha);
    gfx_circle_a(cx + 48, cy - 42, 6, body_blue, alpha);

    /* Dragon eye socket */
    gfx_circle_a(cx + 32, cy - 36, 8, dark, alpha);
    /* Glowing eye */
    gfx_circle_a(cx + 33, cy - 37, 5, gold, alpha);
    gfx_circle_a(cx + 33, cy - 37, 3, white, alpha);
    gfx_circle_a(cx + 34, cy - 38, 1, white, alpha);

    /* Dragon horns - sharp and angular */
    gfx_line(cx + 28, cy - 42, cx + 18, cy - 60, ice_blue);
    gfx_line(cx + 30, cy - 44, cx + 22, cy - 62, ice_blue);
    gfx_line(cx + 32, cy - 45, cx + 26, cy - 64, white);
    /* Horn tips - glowing */
    gfx_circle_a(cx + 18, cy - 60, 3, white, alpha);
    gfx_circle_a(cx + 22, cy - 62, 3, white, alpha);
    gfx_circle_a(cx + 26, cy - 64, 2, white, alpha);

    /* Dragon ears/frills */
    gfx_line(cx + 24, cy - 35, cx + 14, cy - 48, bright_blue);
    gfx_line(cx + 22, cy - 34, cx + 12, cy - 46, bright_blue);
    gfx_circle_a(cx + 14, cy - 48, 4, ice_blue, alpha);
    gfx_circle_a(cx + 12, cy - 46, 3, ice_blue, alpha);

    /* Dragon wings - large and impressive */
    /* Left wing (viewer's left, dragon's right) */
    gfx_line(cx + 10, cy - 5, cx - 15, cy - 35, glow_blue);
    gfx_line(cx + 8, cy - 3, cx - 20, cy - 38, glow_blue);
    gfx_line(cx + 5, cy, cx - 28, cy - 40, bright_blue);
    gfx_line(cx + 2, cy + 2, cx - 35, cy - 38, bright_blue);
    gfx_line(cx - 2, cy + 4, cx - 42, cy - 32, mid_blue);
    /* Wing membrane details */
    gfx_circle_a(cx - 15, cy - 35, 8, bright_blue, (u8)(alpha * 2 / 3));
    gfx_circle_a(cx - 28, cy - 40, 6, bright_blue, (u8)(alpha * 2 / 3));
    gfx_circle_a(cx - 40, cy - 35, 5, mid_blue, (u8)(alpha * 2 / 3));
    /* Wing tip feathers */
    gfx_circle_a(cx - 15, cy - 35, 4, ice_blue, alpha);
    gfx_circle_a(cx - 28, cy - 40, 3, ice_blue, alpha);
    gfx_circle_a(cx - 40, cy - 35, 2, ice_blue, alpha);

    /* Dragon tail - long and flowing */
    gfx_circle_a(cx - 35, cy + 45, 20, body_blue, alpha);
    gfx_circle_a(cx - 45, cy + 55, 14, body_blue, alpha);
    gfx_circle_a(cx - 55, cy + 62, 10, deep_blue, alpha);
    gfx_circle_a(cx - 62, cy + 68, 6, deep_blue, alpha);
    gfx_circle_a(cx - 68, cy + 72, 3, mid_blue, alpha);
    /* Tail tuft */
    gfx_line(cx - 68, cy + 72, cx - 75, cy + 78, bright_blue);
    gfx_line(cx - 68, cy + 72, cx - 78, cy + 75, bright_blue);
    gfx_line(cx - 68, cy + 72, cx - 76, cy + 80, ice_blue);

    /* Dragon claws - sharp and dangerous */
    gfx_line(cx + 20, cy + 15, cx + 25, cy + 35, body_blue);
    gfx_line(cx + 18, cy + 18, cx + 22, cy + 38, body_blue);
    gfx_line(cx + 22, cy + 20, cx + 30, cy + 36, body_blue);
    gfx_line(cx + 25, cy + 22, cx + 35, cy + 34, body_blue);
    /* Claw tips */
    gfx_circle_a(cx + 25, cy + 35, 2, white, alpha);
    gfx_circle_a(cx + 22, cy + 38, 2, white, alpha);
    gfx_circle_a(cx + 30, cy + 36, 2, white, alpha);
    gfx_circle_a(cx + 35, cy + 34, 2, white, alpha);

    /* Belly scales - lighter underbelly */
    gfx_circle_a(cx - 5, cy + 18, 10, ice_blue, (u8)(alpha / 2));
    gfx_circle_a(cx + 5, cy + 8, 12, ice_blue, (u8)(alpha / 2));
    gfx_circle_a(cx + 15, cy - 2, 10, ice_blue, (u8)(alpha / 2));

    /* Nostril smoke/breath effect */
    gfx_circle_a(cx + 50, cy - 41, 3, (u8)(alpha / 2), (u8)(alpha / 2));
    gfx_circle_a(cx + 52, cy - 40, 2, (u8)(alpha / 3), (u8)(alpha / 3));

    /* Final glow ring */
    gfx_circle_outline(cx, cy, 65, glow_blue);
    gfx_circle_outline(cx, cy, 68, (u8)(alpha / 2));
}

/* --------------------------------------------------------------------------- */
static void boot_splash(void)
{
#ifdef FALCON_BOOT_GLB
    extern void boot_glb_splash(void);
    boot_glb_splash();
    return;
#else
    /* run for ~150 ticks (1500 ms at 100 Hz) — clean simple boot */
    u32 start = g_ticks;
    while (g_ticks - start < 150) {
        u32 dt = g_ticks - start;

        /* Clean gradient background */
        gfx_gradient_v(0x1a1a2e, 0x16213e);

        i32 cx = (i32)FB.width  / 2;
        i32 cy = (i32)FB.height / 2;

        u8  alpha = dt < 20 ? (u8)(dt * 12) : 240;

        /* Simple FalconOS text - clean and modern */
        gfx_text_lg(cx - 90, cy - 40, "FalconOS", 0x4A90FF);
        gfx_text_lg(cx + 50, cy - 40, "1", 0x6AAFFF);

        /* Version text */
        gfx_text_centered(cx, cy + 10, "Blue Dragon Edition", 0x8899AA);
        i32 r     = 70 + (i32)(dt / 2);

        /* Outer glow rings */
        gfx_circle_a(cx, cy, r + 20, 0x1A3A6A, (u8)(alpha / 3));
        gfx_circle_a(cx, cy, r + 10, 0x2A5A8A, (u8)(alpha / 2));

        /* Main circle with gradient effect */
        gfx_circle_a(cx, cy, r,      0x2A66F5, alpha);
        gfx_circle_a(cx, cy, r - 16, 0x0A1628, alpha);
        gfx_circle_a(cx, cy, r - 32, 0x2A66F5, (u8)(alpha * 3 / 4));
        gfx_circle_a(cx, cy, r - 48, 0x0A1628, alpha);

        /* Draw enhanced dragon */
        draw_blue_dragon(cx, cy, alpha);

        /* FalconOS 1 text - large and prominent */
        gfx_text_lg(cx - 80, cy + r + 30, "FalconOS", 0xFFFFFF);
        gfx_text_lg(cx + 56, cy + r + 30, "1", 0x5588FF);

        /* Subtitle with version */
        gfx_text_centered(cx, cy + r + 70,
            T("Blue Dragon Edition", "Mavi Ejderha Surumu"), 0xBDE2FF);

        /* Starting message */
        gfx_text_centered(cx, cy + r + 92,
            T("Starting kernel...", "Cekirdek baslatiliyor..."), 0x6688AA);

        /* Architecture badge */
        gfx_text_centered(cx, cy + r + 114, "x86_64 Long Mode | 64-bit", 0x446688);

        /* Progress bar effect */
        i32 bar_w = 200;
        i32 bar_h = 4;
        i32 bar_x = cx - bar_w / 2;
        i32 bar_y = cy + r + 135;
        i32 progress = (i32)(dt * bar_w / 200);
        gfx_rect(bar_x, bar_y, bar_w, bar_h, 0x1A3A6A);
        gfx_rect(bar_x, bar_y, progress, bar_h, 0x2A66F5);

        gfx_present();
        __asm__ volatile ("hlt");
    }
#endif
}

/* --------------------------------------------------------------------------- */
static void render_panic_overlay(void)
{
    gfx_dim(80);
    i32 w = 540, h = 120;
    i32 x = ((i32)FB.width - w) / 2;
    i32 y = ((i32)FB.height - h) / 2;
    gfx_round_glass(x, y, w, h, 18);
    gfx_round_outline(x, y, w, h, 18, COL_ERR);
    gfx_circle(x + 28, y + h / 2, 12, COL_ERR);
    gfx_text(x + 56, y + 24, "kernel halted", COL_ERR);
    gfx_text(x + 56, y + 48, g_panic_msg,     PAL_TEXT);
    gfx_text(x + 56, y + 80, "reset to recover",  PAL_TEXT_DIM);
}

/* --------------------------------------------------------------------------- */
/* Spin a pre-desktop modal (installer or lockscreen). The provided render
 * + input callbacks are called every frame; the predicate decides when to
 * exit the loop.                                                              */
typedef bool (*pred_fn)(void);
typedef void (*render_fn)(u32);
typedef void (*key_fn)(i32);

static void modal_loop(pred_fn done, render_fn ren, key_fn ki)
{
    u32 frame = 0;
    u32 last  = g_ticks;
    while (!done()) {
        if (g_panic) { render_panic_overlay(); gfx_present();
                       for (;;) __asm__ volatile ("hlt"); }

        i32 k;
        while ((k = kbd_poll()) != -1) ki(k);

        gfx_wallpaper();
        ren(frame);
        draw_cursor();
        gfx_present();
        /* Use the same connection lifecycle in setup, lock and desktop. */
        audio_pcm_poll();
        native_net_poll();
        network_center_tick();
        frame++;

        while (g_ticks - last < 2) __asm__ volatile ("hlt");
        last = g_ticks;
    }
}

/* --------------------------------------------------------------------------- */
static void kernel_boot_stage(const char *s){
    const char *p="KERNEL STAGE ";for(;*p;p++)outb(0xe9,(u8)*p);
    for(p=s;*p;p++)outb(0xe9,(u8)*p);
    outb(0xe9,'\n');
    gfx_rect(0,(i32)FB.height/2-35,(i32)FB.width,70,0x102742u);
    gfx_text_centered((i32)FB.width/2,(i32)FB.height/2-8,s,0xffffffu);
    gfx_present();
}
/* Sole native kernel entry: FalconBoot passes RDI / RSI per System-V. */
void long_start(u64 magic, u64 info_ptr)
{
#ifdef FALCON_QEMU_TLS_TEST
    outb(0xE9,'0'); /* physical kernel entry */
#endif
    if(!parse_falcon_boot(magic,info_ptr)){
        const char *s="FALCONBOOT NATIVE ABI REJECTED\n";
        for(;*s;s++)outb(0xe9,(u8)*s);
        for(;;)__asm__ volatile("cli; hlt");
    }
    const char *abi="FALCONBOOT NATIVE ABI ACCEPTED\n";
    for(;*abi;abi++)outb(0xe9,(u8)*abi);
#ifdef FALCON_QEMU_TLS_TEST
    outb(0xE9,'1'); /* framebuffer parsed */
#endif

    if (!FB.pixels) for (;;) __asm__ volatile ("hlt");

    /* set up real interrupts so we get a 100 Hz clock + async I/O          */
    kernel_boot_stage("10 CPU AND INTERRUPTS");
    gdt_install();
    pic_remap();
    idt_install();
    pit_init();
    kernel_boot_stage("11 PS2 INPUT");
    mouse_init();
    kernel_boot_stage(ps2_status());
    /* Probe ATA controller BEFORE settings_init so its diskdb_load() can
     * see attached disks and try to restore SET from LBA0 superblock.     */
    kernel_boot_stage("12 STORAGE AND PCI");
    falcon_drivers_init();
    pci_extended_probe();   /* NVMe/xHCI/VGA detection only, no DMA writes */
#ifdef FALCON_QEMU_PCI_TEST
    outb(0xE9,pci_extended_count(1)>0&&pci_extended_mmio(1)?'V':'v');
    outb(0xE9,pci_extended_count(2)>0&&pci_extended_mmio(2)?'U':'u');
    outb(0xE9,pci_extended_count(3)>0?'G':'g');
#endif
#ifdef FALCON_QEMU_NVME_ID_TEST
    {
        extern bool nvme_qemu_identify(void);
        outb(0xE9,nvme_qemu_identify()?'I':'i');
    }
#endif
#ifdef FALCON_QEMU_XHCI_CMD_TEST
    {
        extern bool xhci_qemu_noop(void);
        outb(0xE9,xhci_qemu_noop()?'X':'x');
    }
#endif
    kernel_boot_stage("13 SETTINGS");
    settings_init();
    /* Installer may choose secure RAM-only mode or an explicit 0xFA partition.
     * Defer app and persistent file loading until AFTER installer decision. */

    kernel_boot_stage("14 TIMER IRQ");
    pic_unmask(0);   /* PIT      */
    pic_unmask(1);   /* keyboard */
    pic_unmask(2);   /* cascade  */
    pic_unmask(12);  /* mouse    */
    __asm__ volatile ("sti");
    (void)net_init(); /* PCI inventory is complete; timed resets can now run. */
#ifdef FALCON_QEMU_BROWSER_TEST
    if(hda_qemu_present()){
        const char*msg=audio_pcm_test()?"HDA:PCM-PASS\n":"HDA:PCM-FAIL\n";while(*msg)outb(0xe9,(u8)*msg++);
    }
#endif
#if defined(FALCON_RING3_TEST) && (!defined(FALCON_IMAGE_WORKER) || defined(FALCON_QEMU_SANDBOX_SELFTEST))
    {
        extern bool ring3_probe(void);
        outb(0xE9,'E');
        outb(0xE9,ring3_probe()?'R':'r');
        extern bool ring3_sandbox_demo(void);
        const char *result=ring3_sandbox_demo()?"\nSANDBOX:PASS\n":"\nSANDBOX:FAIL\n";
        while(*result)outb(0xE9,(u8)*result++);
#if defined(FALCON_IMAGE_WORKER) && defined(FALCON_QEMU_SANDBOX_SELFTEST)
        extern bool falco_image_isolation_selftest(void);
        result=falco_image_isolation_selftest()?"\nIMAGE:PASS\n":"\nIMAGE:FAIL\n";
        while(*result)outb(0xE9,(u8)*result++);
#ifdef FALCON_QUICKJS_WORKER
        extern bool falco_quickjs_selftest(void);
        result=falco_quickjs_selftest()?"\nQUICKJS:PASS\n":"\nQUICKJS:FAIL\n";
        while(*result)outb(0xE9,(u8)*result++);
#endif
#endif
    }
#endif

#ifdef FALCON_QEMU_NET_TEST
    /* CI-only: a real packet exchange, not a mocked socket or fake ping. */
    {
        const u8 gateway[4] = {10,0,2,2};
        outb(0xE9, net_present() ? 'V' : 'v');
        bool icmp_ok=native_net_ping(gateway);
        outb(0xE9,icmp_ok?'N':'n');
        /* Delimiter proves this exact kernel path emitted the result,
         * not text from the UEFI FalconBoot stage. CI-only diagnostic. */
        outb(0xE9,icmp_ok?'!':'?');
        u8 remote[4];
        outb(0xE9, native_net_dns_query("example.com", remote) ? 'D' : 'd');
#ifdef FALCON_QEMU_DHCP_TEST
        outb(0xE9,(net_dhcp() &&
            k_strcmp(net_ip_addr(),"10.0.2.15")==0)?'B':'b');
#endif
#ifdef FALCON_QEMU_TCP_TEST
        char http[512];
        outb(0xE9,native_http_get_port("10.0.2.2",18080,"/falcon-test",http,sizeof(http)) ? 'T' : 't');
#endif
    }
#endif

#ifdef FALCON_QEMU_TLS_TEST
    {
        extern bool native_https_ci_smoke(void);
        outb(0xE9,'J'); /* before TLS */
        outb(0xE9,native_https_ci_smoke()?'Z':'z');
    }
#endif

#ifdef FALCON_QEMU_TLS_PUBLIC_TEST
    /* Real outgoing IPv4/DNS/TCP/TLS from QEMU slirp over GitHub runner
     * internet, NOT any local host TLS proxy. CA and hostname verified by
     * BearSSL. A render-only snippet is allowed when a public server omits
     * Content-Length; package downloads still require strict completeness. */
    {
        char webpage[4096];
        outb(0xE9,'p');
        bool ok=native_https_get_preview("example.com","/",webpage,sizeof webpage);
        bool has_page=false;
        if(ok)for(u32 i=0;i+14u<sizeof webpage && webpage[i];i++){
            if(k_strncmp(webpage+i,"Example Domain",14)==0){
                has_page=true;break;
            }
        }
        outb(0xE9,'P'); /* final result delimiter after TLS stage trace */
        outb(0xE9,ok&&has_page?'Y':'N');
    }
#endif

#ifdef FALCON_QEMU_TCP_MULTI_TEST
    {
        const u8 gateway[4]={10,0,2,2};
        i32 a=native_tcp_socket_open(gateway,18081);
        i32 b=native_tcp_socket_open(gateway,18082);
        bool good=a>=1&&b>=1&&a!=b;
        static const u8 first[]="first";
        static const u8 second[]="second";
        u8 ra[32],rb[32];
        if(good){
            good=native_tcp_socket_write(a,first,sizeof(first)-1)==5 &&
                 native_tcp_socket_write(b,second,sizeof(second)-1)==6;
        }
        if(good){
            i32 n1=native_tcp_socket_read(a,ra,sizeof ra,250);
            i32 n2=native_tcp_socket_read(b,rb,sizeof rb,250);
            good=n1>0&&n2>0&&ra[0]=='1'&&rb[0]=='2';
        }
        if(a>=1)(void)native_tcp_socket_close(a);
        if(b>=1)(void)native_tcp_socket_close(b);
        outb(0xE9,good?'Q':'q');
    }
#endif

#ifdef FALCON_QEMU_ELF_TEST
    {
        extern bool ring3_elf_demo(void);
        outb(0xE9,'e');
        outb(0xE9,ring3_elf_demo()?'L':'l');
    }
#endif

#ifdef FALCON_QEMU_SCHED_TEST
    {
        extern bool ring3_sched_demo(void);
        outb(0xE9,'K');
        outb(0xE9,ring3_sched_demo()?'Z':'z');
    }
#endif
    kernel_boot_stage("15 BOOT ANIMATION");
    boot_splash();

    /* installer: only on the very first boot                                */
    if (!SET.installed) {
        kbd_drain(); mouse_drain();
        modal_loop(installer_is_done, installer_render, installer_input);
    }

    shfs_init();
    pfs_mount();              /* replay checksum-verified durable user files */
    (void)xfs_mount();         /* separate 32-KiB large-object COW volume */
    (void)jfs_mount();         /* independent bounded append-only JFS2 journal */
    (void)lfs_mount();         /* streamed large files in separate safe extent range */
    market_init();            /* restore downloaded apps after PFS replay */
    os_update_init();         /* independent COM2 OS update manager */
    apps_pkg_sync_receipts_from_state();

    /* Drain any keys/clicks queued during the installer so the lockscreen
     * does not see a stale Enter from the final wizard step.            */
    kbd_drain(); mouse_drain();

    /* Passwordless default accounts bypass only the INITIAL cold-boot lock.
     * Explicit Lock remains visible and requires Enter to unlock. */
    lockscreen_boot_autologin();
    modal_loop(lockscreen_is_unlocked, lockscreen_render, lockscreen_input);

    /* Same for the lockscreen → desktop handoff.                          */
    kbd_drain(); mouse_drain();
    outb(0xE9, 'H'); /* QEMU: user authenticated and desktop entered */

    /* First time the user reaches the desktop, slide the Help drawer
     * open automatically so they discover the F1/F2/F12 shortcuts and
     * mouse / window gestures immediately.  diskdb_save() in
     * helppanel_handle_*() flips SET.help_seen so it stays dismissed.  */
    /* First-boot Help remains available from the ? glyph, but must not
     * cover the upper-right window controls on every fresh desktop. */
    helppanel_close();

    /* main loop: paced to PIT — wait for at least 1 tick before next frame */
    u32 last = g_ticks;
    for (;;) {
        market_poll(); /* bounded COM1 input: no blocking network I/O */
        fpassword_tick();
        os_update_poll(); /* bounded COM2 replies, timed automatic checks */
        if (g_panic) { render_panic_overlay(); gfx_present();
                       for (;;) __asm__ volatile ("hlt"); }

        /* Sign out / Sleep from the power menu set lockscreen back to
         * locked — re-enter the lockscreen modal until unlocked again.   */
        if (!lockscreen_is_unlocked()) {
            /* Network is device-level and stays connected through lock/sleep.
             * The single PMK is volatile and cleared on explicit disconnect. */
            mode_personal_reset();
            apps_close_all();
            if (launchpad_is_open()) launchpad_close();
            power_menu_close();
            kbd_drain(); mouse_drain();
            modal_loop(lockscreen_is_unlocked, lockscreen_render, lockscreen_input);
            kbd_drain(); mouse_drain();
            last = g_ticks;
        }

        i32 k;
        while ((k = kbd_poll()) != -1) {
            /* OBS-style global hotkeys still work when Falco is focused. */
            if(capture_studio_hotkey(k)) continue;
#ifdef FALCON_QEMU_AEROFLOW_TEST
            /* Test-only native palette cycle. The shipping OS switches
             * themes through Settings; F10 is NOT a secret user shortcut. */
            if(k==KEY_F10){
                SET.theme=(theme_t)(((u32)SET.theme+1u)%THEME_COUNT);
                outb(0xE9,'A');outb(0xE9,(u8)('0'+SET.theme));
                continue;
            }
#endif
            /* Power menu absorbs all keys while open (Esc / arrows / Enter). */
            if (power_menu_is_open()) { power_menu_handle_key(k); continue; }
            /* Help drawer absorbs everything except F-keys so the user
             * can still reach Power / Launchpad / kernel toggle from it. */
            if (helppanel_is_open() && k != KEY_F1 && k != KEY_F2 && k != KEY_F12) {
                helppanel_handle_key(k); continue;
            }
            /* F1 now opens/closes contextual Help; never exits desktop. */
            if (k == KEY_F1) {
                desktop_menu_close();
                if (helppanel_is_open())helppanel_close();
                else helppanel_open();
                continue;
            }
            if (k == KEY_F2) {
                desktop_menu_close();
                if (launchpad_is_open()) launchpad_close();
                else                     launchpad_open();
                continue;
            }
            if (k == KEY_F12) {
                desktop_menu_close();
                if (launchpad_is_open()) launchpad_close();
                power_menu_open();
                continue;
            }
            if (launchpad_is_open()) {
                launchpad_input(k);
                continue;
            }
            mode_personal_input(k);
        }

        i32 wheel=mouse_consume_wheel();
        if(wheel&&!power_menu_is_open()&&!helppanel_is_open()&&!launchpad_is_open())
            apps_mouse_wheel(wheel);

        /* Mouse: power menu > help drawer > menubar glyphs > desktop.
         *
         * Important: the help drawer must NOT swallow clicks that fall
         * outside its 420-px right-edge panel.  Earlier builds consumed
         * any click while the drawer was up, which silently ate the
         * very first traffic-light / dock click new users tried.  Now
         * an outside click closes the drawer AND falls through to the
         * normal WM / dock / desktop pipeline so the same click also
         * does what the user expected (open Calculator, click a traffic
         * light, etc.).                                                  */
        {
            i32 mx, my; bool ml; mouse_get(&mx, &my, &ml);
            (void)ml;
            if (power_menu_is_open()) {
                bool edge = mouse_consume_click();
                (void)power_menu_handle_mouse(mx, my, edge);
            } else if (mouse_peek_click() && menu_bar_power_hit(mx, my)) {
                (void)mouse_consume_click();   /* swallow */
                desktop_menu_close();
                power_menu_open();
            } else if (mouse_peek_click() && main_help_glyph_hit(mx, my)) {
                (void)mouse_consume_click();
                desktop_menu_close();
                if (helppanel_is_open()) helppanel_close();
                else                     helppanel_open();
            } else if (helppanel_is_open()) {
                /* peek (don't consume) so an outside click can still
                 * reach the WM / dock / desktop after dismissing the
                 * drawer.                                                */
                i32 panel_x = (i32)FB.width - 420;
                bool inside = (mx >= panel_x);
                bool edge   = mouse_peek_click();
                if (inside && edge) {
                    (void)mouse_consume_click();
                    (void)helppanel_handle_mouse(mx, my, true);
                } else if (edge) {
                    /* outside click: dismiss drawer but DO NOT consume
                     * the click — let the WM / dock see it normally.   */
                    helppanel_close();
                }
            }
            /* else: leave the click in the queue; personal/dev paths will
             * consume it themselves (desktop pins, WM, etc.).             */
        }

        gfx_wallpaper();

        mode_personal_render(g_tick);

        if (launchpad_is_open()) launchpad_render(g_tick);

        draw_menu_bar();
        helppanel_render(g_tick);                /* slides in/out      */
        if (power_menu_is_open()) power_menu_render(g_tick);
        gfx_apply_viewport();
        draw_cursor();

        gfx_present();
        static bool desktop_reported=false;
        if(!desktop_reported){const char*s="\nSHELL:DESKTOP\n";while(*s)outb(0xE9,(u8)*s++);desktop_reported=true;}
        /* Capture exactly the COMPOSITED frame, including the real Falco
         * browser and mouse cursor, and maintain a bounded native replay. */
        capture_studio_after_present();
#ifdef FALCON_QEMU_UI_GALLERY
        /* Only emit a framebuffer-proof marker after the complete frame
         * was painted with Launchpad closed. 'g'+appId verifies native app
         * content, not a stale popup or an app-open event alone. */
        if (!launchpad_is_open() && apps_active() >= 0) {
            outb(0xE9,'g');
            outb(0xE9,(u8)('A'+apps_active()));
        }
#endif
        g_tick++;
        audio_pcm_poll();
        media_tick();
        native_net_poll(); /* poll current authenticated interface */
        network_center_tick(); /* recover lost station only outside blocking protocol callbacks */
        fmail_tick(); /* at most one scheduled request; never in lockscreen or render */
        fvm_tick();        /* cooperative, bounded application scheduling */
        /* One bounded copy-on-write SHFS record at most every 0.1 seconds. */
        if ((g_tick % 5u) == 0u) pfs_sync_step();

        /* pace at ~50 FPS (every 2 PIT ticks) — halt CPU between frames     */
        while (g_ticks - last < 2) __asm__ volatile ("hlt");
        last = g_ticks;
    }
}

/* FalconBoot is the sole supported kernel entry. */
