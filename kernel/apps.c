/* =============================================================================
 *  FalconOS — application framework (Personal kernel, v4 "Lumen")
 * -----------------------------------------------------------------------------
 *  12 self-contained mini-apps surfaced through the dock & Launchpad.  Each
 *  app has a name, dock tint, render() callback for window contents, optional
 *  input() callback, and an icon glyph drawer.
 *
 *  Built-in apps (12):
 *      Home       - quick-link cards
 *      Files      - in-memory file browser
 *      Clock      - analog dial driven by PIT uptime
 *      Stats      - live tsc / uptime / RAM
 *      About      - system info & credits
 *      Terminal   - fake POSIX-style prompt
 *      Calculator - 4-fn arithmetic (keyboard input)
 *      Settings   - toggles & accent color preview
 *      Notes      - free-form note pad (keyboard input)
 *      Calendar   - month grid with PIT-driven "today"
 *      Gallery    - color swatches for the Lumen palette
 *      Browser    - fake URL bar + bookmark cards
 * ============================================================================= */
#include "falcon.h"
extern bool falcon_rtl8723be_detected(void);
extern void falcon_wifi_boot_report(char*,u32);
#include "shfs.h"
#include "fapp_sdk.h"
#include "fapp_ui.h"
#include "falco_theme.h"
#include "falco_html_text.h"
#include "falco_miniweb.h"
#include "falco_image.h"
#include "falco_http.h"
#include "download_name.h"
#include "rtl8723be_native.h"
#include "largefs.h"
#include "media_format.h"
#include "media_view.h"
#include "mp4_mjpeg.h"
#include "falco_source_buffer.h"
#include "../boot/falcon_boot_abi.h"
extern struct falcon_boot_devices falcon_boot_devices;
extern u32 falcon_power_hints;
extern struct falcon_boot_telemetry falcon_telemetry;
#include "../workers/falco_mp3_abi.h"
#include "../workers/falco_avc_aac_abi.h"
#include "../workers/falco_adts.h"
#ifdef FALCON_IMAGE_WORKER
extern bool falco_mp3_isolated(const fm3_request*,const u8*,fm3_result*);
extern bool falco_image_decode_isolated(const u8*,u32,u32*,u32*,u32*);
extern bool falco_jpeg565_isolated(const u8*,u32,u8*,u32,u32);
extern bool falco_avc_isolated(const favc_request*,const u8*,u8*);
extern bool falco_aac_isolated(const faac_request*,const u8*,faac_result*);
#endif
#include "fpassword.h"
#include "version.h"
#include "calendar_math.h"
#include "aeroflow.h"
#include "native_clipboard.h"
#define FALCON_QR_KERNEL
#include "qrcodegen.h"
#undef FALCON_QR_KERNEL

static fc_clipboard os_clip;
/* Whole-field shortcuts for simple append-only text inputs. No multiline
 * paste into the command prompt or URL bar; pasted text never submits. */
static bool clip_field(char *text,i32 *len,i32 cap,i32 key,bool multiline){
    if(!(kbd_mod_state()&KMOD_CTRL))return false;
    if(key=='c'||key=='C'||key=='x'||key=='X'){
        if(*len>0&&fc_clip_set(&os_clip,text,*len,0)&&(key=='x'||key=='X')){
            text[0]=0;*len=0;
        }
        return true;
    }
    if(key=='v'||key=='V'){
        if(os_clip.len&&!os_clip.sensitive)
            (void)fc_edit_replace(text,len,cap,*len,*len,os_clip.text,os_clip.len,multiline,0);
        return true;
    }
    return false;
}
static i32 active_app = -1;
#define CODEDIUM_APP_ID 18
static void code_review_wipe(void);
static bool code_designer;
static i32 code_drag=-1;
static void fapp_clear_contexts(void);
static u32 open_at_ms = 0;     /* used for slide-in animation */
static i32 minimized_app = -1; /* last app sent to dock by yellow light */
static void falco_set_query(const char *q);
static void falco_open_site(const char *address);
static void falco_open_site_host(const char *address);
static void chrome_input_key(i32 key);
static void browser_open_vault(void);
static void nc_wipe(void);
static void chrome_focus_url(void);
static void render_browser(i32 x,i32 y,i32 w,i32 h,u32 frame);
static void market_launch(i32 i);
static void files_launch_pkg_for(const char*,i32);
static void apps_open_window(i32);
static i32 builtin_app_count(void);

/* ---- Contour native window stack (up to 4 simultaneous application windows).
 * No heap / GPU dependency. Each built-in app remains a singleton, but
 * different applications can be shown, positioned and focused concurrently.
 * Geometry lives per window; the selected window alone receives keyboard
 * and mouse events. This is OS framebuffer code, not the web preview. */
#define WM_MAX_WINDOWS 8
typedef struct { i32 app, dx, dy, dw, dh; bool maximized, minimized, desktop_hidden; } wm_slot_t;
static wm_slot_t wm_slots[WM_MAX_WINDOWS];
static i32 wm_slot_count;
static i32 wm_dx, wm_dy, wm_dw, wm_dh;
static bool wm_max, wm_dragging, wm_resizing, wm_passive_paint, wm_modal;
static i32 wm_drag_grab_x, wm_drag_grab_y;
static i32 wm_resize_grab_x, wm_resize_grab_y;
static i32 wm_resize_start_w, wm_resize_start_h;
static i32 wm_resize_left,wm_resize_top;
static u8 wm_resize_edges;
static i32 wm_snap_hint;
static bool wm_window_rect(i32*,i32*,i32*,i32*);

static bool wm_click_enabled(void) {
    if(wm_modal||wm_passive_paint||!mouse_peek_click())return false;
    i32 x,y,w,h,mx,my;bool held;
    if(!wm_window_rect(&x,&y,&w,&h))return false;
    mouse_get(&mx,&my,&held);
    return mx>=x&&mx<x+w&&my>=y+44&&my<y+h;
}
bool fpassword_click_enabled(void){return active_app==22&&wm_click_enabled();}
bool fmail_click_enabled(void){return active_app==24&&wm_click_enabled();}
static void wm_store_top(void) {
    if (wm_slot_count <= 0 || active_app < 0) return;
    wm_slot_t *w=&wm_slots[wm_slot_count-1];
    w->dx=wm_dx; w->dy=wm_dy; w->dw=wm_dw; w->dh=wm_dh;
    w->maximized=wm_max;
}
static void wm_load_top(void) {
    if (wm_slot_count <= 0) {
        active_app=-1; code_review_wipe();code_drag=-1;wm_dx=wm_dy=wm_dw=wm_dh=0; wm_max=false;
        return;
    }
    const wm_slot_t *w=&wm_slots[wm_slot_count-1];
    active_app=w->minimized?-1:w->app;
    if(active_app!=CODEDIUM_APP_ID){code_review_wipe();code_drag=-1;}
    wm_dx=w->dx; wm_dy=w->dy;
    wm_dw=w->dw; wm_dh=w->dh; wm_max=w->maximized;
}
static void wm_raise(i32 index) {
    if (index<0||index>=wm_slot_count)return;
    wm_store_top();
    if(index==wm_slot_count-1){
        wm_slots[index].minimized=false;wm_slots[index].desktop_hidden=false;wm_load_top();return;
    }
    wm_slot_t raised=wm_slots[index];
    raised.minimized=false;raised.desktop_hidden=false;
    for(i32 j=index;j<wm_slot_count-1;j++) wm_slots[j]=wm_slots[j+1];
    wm_slots[wm_slot_count-1]=raised;
    wm_load_top();
    wm_dragging=wm_resizing=false;
    open_at_ms=pit_ms();
}
static void wm_minimize_top(void) {
    if(wm_slot_count<=0 || active_app<0)return;
    wm_store_top();
    wm_slot_t hidden=wm_slots[wm_slot_count-1];
    hidden.minimized=true;hidden.desktop_hidden=false;
    for(i32 j=wm_slot_count-1;j>0;j--)wm_slots[j]=wm_slots[j-1];
    wm_slots[0]=hidden;
    minimized_app=hidden.app;
    wm_load_top();
    wm_dragging=wm_resizing=false;
}
void apps_window_minimize(void){wm_minimize_top();}
void apps_show_desktop(void){
    wm_store_top();bool visible=false;for(i32 j=0;j<wm_slot_count;j++)if(!wm_slots[j].minimized)visible=true;
    if(visible){for(i32 j=0;j<wm_slot_count;j++)if(!wm_slots[j].minimized){wm_slots[j].minimized=true;wm_slots[j].desktop_hidden=true;}}
    else{
        for(i32 j=0;j<wm_slot_count;j++)if(wm_slots[j].desktop_hidden){wm_slots[j].desktop_hidden=false;wm_slots[j].minimized=false;}
        /* Restore focus to the top visible window. */
        for(i32 j=wm_slot_count-1;j>=0;j--)if(!wm_slots[j].minimized){wm_raise(j);break;}
    }
    wm_load_top();wm_dragging=wm_resizing=false;wm_snap_hint=0;
}
i32 apps_window_count(void) {return wm_slot_count;}
i32 apps_window_id(i32 j){return j>=0&&j<wm_slot_count?wm_slots[j].app:-1;}
bool apps_window_hidden(i32 j){return j>=0&&j<wm_slot_count&&wm_slots[j].minimized;}
void apps_window_focus(i32 j){if(j>=0&&j<wm_slot_count)wm_raise(j);}
void apps_window_cycle(void){
    if(wm_slot_count<=0)return;
    if(active_app<0){wm_raise(wm_slot_count-1);return;}
    if(wm_slot_count>1)wm_raise(0);
}
void apps_window_modal(bool open){
    wm_modal=open;
    if(open)wm_dragging=wm_resizing=false;
}
bool apps_is_open(i32 app) {
    for(i32 j=0;j<wm_slot_count;j++)if(wm_slots[j].app==app)return true;
    return false;
}
void apps_open(i32 app) {
    if(app<0||app>=apps_count())return;
    if(app!=22&&active_app==22)fpassword_lock();
    if(app==22||app==24)capture_studio_privacy_pause();
    if(app>=builtin_app_count()){
        i32 idx=app-builtin_app_count();
        if(apps_is_open(app)){apps_open_window(app);return;}
        if(market_installed(idx))market_launch(idx);
        else {apps_open(2);market_download(idx);}
        return;
    }
    apps_open_window(app);
}
static void apps_open_window(i32 app) {
    if(app<0||app>=apps_count())return;
    /* Never allow a translucent help sheet to consume the next click
     * intended for the opened window's titlebar traffic lights. */
    if(helppanel_is_open())helppanel_close();
    if(app==2&&!market_catalog_fresh())market_refresh(); /* keep verified catalog on reopen; F5 refreshes */
    wm_store_top();
    for(i32 j=0;j<wm_slot_count;j++) {
        if(wm_slots[j].app==app) {
            wm_raise(j);
            minimized_app=-1; open_at_ms=pit_ms();
            outb(0xE9,'z');outb(0xE9,(u8)('A'+app));
            outb(0xE9,'n');outb(0xE9,(u8)('0'+wm_slot_count));
            return;
        }
    }
    if(wm_slot_count==WM_MAX_WINDOWS)return; /* never silently discard open windows */
    /* Stagger windows across the desktop instead of stacking every title
     * bar on top of the same place.  Keeps background windows selectable. */
    static const i32 x_off[8]={-190,145,-115,220,-240,70,-75,175};
    static const i32 y_off[8]={-95,-35,45,105,0,80,115,-115};
    i32 cascade=wm_slot_count;
    wm_slot_t item={.app=app,.dx=x_off[cascade],.dy=y_off[cascade],
                    .dw=0,.dh=0,.maximized=(app==13||app==24),.minimized=false};
    wm_slots[wm_slot_count++]=item;
    wm_load_top();
    if(app==2)outb(0xE9,'S');
    outb(0xE9,'z');outb(0xE9,(u8)('A'+app));
    outb(0xE9,'n');outb(0xE9,(u8)('0'+wm_slot_count));
    minimized_app=-1; open_at_ms=pit_ms();
    wm_dragging=wm_resizing=false;
}
void apps_close(void) {
    if(active_app==21)nc_wipe();
    if(active_app==22)fpassword_lock();
    if(wm_slot_count>0&&active_app>=0)wm_slot_count--;
    if(minimized_app==active_app)minimized_app=-1;
    wm_load_top();
    wm_dragging=wm_resizing=false;
}
bool apps_close_id(i32 id){
    if(id==active_app&&id>=0){apps_close();return true;}
    wm_store_top();
    for(i32 j=0;j<wm_slot_count;j++)if(wm_slots[j].app==id){
        if(id==21)nc_wipe();if(id==22)fpassword_lock();
        for(i32 k=j;k+1<wm_slot_count;k++)wm_slots[k]=wm_slots[k+1];
        wm_slot_count--;wm_load_top();wm_dragging=wm_resizing=false;
        if(minimized_app==id)minimized_app=-1;
        return true;
    }
    return false;
}
i32 apps_active(void) {return active_app;}
i32 apps_minimized(void) {return minimized_app;}
void apps_close_all(void) {
    fc_clip_clear(&os_clip);
    fpassword_lock();
    fmail_reset();
    falco_tabs_clear();
    code_review_wipe();
    fapp_clear_contexts();
    nc_wipe();
    wm_slot_count=0;wm_dx=wm_dy=wm_dw=wm_dh=0;
    active_app=-1;minimized_app=-1;wm_max=false;
    wm_dragging=wm_resizing=wm_modal=false;
}

/* ===== icon glyphs ======================================================== */
static void icon_home(i32 cx, i32 cy)
{
    /* solid rounded square + cleaner roofline + door */
    gfx_round_rect(cx - 16, cy - 14, 32, 30, 6, PAL_ACCENT);
    /* white roof triangle */
    for (i32 dy = -14; dy <= -4; dy++) {
        i32 half = 14 + dy;            /* widens as dy moves toward -4 */
        gfx_rect(cx - half, cy + dy, half * 2 + 1, 1, 0xFFFFFF);
    }
    /* white door */
    gfx_round_rect(cx - 4, cy + 2, 8, 12, 2, 0xFFFFFF);
    gfx_pixel(cx + 2, cy + 8, PAL_ACCENT);
}
static void icon_files(i32 cx, i32 cy)
{
    /* manila folder with tab + page peeking out */
    gfx_round_rect(cx - 16, cy - 12, 14, 6, 3, 0xFFC56C);
    gfx_round_rect(cx - 16, cy -  8, 32, 22, 4, 0xFFD58A);
    gfx_round_rect(cx - 12, cy -  4, 24, 14, 3, 0xFFFFFF);
    gfx_rect(cx - 9, cy +  0, 18, 1, 0xC8AA80);
    gfx_rect(cx - 9, cy +  4, 14, 1, 0xC8AA80);
}
static void icon_clock(i32 cx, i32 cy)
{
    /* circular dial with 12 tick marks + hour & minute hands */
    gfx_circle(cx, cy, 17, PAL_TEXT);
    gfx_circle(cx, cy, 15, 0xFFFFFF);
    gfx_pixel(cx,      cy - 12, PAL_TEXT);
    gfx_pixel(cx,      cy + 12, PAL_TEXT);
    gfx_pixel(cx - 12, cy,      PAL_TEXT);
    gfx_pixel(cx + 12, cy,      PAL_TEXT);
    gfx_line(cx, cy, cx,     cy -  9, PAL_TEXT);   /* hour   */
    gfx_line(cx, cy, cx + 8, cy +  3, COL_ERR);    /* minute */
    gfx_circle(cx, cy, 2, COL_ERR);
}
static void icon_stats(i32 cx, i32 cy)
{
    /* tinted card behind stepped bars */
    gfx_round_rect(cx - 16, cy - 14, 32, 28, 5, PAL_PANEL_DEEP);
    for (i32 i = 0; i < 5; i++) {
        i32 h = 4 + (i * 3);
        u32 c = (i == 4) ? COL_OK : (i >= 2 ? PAL_ACCENT : COL_WARN);
        gfx_round_rect(cx - 12 + i * 5, cy + 9 - h, 3, h, 1, c);
    }
}
static void icon_about(i32 cx, i32 cy)
{
    /* falcon emblem — accent-tinted disc with stylised wing */
    gfx_circle(cx, cy, 17, PAL_ACCENT);
    gfx_circle(cx, cy, 14, 0xFFFFFF);
    gfx_line(cx - 8, cy + 4, cx + 4, cy - 6, PAL_ACCENT);
    gfx_line(cx - 4, cy + 4, cx + 8, cy - 2, PAL_ACCENT);
    gfx_pixel(cx + 6, cy - 4, COL_ERR);
}
static void icon_term(i32 cx, i32 cy)
{
    /* dark window with chrome strip + prompt cursor */
    gfx_round_rect(cx - 16, cy - 13, 32, 26, 4, 0x10141C);
    gfx_rect(cx - 16, cy - 13, 32, 5, 0x1B2129);
    gfx_circle(cx - 12, cy - 11, 1, COL_ERR);
    gfx_circle(cx -  8, cy - 11, 1, COL_WARN);
    gfx_circle(cx -  4, cy - 11, 1, COL_OK);
    gfx_text(cx - 12, cy - 4, ">_", COL_OK);
}
static void icon_calc(i32 cx, i32 cy)
{
    /* rounded body with screen + 3x3 keypad + accent equals */
    gfx_round_rect(cx - 15, cy - 15, 30, 30, 5, PAL_PANEL);
    gfx_round_rect(cx - 11, cy - 11, 22,  7, 2, 0x202836);
    for (i32 i = 0; i < 3; i++)
        for (i32 j = 0; j < 3; j++) {
            u32 c = (i == 2 && j == 2) ? PAL_ACCENT : PAL_TEXT_DIM;
            gfx_round_rect(cx - 11 + j * 7, cy + 0 + i * 5, 5, 3, 1, c);
        }
}
static void icon_settings(i32 cx, i32 cy)
{
    /* 8-tooth gear: outer flange ring + inner accent core */
    gfx_circle(cx, cy, 15, PAL_PANEL_DEEP);
    /* teeth around 8 cardinal positions */
    static const i32 TX[8] = { 0, 11, 14, 11,  0,-11,-14,-11 };
    static const i32 TY[8] = {-14,-11, 0, 11, 14, 11,  0,-11 };
    for (i32 a = 0; a < 8; a++)
        gfx_round_rect(cx + TX[a] - 2, cy + TY[a] - 2, 5, 5, 1, PAL_PANEL_DEEP);
    gfx_circle(cx, cy, 11, PAL_PANEL);
    gfx_circle(cx, cy,  5, PAL_ACCENT);
    gfx_circle(cx, cy,  2, 0xFFFFFF);
}
static void icon_notes(i32 cx, i32 cy)
{
    /* paper card with yellow highlight strip + ruled lines */
    gfx_round_rect(cx - 14, cy - 14, 28, 28, 4, 0xFFFFFF);
    gfx_rect(cx - 14, cy - 14, 28, 6, 0xFFE082);
    gfx_rect(cx - 11, cy -  4, 22, 1, PAL_TEXT_FAINT);
    gfx_rect(cx - 11, cy +  0, 18, 1, PAL_TEXT_FAINT);
    gfx_rect(cx - 11, cy +  4, 22, 1, PAL_TEXT_FAINT);
    gfx_rect(cx - 11, cy +  8, 14, 1, PAL_TEXT_FAINT);
}
static void icon_calendar(i32 cx, i32 cy)
{
    /* page with red header band + binding tabs + day grid */
    gfx_round_rect(cx - 14, cy - 14, 28, 28, 4, 0xFFFFFF);
    gfx_round_rect(cx - 14, cy - 14, 28,  9, 4, COL_ERR);
    gfx_rect(cx - 9, cy - 16, 2, 4, PAL_TEXT);
    gfx_rect(cx + 7, cy - 16, 2, 4, PAL_TEXT);
    for (i32 r = 0; r < 3; r++)
        for (i32 c = 0; c < 5; c++)
            gfx_round_rect(cx - 11 + c * 5, cy - 2 + r * 5, 3, 3, 1,
                            (r == 1 && c == 2) ? PAL_ACCENT : PAL_TEXT_FAINT);
}
static void icon_gallery(i32 cx, i32 cy)
{
    /* photo frame with mountains + sun */
    gfx_round_rect(cx - 16, cy - 13, 32, 26, 4, 0xFFFFFF);
    gfx_round_rect(cx - 14, cy - 11, 28, 22, 3, 0x9CC2EE);
    gfx_circle(cx + 6, cy - 5, 3, 0xFFD580);
    /* triangular mountains */
    for (i32 i = 0; i < 8; i++)
        gfx_rect(cx - 12 + i, cy + 1 - i, 3, i + 1, 0x4F6E92);
    for (i32 i = 0; i < 6; i++)
        gfx_rect(cx - 4 + i, cy + 3 - i, 3, i + 1, 0x344C6E);
}
static void icon_browser(i32 cx, i32 cy)
{
    /* Chrome-style multi-colour wheel: red / yellow / green outer ring,
     * blue centre dot. Drawn with three pie wedges + a centre fill so
     * the silhouette reads as Chrome at any size.                       */
    gfx_circle(cx, cy, 16, 0xF8F8F8);                 /* white halo     */
    gfx_circle_a(cx, cy, 14, 0xEA4335, 0xFF);         /* red top-left   */
    /* mask out top-right with yellow                                    */
    for (i32 dy = -14; dy <= 0; dy++)
        for (i32 dx = 0; dx <= 14; dx++)
            if (dx*dx + dy*dy <= 14*14)
                gfx_pixel(cx + dx, cy + dy, 0xFBBC04);
    /* mask out bottom half with green                                  */
    for (i32 dy = 1; dy <= 14; dy++)
        for (i32 dx = -14; dx <= 14; dx++)
            if (dx*dx + dy*dy <= 14*14)
                gfx_pixel(cx + dx, cy + dy, 0x34A853);
    gfx_circle(cx, cy, 6, 0x4285F4);                  /* blue centre    */
    gfx_circle_outline(cx, cy, 6, 0xFFFFFF);
}
static void icon_falco(i32 cx, i32 cy)
{
    /* Falco mark: blue dragon head in a rounded badge. */
    gfx_round_rect(cx - 16, cy - 16, 32, 32, 8, 0x163C8C);
    gfx_round_outline(cx - 16, cy - 16, 32, 32, 8, PAL_HAIRLINE);
    gfx_circle(cx - 3, cy + 2, 11, 0x2A66F5);
    gfx_circle(cx + 7, cy - 5, 7, 0x2A66F5);
    gfx_circle(cx + 11, cy - 12, 3, 0xBDE2FF);
    gfx_line(cx - 10, cy + 10, cx - 15, cy + 15, 0x123A9C);
    gfx_line(cx - 7,  cy + 5,  cx - 15, cy + 8, 0x123A9C);
}
static void icon_store(i32 cx, i32 cy)
{
    /* shopping bag with "P" */
    gfx_round_rect(cx - 12, cy - 8, 24, 18, 3, COL_PANEL);
    gfx_line(cx - 8, cy - 8, cx - 8, cy - 14, COL_PANEL);
    gfx_line(cx + 8, cy - 8, cx + 8, cy - 14, COL_PANEL);
    gfx_line(cx - 8, cy - 14, cx + 8, cy - 14, COL_PANEL);
    gfx_text_centered(cx, cy - 6, "P", COL_ACCENT);
}
static void icon_updates(i32 cx, i32 cy)
{
    /* downward refresh arrow */
    gfx_round_rect(cx - 13, cy - 12, 26, 20, 4, PAL_PANEL_DEEP);
    gfx_round_outline(cx - 13, cy - 12, 26, 20, 4, PAL_HAIRLINE);
    gfx_line(cx - 5, cy - 8, cx, cy + 8, PAL_ACCENT);
    gfx_line(cx + 5, cy - 8, cx, cy + 8, PAL_ACCENT);
    gfx_line(cx - 10, cy + 6, cx + 10, cy + 6, PAL_ACCENT);
}
static void icon_video(i32 cx, i32 cy)
{
    gfx_round_rect(cx - 16, cy - 12, 32, 24, 6, 0x10141C);
    gfx_round_outline(cx - 16, cy - 12, 32, 24, 6, PAL_HAIRLINE);
    for (i32 y = -9; y <= 9; y++)
        for (i32 x = -13; x <= 13; x++) {
            u8 a = (u8)(120 + ((x + 13) * 80) / 26);
            gfx_pixel_a(cx + x, cy + y, PAL_ACCENT, a);
        }
    for (i32 y = -5; y <= 5; y++)
        for (i32 x = -2; x <= 6; x++)
            if (x + y / 2 >= -2 && x - y / 2 <= 6)
                gfx_pixel(cx + x, cy + y, 0xFFFFFF);
}
static void icon_heroic(i32 cx, i32 cy)
{
    gfx_round_rect(cx - 16, cy - 16, 32, 32, 8, 0x1E2635);
    gfx_round_outline(cx - 16, cy - 16, 32, 32, 8, PAL_HAIRLINE);
    gfx_text_centered(cx, cy - 8, "H", PAL_ACCENT);
    gfx_rect(cx - 8, cy + 2, 16, 2, 0x34A853);
    gfx_rect(cx - 6, cy + 6, 12, 2, 0xFBBC04);
    gfx_rect(cx - 4, cy + 10, 8, 2, 0xEA4335);
}

/* ===== app render functions ============================================== */

/* shared section header */
static void section(i32 wx, i32 wy, const char *title, const char *subtitle)
{
    gfx_text(wx + 24, wy + 6,  title,    PAL_TEXT);
    gfx_text(wx + 24, wy + 28, subtitle, PAL_TEXT_DIM);
}

/* --- Home: quick-link cards ---------------------------------------------- */
static void render_home(i32 wx, i32 wy, i32 ww, i32 wh, u32 frame)
{
    (void)frame;
    section(wx, wy,
            T("Welcome to FalconOS", "FalconOS'a hoş geldiniz"),
            T("Quick links", "Hızlı bağlantılar"));

    const char *c0 = T("Recent docs", "Son dosyalar");
    const char *c1 = T("System info", "Sistem bilgisi");
    const char *c2 = T("Network", "Ağ");
    const char *c3 = T("Theme", "Tema");
    const char *s0 = T("open last 5", "dosya demo");
    const char *s1 = T("uptime / RAM map", "çalışma / RAM");
    const char *s2 = T("no driver yet — virtio-net roadmap", "sürücü yok — virtio-net");
    const char *s3 = T("Liquid Glass default", "Liquid Glass varsayılan");
    const char *cards[] = { c0, c1, c2, c3 };
    const char *subs[]  = { s0, s1, s2, s3 };
    const u32   tints[]    = { PAL_ACCENT, COL_OK, COL_WARN, COL_PURPLE };

    i32 cw = (ww - 72) / 2;
    i32 ch = (wh - 100) / 2;
    for (i32 i = 0; i < 4; i++) {
        i32 r = i / 2, c = i % 2;
        i32 x = wx + 24 + c * (cw + 16);
        i32 y = wy + 60 + r * (ch + 16);
        gfx_round_rect_a(x, y, cw, ch, 12, PAL_PANEL_DEEP, 255);
        gfx_round_outline(x, y, cw, ch, 12, PAL_HAIRLINE);
        gfx_circle(x + 26, y + 24, 12, tints[i]);
        gfx_text(x + 50, y + 12, cards[i], PAL_TEXT);
        gfx_text(x + 50, y + 36, subs[i],  PAL_TEXT_DIM);
    }
}

/* --- Files: live SHFS browser with real folders and a searchable list. ---
 * This UI never fabricates files; only SHFS enumerated entries are displayed.
 * F4 search, Left/Right locations, Up/Down scroll. The same exact file state
 * is shared with Notes, Codedium and downloaded FAPP/1 packages. */
static i32 files_scroll, files_scope;
static char files_selected[SHFS_PATH],files_last_click_path[SHFS_PATH];
static u32 files_last_click_ms;
static const char *files_action_status="Double click .app.pkg to review setup";
static char setup_path[SHFS_PATH];
static void files_prepare_pkg(const char*);
static bool media_open_path(const char*,bool);
#if defined(FALCON_IMAGE_WORKER) && defined(FALCON_QUICKJS_WORKER)
static bool media_open_web_staged(void);
#endif
static void media_wallpaper_clear(void);
static bool media_suffix(const char*,const char*);
static bool media_is_image(const char*);
static bool media_is_file(const char*);
static void market_trim(i32,i32,const char*,i32,u32);
#ifdef FALCON_QEMU_BROWSER_TEST
static bool media_test_seed(void);
#endif
static void web_foreach_extra(void (*cb)(const char*,bool,u32,void*),void*);
static char files_detail[128];
#define FAPP_RUNNER_APP_ID 19  /* appended after original 19 builtin apps */
#define FAPP_GUI_BUTTONS FSDK_BUTTONS
typedef struct {char caption[30];char command[181];} fapp_gui_button_t;
typedef struct {
    char title[48],source[SHFS_PATH],output[12][80];
    bool valid,frozen,custom;
    fapp_gui_button_t buttons[FAPP_GUI_BUTTONS];
    i32 button_count,button_selected;
    char heading[70],description[164];
    fsdk_state sdk;
    fui_spec ui;
    i32 ui_page,widget_cursor,result_cursor,action_status,input_focus;
} fapp_context_t;
static fapp_context_t FAPP_CONTEXTS[49];
static fapp_context_t *FAPP_CTX=&FAPP_CONTEXTS[0];
static void fapp_clear_contexts(void){k_memset(FAPP_CONTEXTS,0,sizeof FAPP_CONTEXTS);FAPP_CTX=&FAPP_CONTEXTS[0];}
static void fapp_select_context(i32 app){
    i32 idx=app>=builtin_app_count()?app-builtin_app_count()+1:0;
    if(idx<0||idx>=49)idx=0;
    FAPP_CTX=&FAPP_CONTEXTS[idx];
}
#define fapp_running_title (FAPP_CTX->title)
#define fapp_running_source (FAPP_CTX->source)
#define fapp_running_output (FAPP_CTX->output)
#define fapp_running_valid (FAPP_CTX->valid)
#define fapp_running_output_frozen (FAPP_CTX->frozen)
#define fapp_gui_custom (FAPP_CTX->custom)
#define fapp_buttons (FAPP_CTX->buttons)
#define fapp_button_count (FAPP_CTX->button_count)
#define fapp_button_selected (FAPP_CTX->button_selected)
#define fapp_gui_heading (FAPP_CTX->heading)
#define fapp_gui_description (FAPP_CTX->description)
static void fapp_gui_run_action(i32 index);
static void fapp_gui_input(i32 key);
static void files_launch_pkg(const char *path);

static bool files_search_mode;
static char files_root[SHFS_PATH];
static char files_filter[40];
static i32 files_filter_len;
static const char *FILES_ROOTS[5] = {
    "", "/home/falcon", "/home/falcon/Desktop", "/home/falcon/Downloads",
    "/home/falcon/apps"
};
static const char *FILES_LABELS[5] = {
    "All files", "Home", "Desktop", "Downloads", "Apps"
};
void apps_open_desktop_file(const char *path){
    if(!path||k_strncmp(path,SHFS_DESKTOP "/",sizeof(SHFS_DESKTOP "/")-1)!=0||k_strlen(path)>=SHFS_PATH||!shfs_lookup(path))return;
    files_scope=2;files_root[0]=0;files_scroll=0;files_search_mode=false;files_filter_len=0;files_filter[0]=0;setup_path[0]=0;
    k_strcpy(files_selected,path);apps_open(1);files_prepare_pkg(path);
}
static bool files_matches(const char *path) {
    const char *root=files_root[0]?files_root:FILES_ROOTS[files_scope];
    i32 root_len=k_strlen(root);
    /* Scope to child entries, not the folder itself; Downloads should
     * show downloaded app.pkg files immediately, not its own root row. */
    if(root_len && (k_strncmp(path,root,root_len)!=0 ||
        path[root_len]!='/'))return false;
    if(files_root[0])for(const char*p=path+root_len+1;*p;p++)if(*p=='/')return false;
    if(!files_filter_len)return true;
    for(i32 i=0;path[i];i++) {
        i32 j=0;
        while(files_filter[j]&&path[i+j]) {
            char a=path[i+j],b=files_filter[j];
            if(a>='A'&&a<='Z')a+=32;
            if(b>='A'&&b<='Z')b+=32;
            if(a!=b)break;
            j++;
        }
        if(!files_filter[j])return true;
    }
    return false;
}
static void files_input_key(i32 key) {
    if(setup_path[0]){
        if(key==KEY_F7){setup_path[0]=0;files_action_status="Setup canceled";return;}
        if(key==KEY_F8){
            shfs_ent_t *file=shfs_lookup(setup_path);
            if(file&&SET.active_user>=0&&SET.active_user==SET.default_user&&!market_catalog_fresh()&&net_connected())market_refresh();
            i32 idx=file?market_install_local(file->data,file->len):-1;
            files_action_status=market_status();setup_path[0]=0;
            if(idx>=0){i32 app=builtin_app_count()+idx;if(!desktop_pin_is_pinned(app))(void)desktop_pin_toggle(app);apps_open(app);}
        }else if(key==KEY_F9){char path[SHFS_PATH];k_strcpy(path,setup_path);setup_path[0]=0;files_launch_pkg(path);}
        return;
    }
    if(key==KEY_F4){files_search_mode=!files_search_mode;return;}
    if(files_search_mode){
        if(key==KEY_BACKSPACE){
            if(files_filter_len>0)files_filter[--files_filter_len]=0;
            files_scroll=0;
        }else{
            char bytes[4];i32 n=key_to_utf8(key,bytes);
            if(n>0&&files_filter_len+n<(i32)sizeof files_filter){
                for(i32 i=0;i<n;i++)files_filter[files_filter_len++]=bytes[i];
                files_filter[files_filter_len]=0;files_scroll=0;
            }
        }
        return;
    }
    if((key==KEY_BACKSPACE||key==KEY_LEFT)&&files_root[0]){
        i32 n=k_strlen(files_root);while(n>0&&files_root[n-1]!='/')n--;
        if(n>1)files_root[n-1]=0;else files_root[0]=0;
        files_scroll=0;files_selected[0]=0;return;
    }
    if(key==KEY_LEFT){files_scope=(files_scope+4)%5;files_root[0]=0;files_scroll=0;files_selected[0]=0;}
    if(key==KEY_RIGHT){files_scope=(files_scope+1)%5;files_root[0]=0;files_scroll=0;files_selected[0]=0;}
    if(key==KEY_F6&&files_selected[0]&&lfs_exists(files_selected)){
        files_action_status=lfs_verify(files_selected)?"Disk payload SHA-256 verified":"Disk payload verification FAILED";return;
    }
    if(key==KEY_F8&&(media_suffix(files_selected,".fvid")||media_suffix(files_selected,".mp4"))){(void)media_open_path(files_selected,true);return;}
    if(key==KEY_ENTER&&!files_search_mode){files_prepare_pkg(files_selected);return;}
    if(key==KEY_UP&&files_scroll>0)files_scroll--;
    if(key==KEY_DOWN&&files_scroll<SHFS_MAX_ENTRIES+128+LFS_SLOTS+4-1)files_scroll++;
}
typedef struct {
    i32 x,y,w,limit,row,seen,files,dirs,mx,my;
    bool clicked,consumed;
    char open_path[SHFS_PATH];
} file_draw_ctx_t;
static void files_size(u32 len,char *out){
    u32 unit=1;const char*label=" B";
    if(len>=1073741824u){unit=1073741824u;label=" GiB";}
    else if(len>=1048576u){unit=1048576u;label=" MiB";}
    else if(len>=1024u){unit=1024u;label=" KiB";}
    k_itoa(len/unit,out,10);if(unit>1){u32 at=(u32)k_strlen(out);out[at]='.';out[at+1]=(char)('0'+((u64)(len%unit)*10u/unit));out[at+2]=0;}
    k_strcat(out,label);
}
static void files_row(const char *path, bool is_dir, u32 len, void *ud) {
    file_draw_ctx_t *c=(file_draw_ctx_t *)ud;
    if(!files_matches(path))return;
    if(is_dir)c->dirs++;else c->files++;
    if(c->seen++<files_scroll||c->row>=c->limit)return;
    i32 y=c->y+c->row*37;
    bool selected=k_strcmp(files_selected,path)==0;
    gfx_round_rect_a(c->x,y,c->w,34,10,
        selected?PAL_ACCENT_DIM:((c->row&1)?PAL_PANEL:PAL_PANEL_DEEP),255);
    bool app_pkg=false;
    if(!is_dir){
        u32 size=(u32)k_strlen(path);
        app_pkg=size>=8u&&(k_strcmp(path+size-8u,".app.pkg")==0 || k_strcmp(path+size-8u,".app.kkg")==0);
    }
    gfx_round_rect(c->x+9,y+7,24,20,6,
        is_dir?0xF3BC5Du:(app_pkg?0x26A78Cu:0x548FEBu));
    gfx_text_centered(c->x+21,y+10,is_dir?"D":(app_pkg?"A":"F"),0xFFFFFFu);
    if(c->clicked&&!c->consumed&&c->mx>=c->x&&c->mx<c->x+c->w &&
       c->my>=y&&c->my<y+34){
        u32 now=pit_ms();
        bool double_click=k_strcmp(files_last_click_path,path)==0 &&
            now-files_last_click_ms>=45u && now-files_last_click_ms<=3200u;
        k_strcpy(files_selected,path);
        k_strcpy(files_last_click_path,path);
        files_last_click_ms=now;
        if(double_click)k_strcpy(c->open_path,path);
        (void)mouse_consume_click();
        c->consumed=true;
#ifdef FALCON_QEMU_UI_GALLERY
        outb(0xE9,'f');outb(0xE9,double_click?'2':'1');
#endif
    }
    const char *name=path;
    for(i32 i=0;path[i];i++)if(path[i]=='/'&&path[i+1])name=path+i+1;
    char clipped[53];i32 max=(c->w-135)/8;
    if(max<10)max=10;if(max>52)max=52;
    i32 k=0;while(name[k]&&k<max){clipped[k]=name[k];k++;}
    clipped[k]=0;
    gfx_text(c->x+42,y+10,clipped,PAL_TEXT);
    if(!is_dir){
        char digits[20];files_size(len,digits);
        gfx_text(c->x+c->w-96,y+10,digits,PAL_TEXT_DIM);
    }
    c->row++;
}
static void render_files(i32 wx,i32 wy,i32 ww,i32 wh,u32 frame){
    (void)frame;shfs_init();
    i32 margin=18,sidebar=122,top=91,bottom=45;
    i32 sx=wx+margin,main_x=sx+sidebar+14;
    i32 main_w=ww-2*margin-sidebar-14;
    gfx_round_rect_a(sx,wy+10,ww-2*margin,65,16,PAL_PANEL_DEEP,255);
    gfx_round_rect(sx+14,wy+23,36,36,11,0xF3BC5Du);
    gfx_text_centered(sx+32,wy+33,"F",0xFFFFFFu);
    gfx_text_lg(sx+62,wy+16,T("Files","Dosyalar"),PAL_TEXT);
    gfx_text(sx+62,wy+51,
        files_root[0]?files_root:T("Your actual FalconOS files","FalconOS dosyalarin"),PAL_TEXT_DIM);
    gfx_round_rect_a(sx,wy+top,sidebar,wh-top-bottom,13,PAL_PANEL_DEEP,255);
    i32 mx,my;bool held;mouse_get(&mx,&my,&held);(void)held;
    bool clicked=wm_click_enabled();
    for(i32 i=0;i<5;i++){
        i32 sy=wy+top+13+i*43;
        bool chosen=i==files_scope;
        gfx_round_rect(sx+7,sy,sidebar-14,36,11,
            chosen?PAL_ACCENT_DIM:PAL_PANEL);
        gfx_text(sx+19,sy+11,FILES_LABELS[i],chosen?PAL_ACCENT:PAL_TEXT_DIM);
        if(clicked&&mx>=sx+7&&mx<sx+sidebar-7&&my>=sy&&my<sy+36){
            files_scope=i;files_root[0]=0;files_scroll=0;files_selected[0]=0;
            (void)mouse_consume_click();clicked=false;
        }
    }
    gfx_text(sx+13,wy+wh-76,"RAM / Disk",PAL_TEXT_DIM);
    gfx_text(sx+13,wy+wh-56,"Real storage",PAL_TEXT_FAINT);
    gfx_round_rect_a(main_x,wy+top,main_w,38,11,PAL_PANEL_DEEP,255);
    gfx_circle_outline(main_x+19,wy+top+18,7,PAL_ACCENT);
    gfx_line(main_x+24,wy+top+23,main_x+30,wy+top+29,PAL_ACCENT);
    gfx_text(main_x+38,wy+top+12,
        files_filter_len?files_filter:(files_search_mode?"Type to search...":"F4: Search files"),
        files_filter_len?PAL_TEXT:PAL_TEXT_DIM);
    if(clicked&&mx>=main_x&&mx<main_x+main_w&&my>=wy+top&&my<wy+top+38){
        files_search_mode=true;(void)mouse_consume_click();
    }
    file_draw_ctx_t ctx={0};
    ctx.x=main_x;ctx.y=wy+top+49;ctx.w=main_w;
    ctx.limit=(wh-top-bottom-53)/37;
    ctx.mx=mx;ctx.my=my;ctx.clicked=clicked;
    if(ctx.limit<1)ctx.limit=1;
    shfs_foreach_path(files_row,&ctx);
    web_foreach_extra(files_row,&ctx);
    if(files_scroll>=ctx.seen)files_scroll=ctx.seen>ctx.limit?ctx.seen-ctx.limit:0;
    /* Run OUTSIDE the SHFS enumeration callback. Never trust the file
     * extension alone: market_validate_app_pkg checks all manifest/body. */
    if(ctx.open_path[0])files_prepare_pkg(ctx.open_path);
    if(ctx.seen==0)
        gfx_text(main_x+16,wy+top+89,
            files_filter_len?"No matching files":"No files in this location",PAL_TEXT_DIM);
    if(setup_path[0]&&main_w>=280&&wh>=260){
        i32 bx=main_x+12,by=wy+wh-170,bw=main_w-24;
        gfx_round_rect(bx,by,bw,127,14,PAL_PANEL);gfx_round_outline(bx,by,bw,127,14,PAL_ACCENT);
        gfx_text(bx+12,by+12,T("Review application package","Uygulama paketini incele"),PAL_TEXT);
        const char*name=setup_path;for(const char*p=setup_path;*p;p++)if(*p=='/')name=p+1;
        gfx_web_text(bx+12,by+39,name,15,PAL_TEXT_DIM,false,bx+12,by+36,bx+bw-12,by+61);
        i32 btn=(bw-32)/3;const char*actions[]={T("Install","Kur"),T("Run once","Bir kez ac"),T("Cancel","Iptal")};
        const i32 keys[]={KEY_F8,KEY_F9,KEY_F7};
        for(i32 i=0;i<3;i++){i32 xx=bx+8+i*(btn+8);aero_chip(xx,by+78,btn,35,actions[i],i==0);
            if(wm_click_enabled()&&mx>=xx&&mx<xx+btn&&my>=by+78&&my<by+113){(void)mouse_consume_click();files_input_key(keys[i]);return;}}
    }
    gfx_text(main_x+9,wy+wh-64,files_action_status,PAL_TEXT_DIM);
    gfx_rect(sx,wy+wh-36,ww-2*margin,1,PAL_HAIRLINE);
    char count[16];k_itoa(ctx.files,count,10);
    gfx_text(sx+4,wy+wh-26,count,PAL_ACCENT);
    gfx_text(sx+35,wy+wh-26,"Enter Open | F4 Search | F6 Verify | F8 Wallpaper",
        PAL_TEXT_DIM);
}

static void render_clock(i32 wx, i32 wy, i32 ww, i32 wh, u32 frame)
{
    (void)frame;
    section(wx, wy, T("Clock", "Saat"),
            T("Synced to timer IRQ0", "IRQ0 zamanlayıcı ile"));
    u32 h, m, s; pit_uptime(&h, &m, &s);

    i32 cx = wx + ww / 2;
    i32 cy = wy + wh / 2 + 10;
    i32 R  = (wh - 100) / 2;
    if (R > 130) R = 130;

    gfx_circle(cx, cy, R + 8, PAL_HAIRLINE);
    gfx_circle(cx, cy, R,     PAL_PANEL_DEEP);

    static const i8 SX[12] = {  0, 50, 87,100, 87, 50,  0,-50,-87,-100,-87,-50};
    static const i8 SY[12] = {-100,-87,-50,  0, 50, 87,100, 87, 50,   0,-50,-87};
    for (i32 i = 0; i < 12; i++) {
        i32 ex = cx + (i32)SX[i] * R / 100;
        i32 ey = cy + (i32)SY[i] * R / 100;
        gfx_circle(ex, ey, 3, PAL_TEXT_DIM);
    }

    static const i8 LX[60] = {
         0, 10, 21, 31, 41, 50, 59, 67, 74, 81, 87, 91, 95, 98, 99,100, 99, 98, 95, 91,
        87, 81, 74, 67, 59, 50, 41, 31, 21, 10,  0,-10,-21,-31,-41,-50,-59,-67,-74,-81,
       -87,-91,-95,-98,-99,-100,-99,-98,-95,-91,-87,-81,-74,-67,-59,-50,-41,-31,-21,-10};
    static const i8 LY[60] = {
       -100,-99,-98,-95,-91,-87,-81,-74,-67,-59,-50,-41,-31,-21,-10,  0, 10, 21, 31, 41,
         50, 59, 67, 74, 81, 87, 91, 95, 98, 99,100, 99, 98, 95, 91, 87, 81, 74, 67, 59,
         50, 41, 31, 21, 10,  0,-10,-21,-31,-41,-50,-59,-67,-74,-81,-87,-91,-95,-98,-99};

    i32 si = (i32)(s % 60);
    i32 mi = (i32)(m % 60);
    i32 hi = (i32)(((h % 12) * 5 + m / 12) % 60);

    gfx_line(cx, cy, cx + (i32)LX[hi] * (R - 40) / 100,
                      cy + (i32)LY[hi] * (R - 40) / 100, PAL_TEXT);
    gfx_line(cx, cy, cx + (i32)LX[mi] * (R - 16) / 100,
                      cy + (i32)LY[mi] * (R - 16) / 100, PAL_ACCENT);
    gfx_line(cx, cy, cx + (i32)LX[si] * (R -  8) / 100,
                      cy + (i32)LY[si] * (R -  8) / 100, COL_ERR);
    gfx_circle(cx, cy, 5, PAL_TEXT);

    char buf[16] = "00:00:00";
    char tmp[8];
    k_itoa(h, tmp, 10); if (h < 10) { buf[0]='0'; buf[1]=tmp[0]; } else { buf[0]=tmp[0]; buf[1]=tmp[1]; }
    k_itoa(m, tmp, 10); if (m < 10) { buf[3]='0'; buf[4]=tmp[0]; } else { buf[3]=tmp[0]; buf[4]=tmp[1]; }
    k_itoa(s, tmp, 10); if (s < 10) { buf[6]='0'; buf[7]=tmp[0]; } else { buf[6]=tmp[0]; buf[7]=tmp[1]; }
    buf[8]=0;
    gfx_text_centered(cx, cy + R + 24, buf, PAL_TEXT);
}

/* --- Stats --------------------------------------------------------------- */
static void render_stats(i32 wx, i32 wy, i32 ww, i32 wh, u32 frame)
{
    (void)frame; (void)wh;
    section(wx, wy, T("Stats", "İstatistik"),
            T("live telemetry", "Canlı sistem telemetrisi"));

    u64 t = rdtsc();
    u32 hi = (u32)(t >> 32), lo = (u32)t;
    u32 h, m, s; pit_uptime(&h, &m, &s);

    char hex[22], mib[28], line[96];

    k_strcpy(line, "tsc       0x");
    k_itoa(hi, hex, 16); k_strcat(line, hex);
    k_itoa(lo, hex, 16); k_strcat(line, hex);
    gfx_text(wx + 24, wy + 60, line, PAL_TEXT);

    char th[8], tm[8], ts[8];
    k_itoa(h, th, 10); k_itoa(m, tm, 10); k_itoa(s, ts, 10);
    k_strcpy(line, T("uptime    ", "çalışma   "));
    k_strcat(line, th); k_strcat(line, "h ");
    k_strcat(line, tm); k_strcat(line, "m ");
    k_strcat(line, ts); k_strcat(line, "s");
    gfx_text(wx + 24, wy + 86, line, PAL_TEXT);

    k_strcpy(line, T("ticks     ", "tik       "));
    k_itoa(g_ticks, hex, 10); k_strcat(line, hex);
    gfx_text(wx + 24, wy + 110, line, PAL_TEXT);

    u64 mib_val = RAM_TOTAL_BYTES / ((u64)1024 * 1024);
    k_u64_to_dec(mib_val, mib);
    k_strcpy(line, T("ram (mmap)", "RAM (mmap"));
    k_strcat(line, ") ");
    k_strcat(line, mib);
    k_strcat(line, T(" MiB", " MiB"));
    gfx_text(wx + 24, wy + 134, line, PAL_TEXT);

    k_strcpy(line, T("screen    ", "ekran    "));
    k_itoa(FB.width, hex, 10); k_strcat(line, hex); k_strcat(line, "x");
    k_itoa(FB.height, hex, 10); k_strcat(line, hex); k_strcat(line, "@");
    k_itoa(FB.bpp, hex, 10); k_strcat(line, hex);
    gfx_text(wx + 24, wy + 158, line, PAL_TEXT);

    /* pulse bar */
    i32 pw = (i32)((g_ticks % 100) * (ww - 48) / 100);
    gfx_round_rect(wx + 24, wy + 210, ww - 48, 6, 3, PAL_HAIRLINE);
    gfx_round_rect(wx + 24, wy + 210, pw,      6, 3, PAL_ACCENT);
}

/* --- About --------------------------------------------------------------- */
static void render_about(i32 wx, i32 wy, i32 ww, i32 wh, u32 frame)
{
    (void)frame; (void)wh;
    section(wx, wy, T("About FalconOS", "FalconOS Hakkında"),
            T("V2 Beta | Version & credits", "V2 Beta | Sürüm ve katkılar"));

    i32 cx = wx + ww / 2;
    gfx_circle(cx, wy + 110, 56, PAL_ACCENT);
    gfx_circle(cx, wy + 110, 36, PAL_PANEL);
    gfx_circle(cx, wy + 110, 18, PAL_ACCENT);

    /* Never hardcode the V1 label on the V2 beta branch. */
    gfx_text_lg_centered(cx, wy + 180, FALCON_RELEASE_LABEL, PAL_TEXT);
    gfx_text_centered(cx, wy + 210,
#if ARCH_x86_64
        "bare-metal x86_64 — personal + developer",
#else
        "bare-metal i386 — personal + developer",
#endif
                      PAL_ACCENT);
    gfx_text_centered(cx, wy + 232,
        T("Beta channel: v2-beta | Desktop & developer tools",
          "Beta kanali: v2-beta | Masaustu ve gelistirici araclari"),
        PAL_TEXT_DIM);

    /* Native subsystems strip */
    char buf[80];
    k_strcpy(buf, T("Storage: ", "Depolama: "));
    k_strcat(buf, falcon_drivers_summary());
    gfx_text_centered(cx, wy + 256, buf, PAL_TEXT_DIM);

    char hidsum[80];
    hid_keymap_dump(hidsum, sizeof hidsum);
    gfx_text_centered(cx, wy + 274, hidsum, PAL_TEXT_FAINT);

    /* Live capabilities, not fictional readiness badges. The native OS
     * must distinguish devices being detected from production support. */
    gfx_text_centered(cx, wy + 296,
        T("Experimental beta  -  native x86 kernel  -  QEMU verification",
          "Deneysel beta  -  yerel x86 cekirdegi  -  QEMU dogrulamasi"),
        PAL_TEXT_FAINT);
    if(wh>=515 && ww>=550){
        i32 left=wx+26, gap=15, cardw=(ww-67)/2, cy=wy+337;
        gfx_round_rect(left,cy,cardw,124,14,PAL_PANEL_DEEP);
        gfx_round_outline(left,cy,cardw,124,14,PAL_HAIRLINE);
        gfx_round_rect(left+cardw+gap,cy,cardw,124,14,PAL_PANEL_DEEP);
        gfx_round_outline(left+cardw+gap,cy,cardw,124,14,PAL_HAIRLINE);
        gfx_text(left+16,cy+14,T("NETWORK","AG"),PAL_ACCENT);
        gfx_text(left+16,cy+43,net_present()?
                 (native_net_is_wifi()?T("Wi-Fi associated","Wi-Fi baglandi"):T("RTL8139 detected","RTL8139 algilandi")):
                 (falcon_rtl8723be_detected()?T("RTL8723BE: driver incomplete","RTL8723BE: surucu eksik"):T("No supported network card","Desteklenen ag karti yok")),PAL_TEXT);
        gfx_text(left+16,cy+76,
                 T("Native TLS not release-certified","Yerel TLS surum onayli degil"),
                 PAL_TEXT_DIM);
        i32 right=left+cardw+gap;
        gfx_text(right+16,cy+14,T("STORAGE","DEPOLAMA"),PAL_ACCENT);
        gfx_text(right+16,cy+43,diskdb_present()?
                 T("FalconFS test partition active","FalconFS test bolumu etkin"):
                 T("RAM-only / no persistent volume","Sadece RAM / kalici disk yok"),PAL_TEXT);
        gfx_text(right+16,cy+76,
                 T("Do not use production drives","Gercek disklerde kullanmayin"),
                 PAL_TEXT_DIM);
    }
    (void)frame;
}

/* ---- FalconOS System Updates: separate core app, NOT Marketplace -------- */
static void updates_input_key(i32 key){
    if(key=='c'||key=='C'||key==KEY_F5)os_update_check();
    else if(key=='i'||key=='I'||key==KEY_ENTER)os_update_apply();
    else if(key=='a'||key=='A')os_update_toggle_auto();
    else if(key=='1')os_update_set_channel(0);
    else if(key=='2')os_update_set_channel(1);
    else if(key=='3')os_update_set_channel(2);
}
static void render_updates(i32 wx, i32 wy, i32 ww, i32 wh, u32 frame){
    (void)frame;
    const i32 pad=22,w=ww-2*pad,x=wx+pad;
    aero_panel(x,wy+15,w,102,18);
    gfx_round_rect(x+17,wy+31,60,60,18,0x218DC3u);
    gfx_text_lg_centered(x+47,wy+45,"U",0xFFFFFFu);
    gfx_text_lg(x+97,wy+28,T("System Updates","Sistem Guncellemeleri"),aero_text());
    gfx_text(x+97,wy+67,
        T("Marketplace / updates branch and installed apps",
          "Marketplace / updates dali ve kurulu uygulamalar"),aero_dim());

    aero_panel(x,wy+132,w,162,18);
    gfx_text(x+21,wy+152,T("INSTALLED SYSTEM","YUKLU SISTEM"),aero_dim());
    gfx_text_lg(x+21,wy+178,FALCON_RELEASE_LABEL,aero_text());
    gfx_text(x+23,wy+218,FALCON_RELEASE_SEMVER,aero_accent());
    gfx_text(x+23,wy+253,
        T("Release program","Guncelleme programi"),aero_dim());
    const char *programs[]={"Stable","Beta","Alpha"};
    i32 cmx,cmy;bool cmheld;mouse_get(&cmx,&cmy,&cmheld);(void)cmheld;
    const i32 channel_w=(w-256)/3;
    for(i32 i=0;i<3 && channel_w>=64;i++){
        i32 bx=x+222+i*(channel_w+8);
        aero_chip(bx,wy+242,channel_w,35,programs[i],
                  (i32)os_update_channel()==i);
        if(wm_click_enabled()&&cmx>=bx&&cmx<bx+channel_w&&
           cmy>=wy+242&&cmy<wy+277){
            (void)mouse_consume_click();
            os_update_set_channel((u8)i);
        }
    }

    const i32 sy=wy+310;
    aero_panel(x,sy,w,wh>610?171:139,18);
    gfx_text(x+21,sy+17,T("UPDATE STATUS","GUNCELLEME DURUMU"),aero_dim());
    const char *state=os_update_status();
    gfx_text_lg(x+21,sy+49,state,aero_text());
    gfx_text(x+21,sy+87,os_update_details(),aero_dim());
    if(os_update_available()){
        gfx_text(x+21,sy+117,"Available: ",aero_accent());
        gfx_text(x+114,sy+117,os_update_version(),aero_text());
    }

    i32 mx,my;bool held;mouse_get(&mx,&my,&held);(void)held;
    const i32 by=sy+(wh>610?195:157),gap=13,btn_w=(w-2*gap)/3;
    const char *actions[3]={
        T("Check now","Simdi denetle"),
        os_update_staged()?T("Restart required","Yeniden baslat"):
        T("Download update","Guncellemeyi indir"),
        os_update_auto_stage()?T("Auto download: ON","Oto indir: ACIK"):
                               T("Auto download: OFF","Oto indir: KAPALI")
    };
    for(i32 i=0;i<3;i++){
        i32 bx=x+i*(btn_w+gap);
        bool disabled=(i==1&&!os_update_available())||
                      (i==1&&os_update_installing())||
                      (i==1&&os_update_staged());
        aero_chip(bx,by,btn_w,47,actions[i],i==0||i==1);
        if(disabled)
            gfx_round_rect_a(bx,by,btn_w,47,12,PAL_PANEL_DEEP,140);
        if(!disabled&&wm_click_enabled()&&mx>=bx&&mx<bx+btn_w&&
           my>=by&&my<by+47){
            (void)mouse_consume_click();
            if(i==0)os_update_check();
            if(i==1)os_update_apply();
            if(i==2)os_update_toggle_auto();
        }
    }
    gfx_text(x+4,by+67,
        T("1 Stable  2 Beta  3 Alpha  |  C Check  I Install  A Auto",
          "1 Stable  2 Beta  3 Alpha  |  C Denetle  I Kur  A Otomatik"),aero_dim());
    gfx_text(x+4,by+94,T("Native HTTPS | verified app and ISO downloads","Yerel HTTPS | dogrulanmis paket ve ISO indirme"),aero_dim());
    gfx_text(x+4,by+115,T("Verified staging; physical EFI install requires recovery media.","Dogrulanmis indirme; fiziksel kurulum kurtarma medyasi ister."),aero_dim());
#ifdef FALCON_QEMU_UI_GALLERY
    outb(0xE9,'u');outb(0xE9,'W');
#endif
}

/* --- Store (prg package browser, GUI) ----------------------------------- */
static i32 store_cursor = 0;
static i32 store_filter = 0;     /* 0 all, 1 installed */

static bool store_pkg_visible(i32 pkg_i)
{
    if (store_filter == 0) return true;
    return prg_is_installed(pkg_i);
}

static i32 store_visible_count(void)
{
    i32 n = 0;
    for (i32 i = 0; i < prg_count(); i++) if (store_pkg_visible(i)) n++;
    return n;
}

static i32 store_visible_to_pkg(i32 vis_i)
{
    if (vis_i < 0) return -1;
    i32 seen = 0;
    for (i32 i = 0; i < prg_count(); i++) {
        if (!store_pkg_visible(i)) continue;
        if (seen == vis_i) return i;
        seen++;
    }
    return -1;
}

static i32 store_pkg_to_visible(i32 pkg_i)
{
    if (pkg_i < 0) return -1;
    i32 vis = 0;
    for (i32 i = 0; i < prg_count(); i++) {
        if (!store_pkg_visible(i)) continue;
        if (i == pkg_i) return vis;
        vis++;
    }
    return -1;
}

static void store_clamp_cursor(void)
{
    i32 n = store_visible_count();
    if (n <= 0) { store_cursor = 0; return; }
    if (store_cursor < 0) store_cursor = 0;
    if (store_cursor >= n) store_cursor = n - 1;
}

static void store_set_filter(i32 new_filter)
{
    if (new_filter < 0 || new_filter > 1) return;
    i32 keep_pkg = store_visible_to_pkg(store_cursor);
    store_filter = new_filter;
    if (keep_pkg >= 0) {
        i32 v = store_pkg_to_visible(keep_pkg);
        store_cursor = (v >= 0) ? v : 0;
    }
    store_clamp_cursor();
}

static void store_input_key(i32 key)
{
    store_clamp_cursor();
    if (key == KEY_LEFT)  { store_set_filter(0); return; }
    if (key == KEY_RIGHT) { store_set_filter(1); return; }

    i32 n = store_visible_count();
    if (n <= 0) return;

    if (key == KEY_UP   && store_cursor > 0) store_cursor--;
    if (key == KEY_DOWN && store_cursor < n - 1) store_cursor++;

    i32 pkg_i = store_visible_to_pkg(store_cursor);
    if (pkg_i < 0) return;
    if (key == KEY_ENTER || key == ' ' || key == 'i' || key == 'I') {
        prg_install(pkg_i);
    }
    if (key == 'r' || key == 'R' || key == KEY_BACKSPACE) {
        prg_remove(pkg_i);
    }
}

static void render_store(i32 wx, i32 wy, i32 ww, i32 wh, u32 frame)
{
    (void)frame;
    section(wx, wy,
            T("Store",  "Mağaza"),
            T("up/down pick  Enter install  R remove  mouse: click row/action",
              "yukarı/aşağı seç  Enter yükle  R kaldır  fare: satır/eylem tıkla"));

    store_clamp_cursor();

    char hdr[80], num[12];
    k_strcpy(hdr, T("packages: ", "paket: "));
    k_itoa((u32)prg_installed_count(), num, 10);
    k_strcat(hdr, num);
    k_strcat(hdr, "/");
    k_itoa((u32)prg_count(), num, 10);
    k_strcat(hdr, num);
    k_strcat(hdr, T("  installed", "  kurulu"));
    gfx_text(wx + 24, wy + 38, hdr, PAL_TEXT_DIM);

    /* filter chips: all / installed */
    const char *chip_all  = T("all", "tümü");
    const char *chip_inst = T("installed", "kurulu");
    i32 chip_y  = wy + 54;
    i32 all_w   = gfx_text_width(chip_all) + 20;
    i32 inst_w  = gfx_text_width(chip_inst) + 20;
    i32 all_x   = wx + 24;
    i32 inst_x  = all_x + all_w + 10;
    bool all_on = (store_filter == 0);

    gfx_round_rect_a(all_x, chip_y, all_w, 20, 10, all_on ? PAL_ACCENT_DIM : PAL_PANEL_DEEP, 255);
    gfx_round_outline(all_x, chip_y, all_w, 20, 10, all_on ? PAL_ACCENT : PAL_HAIRLINE);
    gfx_text(all_x + 10, chip_y + 5, chip_all, all_on ? PAL_ACCENT : PAL_TEXT_DIM);
    gfx_round_rect_a(inst_x, chip_y, inst_w, 20, 10, all_on ? PAL_PANEL_DEEP : PAL_ACCENT_DIM, 255);
    gfx_round_outline(inst_x, chip_y, inst_w, 20, 10, all_on ? PAL_HAIRLINE : PAL_ACCENT);
    gfx_text(inst_x + 10, chip_y + 5, chip_inst, all_on ? PAL_TEXT_DIM : PAL_ACCENT);

    i32 lx = wx + 24, ly = wy + 82, lw = ww - 48;
    i32 row_h = 32;
    i32 visible_total = store_visible_count();
    i32 visible = (wh - 112) / row_h;
    if (visible < 1) visible = 1;
    i32 first = store_cursor - visible / 2;
    if (first < 0) first = 0;
    if (first > visible_total - visible) first = visible_total - visible;
    if (first < 0) first = 0;

    i32 mx, my; bool ml;
    mouse_get(&mx, &my, &ml);
    (void)ml;
    bool edge = wm_click_enabled();
    bool click_used = false;

    if (edge && mx >= all_x && mx <= all_x + all_w && my >= chip_y && my <= chip_y + 20) {
        store_set_filter(0); click_used = true;
    } else if (edge && mx >= inst_x && mx <= inst_x + inst_w &&
               my >= chip_y && my <= chip_y + 20) {
        store_set_filter(1); click_used = true;
    }

    if (visible_total <= 0) {
        gfx_round_rect_a(lx, ly, lw, 28, 8, PAL_PANEL_DEEP, 255);
        gfx_round_outline(lx, ly, lw, 28, 8, PAL_HAIRLINE);
        gfx_text(lx + 10, ly + 8,
                 T("no packages in this filter", "bu filtrede paket yok"),
                 PAL_TEXT_DIM);
        if (click_used) (void)mouse_consume_click();
        return;
    }

    for (i32 v = first; v < first + visible && v < visible_total; v++) {
        i32 i = store_visible_to_pkg(v);
        const prg_pkg_t *p = prg_at(i);
        i32 y = ly + (v - first) * row_h;
        bool active = (v == store_cursor);
        gfx_round_rect_a(lx, y, lw, row_h - 4, 8,
                         active ? PAL_ACCENT_DIM : PAL_PANEL_DEEP, 255);
        gfx_round_outline(lx, y, lw, row_h - 4, 8,
                          active ? PAL_ACCENT : PAL_HAIRLINE);
        /* category dot */
        u32 cat_color = COL_OK;
        if (p->category[0] == 'd') cat_color = COL_WARN;          /* drivers */
        else if (p->category[0] == 't') cat_color = 0xE85D9C;     /* themes  */
        else if (p->category[0] == 'l') cat_color = 0x16B5A8;     /* libs    */
        else if (p->category[0] == 'g') cat_color = COL_PURPLE;   /* games   */
        else if (p->category[0] == 'c') cat_color = 0x3070FF;     /* compat  */
        gfx_circle(lx + 14, y + 14, 5, cat_color);
        /* name + version */
        gfx_text(lx + 30, y + 8, p->name, PAL_TEXT);
        gfx_text(lx + 30 + gfx_text_width(p->name) + 8,
                 y + 8, p->version, PAL_TEXT_FAINT);
        /* summary */
        gfx_text(lx + 30 + gfx_text_width(p->name) + 8 + gfx_text_width(p->version) + 14,
                 y + 8, p->summary, PAL_TEXT_DIM);

        /* status/action pill */
        bool installed = prg_is_installed(i);
        const char *badge =
            p->builtin             ? T("built-in",  "yerlesik") :
            installed              ? T("remove",    "kaldir")   :
                                     T("get",       "yükle");
        i32 bw = gfx_text_width(badge) + 14;
        i32 bx = lx + lw - bw - 10;
        u32 bc = p->builtin ? PAL_PANEL_HI : (installed ? 0xEBC9C8 : PAL_ACCENT);
        u32 tc = p->builtin ? PAL_TEXT_DIM : 0xFFFFFF;
        gfx_round_rect_a(bx, y + 4, bw, row_h - 12, 8, bc, 255);
        gfx_round_outline(bx, y + 4, bw, row_h - 12, 8, PAL_HAIRLINE);
        gfx_text(bx + 7, y + 8, badge, tc);

        if (edge && !click_used &&
            mx >= lx && mx <= lx + lw && my >= y && my <= y + row_h - 4) {
            store_cursor = v;
            if (mx >= bx && mx <= bx + bw && my >= y + 4 && my <= y + row_h - 8 && !p->builtin) {
                if (installed) (void)prg_remove(i);
                else           (void)prg_install(i);
            }
            click_used = true;
        }
    }

    /* footer status */
    const prg_pkg_t *cur = prg_at(store_visible_to_pkg(store_cursor));
    char foot[80];
    k_strcpy(foot, T("category: ", "kategori: "));
    k_strcat(foot, cur->category);
    gfx_text(wx + 24, wy + wh - 22, foot, PAL_TEXT_FAINT);

    if (click_used) (void)mouse_consume_click();
}

/* --- Terminal (POSIX shell subset, FalconOS 1.1) -------------------------
 * A compact, real shell with a 60+ command vocabulary that mirrors the
 * GNU coreutils + util-linux command surface most users reach for first.
 * All commands operate against a 16-slot RAM-backed flat filesystem
 * ("shfs") so behaviour is real (mkdir/rm/cp/mv/tee actually mutate
 * state, head/tail/wc/sort/uniq/grep/tr/cut produce the expected output)
 * within the BSS budget.
 *
 *   file ops      pwd cd ls cat head tail wc sort uniq grep tr cut tee
 *                 find rm touch cp mv mkdir rmdir basename dirname
 *                 more less xxd hexdump file
 *   text/string   echo printf yes seq expr test [ true false
 *   shell         env set unset export alias history clear help exit
 *                 if/then/fi for/in/do/done | > >>
 *   process       ps top jobs kill (best-effort, single-task kernel)
 *   user / sys    uname whoami id groups who w hostname uptime date cal
 *   storage       df du free mount lsblk
 *   power         reboot shutdown poweroff
 *
 * Commands return shell exit status (0 = success).  Unknown commands
 * land in the "command not found" branch identical to bash.            */
#define TERM_LINES 12
#define TERM_COLS  80
#define SH_VARS    16
#define SH_FBYTES  SHFS_FBYTES

typedef struct { char name[16]; char value[64]; bool used; } shvar_t;

static char term_buf[TERM_LINES][TERM_COLS];
static i32  term_init_done = 0;
static i32  term_input_len = 0;
static char term_input[TERM_COLS];
static shvar_t  sh_vars [SH_VARS];

static void term_push(const char *s)
{
    for (i32 i = 1; i < TERM_LINES; i++) k_strcpy(term_buf[i - 1], term_buf[i]);
    k_strcpy(term_buf[TERM_LINES - 1], "");
    /* truncate-copy */
    char *d = term_buf[TERM_LINES - 1]; i32 n = 0;
    while (s[n] && n < TERM_COLS - 1) { d[n] = s[n]; n++; }
    d[n] = 0;
}

static void term_init(void)
{
    if (term_init_done) return;
    term_init_done = 1;
    for (i32 i = 0; i < TERM_LINES; i++) term_buf[i][0] = 0;
    term_push(T("FalconOS shell — cd/ls/cat/echo/if/for/|/ >",
                "FalconOS kabuğu — cd/ls/cat/echo/if/for/| / >"));
    term_push(T("Type 'help', 'hwinfo', 'ai', or Mağaza / güncelleme.",
                "'help', 'hwinfo', 'ai' yazın; Mağaza / güncelleme."));
    term_push("");
    shfs_init();
}

static shvar_t *sh_var_find(const char *n)
{
    for (i32 i = 0; i < SH_VARS; i++)
        if (sh_vars[i].used && k_strcmp(sh_vars[i].name, n) == 0)
            return &sh_vars[i];
    return 0;
}
static void sh_var_set(const char *n, const char *v)
{
    shvar_t *s = sh_var_find(n);
    if (!s) {
        for (i32 i = 0; i < SH_VARS; i++) if (!sh_vars[i].used) { s = &sh_vars[i]; break; }
    }
    if (!s) return;
    s->used = true;
    k_strcpy(s->name, n);
    /* truncate to 63 */
    i32 i = 0;
    while (v[i] && i < 63) { s->value[i] = v[i]; i++; }
    s->value[i] = 0;
}
/* --- prg install receipts under /home/falcon/.prg/ ---------------------- */
static void pkg_receipt_abs(i32 idx, char *buf, i32 cap)
{
    k_strcpy(buf, "/home/falcon/.prg/r");
    char num[12];
    k_itoa((u32)idx, num, 10);
    k_strcat(buf, num);
    (void)cap;
}

void apps_pkg_on_install(i32 idx)
{
    const prg_pkg_t *p = prg_at(idx);
    if (!p || p->builtin) return;
    char abs[SHFS_PATH];
    pkg_receipt_abs(idx, abs, (i32)sizeof abs);
    shfs_ent_t *f = shfs_open_w_abs(abs, false);
    if (!f) return;
    k_strcpy(f->data, "package ");
    k_strcat(f->data, p->name);
    k_strcat(f->data, "\nver ");
    k_strcat(f->data, p->version);
    k_strcat(f->data, "\n");
    k_strcat(f->data, p->summary);
    f->len = k_strlen(f->data);
    if (f->len >= SH_FBYTES) {
        f->data[SH_FBYTES - 1] = 0;
        f->len = SH_FBYTES - 1;
    }
}

void apps_pkg_on_remove(i32 idx)
{
    char abs[SHFS_PATH];
    pkg_receipt_abs(idx, abs, (i32)sizeof abs);
    (void)shfs_rm_abs(abs);
}

void apps_pkg_sync_receipts_from_state(void)
{
    for (i32 i = 0; i < prg_count(); i++) {
        const prg_pkg_t *p = prg_at(i);
        if (!p || p->builtin) continue;
        if (prg_is_installed(i)) apps_pkg_on_install(i);
        else                     apps_pkg_on_remove(i);
    }
}

/* small helpers --------------------------------------------------------- */
static bool sh_isspace(char c) { return c == ' ' || c == '\t'; }
static char sh_tolower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c; }

static bool sh_streq_ci(const char *a, const char *b)
{
    i32 i = 0;
    while (a[i] && b[i]) {
        if (sh_tolower(a[i]) != sh_tolower(b[i])) return false;
        i++;
    }
    return a[i] == 0 && b[i] == 0;
}

static bool sh_contains_ci(const char *hay, const char *needle)
{
    if (!needle || !needle[0]) return true;
    for (i32 i = 0; hay[i]; i++) {
        i32 j = 0;
        while (needle[j] && hay[i + j] &&
               sh_tolower(hay[i + j]) == sh_tolower(needle[j])) j++;
        if (!needle[j]) return true;
    }
    return false;
}

static i32 sh_find_pkg_idx(const char *name)
{
    for (i32 i = 0; i < prg_count(); i++) {
        const prg_pkg_t *p = prg_at(i);
        if (p && sh_streq_ci(p->name, name)) return i;
    }
    return -1;
}

static i32 sh_find_app_idx(const char *name)
{
    if (!name || !name[0]) return -1;
    for (i32 i = 0; i < apps_count(); i++)
        if (sh_streq_ci(apps_name(i), name)) return i;
    if (sh_streq_ci(name, "updates") || sh_streq_ci(name, "güncelleme") ||
        sh_streq_ci(name, "guncelleme") ||
        sh_streq_ci(name, "sistem güncellemeleri") ||
        sh_streq_ci(name, "sistem-güncellemeleri"))
        return sh_find_app_idx("Sistem Güncellemeleri");
    if (sh_streq_ci(name, "google-chrome") || sh_streq_ci(name, "googlechrome"))
        return sh_find_app_idx("Browser");
    if (sh_streq_ci(name, "heroic-launcher") || sh_streq_ci(name, "heroiclauncher"))
        return sh_find_app_idx("Heroic");
    if (sh_streq_ci(name, "media") || sh_streq_ci(name, "video-player"))
        return sh_find_app_idx("Video");
    if (sh_streq_ci(name, "falco") || sh_streq_ci(name, "falco-browser") ||
        sh_streq_ci(name, "browser"))
        return sh_find_app_idx("Falco");

    static const struct { const char *alias; i32 idx; } TR_ALIAS[] = {
        { "ana sayfa", 0 },       { "anasayfa", 0 },
        { "dosyalar", 1 },      { "dosya", 1 },
        { "mağaza", 2 },        { "magaza", 2 },
        { "ayarlar", 3 },
        { "terminal", 5 },
        { "hesap makinesi", 6 }, { "hesap", 6 },
        { "notlar", 7 },        { "not defteri", 7 },
        { "saat", 8 },
        { "istatistik", 9 },
        { "takvim", 10 },
        { "galeri", 11 },
        { "video", 12 },
        { "falco tarayıcı", 13 }, { "falco tarayici", 13 },
        { "asistan", 16 },       { "yardımcı", 16 },
        { "hakkında", 17 },      { "hakkinda", 17 },
    };
    for (u32 kk = 0; kk < sizeof TR_ALIAS / sizeof TR_ALIAS[0]; kk++) {
        if (sh_streq_ci(name, TR_ALIAS[kk].alias))
            return TR_ALIAS[kk].idx;
    }
    return -1;
}

static void sh_buf_pop_utf8(char *buf, i32 *len)
{
    if (!buf || !len || *len <= 0) return;
    i32 i = *len - 1;
    while (i > 0 && (((u8)buf[i] & 0xC0u) == 0x80u)) i--;
    buf[i] = 0;
    *len = i;
}

static bool sh_buf_append_key(char *buf, i32 *len, i32 cap, i32 key)
{
    char utf[4];
    i32 n = key_to_utf8(key, utf);
    if (n <= 0 || !buf || !len) return false;
    if (*len + n >= cap) return false;
    for (i32 i = 0; i < n; i++) buf[*len + i] = utf[i];
    *len += n;
    buf[*len] = 0;
    return true;
}

static i32 sh_utf8_chars_between(const char *buf, i32 from, i32 to)
{
    i32 n = 0;
    if (from < 0) from = 0;
    if (to < from) return 0;
    for (i32 i = from; i < to && buf[i]; i++) {
        if (((u8)buf[i] & 0xC0u) != 0x80u) n++;
    }
    return n;
}

/* Tokenise a single command (no metachars). $X expanded inline. Tokens
 * placed in `out[]`, returns token count. */
static i32 sh_tokenise(const char *cmd, char out[][64], i32 max)
{
    i32 n = 0, i = 0;
    while (cmd[i] && n < max) {
        while (cmd[i] && sh_isspace(cmd[i])) i++;
        if (!cmd[i]) break;
        i32 j = 0;
        while (cmd[i] && !sh_isspace(cmd[i]) && j < 63) {
            if (cmd[i] == '$') {
                /* expand variable */
                i++;
                char vn[16]; i32 k = 0;
                while (cmd[i] && ((cmd[i] >= 'A' && cmd[i] <= 'Z') ||
                                  (cmd[i] >= 'a' && cmd[i] <= 'z') ||
                                  (cmd[i] >= '0' && cmd[i] <= '9') ||
                                   cmd[i] == '_') && k < 15) {
                    vn[k++] = cmd[i++];
                }
                vn[k] = 0;
                shvar_t *v = sh_var_find(vn);
                if (v) {
                    i32 t = 0;
                    while (v->value[t] && j < 63) out[n][j++] = v->value[t++];
                }
            } else {
                out[n][j++] = cmd[i++];
            }
        }
        out[n][j] = 0;
        n++;
    }
    return n;
}

/* Bounded shell output: command handlers may be called by compound
 * expressions with a much smaller output buffer than the main Terminal. */
static void sh_copy_bounded(char *dst,i32 cap,const char *src){
    if(!dst||cap<=0)return;
    i32 i=0;
    while(src[i] && i<cap-1){dst[i]=src[i];i++;}
    dst[i]=0;
}

/* Run a single command (already tokenised). Output goes to `out` (cap
 * `cap`). Returns exit status (0 == success). */
static i32 curl_command(i32 argc,char argv[][64],char*out,i32 cap);
static i32 sh_run_argv(i32 argc, char argv[][64], char *out, i32 cap)
{
    if (argc == 0) return 0;
    out[0] = 0;
    const char *cmd = argv[0];

    /* assignment X=val (only when first token has '=' and no command) */
    {
        i32 eq = -1;
        for (i32 i = 0; cmd[i]; i++) if (cmd[i] == '=') { eq = i; break; }
        if (eq > 0 && argc == 1) {
            char name[16], val[64]; i32 k = 0;
            for (i32 i = 0; i < eq && k < 15; i++) name[k++] = cmd[i];
            name[k] = 0;
            k = 0;
            for (i32 i = eq + 1; cmd[i] && k < 63; i++) val[k++] = cmd[i];
            val[k] = 0;
            sh_var_set(name, val);
            return 0;
        }
    }

    if (k_strcmp(cmd, "true")  == 0) return 0;
    if (k_strcmp(cmd, "false") == 0) return 1;
    if (k_strcmp(cmd, "exit")  == 0) { apps_close(); return 0; }
    if (k_strcmp(cmd, "clear") == 0) {
        for (i32 i = 0; i < TERM_LINES; i++) term_buf[i][0] = 0;
        return 0;
    }
    if (k_strcmp(cmd, "help") == 0) {
        sh_copy_bounded(out,cap,
            "FalconOS V2 Beta | help man doctor ver uname date cal\n"
            "Files: ls cd pwd cat cp mv rm mkdir touch grep find\n"
            "Apps: open falco search prg pkg\n"
            "System: lspci hwcheck hwinfo wifiinfo audioinfo netcards pcmtest soundtest\n"
            "Storage: lsblk df free update check\n"
            "Network: dns ping curl wget (verified HTTPS)\n"
            "Tip: man <command> | F2 Apps | F12 Power");
        return 0;
    }
    if (k_strcmp(cmd, "doctor") == 0) {
        /* Only report measured runtime facts; never claim native TLS,
         * production disk safety or userspace process isolation. */
        sh_copy_bounded(out,cap,FALCON_RELEASE_LABEL " | QEMU test build\n");
        const char *facts[4] = {
            net_present()?(native_net_is_wifi()?"NET: Wi-Fi associated\n":"NET: RTL8139 detected\n"):"NET: NIC unavailable\n",
            diskdb_present()?"STORAGE: FalconFS test volume\n":"STORAGE: RAM-only session\n",
            "TLS: native trust not release-certified\n",
            "ISOLATION: no ring3 app sandbox\n"
        };
        for(i32 i=0;i<4;i++){
            i32 n=k_strlen(out),j=0;
            while(facts[i][j] && n<cap-1)out[n++]=facts[i][j++];
            out[n]=0;
        }
        return 0;
    }
    /* Permission-reviewed FAPP GUI actions: these names are mapped to
     * existing native FalconOS windows, never host executables. */
    if (k_strcmp(cmd, "codedium") == 0) {
        apps_open(18);
        sh_copy_bounded(out,cap,"Native Codedium editor opened.");
        return 0;
    }
    if (k_strcmp(cmd, "themecreator") == 0) {
        apps_open(3);
        sh_copy_bounded(out,cap,"FalconOS Settings opened. Use Appearance / Themes.");
        return 0;
    }
    if (k_strcmp(cmd, "storagecenter") == 0) {
        apps_open(1);
        sh_copy_bounded(out,cap,"Native Files opened. See df for storage details.");
        return 0;
    }
    if (k_strcmp(cmd, "isostudio") == 0) {
        sh_copy_bounded(out,cap,
            "ISO editor unavailable in this beta. No ISO was created.");
        return 1;
    }
    if (k_strcmp(cmd, "man") == 0) {
        if (argc < 2) { k_strcpy(out, "man: usage: man <command>"); return 1; }
        if (k_strcmp(argv[1], "prg") == 0 || k_strcmp(argv[1], "pkg") == 0) {
            k_strcpy(out, "prg: list | installed | search <term> | info <pkg> | install <pkg> | remove <pkg>");
            return 0;
        }
        if (k_strcmp(argv[1], "open") == 0) {
            k_strcpy(out, "open <app-name>  (e.g. open Falco, open Chrome, open Heroic, open Video)");
            return 0;
        }
        if (k_strcmp(argv[1], "falco") == 0) {
            k_strcpy(out, "falco [query]: opens Falco browser; with query, runs in-app search.");
            return 0;
        }
        if (k_strcmp(argv[1], "search") == 0) {
            k_strcpy(out, "search <query>: open Falco and run indexed search.");
            return 0;
        }
        if (k_strcmp(argv[1], "doctor") == 0) {
            sh_copy_bounded(out,cap,
                "doctor: runtime NET/STORAGE/TLS/isolation report; no hardware writes.");
            return 0;
        }
        if (k_strcmp(argv[1], "update") == 0) {
            sh_copy_bounded(out,cap,
                "update check | install | auto | status | channel stable/beta/alpha; QEMU host bridge.");
            return 0;
        }
        if(k_strcmp(argv[1],"curl")==0||k_strcmp(argv[1],"wget")==0){sh_copy_bounded(out,cap,"curl URL | curl -O URL | curl -o NAME URL | wget URL; HTTPS GET only; saved in Downloads");return 0;}
        if (k_strcmp(argv[1], "video") == 0) {
            k_strcpy(out, "video: launches Video app. Keys: Space play/pause, <-/-> seek, Tab next clip.");
            return 0;
        }
        if (k_strcmp(argv[1], "hwinfo") == 0) {
            k_strcpy(out, "hwinfo: CPU vendor/brand via CPUID plus RAMmmap + framebuffer line.");
            return 0;
        }
        if (k_strcmp(argv[1], "ver") == 0 || k_strcmp(argv[1], "version") == 0) {
            k_strcpy(out, "ver / version — prints FalconOS build line (uname style).");
            return 0;
        }
        k_strcpy(out, argv[1]); k_strcat(out, ": manual entry not found");
        return 1;
    }
    if (k_strcmp(cmd, "open") == 0 || k_strcmp(cmd, "xdg-open") == 0) {
        if (argc < 2) { k_strcpy(out, "open: usage: open <app>"); return 1; }
        i32 ai = sh_find_app_idx(argv[1]);
        if (ai < 0 && argc >= 3) {
            char joined[64];
            k_strcpy(joined, argv[1]);
            for (i32 i = 2; i < argc && k_strlen(joined) < 62; i++) {
                k_strcat(joined, " ");
                k_strcat(joined, argv[i]);
            }
            ai = sh_find_app_idx(joined);
        }
        if (ai < 0) { k_strcpy(out, "open: app not found"); return 1; }
        apps_open(ai);
        k_strcpy(out, "opened "); k_strcat(out, apps_display_name(ai));
        return 0;
    }
    if (k_strcmp(cmd, "chrome") == 0) {
        /* Legacy alias: this is Falcon Browser, not Linux/Google Chrome. */
        i32 ai = sh_find_app_idx("Browser");
        if (ai >= 0) apps_open(ai);
        k_strcpy(out, "opening Falcon Browser (native HTTPS text view)");
        return 0;
    }
    if (k_strcmp(cmd, "heroic") == 0) {
        i32 pkg = sh_find_pkg_idx("app-heroic-launcher");
        if (pkg >= 0 && !prg_is_installed(pkg)) {
            k_strcpy(out, "heroic: package not installed (run: prg install app-heroic-launcher)");
            return 1;
        }
        i32 ai = sh_find_app_idx("Heroic");
        if (ai >= 0) apps_open(ai);
        k_strcpy(out, "opening Heroic Launcher");
        return 0;
    }
#ifdef FALCON_QEMU_BROWSER_TEST
    if(k_strcmp(cmd,"mediatest")==0&&argc==1){
        bool ok=media_test_seed();sh_copy_bounded(out,cap,ok?"Local PNG and FVID test files created":"Media fixture creation failed");return ok?0:1;
    }
#endif
    if(k_strcmp(cmd,"view")==0 || (k_strcmp(cmd,"video")==0&&argc>1)){
        char path[SHFS_PATH];
        if(argc!=2||!shfs_abs_from(shfs_cwd,argv[1],path,sizeof path)||!media_is_file(path)||
           (k_strcmp(cmd,"view")==0&&!media_is_image(path))){
            sh_copy_bounded(out,cap,"Usage: view <PNG/JPEG/WebP> or video <media file>");return 1;
        }
        bool ok=media_open_path(path,false);sh_copy_bounded(out,cap,files_action_status);return ok?0:1;
    }
    if (k_strcmp(cmd, "video") == 0) {
        i32 ai = sh_find_app_idx("Video");
        if (ai >= 0) apps_open(ai);
        k_strcpy(out, "opening Video player");
        return 0;
    }
    if (k_strcmp(cmd, "falco") == 0) {
        i32 ai = sh_find_app_idx("Falco");
        if (argc >= 2) {
            char q[80];
            q[0] = 0;
            for (i32 i = 1; i < argc && k_strlen(q) < 78; i++) {
                if (i > 1) k_strcat(q, " ");
                k_strcat(q, argv[i]);
            }
            falco_set_query(q);
        }
        if (ai >= 0) apps_open(ai);
        k_strcpy(out, "opening Falco browser");
        return 0;
    }
    if (k_strcmp(cmd, "search") == 0) {
        if (argc < 2) { k_strcpy(out, "search: usage: search <query>"); return 1; }
        char q[80];
        q[0] = 0;
        for (i32 i = 1; i < argc && k_strlen(q) < 78; i++) {
            if (i > 1) k_strcat(q, " ");
            k_strcat(q, argv[i]);
        }
        falco_set_query(q);
        i32 ai = sh_find_app_idx("Falco");
        if (ai >= 0) apps_open(ai);
        k_strcpy(out, "search forwarded to Falco");
        return 0;
    }
    if (k_strcmp(cmd,"update")==0 || k_strcmp(cmd,"upgrade")==0){
        if(argc<2 || k_strcmp(argv[1],"status")==0){
            sh_copy_bounded(out,cap,os_update_status());return 0;
        }
        if(k_strcmp(argv[1],"check")==0){
            os_update_check();
            sh_copy_bounded(out,cap,os_update_status());return 0;
        }
        if(k_strcmp(argv[1],"install")==0||k_strcmp(argv[1],"apply")==0){
            if(!os_update_available()){
                sh_copy_bounded(out,cap,"No verified OS update available. Run update check.");
                return 1;
            }
            os_update_apply();
            sh_copy_bounded(out,cap,os_update_status());return 0;
        }
        if(k_strcmp(argv[1],"channel")==0){
            if(argc<3){
                sh_copy_bounded(out,cap,os_update_channel_name());
                return 0;
            }
            u8 selection=255;
            if(k_strcmp(argv[2],"stable")==0)selection=0;
            if(k_strcmp(argv[2],"beta")==0)selection=1;
            if(k_strcmp(argv[2],"alpha")==0)selection=2;
            if(selection>2){
                sh_copy_bounded(out,cap,"Use: update channel stable | beta | alpha");
                return 1;
            }
            os_update_set_channel(selection);
            sh_copy_bounded(out,cap,os_update_channel_name());
            return 0;
        }
        if(k_strcmp(argv[1],"auto")==0){
            os_update_toggle_auto();
            sh_copy_bounded(out,cap,os_update_status());return 0;
        }
        sh_copy_bounded(out,cap,"Usage: update check | install | status | auto | channel [stable|beta|alpha]");
        return 1;
    }
    if (k_strcmp(cmd, "prg") == 0 || k_strcmp(cmd, "pkg") == 0) {
        if (argc < 2 || k_strcmp(argv[1], "help") == 0) {
            k_strcpy(out, "prg: list | installed | search <term> | info <pkg> | install <pkg> | remove <pkg>");
            return 0;
        }
        if (k_strcmp(argv[1], "list") == 0) {
            out[0] = 0;
            for (i32 i = 0; i < prg_count(); i++) {
                const prg_pkg_t *p = prg_at(i);
                if (!p) continue;
                if (k_strlen(out) > cap - 40) break;
                k_strcat(out, prg_is_installed(i) ? "[i] " : "[ ] ");
                k_strcat(out, p->name);
                k_strcat(out, "\n");
            }
            i32 n = k_strlen(out); if (n > 0) out[n - 1] = 0;
            return 0;
        }
        if (k_strcmp(argv[1], "installed") == 0) {
            out[0] = 0;
            for (i32 i = 0; i < prg_count(); i++) {
                if (!prg_is_installed(i)) continue;
                const prg_pkg_t *p = prg_at(i);
                if (!p) continue;
                if (k_strlen(out) > cap - 32) break;
                k_strcat(out, p->name); k_strcat(out, "\n");
            }
            i32 n = k_strlen(out); if (n > 0) out[n - 1] = 0;
            if (!out[0]) k_strcpy(out, "(none)");
            return 0;
        }
        if (k_strcmp(argv[1], "search") == 0) {
            if (argc < 3) { k_strcpy(out, "prg search: missing term"); return 1; }
            out[0] = 0;
            for (i32 i = 0; i < prg_count(); i++) {
                const prg_pkg_t *p = prg_at(i);
                if (!p) continue;
                if (!sh_contains_ci(p->name, argv[2]) && !sh_contains_ci(p->summary, argv[2])) continue;
                if (k_strlen(out) > cap - 48) break;
                k_strcat(out, p->name);
                k_strcat(out, " - ");
                k_strcat(out, p->summary);
                k_strcat(out, "\n");
            }
            i32 n = k_strlen(out); if (n > 0) out[n - 1] = 0;
            if (!out[0]) k_strcpy(out, "no matches");
            return 0;
        }
        if (k_strcmp(argv[1], "info") == 0) {
            if (argc < 3) { k_strcpy(out, "prg info: missing package"); return 1; }
            i32 idx = sh_find_pkg_idx(argv[2]);
            if (idx < 0) { k_strcpy(out, "prg info: package not found"); return 1; }
            const prg_pkg_t *p = prg_at(idx);
            k_strcpy(out, p->name); k_strcat(out, " "); k_strcat(out, p->version);
            k_strcat(out, "\n");
            k_strcat(out, p->summary);
            k_strcat(out, "\nstatus: ");
            k_strcat(out, p->builtin ? "built-in" : (prg_is_installed(idx) ? "installed" : "not installed"));
            if (p->depends && p->depends[0]) { k_strcat(out, "\ndepends: "); k_strcat(out, p->depends); }
            return 0;
        }
        if (k_strcmp(argv[1], "install") == 0 || k_strcmp(argv[1], "remove") == 0) {
            if (argc < 3) { k_strcpy(out, "prg: missing package"); return 1; }
            i32 idx = sh_find_pkg_idx(argv[2]);
            if (idx < 0) { k_strcpy(out, "prg: package not found"); return 1; }
            bool ok = (k_strcmp(argv[1], "install") == 0) ? prg_install(idx) : prg_remove(idx);
            if (ok) {
                k_strcpy(out, argv[1]); k_strcat(out, " ok: "); k_strcat(out, argv[2]);
                return 0;
            }
            k_strcpy(out, argv[1]); k_strcat(out, " failed: "); k_strcat(out, argv[2]);
            return 1;
        }
        k_strcpy(out, "prg: unknown subcommand");
        return 1;
    }

    /* Native QEMU network tools: responses originate from NIC RX packets. */
    if (k_strcmp(cmd,"dns")==0 || k_strcmp(cmd,"ping")==0) {
        if(argc<2) {
            k_strcpy(out,"usage: dns <hostname> | ping <IPv4-or-hostname>");
            return 1;
        }
        u8 address[4];
        if(!native_net_parse_ipv4(argv[1],address) &&
           !native_net_dns_query(argv[1],address)) {
            k_strcpy(out,"network: DNS resolution failed or timed out");
            return 1;
        }
        if(k_strcmp(cmd,"ping")==0) {
            bool success=native_net_ping(address);
            k_strcpy(out,success?"ping: ICMP reply received":"ping: timeout/no ICMP reply");
            return success?0:1;
        }
        out[0]=0;
        char number[16];
        for(i32 i=0;i<4;i++){
            k_itoa(address[i],number,10);
            k_strcat(out,number);
            if(i<3)k_strcat(out,".");
        }
        return 0;
    }
    if(k_strcmp(cmd,"curl")==0 || k_strcmp(cmd,"wget")==0)return curl_command(argc,argv,out,cap);
    if(k_strcmp(cmd,"https")==0 || k_strcmp(cmd,"http")==0) {
        if(argc<3 || cap<128 || cap>4096) {
            k_strcpy(out,"usage: https <hostname> <path> (TLS verified) | http <hostname> <path> (plaintext)");
            return 1;
        }
        bool secure=k_strcmp(cmd,"https")==0;
        bool ok=secure ? native_https_get(argv[1],argv[2],out,(u32)cap)
                       : native_http_get(argv[1],argv[2],out,(u32)cap);
        if(!ok) {
            k_strcpy(out, secure ?
                 "https: TLS handshake, certificate, DNS or response validation failed (never downgraded)" :
                 "http: failed, timed out or incomplete response");
            return 1;
        }
        return 0;
    }


    if(k_strcmp(cmd,"jfs")==0){
        if(!jfs_ready()){
            k_strcpy(out,"jfs: journal unavailable or write-protected (use QEMU 0xFA test disk)");
            return 1;
        }
        if(argc<2 || k_strcmp(argv[1],"stat")==0){
            char n[16];k_strcpy(out,"JFS2 journal | files=");
            k_itoa(jfs_file_count(),n,10);k_strcat(out,n);
            k_strcat(out,"/128 | remaining sectors=");
            k_itoa(jfs_free_sectors(),n,10);k_strcat(out,n);
            return 0;
        }
        if(k_strcmp(argv[1],"fsck")==0){
            u32 files=0,invalid=0;
            if(!jfs_fsck(&files,&invalid)){
                k_strcpy(out,"jfs: read-only recovery scan failed");return 1;
            }
            char n[16];k_strcpy(out,"JFS2 recovered ");
            k_itoa(files,n,10);k_strcat(out,n);
            k_strcat(out," files; incomplete transactions=");
            k_itoa(invalid,n,10);k_strcat(out,n);
            return invalid?1:0;
        }
        if(argc<3){
            k_strcpy(out,"jfs: stat | fsck | write <absolute-path> <text> | cat <absolute-path> | rm <absolute-path>");
            return 1;
        }
        if(k_strcmp(argv[1],"write")==0 && argc>=4){
            u32 len=(u32)k_strlen(argv[3]);
            bool ok=jfs_write(argv[2],(const u8*)argv[3],len);
            k_strcpy(out,ok?"jfs: committed to transactional journal":"jfs: rejected path, full journal or write failed");
            return ok?0:1;
        }
        if(k_strcmp(argv[1],"rm")==0){
            bool ok=jfs_remove(argv[2]);
            k_strcpy(out,ok?"jfs: removed with committed tombstone":"jfs: remove failed");
            return ok?0:1;
        }
        if(k_strcmp(argv[1],"cat")==0){
            static u8 bytes[131072u];
            i32 len=jfs_read(argv[2],bytes,sizeof bytes);
            if(len<0){k_strcpy(out,"jfs: file absent or corrupt");return 1;}
            if(len>=cap){k_strcpy(out,"jfs: larger than terminal buffer; use a file reader");return 1;}
            for(i32 j=0;j<len;j++)
                if(bytes[j]<0x20u&&bytes[j]!='\n'&&bytes[j]!='\t'){
                    k_strcpy(out,"jfs: binary file; cannot display as text");
                    return 1;
                }
            k_memcpy(out,bytes,(u32)len);out[len]=0;return 0;
        }
        k_strcpy(out,"jfs: unknown command");return 1;
    }
    if(k_strcmp(cmd,"xfile")==0) {
        if(!xfs_ready()){
            k_strcpy(out,"xfile: 32KiB volume unavailable (safe disk needed)");
            return 1;
        }
        if(argc==1 || k_strcmp(argv[1],"stat")==0){
            char digits[16];
            k_strcpy(out,"XFS1 32KiB objects: ");
            k_itoa(xfs_count(),digits,10);k_strcat(out,digits);
            k_strcat(out," / 32, per object 32768 bytes");
            return 0;
        }
        if(k_strcmp(argv[1],"fsck")==0){
            u32 files=0,bad=0;
            if(!xfs_fsck(&files,&bad)){
                k_strcpy(out,"xfile: read-only consistency scan failed");return 1;
            }
            char digits[16];
            k_strcpy(out,"XFS1 verified files: ");
            k_itoa(files,digits,10);k_strcat(out,digits);
            k_strcat(out,", corrupt bank copies: ");
            k_itoa(bad,digits,10);k_strcat(out,digits);
            return bad?1:0;
        }
        if(argc<3){k_strcpy(out,"xfile: stat | fsck | fill <name> | rm <name> | inspect <name>");return 1;}
        if(k_strcmp(argv[1],"rm")==0){
            bool success=xfs_remove(argv[2]);
            k_strcpy(out,success?"xfile: removed":"xfile: removal failed");
            return success?0:1;
        }
        static u8 object[32768];
        if(k_strcmp(argv[1],"fill")==0){
            for(u32 j=0;j<32768;j++)object[j]=(u8)((j*37u)&255u);
            bool ok=xfs_write(argv[2],object,32768u);
            k_strcpy(out,ok?"xfile: committed 32768 bytes to safe disk":"xfile: disk write/space failure");
            return ok?0:1;
        }
        if(k_strcmp(argv[1],"inspect")==0){
            i32 len=xfs_read(argv[2],object,sizeof object);
            if(len<0){k_strcpy(out,"xfile: no valid checksum-verified object");return 1;}
            char digits[16];
            k_strcpy(out,"xfile: valid object, bytes=");
            k_itoa((u32)len,digits,10);k_strcat(out,digits);
            return 0;
        }
        if(k_strcmp(argv[1],"elfcheck")==0){
            i32 len=xfs_read(argv[2],object,sizeof object);
            u64 entry=0;u32 count=0;
            bool valid=len>0 && elf64_inspect(object,(u32)len,&entry,&count);
            if(!valid){k_strcpy(out,"elfcheck: rejected invalid/unsafe ELF64");return 1;}
            k_strcpy(out,"elfcheck: valid W^X ELF64 (NOT executed), segments=");
            char num[16];k_itoa(count,num,10);k_strcat(out,num);return 0;
        }
        k_strcpy(out,"xfile: stat | fsck | fill | rm | inspect | elfcheck");
        return 1;
    }
    if(k_strcmp(cmd,"ssdinfo")==0){
        sh_copy_bounded(out,cap,"UEFI firmware storage inventory (no native I/O permission)\n");
        for(u32 i=0;i<falcon_boot_devices.count;i++){
            if(k_strlen(out)>cap-130)break;
            const struct falcon_boot_disk*d=&falcon_boot_devices.disk[i];char num[16];
            const char*kind=d->kind==FALCON_DISK_NVME?"NVMe":d->kind==FALCON_DISK_SATA?"SATA":d->kind==FALCON_DISK_USB?"USB":"Other";
            k_strcat(out,kind);k_strcat(out," ");k_itoa((u32)(d->bytes>>30),num,10);k_strcat(out,num);k_strcat(out," GiB | sector ");k_itoa(d->block,num,10);k_strcat(out,num);k_strcat(out," B");
            u32 f=falcon_telemetry.disk_read_flags[i];if(f&FALCON_STORAGE_READ)k_strcat(out," | boot read OK");if(f&FALCON_STORAGE_GPT)k_strcat(out," | GPT CRC OK");k_strcat(out,"\n");
        }
        return 0;
    }
    if(k_strcmp(cmd,"vmdinfo")==0){
        sh_copy_bounded(out,cap,"Intel VMD controllers (firmware): ");if(cap<240)return 1;char num[16];k_itoa(falcon_telemetry.vmd_count,num,10);k_strcat(out,num);k_strcat(out,"\nNVMe endpoints across firmware PCI segments:\n");
        for(u32 i=0;i<falcon_telemetry.endpoint_count;i++){
          if(k_strlen(out)>cap-100)break;
          const struct falcon_vmd_endpoint*e=&falcon_telemetry.endpoint[i];k_itoa(e->segment,num,16);k_strcat(out,"segment ");k_strcat(out,num);k_strcat(out," BDF ");k_itoa(e->bdf,num,16);k_strcat(out,num);k_strcat(out,"\n");
        }
        k_strcat(out,"Firmware observation only; native VMD DMA not enabled.");return 0;
    }
    if(k_strcmp(cmd,"batteryinfo")==0){
        if((falcon_telemetry.battery_flags&FALCON_BAT_VALID)&&cap>=100){char num[16];k_itoa(falcon_telemetry.battery_percent,num,10);sh_copy_bounded(out,cap,"Battery at boot: ");k_strcat(out,num);k_strcat(out,"% (UEFI snapshot, not live)");return 0;}
        sh_copy_bounded(out,cap,(falcon_power_hints&FALCON_POWER_BAT_HINT)?"ACPI battery ID detected; AML/EC runtime required for actual charge.":"No usable battery telemetry. Percentage unknown.");
        return 0;
    }
    if(k_strcmp(cmd,"hdainfo")==0){
        sh_copy_bounded(out,cap,"HDA firmware observation: ");
        if(!(falcon_boot_devices.hda_flags&FALCON_HDA_FOUND)){sh_copy_bounded(out,cap,"No HDA firmware device");return 1;}
        if(cap<140)return 1;char num[16];k_itoa(falcon_boot_devices.hda_id,num,16);k_strcat(out,num);
        if(falcon_boot_devices.hda_flags&FALCON_HDA_REGS){k_strcat(out," GCAP=0x");k_itoa(falcon_boot_devices.hda_gcap,num,16);k_strcat(out,num);k_strcat(out," STATESTS=0x");k_itoa(falcon_boot_devices.hda_states,num,16);k_strcat(out,num);}
        k_strcat(out," | ");k_strcat(out,hda_pcm_status());return 0;
    }
    if(k_strcmp(cmd,"audioinfo")==0||k_strcmp(cmd,"netcards")==0){
        bool audio=k_strcmp(cmd,"audioinfo")==0;
        sh_copy_bounded(out,cap,audio?"PCI audio controllers / AC97 PCM diagnostic\n":"PCI network controllers\n");
        u32 count=0;
        for(u32 i=0;i<pci_inventory_count();i++){
            u32 cls=pci_inventory_field(i,1),id=pci_inventory_field(i,0);
            if((cls>>16)!=(audio?4u:2u))continue;
            count++;if(k_strlen(out)>cap-110)break;
            char number[16];k_itoa(id&65535u,number,16);k_strcat(out,number);k_strcat(out,":");k_itoa(id>>16,number,16);k_strcat(out,number);k_strcat(out," ");
            const char *kind=audio?((cls>>8)==0x0403u?"HDA (verified DMA required)":(id==0x24158086u)?"AC97 QEMU PCM (TCG only)":(cls>>8)==0x0401u?"AC97/multimedia audio (driver needed)":"multimedia (probe)"):
                (id==0xb72310ecu?(native_net_is_wifi()?"RTL8723BE associated":"RTL8723BE supported"):(id==0x813910ecu?"RTL8139 supported":id==0x10d38086u?"82574L QEMU (TCG only)":((cls>>8)==0x0200u?"Ethernet (driver needed)":"Network (driver needed)")));
            k_strcat(out,kind);k_strcat(out,"\n");
        }
        if(!count)sh_copy_bounded(out,cap,audio?"No PCI audio controller found":"No PCI network controller found");
        return 0;
    }
    if(k_strcmp(cmd,"pcmtest")==0){bool ok=audio_pcm_test();sh_copy_bounded(out,cap,audio_pcm_status());return ok?0:1;}
    if(k_strcmp(cmd,"soundtest")==0){
        /* Explicit legacy PIT2 speaker test, no PCI MMIO or DMA. It does not
         * imply HDA codec or headphone playback is functional. */
        u8 old=inb(0x61);u16 divisor=(u16)(1193182u/523u);
        outb(0x61,old&~3u);outb(0x43,0xB6);outb(0x42,(u8)divisor);outb(0x42,(u8)(divisor>>8));outb(0x61,(old&~3u)|3u);
        pit_sleep(150);outb(0x61,old&~3u);
        sh_copy_bounded(out,cap,"Legacy PC speaker tone requested. HDA/headphones not supported yet.");return 0;
    }
    if(k_strcmp(cmd,"lspci")==0){
        if(cap<220){
            sh_copy_bounded(out,cap,"lspci: output buffer too small");
            return 1;
        }
        u32 total=pci_inventory_count(),start=0;
        bool verbose=argc>=2&&(k_strcmp(argv[1],"-v")==0||
                               k_strcmp(argv[1],"--drivers")==0);
        if(argc>(verbose?2:1)){const char*q=argv[verbose?2:1];while(*q>='0'&&*q<='9'&&start<=256u){start=start*10u+(u32)(*q++-'0');}if(*q||start>total){sh_copy_bounded(out,cap,"Usage: lspci [-v] [offset]");return 1;}}
        u32 limit=total;if(limit>start+20u)limit=start+20u;
        u32 shown=start;
        k_strcpy(out,"PCI inventory: detected devices / active driver status\n");
        for(u32 i=start;i<limit;i++){
            if(k_strlen(out)>cap-190)break;
            shown=i+1u;
            u32 id=pci_inventory_field(i,0),cls=pci_inventory_field(i,1);
            u32 bdf=pci_inventory_field(i,2);
            char n[16];
            k_itoa((bdf>>16)&255u,n,16);k_strcat(out,n);k_strcat(out,":");
            k_itoa((bdf>>8)&31u,n,16);k_strcat(out,n);k_strcat(out,".");
            k_itoa(bdf&7u,n,10);k_strcat(out,n);k_strcat(out," ");
            k_itoa(id&65535u,n,16);k_strcat(out,n);k_strcat(out,":");
            k_itoa(id>>16,n,16);k_strcat(out,n);k_strcat(out," ");
            k_strcat(out,pci_inventory_vendor(i));k_strcat(out," ");
            k_strcat(out,pci_inventory_family(i));k_strcat(out," (class ");
            k_itoa(cls,n,16);k_strcat(out,n);k_strcat(out,") [");
            u32 bound=pci_inventory_field(i,6);
            k_strcat(out,bound==2?"RTL8139 active":pci_inventory_profile(i));k_strcat(out,"]");
            if(verbose){
                u32 caps=pci_inventory_field(i,5);
                if(caps){
                    k_strcat(out," caps:");
                    if(caps&1u)k_strcat(out," PM");
                    if(caps&2u)k_strcat(out," MSI");
                    if(caps&4u)k_strcat(out," PCIe");
                    if(caps&8u)k_strcat(out," MSI-X");
                }
            }
            k_strcat(out,"\n");
        }
        if(total>shown&&k_strlen(out)<cap-64){char n[16];k_strcat(out,"More devices: lspci -v ");k_itoa(shown,n,10);k_strcat(out,n);k_strcat(out,"\n");}
        if(pci_inventory_total()>total&&k_strlen(out)<cap-64)k_strcat(out,"PCI inventory capacity reached.\n");
        return 0;
    }
    if(k_strcmp(cmd,"wifiinfo")==0){
        falcon_wifi_boot_report(out,cap);
        return 0;
    }
    if(k_strcmp(cmd,"hwcheck")==0){
        char digits[16];
        k_strcpy(out,"PCI capability scan (NOT production drivers)\nNVMe: ");
        k_itoa(pci_extended_count(1),digits,10);k_strcat(out,digits);
        k_strcat(out,pci_extended_mmio(1)?" CAP readable":" CAP unavailable");
        k_strcat(out,"\nxHCI: ");
        k_itoa(pci_extended_count(2),digits,10);k_strcat(out,digits);
        k_strcat(out,pci_extended_mmio(2)?" CAP readable":" CAP unavailable");
        k_strcat(out,"\nGPU/VGA: ");
        k_itoa(pci_extended_count(3),digits,10);k_strcat(out,digits);
        return 0;
    }
    if (k_strcmp(cmd,"vm")==0) {
        if (argc<2 || k_strcmp(argv[1],"list")==0) {
            fvm_status(out,cap);return 0;
        }
        if(k_strcmp(argv[1],"start")==0 && argc>=3) {
            i32 slot=fvm_spawn_file(argv[2]);
            if(slot<0){k_strcpy(out,"vm: missing or invalid FVM/1 file");return 1;}
            k_strcpy(out,"vm: started slot ");
            char num[16];k_itoa((u32)slot,num,10);k_strcat(out,num);
            return 0;
        }
        if(k_strcmp(argv[1],"kill")==0 && argc>=3 &&
           argv[2][0]>='0' && argv[2][0]<='3' && !argv[2][1]) {
            bool ok=fvm_kill(argv[2][0]-'0');
            k_strcpy(out,ok?"vm: stopped":"vm: invalid slot");return ok?0:1;
        }
        k_strcpy(out,"vm: list | start <path.fvm> | kill <0..3>");return 1;
    }
    if (k_strcmp(cmd, "pwd") == 0)    { k_strcpy(out, shfs_cwd); return 0; }
    if (k_strcmp(cmd, "uname") == 0)  {
#if ARCH_x86_64
        k_strcpy(out, FALCON_RELEASE_LABEL " x86_64 bare-metal");
#else
        k_strcpy(out, FALCON_RELEASE_LABEL " i386 bare-metal");
#endif
        return 0;
    }
    if (k_strcmp(cmd, "hwinfo") == 0) {
        hw_probe_summary(out, cap);
        return 0;
    }
    if (k_strcmp(cmd, "lscpu") == 0) {
        hw_probe_summary(out, cap);
        return 0;
    }
    if (k_strcmp(cmd, "ver") == 0 || k_strcmp(cmd, "version") == 0) {
        k_strcpy(out, FALCON_RELEASE_KERNEL_PREFIX);
#if ARCH_x86_64
        k_strcat(out, "x86_64  channel=" FALCON_RELEASE_CHANNEL);
#else
        k_strcat(out, "i386  channel=" FALCON_RELEASE_CHANNEL);
#endif
        return 0;
    }
    if (k_strcmp(cmd, "whoami") == 0) {
        const falcon_user_t *u = users_at(SET.active_user);
        k_strcpy(out, u ? u->name : "falcon");
        return 0;
    }
    if (k_strcmp(cmd, "date") == 0) {
        rtc_time_t t; rtc_local(&t);
        char num[16];
        out[0] = 0;
        loc_format_date(out, &t);
        k_strcat(out, "  ");
        if (t.hour < 10) k_strcat(out, "0");
        k_itoa(t.hour, num, 10); k_strcat(out, num); k_strcat(out, ":");
        if (t.min  < 10) k_strcat(out, "0");
        k_itoa(t.min,  num, 10); k_strcat(out, num);
        return 0;
    }
    if (k_strcmp(cmd, "cd") == 0) {
        if (argc < 2) { k_strcpy(shfs_cwd, "/home/falcon"); return 0; }
        char tmp[SHFS_PATH];
        if (argv[1][0] == '/') {
            k_strcpy(tmp, argv[1]);
        } else if (k_strcmp(argv[1], "..") == 0) {
            if (!shfs_abs_from(shfs_cwd, "..", tmp, sizeof tmp)) return 1;
        } else {
            if (!shfs_abs_from(shfs_cwd, argv[1], tmp, sizeof tmp)) return 1;
        }
        shfs_ent_t *t = shfs_lookup(tmp);
        if (!t || !t->is_dir) {
            k_strcpy(out, "cd: not a directory");
            return 1;
        }
        k_strcpy(shfs_cwd, tmp);
        return 0;
    }
    if (k_strcmp(cmd, "ls") == 0) {
        shfs_format_ls(shfs_cwd, out, cap);
        return 0;
    }
    if (k_strcmp(cmd, "cat") == 0) {
        if (argc < 2) return 1;
        shfs_ent_t *f = shfs_lookup_rel(shfs_cwd, argv[1]);
        if (!f || f->is_dir) { k_strcpy(out, "cat: not found: "); k_strcat(out, argv[1]); return 1; }
        i32 k = 0;
        while (f->data[k] && k < cap - 1) { out[k] = f->data[k]; k++; }
        out[k] = 0;
        return 0;
    }
    if (k_strcmp(cmd, "echo") == 0) {
        if(cap<=0)return 1;i32 used=0;
        for(i32 i=1;i<argc&&used<cap-1;i++){
            if(i>1)out[used++]=' ';
            for(i32 j=0;argv[i][j]&&used<cap-1;j++)out[used++]=argv[i][j];
        }
        out[used]=0;return 0;
    }
    if (k_strcmp(cmd, "env") == 0 || k_strcmp(cmd, "set") == 0) {
        out[0] = 0;
        for (i32 i = 0; i < SH_VARS; i++) if (sh_vars[i].used) {
            k_strcat(out, sh_vars[i].name);
            k_strcat(out, "=");
            k_strcat(out, sh_vars[i].value);
            k_strcat(out, " ");
        }
        return 0;
    }
    if (k_strcmp(cmd, "unset") == 0) {
        if (argc < 2) return 1;
        shvar_t *v = sh_var_find(argv[1]);
        if (v) v->used = false;
        return 0;
    }
    if (k_strcmp(cmd, "rm") == 0) {
        if (argc < 2) return 1;
        char abs[SHFS_PATH];
        if (!shfs_abs_from(shfs_cwd, argv[1], abs, sizeof abs)) return 1;
        if (!shfs_rm_abs(abs)) { k_strcpy(out, "rm: failed"); return 1; }
        return 0;
    }
    if (k_strcmp(cmd, "touch") == 0) {
        if (argc < 2) return 1;
        char abs[SHFS_PATH];
        if (!shfs_abs_from(shfs_cwd, argv[1], abs, sizeof abs)) return 1;
        if (!shfs_touch_abs(abs)) return 1;
        return 0;
    }
    if (k_strcmp(cmd, "cp") == 0 || k_strcmp(cmd, "mv") == 0) {
        if (argc < 3) return 1;
        char abs_src[SHFS_PATH], abs_dst[SHFS_PATH];
        if (!shfs_abs_from(shfs_cwd, argv[1], abs_src, sizeof abs_src)) return 1;
        if (!shfs_abs_from(shfs_cwd, argv[2], abs_dst, sizeof abs_dst)) return 1;
        shfs_ent_t *src = shfs_lookup(abs_src);
        if (!src || src->is_dir) { k_strcpy(out, "no such file"); return 1; }
        shfs_ent_t *dst = shfs_open_w_abs(abs_dst, false);
        if (!dst) return 1;
        for (u32 i = 0; i < src->len && i < SH_FBYTES - 1; i++) dst->data[i] = src->data[i];
        dst->len = src->len;
        dst->data[dst->len] = 0;
        if (k_strcmp(cmd, "mv") == 0)
            (void)shfs_rm_abs(abs_src);
        return 0;
    }
    if (k_strcmp(cmd, "mkdir") == 0 || k_strcmp(cmd, "rmdir") == 0) {
        if (argc < 2) { k_strcpy(out, cmd); k_strcat(out, ": missing operand"); return 1; }
        char abs[SHFS_PATH];
        if (!shfs_abs_from(shfs_cwd, argv[1], abs, sizeof abs)) return 1;
        if (k_strcmp(cmd, "mkdir") == 0) {
            if (!shfs_mkdir_abs(abs)) { k_strcpy(out, "mkdir: failed"); return 1; }
            return 0;
        }
        shfs_ent_t *e = shfs_lookup(abs);
        if (!e || !e->is_dir) { k_strcpy(out, "rmdir: not a directory"); return 1; }
        if (!shfs_rm_abs(abs)) { k_strcpy(out, "rmdir: not empty or failed"); return 1; }
        return 0;
    }
    /* head / tail [-n N] file --------------------------------------- */
    if (k_strcmp(cmd, "head") == 0 || k_strcmp(cmd, "tail") == 0) {
        i32 n = 5; i32 farg = 1;
        if (argc >= 3 && argv[1][0] == '-' && argv[1][1] == 'n') {
            n = 0; const char *p = argv[2];
            while (*p >= '0' && *p <= '9') { n = n*10 + (*p - '0'); p++; }
            farg = 3;
        } else if (argc >= 4 && k_strcmp(argv[1], "-n") == 0) {
            n = 0; const char *p = argv[2];
            while (*p >= '0' && *p <= '9') { n = n*10 + (*p - '0'); p++; }
            farg = 3;
        }
        if (argc <= farg) return 1;
        shfs_ent_t *f = shfs_lookup_rel(shfs_cwd, argv[farg]);
        if (!f) { k_strcpy(out, cmd); k_strcat(out, ": no such file"); return 1; }
        /* count newlines */
        i32 total = 1;
        for (u32 i = 0; i < f->len; i++) if (f->data[i] == '\n') total++;
        i32 keep_from = 0, keep_to = total;
        if (k_strcmp(cmd, "head") == 0) keep_to = (n < total) ? n : total;
        else                            keep_from = (total - n > 0) ? total - n : 0;
        out[0] = 0; i32 k = 0; i32 line_idx = 0; i32 oc = 0;
        for (u32 i = 0; i < f->len && oc < cap - 1; i++) {
            if (line_idx >= keep_from && line_idx < keep_to) out[oc++] = f->data[i];
            if (f->data[i] == '\n') line_idx++;
            (void)k;
        }
        out[oc] = 0;
        return 0;
    }
    /* wc [-l|-w|-c] file -------------------------------------------- */
    if (k_strcmp(cmd, "wc") == 0) {
        char mode = 0; i32 farg = 1;
        if (argc >= 3 && argv[1][0] == '-') { mode = argv[1][1]; farg = 2; }
        if (argc <= farg) return 1;
        shfs_ent_t *f = shfs_lookup_rel(shfs_cwd, argv[farg]);
        if (!f) { k_strcpy(out, "wc: no such file"); return 1; }
        u32 lines = 0, words = 0, chars = f->len; bool inw = false;
        for (u32 i = 0; i < f->len; i++) {
            if (f->data[i] == '\n') lines++;
            bool sp = (f->data[i] == ' ' || f->data[i] == '\t' || f->data[i] == '\n');
            if (!sp && !inw) { words++; inw = true; }
            else if (sp)     { inw = false; }
        }
        if (f->len > 0 && f->data[f->len - 1] != '\n') lines++;
        char num[16];
        out[0] = 0;
        if (mode == 'l' || mode == 0) { k_itoa(lines, num, 10); k_strcat(out, num); k_strcat(out, " "); }
        if (mode == 'w' || mode == 0) { k_itoa(words, num, 10); k_strcat(out, num); k_strcat(out, " "); }
        if (mode == 'c' || mode == 0) { k_itoa(chars, num, 10); k_strcat(out, num); k_strcat(out, " "); }
        k_strcat(out, argv[farg]);
        return 0;
    }
    /* sort / uniq — operate on file content line-by-line ------------ */
    if (k_strcmp(cmd, "sort") == 0 || k_strcmp(cmd, "uniq") == 0) {
        if (argc < 2) return 1;
        shfs_ent_t *f = shfs_lookup_rel(shfs_cwd, argv[1]);
        if (!f) { k_strcpy(out, cmd); k_strcat(out, ": no such file"); return 1; }
        /* split into up to 32 lines (max 96 chars each)               */
        char lines[32][96]; i32 nl = 0;
        i32 li = 0; lines[0][0] = 0;
        for (u32 i = 0; i < f->len && nl < 32; i++) {
            if (f->data[i] == '\n') {
                lines[nl][li] = 0; nl++; li = 0;
                if (nl < 32) lines[nl][0] = 0;
            } else if (li < 95) {
                lines[nl][li++] = f->data[i];
            }
        }
        if (li > 0 && nl < 32) { lines[nl][li] = 0; nl++; }
        if (k_strcmp(cmd, "sort") == 0) {
            /* O(n^2) selection sort (n ≤ 32, fine)                   */
            for (i32 a = 0; a < nl - 1; a++) {
                i32 best = a;
                for (i32 b = a + 1; b < nl; b++)
                    if (k_strcmp(lines[b], lines[best]) < 0) best = b;
                if (best != a) {
                    char tmp[96]; k_strcpy(tmp, lines[a]);
                    k_strcpy(lines[a], lines[best]); k_strcpy(lines[best], tmp);
                }
            }
        } else { /* uniq — drop adjacent duplicates                  */
            i32 w = 0;
            for (i32 r = 0; r < nl; r++) {
                if (w == 0 || k_strcmp(lines[w - 1], lines[r]) != 0) {
                    if (w != r) k_strcpy(lines[w], lines[r]);
                    w++;
                }
            }
            nl = w;
        }
        out[0] = 0; i32 oc = 0;
        for (i32 a = 0; a < nl && oc < cap - 2; a++) {
            for (i32 b = 0; lines[a][b] && oc < cap - 2; b++) out[oc++] = lines[a][b];
            if (a < nl - 1) out[oc++] = '\n';
        }
        out[oc] = 0;
        return 0;
    }
    /* grep PATTERN file --------------------------------------------- */
    if (k_strcmp(cmd, "grep") == 0) {
        if (argc < 3) { k_strcpy(out, "grep: usage: grep PATTERN FILE"); return 1; }
        shfs_ent_t *f = shfs_lookup_rel(shfs_cwd, argv[2]);
        if (!f) { k_strcpy(out, "grep: no such file"); return 1; }
        const char *pat = argv[1]; i32 pl = k_strlen(pat);
        out[0] = 0; i32 oc = 0;
        i32 line_start = 0;
        for (u32 i = 0; i <= f->len; i++) {
            if (i == f->len || f->data[i] == '\n') {
                /* check pat in [line_start, i) */
                bool hit = false;
                for (i32 a = line_start; a + pl <= (i32)i && !hit; a++) {
                    bool ok = true;
                    for (i32 b = 0; b < pl && ok; b++)
                        if (f->data[a + b] != pat[b]) ok = false;
                    if (ok) hit = true;
                }
                if (hit) {
                    for (i32 a = line_start; a < (i32)i && oc < cap - 2; a++)
                        out[oc++] = f->data[a];
                    if (oc < cap - 2) out[oc++] = '\n';
                }
                line_start = i + 1;
            }
        }
        if (oc > 0) out[oc - 1] = 0;
        else        out[0] = 0;
        return 0;
    }
    /* tr FROM TO — character-class translate (echo|tr 'a-z' 'A-Z')  */
    if (k_strcmp(cmd, "tr") == 0) {
        if (argc < 3) return 1;
        const char *from = argv[1], *to = argv[2];
        i32 fl = k_strlen(from);
        out[0] = 0; i32 oc = 0;
        /* tr operates on the file we were given, defaulting to a piped
         * stdin (we don't implement pipes here, so callers redirect).  */
        const char *src = (argc >= 4) ? argv[3] : "";
        shfs_ent_t *f = shfs_lookup_rel(shfs_cwd, src);
        const char *data = f ? f->data : src;
        u32 dlen = f ? f->len : (u32)k_strlen(src);
        for (u32 i = 0; i < dlen && oc < cap - 1; i++) {
            char c = data[i]; bool hit = false;
            for (i32 j = 0; j < fl; j++) {
                if (from[j] == c) {
                    out[oc++] = (j < k_strlen(to)) ? to[j] : c;
                    hit = true; break;
                }
            }
            if (!hit) out[oc++] = c;
        }
        out[oc] = 0;
        return 0;
    }
    /* cut -c N-M file ----------------------------------------------- */
    if (k_strcmp(cmd, "cut") == 0) {
        if (argc < 4) return 1;
        i32 a = 1, b = 1;
        const char *spec = argv[2];
        if (argv[1][0] == '-' && argv[1][1] == 'c') {
            a = 0; const char *p = spec;
            while (*p >= '0' && *p <= '9') { a = a * 10 + (*p - '0'); p++; }
            if (*p == '-') {
                p++; b = 0;
                while (*p >= '0' && *p <= '9') { b = b * 10 + (*p - '0'); p++; }
            } else b = a;
        }
        shfs_ent_t *f = shfs_lookup_rel(shfs_cwd, argv[3]);
        if (!f) return 1;
        out[0] = 0; i32 oc = 0; i32 col = 1;
        for (u32 i = 0; i < f->len && oc < cap - 1; i++) {
            if (f->data[i] == '\n') {
                out[oc++] = '\n'; col = 1; continue;
            }
            if (col >= a && col <= b) out[oc++] = f->data[i];
            col++;
        }
        out[oc] = 0;
        return 0;
    }
    /* tee file — overwrite a file with the joined remaining args ---- */
    if (k_strcmp(cmd, "tee") == 0) {
        if (argc < 2) return 1;
        shfs_ent_t *f = shfs_open_w_rel(shfs_cwd, argv[1], false);
        if (!f) return 1;
        out[0] = 0;
        for (i32 i = 2; i < argc; i++) {
            i32 ol = k_strlen(out);
            if (i > 2 && ol < cap - 1) k_strcat(out, " ");
            k_strcat(out, argv[i]);
        }
        i32 ol = k_strlen(out);
        for (i32 i = 0; i < ol && i < SH_FBYTES - 1; i++) f->data[i] = out[i];
        f->len = ol; f->data[f->len] = 0;
        return 0;
    }
    /* find — list all absolute shfs paths ---------------------------- */
    if (k_strcmp(cmd, "find") == 0) {
        shfs_paths_dump(out, cap);
        return 0;
    }
    /* basename / dirname ------------------------------------------- */
    if (k_strcmp(cmd, "basename") == 0) {
        if (argc < 2) return 1;
        const char *p = argv[1]; const char *last = p;
        for (; *p; p++) if (*p == '/') last = p + 1;
        k_strcpy(out, last);
        return 0;
    }
    if (k_strcmp(cmd, "dirname") == 0) {
        if (argc < 2) return 1;
        i32 last = -1;
        for (i32 i = 0; argv[1][i]; i++) if (argv[1][i] == '/') last = i;
        if (last < 0) { k_strcpy(out, "."); return 0; }
        for (i32 i = 0; i < last; i++) out[i] = argv[1][i];
        out[last] = 0; if (last == 0) k_strcpy(out, "/");
        return 0;
    }
    /* more / less — single-page cat ------------------------------- */
    if (k_strcmp(cmd, "more") == 0 || k_strcmp(cmd, "less") == 0) {
        if (argc < 2) return 1;
        shfs_ent_t *f = shfs_lookup_rel(shfs_cwd, argv[1]);
        if (!f) return 1;
        i32 k = 0;
        while (f->data[k] && k < cap - 1) { out[k] = f->data[k]; k++; }
        out[k] = 0;
        return 0;
    }
    /* xxd / hexdump first 64 bytes -------------------------------- */
    if (k_strcmp(cmd, "xxd") == 0 || k_strcmp(cmd, "hexdump") == 0) {
        if (argc < 2) return 1;
        shfs_ent_t *f = shfs_lookup_rel(shfs_cwd, argv[1]);
        if (!f) return 1;
        out[0] = 0; char num[8]; i32 oc = 0;
        for (u32 i = 0; i < f->len && i < 64 && oc < cap - 8; i++) {
            u8 b = (u8)f->data[i];
            const char *hex = "0123456789abcdef";
            num[0] = hex[(b >> 4) & 0xF]; num[1] = hex[b & 0xF]; num[2] = ' '; num[3] = 0;
            k_strcat(out, num); oc += 3;
        }
        return 0;
    }
    /* file — guess content type ------------------------------------ */
    if (k_strcmp(cmd, "file") == 0) {
        if (argc < 2) return 1;
        shfs_ent_t *f = shfs_lookup_rel(shfs_cwd, argv[1]);
        if (!f) { k_strcpy(out, "file: no such file"); return 1; }
        bool ascii = true;
        for (u32 i = 0; i < f->len; i++) {
            u8 c = (u8)f->data[i];
            if (c < 9 || (c > 13 && c < 32) || c == 127) { ascii = false; break; }
        }
        k_strcpy(out, argv[1]);
        k_strcat(out, ascii ? ": ASCII text" : ": data");
        return 0;
    }
    /* printf — %s only --------------------------------------------- */
    if (k_strcmp(cmd, "printf") == 0) {
        out[0] = 0;
        if (argc < 2) return 0;
        i32 ai = 2;
        for (i32 i = 0; argv[1][i]; i++) {
            if (argv[1][i] == '%' && argv[1][i + 1] == 's' && ai < argc) {
                k_strcat(out, argv[ai++]); i++;
            } else if (argv[1][i] == '\\' && argv[1][i + 1] == 'n') {
                k_strcat(out, "\n"); i++;
            } else {
                char one[2] = { argv[1][i], 0 }; k_strcat(out, one);
            }
        }
        return 0;
    }
    /* yes — bash echoes 'y' forever; we echo it once so the term
     * doesn't lock up                                              */
    if (k_strcmp(cmd, "yes") == 0) {
        k_strcpy(out, argc >= 2 ? argv[1] : "y");
        return 0;
    }
    /* seq M [N] ---------------------------------------------------- */
    if (k_strcmp(cmd, "seq") == 0) {
        if (argc < 2) return 1;
        i32 a = 1, b = 0;
        const char *p1 = argv[1];
        i32 v1 = 0; while (*p1 >= '0' && *p1 <= '9') { v1 = v1 * 10 + (*p1 - '0'); p1++; }
        if (argc >= 3) {
            a = v1;
            const char *p2 = argv[2]; b = 0;
            while (*p2 >= '0' && *p2 <= '9') { b = b * 10 + (*p2 - '0'); p2++; }
        } else { a = 1; b = v1; }
        out[0] = 0; char num[16];
        for (i32 i = a; i <= b && k_strlen(out) < cap - 8; i++) {
            k_itoa(i, num, 10); k_strcat(out, num);
            if (i < b) k_strcat(out, "\n");
        }
        return 0;
    }
    /* expr / test / [ ---------------------------------------------- */
    if (k_strcmp(cmd, "expr") == 0) {
        if (argc < 4) return 1;
        i32 a = 0, b = 0;
        const char *p = argv[1]; while (*p >= '0' && *p <= '9') { a = a * 10 + (*p - '0'); p++; }
        p = argv[3]; while (*p >= '0' && *p <= '9') { b = b * 10 + (*p - '0'); p++; }
        i32 r = 0;
        if (k_strcmp(argv[2], "+") == 0) r = a + b;
        else if (k_strcmp(argv[2], "-") == 0) r = a - b;
        else if (k_strcmp(argv[2], "*") == 0) r = a * b;
        else if (k_strcmp(argv[2], "/") == 0) r = (b == 0) ? 0 : a / b;
        else if (k_strcmp(argv[2], "%") == 0) r = (b == 0) ? 0 : a % b;
        else { k_strcpy(out, "expr: unsupported op"); return 2; }
        char num[16]; k_itoa(r, num, 10); k_strcpy(out, num);
        return 0;
    }
    if (k_strcmp(cmd, "test") == 0 || k_strcmp(cmd, "[") == 0) {
        /* [ -z STR ] / [ -n STR ] / [ A = B ] / [ A != B ] / [ A -lt B ] etc */
        i32 stripped = (k_strcmp(cmd, "[") == 0 &&
                        argc >= 2 && k_strcmp(argv[argc - 1], "]") == 0) ? 1 : 0;
        i32 nargs = argc - stripped;
        if (nargs == 3) {
            i32 a = 0, b = 0;
            for (i32 i = 0; argv[1][i]; i++) a = a * 10 + (argv[1][i] - '0');
            for (i32 i = 0; argv[3][i]; i++) b = b * 10 + (argv[3][i] - '0');
            if (k_strcmp(argv[2], "=")    == 0) return k_strcmp(argv[1], argv[3]) == 0 ? 0 : 1;
            if (k_strcmp(argv[2], "!=")   == 0) return k_strcmp(argv[1], argv[3]) != 0 ? 0 : 1;
            if (k_strcmp(argv[2], "-eq")  == 0) return a == b ? 0 : 1;
            if (k_strcmp(argv[2], "-ne")  == 0) return a != b ? 0 : 1;
            if (k_strcmp(argv[2], "-lt")  == 0) return a <  b ? 0 : 1;
            if (k_strcmp(argv[2], "-le")  == 0) return a <= b ? 0 : 1;
            if (k_strcmp(argv[2], "-gt")  == 0) return a >  b ? 0 : 1;
            if (k_strcmp(argv[2], "-ge")  == 0) return a >= b ? 0 : 1;
        } else if (nargs == 2) {
            if (k_strcmp(argv[1], "-z") == 0) return argv[2][0] == 0 ? 0 : 1;
            if (k_strcmp(argv[1], "-n") == 0) return argv[2][0] != 0 ? 0 : 1;
            if (k_strcmp(argv[1], "-e") == 0 || k_strcmp(argv[1], "-f") == 0)
                return shfs_lookup_rel(shfs_cwd, argv[2]) ? 0 : 1;
        }
        return 1;
    }
    /* alias / export — we accept the syntax but treat them as no-ops
     * (assignment via X=val already covered above)                  */
    if (k_strcmp(cmd, "alias") == 0 || k_strcmp(cmd, "export") == 0) return 0;
    /* sleep — cooperative spin (1s = ~PIT_HZ ticks).  Single-task
     * kernel, so we just no-op past tiny intervals.                 */
    if (k_strcmp(cmd, "sleep") == 0) return 0;
    /* history — show the last command we just ran (single slot).    */
    if (k_strcmp(cmd, "history") == 0) { k_strcpy(out, "1  (history is shell-buffered)"); return 0; }
    /* ---- system info commands ---------------------------------- */
    if (k_strcmp(cmd, "hostname") == 0) { k_strcpy(out, "falcon-1"); return 0; }
    if (k_strcmp(cmd, "id") == 0) {
        const falcon_user_t *u = users_at(SET.active_user);
        k_strcpy(out, "uid=1000(");
        k_strcat(out, u ? u->name : "falcon");
        k_strcat(out, ") gid=1000(staff)");
        return 0;
    }
    if (k_strcmp(cmd, "groups") == 0) { k_strcpy(out, "staff falcon"); return 0; }
    if (k_strcmp(cmd, "who") == 0 || k_strcmp(cmd, "w") == 0 ||
        k_strcmp(cmd, "users") == 0) {
        out[0] = 0;
        for (i32 i = 0; i < SET.user_count; i++) {
            if (i > 0) k_strcat(out, "\n");
            k_strcat(out, SET.users[i].name);
            k_strcat(out, "  tty1   (local)");
        }
        return 0;
    }
    if (k_strcmp(cmd, "uptime") == 0) {
        u32 h = 0, m = 0, s = 0; pit_uptime(&h, &m, &s);
        char num[16]; out[0] = 0;
        k_strcat(out, "up ");
        k_itoa(h, num, 10); k_strcat(out, num); k_strcat(out, "h ");
        k_itoa(m, num, 10); k_strcat(out, num); k_strcat(out, "m ");
        k_itoa(s, num, 10); k_strcat(out, num); k_strcat(out, "s, ");
        k_itoa(SET.user_count, num, 10); k_strcat(out, num);
        k_strcat(out, " user(s)");
        return 0;
    }
    if (k_strcmp(cmd, "cal") == 0) {
        rtc_time_t t; rtc_local(&t);
        char num[16];
        k_strcpy(out, loc_month_short(t.month)); k_strcat(out, " ");
        k_itoa(t.year, num, 10); k_strcat(out, num);
        return 0;
    }
    /* ps / top — single-task kernel; show one fake row              */
    if (k_strcmp(cmd, "ps") == 0 || k_strcmp(cmd, "top") == 0 ||
        k_strcmp(cmd, "jobs") == 0) {
        k_strcpy(out, "  PID TTY     TIME CMD\n    1 tty1   0:00 falcon-kernel\n   42 tty1   0:00 ");
        k_strcat(out, cmd);
        return 0;
    }
    if (k_strcmp(cmd, "kill") == 0) { k_strcpy(out, "kill: no userland processes"); return 1; }
    /* df / du / free / mount / lsblk -------------------------------- */
    if (k_strcmp(cmd, "df") == 0) {
        i32 disks = ata_probe_count();
        char num[28], tag[24];
        k_strcpy(out,
                 "Filesystem   SizeMiB  UsedMiB AvailMiB Mounted\n");
        if (disks <= 0) {
            k_strcat(out,
                     "ramfs        -       -       -       /\n");
            return 0;
        }
        for (i32 d = 0; d < disks; d++) {
            u64 sec = ata_sectors(d);
            if (sec == 0) continue;
            u32 mib = (u32)((sec * 512u) / (1024u * 1024u));
            tag[0] = 0;
            k_strcpy(tag, "ata");
            k_itoa((u32)d, num, 10);
            k_strcat(tag, num);
            k_strcat(out, tag);
            for (i32 pad = k_strlen(tag); pad < 14; pad++) k_strcat(out, " ");
            k_itoa(mib, num, 10);
            k_strcat(out, num);
            k_strcat(out, "     -       -       /\n");
        }
        return 0;
    }
    if (k_strcmp(cmd, "du") == 0) {
        shfs_du_dump(out, cap);
        return 0;
    }
    if (k_strcmp(cmd, "free") == 0) {
        char tot[28], used[28], fr[28];
        u64 mib = RAM_TOTAL_BYTES / ((u64)1024 * 1024);
        u64 u_mib = (mib > 256u) ? 256u : (mib > 32u ? mib / 8u : 8u);
        u64 f_mib = (mib > u_mib) ? (mib - u_mib) : 0;
        k_u64_to_dec(mib, tot);
        k_u64_to_dec(u_mib, used);
        k_u64_to_dec(f_mib, fr);
        k_strcpy(out,
                 "               totalMiB       usedMiB       freeMiB\nMem: ");
        k_strcat(out, tot);
        while (k_strlen(out) < 42) k_strcat(out, " ");
        k_strcat(out, used);
        while (k_strlen(out) < 58) k_strcat(out, " ");
        k_strcat(out, fr);
        k_strcat(out, "\n(mmap totals from firmware; kernel+BSS heuristic in used)");
        return 0;
    }
    if (k_strcmp(cmd, "mount") == 0) {
        k_strcpy(out, "ata0 on / type FalconFS (rw,relatime)\nshfs on /home/falcon type ramfs (rw)");
        return 0;
    }
    if (k_strcmp(cmd, "lsblk") == 0) {
        char num[28], nm[24];
        k_strcpy(out, "NAME        SIZEMiB TRAN\n");
        i32 disks = ata_probe_count();
        for (i32 i = 0; i < disks; i++) {
            u64 sec = ata_sectors(i);
            u32 mib = sec ? (u32)((sec * 512ull) / (1024ull * 1024ull)) : 0;
            nm[0] = 0;
            k_strcpy(nm, "ata");
            k_itoa((u32)i, num, 10); k_strcat(nm, num);
            k_strcat(out, nm);
            for (i32 pad = k_strlen(nm); pad < 12; pad++) k_strcat(out, " ");
            k_itoa(mib, num, 10);
            k_strcat(out, num);
            k_strcat(out, "    disk\n");
        }
        if (disks == 0)
            k_strcat(out, "(no block devices)\n");
        return 0;
    }
    /* power -------------------------------------------------------- */
    if (k_strcmp(cmd, "reboot") == 0) {
        k_strcpy(out, "reboot scheduled — see Power menu (F12)");
        return 0;
    }
    if (k_strcmp(cmd, "shutdown") == 0 || k_strcmp(cmd, "poweroff") == 0 ||
        k_strcmp(cmd, "halt") == 0) {
        k_strcpy(out, cmd); k_strcat(out, ": use F12 power menu to confirm");
        return 0;
    }
    /* which / type — search built-in keywords ---------------------- */
    if (k_strcmp(cmd, "which") == 0 || k_strcmp(cmd, "type") == 0) {
        if (argc < 2) return 1;
        static const char *BUILTINS[] = {
            "pwd","cd","ls","cat","echo","env","set","unset","export","alias",
            "rm","touch","cp","mv","mkdir","rmdir","head","tail","wc","sort",
            "uniq","grep","tr","cut","tee","find","basename","dirname","more",
            "less","xxd","hexdump","file","printf","yes","seq","expr","test",
            "[","sleep","history","hostname","id","groups","who","w","users",
            "uptime","cal","ps","top","jobs","kill","df","du","free","mount",
            "lsblk","lspci","hwcheck","wifiinfo","reboot","shutdown","poweroff","halt","which","type","hwinfo",
            "uname","whoami","doctor","date","clear","help","true","false","exit",
            "man","open","xdg-open","prg","pkg","chrome","falco","heroic",
            "video","search","update","upgrade","ver","version","lscpu",NULL
        };
        for (i32 i = 0; BUILTINS[i]; i++) {
            if (k_strcmp(BUILTINS[i], argv[1]) == 0) {
                k_strcpy(out, argv[1]);
                k_strcat(out, ": shell builtin");
                return 0;
            }
        }
        k_strcpy(out, argv[1]); k_strcat(out, " not found");
        return 1;
    }
    /* unknown */
    k_strcpy(out, cmd); k_strcat(out, ": command not found");
    return 127;
}

/* Find the first occurrence of needle in haystack, returning its index
 * or -1.  We can't rely on libc.                                     */
static i32 sh_find(const char *hay, const char *needle)
{
    i32 nl = k_strlen(needle);
    for (i32 i = 0; hay[i]; i++) {
        bool ok = true;
        for (i32 j = 0; j < nl && ok; j++)
            if (hay[i + j] != needle[j]) ok = false;
        if (ok) return i;
    }
    return -1;
}

static void sh_emit(const char *s, char *out, i32 cap)
{
    if (!out) { term_push(s); return; }
    i32 k = k_strlen(out);
    while (*s && k < cap - 1) out[k++] = *s++;
    out[k] = 0;
}

/* Run one statement (already split on ';'). Recurses for if/for. */
static void sh_run_stmt(const char *line, char *out, i32 cap)
{
    /* skip leading spaces */
    while (sh_isspace(*line)) line++;
    if (!*line) return;

    /* if cmd ; then cmd ; fi */
    if (k_strncmp(line, "if ", 3) == 0) {
        i32 t = sh_find(line, " then ");
        i32 f = sh_find(line, " fi");
        if (t > 0 && f > t) {
            char cond[128], body[128];
            i32 ci = 0;
            for (i32 i = 3; i < t && ci < 127; i++) cond[ci++] = line[i];
            cond[ci] = 0;
            i32 bi = 0;
            for (i32 i = t + 6; i < f && bi < 127; i++) body[bi++] = line[i];
            body[bi] = 0;
            char buf[64]; sh_run_stmt(cond, buf, sizeof buf);
            /* exit status 0 from cond means "true": run body. We
             * approximate by checking whether `true` / non-`false` was
             * the cond first arg.                                    */
            char tok[1][64];
            i32 nt = sh_tokenise(cond, tok, 1);
            i32 truthy = (nt > 0 && k_strcmp(tok[0], "false") != 0);
            if (truthy) sh_run_stmt(body, out, cap);
        }
        return;
    }
    /* for x in a b c ; do cmd ; done */
    if (k_strncmp(line, "for ", 4) == 0) {
        i32 in_idx = sh_find(line, " in ");
        i32 do_idx = sh_find(line, " do ");
        i32 dn_idx = sh_find(line, " done");
        if (in_idx > 0 && do_idx > in_idx && dn_idx > do_idx) {
            char var[16]; i32 vi = 0;
            for (i32 i = 4; i < in_idx && vi < 15; i++) var[vi++] = line[i];
            var[vi] = 0;
            char list[128]; i32 li = 0;
            for (i32 i = in_idx + 4; i < do_idx && li < 127; i++) list[li++] = line[i];
            list[li] = 0;
            char body[128]; i32 bi = 0;
            for (i32 i = do_idx + 4; i < dn_idx && bi < 127; i++) body[bi++] = line[i];
            body[bi] = 0;
            char items[8][64];
            i32 nitems = sh_tokenise(list, items, 8);
            for (i32 i = 0; i < nitems; i++) {
                sh_var_set(var, items[i]);
                sh_run_stmt(body, out, cap);
            }
        }
        return;
    }

    /* pipe + redirect: split at first '|', then handle '>' on RHS too */
    char left[128] = {0}, right[128] = {0};
    bool has_pipe = false;
    i32 pi = sh_find(line, "|");
    if (pi >= 0) {
        for (i32 i = 0; i < pi && i < 127; i++) left[i] = line[i];
        i32 r = 0; for (i32 i = pi + 1; line[i] && r < 127; i++) right[r++] = line[i];
        has_pipe = true;
    } else {
        k_strcpy(left, line);
    }

    /* output redirect on left side */
    char redir_name[16] = {0};
    bool append = false;
    {
        i32 gg = sh_find(left, ">>");
        if (gg >= 0) {
            append = true;
            char fn[64]; i32 k = 0;
            for (i32 i = gg + 2; left[i] && k < 63; i++) if (!sh_isspace(left[i]) || k) fn[k++] = left[i];
            fn[k] = 0;
            /* strip trailing spaces in name */
            while (k > 0 && sh_isspace(fn[k - 1])) fn[--k] = 0;
            k_strcpy(redir_name, fn);
            left[gg] = 0;
        } else {
            i32 g = sh_find(left, ">");
            if (g >= 0) {
                char fn[64]; i32 k = 0;
                for (i32 i = g + 1; left[i] && k < 63; i++) if (!sh_isspace(left[i]) || k) fn[k++] = left[i];
                fn[k] = 0;
                while (k > 0 && sh_isspace(fn[k - 1])) fn[--k] = 0;
                k_strcpy(redir_name, fn);
                left[g] = 0;
            }
        }
    }

    /* run left */
    char larg[8][64];
    i32 lac = sh_tokenise(left, larg, 8);
    char lout[256];
    sh_run_argv(lac, larg, lout, sizeof lout);

    if (redir_name[0]) {
        shfs_ent_t *f = shfs_open_w_rel(shfs_cwd, redir_name, append);
        if (f) {
            u32 n = f->len;
            for (i32 i = 0; lout[i] && n < SH_FBYTES - 2; i++) f->data[n++] = lout[i];
            f->data[n++] = '\n';
            f->data[n] = 0;
            f->len = n;
        }
        return;
    }

    if (has_pipe) {
        /* feed lout as $_ to right side */
        sh_var_set("_", lout);
        char rarg[8][64];
        i32 rac = sh_tokenise(right, rarg, 8);
        char rout[256];
        /* if right is `cat`/`grep`/`wc`, treat lout as input. We
         * simplify: if right is `wc`, count words; if `grep <pat>`,
         * filter lines containing pat; otherwise fall back to running
         * the right command and concatenating its own output.        */
        if (rac > 0 && k_strcmp(rarg[0], "wc") == 0) {
            i32 nw = 0; bool in = false;
            for (i32 i = 0; lout[i]; i++) {
                if (sh_isspace(lout[i])) in = false;
                else if (!in) { in = true; nw++; }
            }
            char num[16]; k_itoa((u32)nw, num, 10);
            sh_emit(num, out, cap);
        } else if (rac >= 2 && k_strcmp(rarg[0], "grep") == 0) {
            const char *pat = rarg[1];
            i32 i = 0; bool any = false;
            while (lout[i]) {
                i32 j = i; while (lout[j] && lout[j] != '\n') j++;
                /* line is lout[i..j) */
                bool match = false;
                for (i32 s = i; s < j && !match; s++) {
                    bool ok = true;
                    for (i32 t = 0; pat[t] && ok; t++)
                        if (s + t >= j || lout[s + t] != pat[t]) ok = false;
                    if (ok) match = true;
                }
                if (match) {
                    if (any) sh_emit("\n", out, cap);
                    char tmp[160]; i32 k = 0;
                    for (i32 s = i; s < j && k < 159; s++) tmp[k++] = lout[s];
                    tmp[k] = 0;
                    sh_emit(tmp, out, cap);
                    any = true;
                }
                i = j; if (lout[i]) i++;
            }
        } else {
            sh_run_argv(rac, rarg, rout, sizeof rout);
            sh_emit(rout, out, cap);
        }
        return;
    }

    sh_emit(lout, out, cap);
}

static void sh_run_line(const char *line)
{
    /* split on ';' */
    char buf[128];
    i32 bi = 0;
    for (i32 i = 0; line[i] && i < 127; i++) {
        if (line[i] == ';') {
            buf[bi] = 0;
            char outbuf[256]; outbuf[0] = 0;
            sh_run_stmt(buf, outbuf, sizeof outbuf);
            if (outbuf[0]) {
                /* split on '\n' so multi-line output scrolls properly */
                i32 s = 0;
                for (i32 j = 0; ; j++) {
                    if (outbuf[j] == '\n' || outbuf[j] == 0) {
                        char tmp[TERM_COLS];
                        i32 k = 0;
                        for (i32 t = s; t < j && k < TERM_COLS - 1; t++) tmp[k++] = outbuf[t];
                        tmp[k] = 0;
                        if (k) term_push(tmp);
                        if (outbuf[j] == 0) break;
                        s = j + 1;
                    }
                }
            }
            bi = 0;
        } else {
            buf[bi++] = line[i];
        }
    }
    buf[bi] = 0;
    if (bi == 0) return;
    char outbuf[256]; outbuf[0] = 0;
    sh_run_stmt(buf, outbuf, sizeof outbuf);
    if (outbuf[0]) {
        i32 s = 0;
        for (i32 j = 0; ; j++) {
            if (outbuf[j] == '\n' || outbuf[j] == 0) {
                char tmp[TERM_COLS];
                i32 k = 0;
                for (i32 t = s; t < j && k < TERM_COLS - 1; t++) tmp[k++] = outbuf[t];
                tmp[k] = 0;
                if (k) term_push(tmp);
                if (outbuf[j] == 0) break;
                s = j + 1;
            }
        }
    }
}

static void render_term(i32 wx, i32 wy, i32 ww, i32 wh, u32 frame)
{
    (void)frame;
    term_init();
    /* dark terminal panel for contrast against light theme */
    gfx_round_rect_a(wx + 20, wy + 8, ww - 40, wh - 28, 10, 0x101218, 255);
    gfx_round_outline(wx + 20, wy + 8, ww - 40, wh - 28, 10, PAL_HAIRLINE);

    gfx_text(wx + 30, wy + 18,
             T("FalconOS shell — POSIX subset", "FalconOS kabuğu — POSIX alt kümesi"),
             0xCFE6FF);
    gfx_text(wx + 30, wy + 38,
             T("Try: help · hwinfo · prg · update check — cat readme.txt",
              "Deneyin: help · hwinfo · prg · update check — cat readme.txt"),
             0x8AAACE);

    for (i32 i = 0; i < TERM_LINES; i++) {
        gfx_text(wx + 32, wy + 64 + i * 18, term_buf[i], 0xDEEEFF);
    }
    /* current input line */
    char line[TERM_COLS + 24];
    k_strcpy(line, "[");
    const falcon_user_t *u = users_at(SET.active_user);
    k_strcat(line, u ? u->name : "falcon");
    k_strcat(line, "@falcon ");
    /* show only the basename of CWD to keep prompt short */
    const char *base = shfs_cwd; for (i32 i = 0; shfs_cwd[i]; i++) if (shfs_cwd[i] == '/') base = &shfs_cwd[i + 1];
    k_strcat(line, base[0] ? base : "/");
    k_strcat(line, "]$ ");
    k_strcat(line, term_input);
    if ((g_ticks / 50) & 1) k_strcat(line, "_");
    gfx_text(wx + 32, wy + 64 + TERM_LINES * 18, line, COL_OK);
}

static void term_input_key(i32 key)
{
    term_init();
    if(clip_field(term_input,&term_input_len,TERM_COLS,key,false))return;
    if (key == KEY_ENTER) {
        char prompt[TERM_COLS];
        k_strcpy(prompt, "$ ");
        k_strcat(prompt, term_input);
        term_push(prompt);
        sh_run_line(term_input);
        term_input_len = 0;
        term_input[0]  = 0;
        return;
    }
    if (key == KEY_BACKSPACE) {
        sh_buf_pop_utf8(term_input, &term_input_len);
        return;
    }
    (void)sh_buf_append_key(term_input, &term_input_len, TERM_COLS, key);
}

/* --- Calculator ---------------------------------------------------------- */
static i32  calc_acc      = 0;
static i32  calc_buf      = 0;
static char calc_op       = '+';
static bool calc_has_buf  = false;
static char calc_disp[24] = "0";

static void calc_refresh_disp(void)
{
    i32 v = calc_has_buf ? calc_buf : calc_acc;
    char tmp[16];
    bool neg = (v < 0);
    if (neg) v = -v;
    k_itoa((u32)v, tmp, 10);
    k_strcpy(calc_disp, neg ? "-" : "");
    k_strcat(calc_disp, tmp);
}
static void calc_apply(void)
{
    if (!calc_has_buf) return;
    switch (calc_op) {
    case '+': calc_acc += calc_buf; break;
    case '-': calc_acc -= calc_buf; break;
    case '*': calc_acc *= calc_buf; break;
    case '/': calc_acc = calc_buf ? calc_acc / calc_buf : 0; break;
    }
    calc_buf = 0;
    calc_has_buf = false;
    calc_refresh_disp();
}
static void calc_input_key(i32 key)
{
    if (key >= '0' && key <= '9') {
        calc_buf = calc_buf * 10 + (key - '0');
        calc_has_buf = true;
        calc_refresh_disp();
        return;
    }
    if (key == '+' || key == '-' || key == '*' || key == '/') {
        calc_apply();
        calc_op = (char)key;
        return;
    }
    if (key == KEY_ENTER || key == '=') { calc_apply(); return; }
    if (key == 'c' || key == 'C')        {
        calc_acc = calc_buf = 0; calc_has_buf = false; calc_op = '+';
        calc_refresh_disp(); return;
    }
}
static void render_calc(i32 wx, i32 wy, i32 ww, i32 wh, u32 frame)
{
    (void)frame; (void)wh;
    section(wx, wy, T("Calculator", "Hesap makinesi"),
            T("+ − × ÷ digits  c=clear  Enter =", "+ − × ÷ rakamlar c=temizle Enter ="));

    /* readout */
    i32 dx = wx + 24, dy = wy + 60, dw = ww - 48, dh = 60;
    gfx_round_rect_a(dx, dy, dw, dh, 12, PAL_PANEL_DEEP, 255);
    gfx_round_outline(dx, dy, dw, dh, 12, PAL_HAIRLINE);
    gfx_text(dx + dw - gfx_text_width(calc_disp) - 16, dy + 22, calc_disp, PAL_TEXT);

    /* op + acc indicator */
    char hint[40] = "acc ";
    char tmp[12];
    bool neg = (calc_acc < 0);
    k_itoa(neg ? (u32)(-calc_acc) : (u32)calc_acc, tmp, 10);
    if (neg) k_strcat(hint, "-");
    k_strcat(hint, tmp);
    k_strcat(hint, "   op ");
    char opbuf[2] = {calc_op, 0};
    k_strcat(hint, opbuf);
    gfx_text(dx + 16, dy + 22, hint, PAL_TEXT_DIM);

    /* on-screen keypad (visual only) */
    const char *keys = "789+456-123*0=c/";
    i32 bx = wx + 24, by = wy + 140, bw = (ww - 48) / 4 - 6, bh = 36;
    for (i32 i = 0; i < 16; i++) {
        i32 r = i / 4, c = i % 4;
        i32 x = bx + c * (bw + 8), y = by + r * (bh + 8);
        bool op = (c == 3) || keys[i] == '=' || keys[i] == 'c';
        gfx_round_rect_a(x, y, bw, bh, 8, op ? PAL_ACCENT_DIM : PAL_PANEL_DEEP, 255);
        gfx_round_outline(x, y, bw, bh, 8, PAL_HAIRLINE);
        char b[2] = {keys[i], 0};
        gfx_text_centered(x + bw / 2, y + bh / 2 - 8, b, PAL_TEXT);
    }
}

/* --- Settings (v5: live, persistent across the kernel) ------------------- */
/*  Settings is a multi-row form; the user selects a row with up/down,
 *  and uses left/right (or Enter) to toggle / cycle the value.            */
typedef enum {
    SR_THEME = 0, SR_ACCENT, SR_AERO, SR_LANG, SR_KBD, SR_TZ, SR_DOCK,
    SR_ANIM, SR_WIDGETS, SR_WALLPAPER, SR_VIEWPORT, SR_PASSWORD, SR_USERS, SR_DRIVERS,
    SR_SAVE, SR_LOCK, SR_COUNT
} set_row_t;

static i32 set_row = 0;
static i32 settings_scroll=0;
static i32 settings_view_min=0,settings_view_max=0;
static const char *VIEWPORT_NAMES[] = {
    "native", "1280x800", "1920x1080", "2560x1440", "1024x768",
};
static const i32 VIEWPORT_W[] = { 0, 1280, 1920, 2560, 1024 };
static const i32 VIEWPORT_H[] = { 0,  800, 1080, 1440,  768 };
static i32 set_viewport_idx = 0;

/* Curated timezone presets — covers the cities our target users live in
 * without dragging in a full zoneinfo / DST database.                   */
typedef struct { const char *label; i32 minutes; } tz_preset_t;
static const tz_preset_t TZ_PRESETS[] = {
    { "Honolulu (UTC-10)",  -600 },
    { "Los Angeles (UTC-8)", -480 },
    { "New York (UTC-5)",    -300 },
    { "Sao Paulo (UTC-3)",   -180 },
    { "London (UTC+0)",         0 },
    { "Paris (UTC+1)",         60 },
    { "Istanbul (UTC+3)",     180 },
    { "Dubai (UTC+4)",        240 },
    { "Mumbai (UTC+5:30)",    330 },
    { "Bangkok (UTC+7)",      420 },
    { "Beijing (UTC+8)",      480 },
    { "Tokyo (UTC+9)",        540 },
    { "Sydney (UTC+10)",      600 },
};
#define TZ_PRESET_COUNT ((i32)(sizeof TZ_PRESETS / sizeof *TZ_PRESETS))

static i32 tz_preset_index(void)
{
    for (i32 i = 0; i < TZ_PRESET_COUNT; i++)
        if (TZ_PRESETS[i].minutes == SET.tz_minutes) return i;
    return 6; /* Istanbul */
}

static char set_pwd[24];
static i32  set_pwd_len = 0;
static bool set_pwd_editing = false;

static void set_input_key(i32 key)
{
    if (set_pwd_editing) {
        if (key == KEY_BACKSPACE) { sh_buf_pop_utf8(set_pwd, &set_pwd_len); return; }
        if (key == KEY_ENTER)     {
            set_pwd[set_pwd_len] = 0;
            k_strcpy(SET.password, set_pwd);
            set_pwd_editing = false;
            return;
        }
        if (key == KEY_ESC)       { set_pwd_editing = false; return; }
        (void)sh_buf_append_key(set_pwd, &set_pwd_len, 24, key);
        return;
    }

    if (key == KEY_UP   && set_row > 0)             set_row--;
    if (key == KEY_DOWN && set_row < SR_COUNT - 1)  set_row++;
    if(set_row<settings_scroll)settings_scroll=set_row;

    if (key == KEY_LEFT || key == KEY_RIGHT || key == KEY_ENTER || key == ' ') {
        i32 d = (key == KEY_LEFT) ? -1 : 1;
        switch (set_row) {
        case SR_THEME: {
            i32 v = (i32)SET.theme + d;
            if (v < 0)             v = THEME_COUNT - 1;
            if (v >= THEME_COUNT)  v = 0;
            SET.theme = (theme_t)v;
            break;
        }
        case SR_ACCENT:
            { i32 v = (i32)SET.accent + d;
              if (v < 0)             v = ACC_COUNT - 1;
              if (v >= ACC_COUNT)    v = 0;
              SET.accent = (accent_t)v; }
            break;
        case SR_AERO:
            SET.aero_enabled = !SET.aero_enabled;
            break;
        case SR_LANG:
            { i32 v = (i32)SET.lang + d;
              if (v < 0)             v = LANG_COUNT - 1;
              if (v >= LANG_COUNT)   v = 0;
              SET.lang = (lang_t)v; }
            break;
        case SR_KBD:
            { i32 v = (i32)SET.kbd_layout + d;
              if (v < 0)               v = KBD_COUNT - 1;
              if (v >= KBD_COUNT)      v = 0;
              SET.kbd_layout = (kbd_layout_t)v; }
            break;
        case SR_TZ:
            { i32 v = (tz_preset_index() + d + TZ_PRESET_COUNT) % TZ_PRESET_COUNT;
              SET.tz_minutes = TZ_PRESETS[v].minutes; }
            break;
        case SR_DOCK:
            { i32 v = SET.dock_size + d; if (v < 0) v = 0; if (v > 4) v = 4;
              SET.dock_size = v; }
            break;
        case SR_ANIM:
            SET.animations = !SET.animations;
            break;
        case SR_WIDGETS:
            SET.widgets_shown = !SET.widgets_shown;
            break;
        case SR_WALLPAPER: {
            media_wallpaper_clear();
            i32 v=(i32)SET.wallpaper_style+d;
            if(v<0)v=7;
            SET.wallpaper_style=(u32)(v%8);
            bool saved=diskdb_save(); /* only validated FalconFS partition */
#ifdef FALCON_QEMU_UI_GALLERY
            outb(0xE9,'w');outb(0xE9,saved?'S':'s');
            outb(0xE9,'w');outb(0xE9,'P');
#endif
            break;
        }
        case SR_VIEWPORT:
            { i32 n = (i32)(sizeof VIEWPORT_NAMES / sizeof *VIEWPORT_NAMES);
              i32 v = (set_viewport_idx + d + n) % n;
              set_viewport_idx = v;
              SET.viewport_w = VIEWPORT_W[v];
              SET.viewport_h = VIEWPORT_H[v]; }
            break;
        case SR_PASSWORD:
            /* Never write plaintext passwords into persistent settings.
             * User credentials are PBKDF2-hashed during first-run setup.
             * Password changes require a future authenticated account UI. */
            break;
        case SR_USERS:
            /* cycle which user is "default" (auto-focused on next boot)   */
            for (i32 i = 0, hops = 0; i < FALCON_MAX_USERS && hops < 2; i++) {
                i32 idx = (SET.default_user + d + FALCON_MAX_USERS) % FALCON_MAX_USERS;
                if (SET.users[idx].in_use) { users_set_default(idx); break; }
                d += (d > 0) ? 1 : -1;
                hops++;
            }
            break;
        case SR_SAVE:
            diskdb_save();
            break;
        case SR_LOCK:
            lockscreen_lock();
            break;
        }
    }
}

#define SR_BOX_H 32

static void s_row(i32 x, i32 y, i32 w, const char *label, const char *val,
                  bool active, u32 valcolor)
{
    y-=settings_scroll*36;
    if(y<settings_view_min||y+SR_BOX_H>settings_view_max)return;
    gfx_round_rect_a(x, y, w, SR_BOX_H, 11,
                     active ? 0xDBE9FFu : PAL_PANEL_DEEP, 255);
    gfx_round_outline(x, y, w, SR_BOX_H, 11,
                      active ? 0x337DF6u : PAL_HAIRLINE);
    gfx_text(x + 14, y + 9, label, PAL_TEXT);
    gfx_text(x + w - gfx_text_width(val) - 14, y + 9, val, valcolor);
}

static void render_settings(i32 wx, i32 wy, i32 ww, i32 wh, u32 frame)
{
    (void)frame;
    i32 sx=wx+22,sw=ww-44;
    gfx_round_rect_a(sx,wy+7,sw,100,19,PAL_PANEL_DEEP,255);
    gfx_round_outline(sx,wy+7,sw,100,19,PAL_HAIRLINE);
    gfx_round_rect(sx+18,wy+24,49,49,16,PAL_ACCENT);
    gfx_circle_outline(sx+43,wy+48,14,0xFFFFFFu);
    gfx_circle(sx+43,wy+48,5,0xFFFFFFu);
    gfx_text_lg(sx+85,wy+22,T("Make FalconOS yours","FalconOS'u kisisellestir"),PAL_TEXT);
    gfx_text(sx+85,wy+60,
        T("Themes / colors / accounts / display","Temalar / renkler / hesaplar / ekran"),PAL_TEXT_DIM);
    /* Interactive theme swatches: native palette changes immediately. */
    static const u32 swatches[THEME_COUNT] = {
        0xE8EFF8u,0x202937u,0x6CB7DCu,0xB9C9D8u,0xDAA5A0u
    };
    i32 mx_theme,my_theme;bool held_theme;
    mouse_get(&mx_theme,&my_theme,&held_theme);(void)held_theme;
    for(i32 t=0;t<THEME_COUNT;t++){
        i32 cx=sx+sw-159+t*29,cy=wy+80;
        gfx_round_rect(cx,cy,24,15,5,swatches[t]);
        if((i32)SET.theme==t)
            gfx_round_outline(cx-2,cy-2,28,19,7,PAL_ACCENT);
        if(wm_click_enabled()&&mx_theme>=cx&&mx_theme<cx+24 &&
           my_theme>=cy&&my_theme<cy+15){
            SET.theme=(theme_t)t;(void)mouse_consume_click();
        }
    }
    i32 sy=wy+124;
    i32 step=36;
    settings_view_min=sy-1;
    settings_view_max=wy+wh-42;
    i32 visible=(settings_view_max-settings_view_min)/step;
    if(visible<2)visible=2;
    if(set_row>=settings_scroll+visible)
        settings_scroll=set_row-visible+1;
    if(set_row<settings_scroll)settings_scroll=set_row;
    gfx_text(wx+ww-192,wy+112,
      "Up/Down   Left/Right",PAL_TEXT_DIM);
    if(wm_click_enabled()){
        i32 mx,my;bool pressed;mouse_get(&mx,&my,&pressed);(void)pressed;
        if(mx>=sx&&mx<sx+sw&&my>=settings_view_min &&
           my<settings_view_max){
            i32 picked=settings_scroll+(my-settings_view_min)/step;
            if(picked>=0&&picked<SR_COUNT){
                (void)mouse_consume_click();
                set_row=picked;
                set_input_key(KEY_RIGHT);
            }
        }
    }     /* row vertical pitch                            */
    char val[40];

    /* Theme ------------------------------------------------------------ */
    {
        const char *theme_names[THEME_COUNT] = {
            "Lumen (Light)", "Nox (Dark)", "Liquid Glass",
            "Nordic", "Rose Gold"
        };
        s_row(sx, sy + SR_THEME * step, sw,
              T("Theme", "Tema"),
              theme_names[SET.theme],
              set_row == SR_THEME, PAL_TEXT);
    }

    /* Accent ----------------------------------------------------------- */
    {
        const char *names[ACC_COUNT] = { "Blue", "Purple", "Green", "Pink", "Graphite" };
        s_row(sx, sy + SR_ACCENT * step, sw,
              T("Accent", "Vurgu"), names[SET.accent],
              set_row == SR_ACCENT, PAL_ACCENT);
        i32 accent_y=sy+(SR_ACCENT-settings_scroll)*step+SR_BOX_H/2;
        if(accent_y>settings_view_min+6&&accent_y<settings_view_max-6)
            gfx_circle(sx+sw-14,accent_y,6,PAL_ACCENT);
    }

    /* Aero --- frosted glass toggle ------------------------------------ */
    s_row(sx, sy + SR_AERO * step, sw,
          T("Aero (transparency)", "Aero (şeffaflık)"),
          SET.aero_enabled ? T("on", "açık") : T("off", "kapalı"),
          set_row == SR_AERO,
          SET.aero_enabled ? COL_OK : PAL_TEXT_DIM);

    /* Language --------------------------------------------------------- */
    s_row(sx, sy + SR_LANG * step, sw,
          TX("Language", "Dil", "Sprache", "Langue", "Idioma"),
          lang_name(SET.lang),
          set_row == SR_LANG, PAL_TEXT);

    /* Keyboard layout -------------------------------------------------- */
    s_row(sx, sy + SR_KBD * step, sw,
          T("Keyboard layout", "Klavye düzeni"),
          kbd_layout_name(SET.kbd_layout),
          set_row == SR_KBD, PAL_TEXT);

    /* Timezone --------------------------------------------------------- */
    s_row(sx, sy + SR_TZ * step, sw,
          T("Timezone", "Zaman dilimi"),
          TZ_PRESETS[tz_preset_index()].label,
          set_row == SR_TZ, PAL_TEXT);

    /* Dock size -------------------------------------------------------- */
    {
        char num[8]; k_itoa(50 + SET.dock_size * 9, num, 10);
        k_strcpy(val, num); k_strcat(val, " px");
        s_row(sx, sy + SR_DOCK * step, sw,
              T("Dock size", "Dock boyutu"), val,
              set_row == SR_DOCK, PAL_TEXT);
    }

    /* Animations ------------------------------------------------------- */
    s_row(sx, sy + SR_ANIM * step, sw,
          T("Animations", "Animasyonlar"),
          SET.animations ? T("on", "açık") : T("off", "kapalı"),
          set_row == SR_ANIM, SET.animations ? COL_OK : PAL_TEXT_DIM);

    /* Widgets ---------------------------------------------------------- */
    s_row(sx, sy + SR_WIDGETS * step, sw,
          T("Desktop widgets", "Masaüstü widgetlar"),
          SET.widgets_shown ? T("shown", "açık") : T("hidden", "gizli"),
          set_row == SR_WIDGETS,
          SET.widgets_shown ? COL_OK : PAL_TEXT_DIM);

    /* Wallpaper --------------------------------------------- */
    {
        static const char *wallpapers[]={
            "Aurora", "Midnight blue", "Violet", "Sunset",
            "Forest", "Graphite", "Ocean", "Rose dawn"
        };
        s_row(sx,sy+SR_WALLPAPER*step,sw,
              T("Wallpaper", "Arka plan"),
              wallpapers[SET.wallpaper_style%8u],
              set_row==SR_WALLPAPER,PAL_ACCENT);
    }

    /* Viewport / resolution ------------------------------------------- */
    s_row(sx, sy + SR_VIEWPORT * step, sw,
          T("Resolution", "Çözünürlük"),
          VIEWPORT_NAMES[set_viewport_idx],
          set_row == SR_VIEWPORT, PAL_TEXT);

    /* Password --------------------------------------------------------- */
    {
        const char *p;
        if (set_pwd_editing) {
            static char masked[24];
            for (i32 i = 0; i < set_pwd_len; i++) masked[i] = '*';
            masked[set_pwd_len] = 0;
            p = masked;
        } else {
            p = "Protected by account login";
        }
        s_row(sx, sy + SR_PASSWORD * step, sw,
              T("Password", "Parola"), p,
              set_row == SR_PASSWORD,
              k_strlen(SET.password) ? COL_OK : PAL_TEXT_DIM);
    }

    /* Users — list count + which user is default ----------------------- */
    {
        char ubuf[40];
        k_itoa((u32)SET.user_count, ubuf, 10);
        k_strcat(ubuf, T(" users  -  default: ", " kullanıcı  -  varsayılan: "));
        if (SET.default_user >= 0 && SET.default_user < FALCON_MAX_USERS &&
            SET.users[SET.default_user].in_use) {
            k_strcat(ubuf, SET.users[SET.default_user].name);
        } else {
            k_strcat(ubuf, "?");
        }
        s_row(sx, sy + SR_USERS * step, sw,
              T("Users", "Kullanıcılar"), ubuf,
              set_row == SR_USERS, PAL_ACCENT);
    }

    /* Drivers status — one-line health summary built from runtime
     * counters in kbd.c / drivers/ata_pio.c.  The label gets a green dot
     * when nothing has gone wrong, an amber/red one when a driver
     * reports retries or hard failures.                              */
    {
        u32 ks, kk, kd; kbd_stats(&ks, &kk, &kd);
        u32 ms, md, mc; mouse_stats(&ms, &md, &mc);
        u32 ar, aw, art, af; ata_stats(&ar, &aw, &art, &af);

        char dbuf[120];
        char tmp[16];
        /* K: keys (drops) | M: clicks (drops) | D: io (retries / FAIL)   */
        k_strcpy(dbuf, "K:");
        k_itoa(kk, tmp, 10); k_strcat(dbuf, tmp);
        if (kd) { k_strcat(dbuf, " drop "); k_itoa(kd, tmp, 10); k_strcat(dbuf, tmp); }
        k_strcat(dbuf, "  M:");
        k_itoa(mc, tmp, 10); k_strcat(dbuf, tmp);
        if (md) { k_strcat(dbuf, " drop "); k_itoa(md, tmp, 10); k_strcat(dbuf, tmp); }
        k_strcat(dbuf, "  D:");
        k_itoa(ar + aw, tmp, 10); k_strcat(dbuf, tmp);
        if (art) { k_strcat(dbuf, " retry "); k_itoa(art, tmp, 10); k_strcat(dbuf, tmp); }
        if (af)  { k_strcat(dbuf, " FAIL ");  k_itoa(af,  tmp, 10); k_strcat(dbuf, tmp); }
        if(k_strlen(dbuf)<78){
            k_strcat(dbuf,"  PCI:");
            k_itoa(pci_inventory_count(),tmp,10);
            k_strcat(dbuf,tmp);
        }
        /* Detected NVMe/xHCI/GPU is not equivalent to a working driver.
         * 'lspci' shows actual PCI IDs with explicit probe-only wording. */
        u32 status_color = COL_OK;
        if (kd || md || art) status_color = COL_WARN;
        if (af)              status_color = COL_ERR;

        s_row(sx, sy + SR_DRIVERS * step, sw,
              T("Drivers", "Sürücüler"), dbuf,
              set_row == SR_DRIVERS, status_color);
    }

    /* Save to disk ----------------------------------------------------- */
    s_row(sx, sy + SR_SAVE * step, sw,
          T("Save to disk", "Diske kaydet"),
          T("Enter", "Enter"),
          set_row == SR_SAVE, COL_OK);

    /* Lock ------------------------------------------------------------- */
    s_row(sx, sy + SR_LOCK * step, sw,
          T("Lock screen now", "Kilit ekranı"),
          T("Enter", "Enter"),
          set_row == SR_LOCK, COL_WARN);
}

/* --- Notes --------------------------------------------------------------- */
#define NOTES_MAX 256
#define NOTES_FILE "/home/falcon/Desktop/Notes.txt"
static char notes_buf[NOTES_MAX] = "Notes - FalconOS\n\n";
static i32 notes_len = 0;
static bool notes_loaded;
static void notes_init_once(void) {
    if(notes_loaded)return;
    notes_loaded=true;
    shfs_ent_t *saved=shfs_lookup(NOTES_FILE);
    if(saved&&!saved->is_dir&&saved->len<NOTES_MAX){
        k_memcpy(notes_buf,saved->data,saved->len);
        notes_len=(i32)saved->len;
        notes_buf[notes_len]=0;
    }else notes_len=k_strlen(notes_buf);
}
static void notes_save(void){
    shfs_ent_t *f=shfs_open_w_abs(NOTES_FILE,false);
    if(!f)return;
    k_memcpy(f->data,notes_buf,(u32)notes_len);
    f->len=(u32)notes_len;f->data[notes_len]=0;
    /* PFS copy-on-write writeback occurs in the kernel main loop. */
}
static void notes_input_key(i32 key)
{
    notes_init_once();
    if(clip_field(notes_buf,&notes_len,NOTES_MAX,key,true)){notes_save();return;}
    if (key == KEY_BACKSPACE) {
        sh_buf_pop_utf8(notes_buf, &notes_len);
    } else if (key == KEY_ENTER) {
        if (notes_len < NOTES_MAX - 1) {
            notes_buf[notes_len++] = '\n';
            notes_buf[notes_len] = 0;
        }
    } else {
        (void)sh_buf_append_key(notes_buf, &notes_len, NOTES_MAX, key);
    }
    notes_save();
#ifdef FALCON_QEMU_UI_GALLERY
    /* Real keyboard-to-editor evidence; do not infer edit success from window paint. */
    outb(0xE9, 't');
#endif
}
static void render_notes(i32 wx, i32 wy, i32 ww, i32 wh, u32 frame)
{
    (void)frame;
    notes_init_once();
    section(wx, wy, T("Notes", "Notlar"),
            T("Type freely · Backspace · Enter newline",
              "Özgür yazın · Geri Sil · Enter satır"));

    i32 px = wx + 24, py = wy + 60, pw = ww - 48, ph = wh - 84;
    gfx_round_rect_a(px, py, pw, ph, 12, PAL_PANEL_DEEP, 255);
    gfx_round_outline(px, py, pw, ph, 12, PAL_HAIRLINE);

    /* render buf with naive line wrapping at \n */
    i32 ty = py + 12;
    i32 line_start = 0;
    for (i32 i = 0; i <= notes_len; i++) {
        if (notes_buf[i] == '\n' || i == notes_len) {
            char tmp[80];
            i32 n = i - line_start;
            if (n > 78) n = 78;
            k_memcpy(tmp, &notes_buf[line_start], n);
            tmp[n] = 0;
            gfx_text(px + 14, ty, tmp, PAL_TEXT);
            ty += 18;
            line_start = i + 1;
            if (ty > py + ph - 24) break;
        }
    }
    /* caret */
    if ((g_ticks / 50) & 1) {
        i32 cols = sh_utf8_chars_between(notes_buf, line_start, notes_len);
        gfx_text(px + 14 + cols * 8, ty, "_", PAL_ACCENT);
    }
}

/* --- Calendar: real RTC dates, Gregorian months, keyboard navigation ---- */
static i32 calendar_view_offset=0; /* +/-24 months from current RTC month */
static void calendar_input_key(i32 key){
    bool moved=false;
    if(key==KEY_LEFT && calendar_view_offset>-24){
        calendar_view_offset--;moved=true;
    }else if(key==KEY_RIGHT && calendar_view_offset<24){
        calendar_view_offset++;moved=true;
    }else if(key=='t'||key=='T'||key==KEY_HOME){
        calendar_view_offset=0;moved=true;
    }
#ifdef FALCON_QEMU_UI_GALLERY
    /* A keypress alone is not proof that the application processed it.
     * CI waits for this marker AND a subsequent complete framebuffer. */
    if(moved){
        outb(0xE9,'M');
        outb(0xE9,(u8)(calendar_view_offset>0?'N':
                        calendar_view_offset<0?'P':'T'));
    }
#else
    (void)moved;
#endif
}
static void render_calendar(i32 wx,i32 wy,i32 ww,i32 wh,u32 frame){
    (void)frame;
    section(wx,wy,T("Calendar","Takvim"),
            T("RTC calendar | arrow keys: months | T: today",
              "Gercek takvim | oklar: aylar | T: bugun"));
    rtc_time_t now;
    rtc_local(&now); /* timezone comes from Settings, not PIT uptime */
    u32 year,month;
    calendar_shift_month(now.year,now.month,calendar_view_offset,&year,&month);
    u32 days=calendar_month_days(year,month);
    u32 first=calendar_weekday_monday(year,month,1u);
    char yearbuf[16],heading[48];
    k_itoa(year,yearbuf,10);
    k_strcpy(heading,loc_month_short((u8)month));
    k_strcat(heading," ");
    k_strcat(heading,yearbuf);

    i32 cx=wx+ww/2,grid_x=wx+24,grid_w=ww-48;
    gfx_round_rect(cx-138,wy+58,276,42,12,PAL_PANEL_HI);
    gfx_text_lg_centered(cx,wy+65,heading,PAL_TEXT);
    /* Clickable native month navigation, not just decorative glyphs. */
    gfx_round_rect(wx+26,wy+59,78,37,10,PAL_PANEL_HI);
    gfx_round_outline(wx+26,wy+59,78,37,10,PAL_HAIRLINE);
    gfx_text_centered(wx+65,wy+70,"< PREV",PAL_ACCENT);
    gfx_round_rect(wx+ww-106,wy+59,78,37,10,PAL_PANEL_HI);
    gfx_round_outline(wx+ww-106,wy+59,78,37,10,PAL_HAIRLINE);
    gfx_text_centered(wx+ww-67,wy+70,"NEXT >",PAL_ACCENT);
    if(wm_click_enabled() && mouse_peek_click()){
        i32 mx,my;bool held;mouse_get(&mx,&my,&held);(void)held;
        if(my>=wy+59 && my<wy+96){
            if(mx>=wx+26 && mx<wx+104 && calendar_view_offset>-24){
                (void)mouse_consume_click();calendar_view_offset--;
            }else if(mx>=wx+ww-106 && mx<wx+ww-28 &&
                     calendar_view_offset<24){
                (void)mouse_consume_click();calendar_view_offset++;
            }
        }
    }

    static const char *week_en[7]={"Mon","Tue","Wed","Thu","Fri","Sat","Sun"};
    static const char *week_tr[7]={"Pzt","Sal","Car","Per","Cum","Cmt","Paz"};
    i32 cell_w=grid_w/7;
    i32 cell_h=(wh-193)/6;
    if(cell_h>66)cell_h=66;
    if(cell_h<18)cell_h=18;
    for(i32 col=0;col<7;col++){
        i32 dx=grid_x+col*cell_w;
        gfx_text_centered(dx+cell_w/2,wy+119,
             SET.lang==LANG_TR?week_tr[col]:week_en[col],
             col>=5?PAL_ACCENT:PAL_TEXT_DIM);
    }
    for(i32 slot=0;slot<42;slot++){
        i32 day=slot-(i32)first+1;
        i32 row=slot/7,col=slot%7;
        i32 dx=grid_x+col*cell_w;
        i32 dy=wy+142+row*cell_h;
        bool valid=day>=1 && (u32)day<=days;
        bool today=valid && (u32)day==now.day && year==now.year &&
                    month==now.month;
        gfx_round_rect(dx+2,dy+2,cell_w-5,cell_h-5,10,
                       today?PAL_ACCENT_DIM:PAL_PANEL_DEEP);
        if(today)gfx_round_outline(dx+2,dy+2,cell_w-5,cell_h-5,10,PAL_ACCENT);
        if(valid){
            char num[8];k_itoa((u32)day,num,10);
            gfx_text_centered(dx+cell_w/2,dy+(cell_h-16)/2,num,
                today?PAL_ACCENT:(col>=5?PAL_TEXT_DIM:PAL_TEXT));
        }
    }
    if(wh>=615)gfx_text(wx+30,wy+wh-38,
        T("Real RTC clock | local timezone from Settings | no simulated dates",
          "Gercek RTC | Ayarlar saat dilimi | sahte tarih yok"),
        PAL_TEXT_FAINT);
}
/* --- Gallery (Lumen palette) -------------------------------------------- */
static void render_gallery(i32 wx, i32 wy, i32 ww, i32 wh, u32 frame)
{
    (void)frame; (void)wh;
    section(wx, wy, T("Gallery", "Galeri"),
            T("Lumen palette swatches", "Lumen palet kartelası"));

    struct { u32 c; const char *n; } SW[] = {
        { PAL_ACCENT,    "Blue 50"   },
        { COL_OK,        "Green 50"  },
        { COL_WARN,      "Amber 50"  },
        { COL_ERR,       "Red 50"    },
        { COL_PURPLE,    "Purple 50" },
        { COL_TEAL,      "Teal 50"   },
        { PAL_BG_TOP,    "BG Top"    },
        { PAL_BG_BOT,    "BG Bottom" },
        { PAL_PANEL,     "Panel"     },
        { PAL_PANEL_HI,  "Hairline"  },
    };
    i32 n = (i32)(sizeof SW / sizeof *SW);
    i32 cw = (ww - 60) / 5;
    i32 ch = 110;
    for (i32 i = 0; i < n; i++) {
        i32 r = i / 5, c = i % 5;
        i32 x = wx + 24 + c * (cw + 4);
        i32 y = wy + 70 + r * (ch + 12);
        gfx_round_rect(x, y, cw, ch - 28, 8, SW[i].c);
        gfx_round_outline(x, y, cw, ch - 28, 8, PAL_HAIRLINE);
        gfx_text(x + 4, y + ch - 24, SW[i].n, PAL_TEXT_DIM);

        char hex[16] = "0x";
        char tmp[8]; k_itoa(SW[i].c, tmp, 16);
        i32 pad = 6 - k_strlen(tmp);
        for (i32 p = 0; p < pad; p++) k_strcat(hex, "0");
        k_strcat(hex, tmp);
        gfx_text(x + 4, y + ch - 8, hex, PAL_TEXT_FAINT);
    }
}

/* Falco Search — live Wikipedia API via explicitly verified host HTTPS.
 * No fabricated result cards or static fake search engine.
 * Guest-to-host NAT hop is plain TCP; real TLS is validated on trusted host.
 */
static char falco_query[240]="FalconOS";
static i32 falco_query_len=8;
static i32 falco_sel=0;
static char falco_http[4096],falco_results[3100];
static char falco_status[128]="Enter a website or search Wikipedia over HTTPS.";
static bool falco_has_results;
static bool falco_dhcp_done;
static bool falco_web_view=true; /* normal Falco opens in the full browser chrome */
static bool falco_native_view;
static bool falco_native_dhcp_started;
static i32 falco_native_scroll;
static char falco_native_result[4096];
static void falco_native_open(void){
    if(native_net_is_wifi()){
        falco_native_view=false;
        falco_open_site("https://falconos.tech/");
        return;
    }
    if(!net_present()){
        k_strcpy(falco_status,"Native Falco requires an active network");return;
    }
    if(!falco_native_dhcp_started){
        falco_native_dhcp_started=true;(void)net_dhcp();
    }
    k_strcpy(falco_status,"Native HTML/CSS subset: loading verified real site...");
    if(!native_http_get_port(net_gateway(),18446,
                            "/falcon/native/",falco_native_result,
                            sizeof falco_native_result) ||
       !falco_native_parse(falco_native_result)){
        k_strcpy(falco_status,
            "Site unavailable. Run the native HTTPS layout companion.");
        falco_native_view=false;
#ifdef FALCON_QEMU_BROWSER_TEST
        outb(0xE9,'v');outb(0xE9,'N');
#endif
        return;
    }
    falco_native_view=true;falco_web_view=false;falco_native_scroll=0;
    k_strcpy(falco_status,"Falco own layout, native pixels; host-verified TLS");
#ifdef FALCON_QEMU_BROWSER_TEST
    outb(0xE9,'v');outb(0xE9,'Y');
#endif
}

static void falco_set_query(const char *q){
    falco_query_len=0;
    while(q&&q[falco_query_len]&&falco_query_len<(i32)sizeof falco_query-1){
        falco_query[falco_query_len]=q[falco_query_len];
        falco_query_len++;
    }
    falco_query[falco_query_len]=0;
    falco_sel=0;
    falco_has_results=false;
    falco_web_view=false;
    falco_native_view=false;
}
static void falco_search(void){
    falco_has_results=false;
    if(!falco_query_len)return;
    /* A URL in Falco is a navigation, not a Wikipedia search. */
    bool has_dot=false,has_space=false;
    for(i32 j=0;j<falco_query_len;j++){
        if(falco_query[j]=='.')has_dot=true;
        if(falco_query[j]==' '||falco_query[j]=='\n')has_space=true;
    }
    if(!has_space && (has_dot || k_strncmp(falco_query,"https://",8)==0 ||
                      k_strncmp(falco_query,"http://",7)==0)){
        /* The actual falconos.tech origin opens the verified visual document
         * from the normal omnibox. F9 is optional, not a secret demo mode. */
        if(k_strcmp(falco_query,"falconos.tech")==0 ||
           k_strcmp(falco_query,"https://falconos.tech/")==0 ||
           k_strcmp(falco_query,"https://falconos.tech")==0){
            falco_native_open();return;
        }
        falco_open_site(falco_query);
        /* Downloaded FAPP files stay INERT in FalconOS Downloads until the
         * user opens Files and double clicks them. No auto-execution. */
        /* falco_navigate owns the actual Downloads view state. */
        return;
    }
    if(!net_present()){
        k_strcpy(falco_status,"No network interface is active");
        return;
    }
#ifdef FALCON_BEARSSL
    {char url[FH_URL];if(!fh_search_url(falco_query,url,sizeof url)){k_strcpy(falco_status,"Search query is too long or invalid");return;}falco_open_site(url);return;}
#else
    if(native_net_is_wifi()){k_strcpy(falco_status,"Native TLS unavailable");return;}
#endif
    if(!falco_dhcp_done){falco_dhcp_done=true;(void)net_dhcp();}
    char path[300];i32 i=0;
    const char *prefix="/search/";
    for(i32 j=0;prefix[j];j++)path[i++]=prefix[j];
    static const char hex[]="0123456789ABCDEF";
    for(i32 j=0;j<falco_query_len && i<270;j++){
        u8 c=(u8)falco_query[j];
        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||
           (c>='0'&&c<='9')||c=='-'){
            path[i++]=(char)c;
        }else{
            path[i++]='%';path[i++]=hex[c>>4];path[i++]=hex[c&15u];
        }
    }
    path[i]=0;
    k_strcpy(falco_status,"Searching Wikipedia HTTPS...");
    if(!native_http_get_port(net_gateway(),18444,path,falco_http,sizeof falco_http)||
       !sh_contains_ci(falco_http,"X-Falcon-Host-HTTPS-Verified: yes")){
        k_strcpy(falco_status,
          "HTTPS host gateway unavailable. Start falcon_https_gateway.py");
        return;
    }
    const char *body=falco_http;
    while(body[0]&&!(body[0]=='\r'&&body[1]=='\n'&&
                      body[2]=='\r'&&body[3]=='\n'))body++;
    if(!body[0]){
        k_strcpy(falco_status,"Malformed search response");return;
    }
    body+=4;
    i32 n=0;
    while(body[n]&&n<(i32)sizeof falco_results-1){
        u8 c=(u8)body[n];
        falco_results[n]=(c<32&&c!='\n')?' ':(char)c; /* retain validated UTF-8 for Turkish */
        n++;
    }
    falco_results[n]=0;
    falco_sel=0;falco_has_results=true;
    k_strcpy(falco_status,
         "Live Wikipedia results - host certificate verified");
}
static void falco_input_key(i32 key){
#ifdef FALCON_QEMU_FALCO_THEME_TEST
    /* Test-only cycle: Liquid -> Dark -> Light -> Liquid, using a real
     * PS/2 F10 event. Never shipped as an undocumented user setting. */
    if(key==KEY_F10){
        SET.theme=SET.theme==THEME_LIQUID?THEME_DARK:
                  (SET.theme==THEME_DARK?THEME_LIGHT:THEME_LIQUID);
        outb(0xE9,'t');
        outb(0xE9,(u8)('0'+SET.theme));
        return;
    }
#endif
    if(key==KEY_F9&&!falco_web_view){falco_native_open();return;}
    if(falco_native_view){
        if((kbd_mod_state() & KMOD_CTRL) && (key=='l'||key=='L')){
            falco_native_view=false;falco_web_view=true;
            chrome_focus_url();return;
        }
        if(key==KEY_F3 || key==KEY_ESC){falco_native_view=false;return;}
        if(key==KEY_F5){falco_native_open();return;}
        if(key=='1')falco_native_scroll=0;   /* Contour hero */
        if(key=='2')falco_native_scroll=8;   /* Features */
        if(key=='3')falco_native_scroll=16;  /* Architecture */
        if(key=='4')falco_native_scroll=24;  /* Install */
        if(key==KEY_UP&&falco_native_scroll>0)falco_native_scroll--;
        if(key==KEY_DOWN&&falco_native_scroll<30)falco_native_scroll++;
#ifdef FALCON_QEMU_BROWSER_TEST
        outb(0xE9,'s');
        outb(0xE9,(u8)('0'+(falco_native_scroll<8?0:
                           falco_native_scroll<16?1:falco_native_scroll<24?2:3)));
#endif
        return;
    }
    if ((kbd_mod_state() & (1u<<1)) && (key=='l'||key=='L')) {
        if(falco_web_view){chrome_focus_url();return;}
        falco_query[0]=0;falco_query_len=0;falco_has_results=false;return;
    }
    if((kbd_mod_state() & (1u<<2)) && key==KEY_LEFT && falco_web_view){
        falco_web_view=false;return;
    }
    /* A deliberate GitHub-docs fallback is NOT the live website. */
    if(key==KEY_F8&&!falco_web_view){
        falco_open_site_host(
            "https://raw.githubusercontent.com/hanefimert2016-oss/FalconOS/FalconOS-1-release/README.md");
        return;
    }
    if(falco_web_view){
        if(key==KEY_F3){falco_web_view=false;return;}
        chrome_input_key(key);return;
    }
    if(clip_field(falco_query,&falco_query_len,sizeof falco_query,key,false))return;
    if(key==KEY_F6){falco_open_site("https://falconos.tech/");return;}
    if(key==KEY_F7){falco_open_site_host("https://falconos.tech/");return;}
    if(key==KEY_F4){
        falco_query[0]=0;falco_query_len=0;
        falco_has_results=false;falco_sel=0;return;
    }
    if(key==KEY_ENTER||key==KEY_F5){falco_search();return;}
    if(key==KEY_UP){if(falco_sel>0)falco_sel--;return;}
    if(key==KEY_DOWN){if(falco_sel<40)falco_sel++;return;}
    if(key==KEY_BACKSPACE){
        sh_buf_pop_utf8(falco_query,&falco_query_len);
        return;
    }
    (void)sh_buf_append_key(falco_query,&falco_query_len,(i32)sizeof falco_query,key);
}
static void render_falco(i32 wx,i32 wy,i32 ww,i32 wh,u32 frame){
    if(falco_native_view){
        i32 ox=wx+5,oy=wy+5,sw=ww-10,sh=wh-10;
        falco_native_paint(ox,oy,sw,sh,falco_native_scroll,frame);
        if(wm_click_enabled()){
            i32 mx,my;bool down;mouse_get(&mx,&my,&down);(void)down;
            i32 nav=ox+sw*54/100,sy=oy+54;
            i32 requested=-1;
            /* Browser chrome: real back and editable omnibox actions. */
            if(my>=oy+10&&my<oy+52){
                if(mx>=ox+195&&mx<ox+274){
                    (void)mouse_consume_click();
                    falco_native_view=false;return;
                }
                if(mx>=ox+281&&mx<ox+sw-375){
                    (void)mouse_consume_click();
                    falco_native_view=false;falco_web_view=true;
                    chrome_focus_url();return;
                }
            }
            /* The actual site's GitHub link opens through verified HTTPS
             * in Falco's supported inert document reader. */
            if(my>=sy+10&&my<sy+62 &&
               mx>=ox+sw-216&&mx<ox+sw-47){
                (void)mouse_consume_click();
                falco_native_view=false;
                falco_open_site_host("https://github.com/hanefimert2016-oss/FalconOS");
                return;
            }
            /* These are actual on-page anchors, not demo buttons:
             * mouse clicks navigate the page's own header and hero.
             * GitHub external navigation stays unavailable, as our HTML
             * engine does not implement arbitrary off-site links yet. */
            if(my>=sy+8&&my<sy+65){
                if(mx>=nav&&mx<nav+130)requested=8;
                else if(mx>=nav+135&&mx<nav+238)requested=16;
                else if(mx>=nav+249&&mx<nav+350)requested=24;
                else if(mx>=nav+354&&mx<nav+508)requested=30;
                if(mx>=ox+sw*13/100&&mx<ox+sw*13/100+200)requested=0;
            }
            if(falco_native_scroll<8){
                i32 siteh=sh-78;
                i32 lx=ox+sw*15/100;
                i32 buttons;
                if(sw>=2100&&siteh>=1080)buttons=sy+siteh*79/100;
                else buttons=sy+siteh-111;
                if(my>=buttons&&my<buttons+66){
                    if(mx>=lx&&mx<lx+285)requested=24;
                    if(mx>=lx+326&&mx<lx+650)requested=8;
                }
            }
            if(requested>=0){
                (void)mouse_consume_click();
                falco_native_scroll=requested;
#ifdef FALCON_QEMU_BROWSER_TEST
                outb(0xE9,'s');outb(0xE9,(u8)('0'+(
                    requested<8?0:requested<16?1:requested<24?2:3)));
#endif
            }
        }
        return;
    }
    if(falco_web_view){render_browser(wx,wy,ww,wh,frame);return;}
    (void)frame;
    i32 x=wx+22,w=ww-44;
    /* Pointer hit-test matches real drawn toolbar controls. */
    i32 mx,my;bool held;mouse_get(&mx,&my,&held);(void)held;
    if(wm_click_enabled()&&mx>=x&&mx<x+w){
        if(my>=wy+109&&my<wy+160){
            (void)mouse_consume_click();
            if(mx>=x+w-126)falco_search();
            return;
        }
        if(my>=wy+165&&my<wy+200){
            i32 rel=mx-x;
            (void)mouse_consume_click();
            if(rel<160)falco_open_site("https://falconos.tech/");
            else if(rel<326)falco_open_site_host("https://falconos.tech/");
            else if(rel<492)falco_input_key(KEY_F8);
            else falco_native_open();
            return;
        }
    }
    const falco_theme_t style=falco_theme_current();
    /* Neutral, OS-native surface: accent appears only on actionable state. */
    gfx_round_rect(x,wy+12,w,84,20,style.surface_alt);
    gfx_round_outline(x,wy+12,w,84,20,style.chrome_border);
    gfx_round_rect(x+14,wy+26,48,48,15,style.accent);
    gfx_text_lg_centered(x+38,wy+34,"F",style.accent_ink);
    gfx_text_lg(x+80,wy+31,"Falco Search",style.text);
    gfx_text(x+80,wy+62,"Private browser | verified HTTPS reader",style.muted);
    gfx_round_rect(x,wy+109,w,51,16,style.omnibox);
    gfx_round_outline(x,wy+109,w,51,16,style.omnibox_focus);
    gfx_circle_outline(x+23,wy+134,8,style.accent);
    gfx_line(x+28,wy+139,x+35,wy+146,style.accent);
    gfx_text(x+51,wy+127,falco_query_len?falco_query:"Search or enter an address",style.text);
    gfx_round_rect(x+w-110,wy+117,100,35,11,style.accent);
    gfx_text_centered(x+w-60,wy+128,"Enter",style.accent_ink);
    /* Explicit clickable HTTPS navigation; no fake "button" labels. */
    const char *actions[4]={"Live site","Host HTTPS","GitHub docs","Native Visual"};
    for(i32 i=0;i<4;i++){
        i32 bx=x+i*166;
        if(bx+157>x+w)break;
        gfx_round_rect(bx,wy+165,157,34,11,
            i==0?style.accent:style.tab_inactive);
        gfx_round_outline(bx,wy+165,157,34,11,
            i==0?style.accent:style.hairline);
        gfx_text_centered(bx+78,wy+175,actions[i],
            i==0?style.accent_ink:style.text);
    }
    gfx_text(x+4,wy+207,falco_status,style.muted);
    gfx_round_rect(x,wy+230,w,wh-290,18,style.surface);
    gfx_round_outline(x,wy+230,w,wh-290,18,style.hairline);
    if(!falco_has_results){
        gfx_text_lg(x+26,wy+253,"Discover something new",PAL_TEXT);
        gfx_text(x+26,wy+283,"Type a topic and press Enter.",PAL_TEXT_DIM);
        gfx_text(x+26,wy+312,
            "HTTPS is verified on the Arch host (not inside FalconOS).",PAL_TEXT_DIM);
        gfx_text(x+26,wy+341,
            "Run the companion gateway first; nothing is simulated.",PAL_TEXT_FAINT);
    }else{
        char line[116];i32 col=0,row=0,logical=0;
        i32 rows=(wh-302)/21;if(rows>19)rows=19;
        i32 max_chars=(w-44)/8;
        if(max_chars>106)max_chars=106;
        for(i32 i=0;falco_results[i]&&row<rows;i++){
            char c=falco_results[i];
            if(c=='\n'||col>=max_chars){
                line[col]=0;
                if(logical>=falco_sel)
                    gfx_text(x+22,wy+251+(row++)*21,line,PAL_TEXT);
                logical++;col=0;
                if(c=='\n')continue;
            }
            if(col<115)line[col++]=c;
        }
        if(col && row<rows && logical>=falco_sel){
            line[col]=0;
            gfx_text(x+22,wy+251+row*21,line,PAL_TEXT);
        }
    }
    gfx_text(x+5,wy+wh-36,
        "F9 visual (own engine) | F5 refresh | F3 back | F6 TLS text",
        PAL_TEXT_FAINT);
}

/* --- Falcon Browser: actual guest TCP + authenticated HTTPS only ---------
 * Not a Chromium/WebKit engine. Real certificate-verified HTTPS fetch,
 * bounded HTML-to-text rendering; no CSS, JavaScript, cookies or sandbox.
 * In preview builds TLS verification is done by native BearSSL in Ring0.
 * HTTPS failure NEVER falls back to plaintext HTTP.
 */
/* Four independently retained documents. Only the active slot is painted;
 * raw response and resource scratch buffers are shared. */
#define WEB_TABS 4
#define WEB_FRAME_PREVIEWS 2u
typedef struct {bool ready;u32 node;char host[201],text[2048];} web_frame_preview;
typedef struct {
    bool initialized,loaded,tls_verified,miniweb,address_focus,host_gateway,replay;
    char address[FH_URL],base[FH_URL],history[16][FH_URL],text[65536],status[120];
    i32 address_len,scroll,history_count,history_pos,doc_height,view_height,layout_w,layout_h;
    u32 started;
    fmw_page_t dom;
    fmw_box_t boxes[FMW_NODES];
    u16 paint_order[FMW_NODES];
    web_frame_preview frames[WEB_FRAME_PREVIEWS];
#ifdef FALCON_QEMU_BROWSER_TEST
    i32 pixel_scroll;u8 pixel_mask;
#endif
} falco_tab_state;
static falco_tab_state web_pages[WEB_TABS];
static u8 web_order[WEB_TABS]={0,1,2,3};
static i32 web_tab_count=1,web_tab=0,web_ui_pending=0;
static falco_tab_state* tab_state(u32 slot){
    falco_tab_state*t=&web_pages[slot];
    if(!t->initialized){
        t->initialized=true;t->address_focus=true;t->history_pos=-1;t->layout_w=t->layout_h=-1;
#ifdef FALCON_QEMU_BROWSER_TEST
        t->pixel_scroll=-1;
#endif
#ifndef FALCON_BEARSSL
        t->host_gateway=true;
#endif
        k_strcpy(t->status,"New tab | Enter a website or search");
    }
    return t;
}
#define TAB (*tab_state(web_order[web_tab]))
#define browser_tls_verified (TAB.tls_verified)
#define browser_address (TAB.address)
#define browser_address_len (TAB.address_len)
#define browser_address_focus (TAB.address_focus)
#define browser_host_gateway (TAB.host_gateway)
#define browser_base (TAB.base)
#define web_history (TAB.history)
#define web_count (TAB.history_count)
#define web_pos (TAB.history_pos)
#define web_replay (TAB.replay)
#define browser_text (TAB.text)
#define browser_dom (TAB.dom)
#define browser_miniweb (TAB.miniweb)
#define browser_status (TAB.status)
#define browser_scroll (TAB.scroll)
#define browser_started (TAB.started)
#define browser_doc_height (TAB.doc_height)
#define browser_view_height (TAB.view_height)
#define browser_boxes (TAB.boxes)
#define browser_loaded (TAB.loaded)
#define browser_layout_width (TAB.layout_w)
#define browser_layout_height (TAB.layout_h)
#define browser_paint_order (TAB.paint_order)
#ifdef FALCON_QEMU_BROWSER_TEST
#define browser_pixel_scroll (TAB.pixel_scroll)
#define browser_pixel_mask (TAB.pixel_mask)
#endif
static void chrome_focus_url(void){
    browser_tls_verified=false;browser_address[0]=0;browser_address_len=0;browser_address_focus=true;
}
static bool browser_dhcp_attempted=false;
static char browser_result[FH_BROWSER_RAW];
static char web_media[FH_MEDIA_RAW],web_media_path[SHFS_PATH];
static u32 web_media_size,web_media_at,browser_media_requested;
static i32 web_media_owner=-1;
static char browser_media_pending[FH_URL];
static u32 browser_media_pending_kind;
static char browser_request[FH_URL];
static bool browser_busy,browser_cancelled,browser_long_load_reported;
static u32 browser_work_start,browser_last_paint,browser_last_net_poll,browser_asset_count;
static const char*browser_phase;
static void browser_load(void);
static bool browser_work_poll(void);
static bool browser_parse_work_poll(void);
/* Native same-origin external resources. No redirects, cookies, auth,
 * cross-origin requests or arbitrary JS networking. Complete HTTPS only.
 * Bounded browser-only response buffers; package/update limits unchanged. */
static char browser_asset_response[FH_BROWSER_RAW];
/* Verified anonymous module source cache, scoped to one navigation.
 * SRI still runs on every use. Never share CORS decisions across origins. */
#define BROWSER_MODULE_CACHE (6u*1024u*1024u)
static char browser_module_cache[BROWSER_MODULE_CACHE];
static struct {char url[FH_URL];u32 offset,size;} browser_module_entries[120];
static u32 browser_module_used,browser_module_count;
static void browser_cache_reset(void){browser_module_used=browser_module_count=0;}
static i32 browser_resource(void*ctx,const char*ref,bool script,char*out,u32 cap){
    if(!browser_work_poll())return -1;
    const char*base=(const char*)ctx;
    static char url[FH_URL],path[FH_PATH],origin_path[FH_PATH],host[201],origin[201];char*response=browser_asset_response;
    if(browser_host_gateway||!fh_resolve(base,ref,url,sizeof url)||!fh_split(url,host,path)||!fh_split(base,origin,origin_path)||(script&&k_strcmp(host,origin)!=0))return -1;
    browser_phase=script?"Loading JavaScript":"Loading CSS";
    browser_asset_count++;
    u32 receive_cap=cap>FH_BROWSER_BODY?sizeof browser_asset_response:cap+FH_BROWSER_OVERHEAD;
    if(receive_cap>sizeof browser_asset_response)receive_cap=sizeof browser_asset_response;
    /* Anonymous CSS may follow verified HTTPS redirects. Scripts stay
     * same-origin with no redirect to another origin. */
    bool ok=script?native_https_browser_get(host,path,response,receive_cap):native_https_browser_follow(url,response,receive_cap);
    browser_phase="Parsing HTML and CSS";
    if(!ok)return -1;
    u32 len=native_https_response_size(),at=0;
    while(at+3<len&&!(response[at]=='\r'&&response[at+1]=='\n'&&response[at+2]=='\r'&&response[at+3]=='\n'))at++;
    if(at+3>=len)return -1;at+=4;
    if(len-at>=cap)return -1;k_memcpy(out,response+at,len-at);out[len-at]=0;return (i32)(len-at);
}
#if defined(FALCON_QUICKJS_WORKER) && defined(FALCON_BEARSSL)
static fh_frame_policy browser_script_policy;
static bool browser_script_policy_ready;
static i32 browser_classic_resource(void*ctx,const char*url,char*out,u32 cap,char*final,u32 final_cap){
    if(!browser_script_policy_ready||browser_host_gateway||cap<2)return -2;
    char origin[201],host[201],path[FH_PATH];
    if(!fh_split((const char*)ctx,origin,path)||!fh_split(url,host,path)||
       !fh_classic_script_allowed(&browser_script_policy,origin,host))return -2;
    if(!browser_work_poll())return -1;
    browser_phase="Loading authenticated classic JavaScript";browser_asset_count++;
    u32 receive_cap=cap+FH_BROWSER_OVERHEAD;
    if(receive_cap>sizeof browser_asset_response)receive_cap=sizeof browser_asset_response;
    bool ok=native_https_classic_get((const char*)ctx,url,browser_asset_response,receive_cap,final,final_cap);
    browser_phase="Running isolated JavaScript";
    if(!ok){
#ifdef FALCON_QEMU_BROWSER_TEST
        const char*tag="\nFALCO:CLASSIC-FAIL ";while(*tag)outb(0xe9,(u8)*tag++);
        const char*why=native_https_status();for(u32 j=0;why&&why[j]&&j<160u;j++){u8 ch=(u8)why[j];outb(0xe9,ch>=32u&&ch<127u?ch:' ');}outb(0xe9,'\n');
#endif
        return -1;
    }
    u32 len=native_https_response_size(),at=0;
    while(at+3u<len&&!(browser_asset_response[at]=='\r'&&browser_asset_response[at+1]=='\n'&&browser_asset_response[at+2]=='\r'&&browser_asset_response[at+3]=='\n'))at++;
    if(at+3u>=len||len-at-4u>=cap)return -1;at+=4u;
    k_memcpy(out,browser_asset_response+at,len-at);out[len-at]=0;
    return (i32)(len-at);
}
static i32 browser_module_resource(void*ctx,const char*url,char*out,u32 cap){
    if(!browser_work_poll()||browser_host_gateway||cap<2)return -1;
    for(u32 i=0;i<browser_module_count;i++){
        if(k_strcmp(url,browser_module_entries[i].url))continue;
        u32 n=browser_module_entries[i].size;if(n>=cap)return -1;
        k_memcpy(out,browser_module_cache+browser_module_entries[i].offset,n);out[n]=0;return (i32)n;
    }
    browser_phase="Loading verified JavaScript module";
    browser_asset_count++;
    u32 receive_cap=cap+FH_BROWSER_OVERHEAD;
    if(receive_cap>sizeof browser_asset_response)receive_cap=sizeof browser_asset_response;
    char*response=browser_asset_response;
    bool ok=native_https_module_get((const char*)ctx,url,response,receive_cap);
    browser_phase="Running isolated JavaScript";
    if(!ok){
#ifdef FALCON_QEMU_BROWSER_TEST
        const char*tag="\nFALCO:MODULE-DETAIL transfer ";while(*tag)outb(0xe9,(u8)*tag++);const char*why=native_https_status();for(u32 j=0;why&&why[j]&&j<160u;j++){u8 ch=(u8)why[j];outb(0xe9,ch>=32u&&ch<127u?ch:' ');}outb(0xe9,'\n');
#endif
        return -1;
    }
    u32 len=native_https_response_size(),at=0;
    while(at+3<len&&!(response[at]=='\r'&&response[at+1]=='\n'&&response[at+2]=='\r'&&response[at+3]=='\n'))at++;
    if(at+3>=len)return -1;at+=4;
    if(len-at>=cap)return -1;
    u32 n=len-at;k_memcpy(out,response+at,n);out[n]=0;
    if(browser_module_count<120u&&n<=BROWSER_MODULE_CACHE-browser_module_used&&k_strlen(url)<(i32)FH_URL){
        u32 i=browser_module_count++;k_strcpy(browser_module_entries[i].url,url);
        browser_module_entries[i].offset=browser_module_used;browser_module_entries[i].size=n;
        k_memcpy(browser_module_cache+browser_module_used,out,n);browser_module_used+=n;
    }
    return (i32)n;
}
#endif
static void browser_load_images(void){
    if(browser_host_gateway)return;
    static char response[FH_RAW],url[FH_URL],path[FH_PATH],base_path[FH_PATH],host[201],origin[201];
    if(!fh_split(browser_base,origin,base_path))return;
    u32 attempts=0;
    for(u32 i=0;i<browser_dom.count&&attempts<4&&browser_parse_work_poll();i++){
        fmw_node_t*n=&browser_dom.nodes[i];
        if(!n->image_src[0]||n->hidden||!fh_resolve(browser_base,n->image_src,url,sizeof url)||!fh_split(url,host,path)||k_strcmp(host,origin))continue;
        attempts++;
        browser_phase="Loading image";browser_asset_count++;
        bool ok=native_https_browser_get(host,path,response,sizeof response);
        browser_phase="Decoding image";
        if(!ok||!browser_parse_work_poll())continue;
        u32 len=native_https_response_size();fh_info info;
        if(fh_browser_headers(response,len,&info)!=FH_DONE||info.head>len||!falco_image_signature((const u8*)response+info.head,len-info.head))continue;
        n->image_slot=(i16)falco_image_load((const u8*)response+info.head,len-info.head,&n->image_width,&n->image_height);
    }
}
/* Read-only child documents. Separate per-tab text buffers, no child
 * scripts, forms, credentials, nested requests or DOM exposure to parent.
 * Never treat an iframe preview as a working authentication widget. */
static const web_frame_preview* browser_frame_at(u32 node){
    for(u32 i=0;i<WEB_FRAME_PREVIEWS;i++)
        if(TAB.frames[i].ready&&TAB.frames[i].node==node)return &TAB.frames[i];
    return 0;
}
static void browser_load_frames(const fh_frame_policy*parent,const char*html){
#ifdef FALCON_BEARSSL
    if(!parent||browser_host_gateway||!html||sh_contains_ci(html,"content-security-policy"))return;
    static char url[FH_URL],path[FH_PATH],origin_path[FH_PATH],host[201],origin[201];
    if(!fh_split(browser_base,origin,origin_path))return;
    u32 attempts=0;
    for(u32 i=0;i<browser_dom.count&&attempts<WEB_FRAME_PREVIEWS&&browser_parse_work_poll();i++){
        fmw_node_t*n=&browser_dom.nodes[i];
        if(k_strcmp(n->tag,"iframe")||n->hidden||!n->href[0]||
           !fh_resolve(browser_base,n->href,url,sizeof url)||!fh_split(url,host,path)||
           !fh_frame_parent_allowed(parent,origin,host))continue;
        web_frame_preview*f=&TAB.frames[attempts++];
        browser_phase="Loading read-only embedded document";browser_asset_count++;
        if(!native_https_browser_get(host,path,browser_asset_response,FH_RAW))continue;
        fh_frame_policy child;
        if(!native_https_frame_policy(&child)||!fh_frame_child_allowed(&child,origin,host))continue;
        u32 len=native_https_response_size(),at=0;
        while(at+3u<len&&!(browser_asset_response[at]=='\r'&&browser_asset_response[at+1]=='\n'&&browser_asset_response[at+2]=='\r'&&browser_asset_response[at+3]=='\n'))at++;
        if(at+3u>=len)continue;at+=4;
        bool valid=true;for(u32 j=at;j<len;j++)if(!browser_asset_response[j]){valid=false;break;}
        if(!valid||sh_contains_ci(browser_asset_response+at,"content-security-policy"))continue;
        if(falco_html_extract(browser_asset_response+at,f->text,sizeof f->text)<=0)continue;
        f->node=i;k_strcpy(f->host,host);f->ready=true;
        if(!n->height){n->height=150;n->height_unit=0;}
        if(!n->width){n->width=300;n->width_pct=0;}
        n->clip=1;
    }
#else
    (void)parent;(void)html;
#endif
}
static void browser_page_from_http(void){
    k_memset(TAB.frames,0,sizeof TAB.frames);
    fh_frame_policy frame_policy;bool have_frame_policy=false;
#ifdef FALCON_BEARSSL
    if(!browser_host_gateway)have_frame_policy=native_https_frame_policy(&frame_policy);
#endif
    /* Verified TLS transport is separate from safe display. This pure
     * FalconOS renderer preserves semantic blocks and decodes entities;
     * scripts, styles, SVG and other active payloads remain inert. */
    const char *p=browser_result;
    while(*p&&!(p[0]=='\r'&&p[1]=='\n'&&p[2]=='\r'&&p[3]=='\n'))p++;
    if(!*p){k_strcpy(browser_status,"Invalid HTTP response");return;}
    p+=4;
    falco_image_reset();
    /* First try native CSS box layout and constrained DOM literal actions.
     * Unsupported content falls back to the already safe SemanticText/2. */
    i32 x,y,w,h;u32 viewport=FB.width,view_height=FB.height;
    if(wm_window_rect(&x,&y,&w,&h)&&w>40){viewport=(u32)(w-38);view_height=h>254?(u32)(h-186):68u;}
#ifdef FALCON_QUICKJS_WORKER
    fmw_quickjs_set_viewport_height(view_height);
#endif
    browser_phase="Parsing HTML and CSS";browser_layout_width=-1;browser_cache_reset();
#ifdef FALCON_QEMU_BROWSER_TEST
    browser_pixel_scroll=-1;browser_pixel_mask=0;
#endif
    fmw_set_text_measure(gfx_web_text_width);
#if defined(FALCON_QUICKJS_WORKER) && defined(FALCON_BEARSSL)
    browser_script_policy_ready=have_frame_policy&&!sh_contains_ci(p,"content-security-policy");
    if(browser_script_policy_ready)browser_script_policy=frame_policy;
    fmw_quickjs_set_classic_loader(browser_script_policy_ready?browser_classic_resource:0);
    fmw_set_module_loader(browser_host_gateway?0:browser_module_resource,browser_base,browser_base);
#endif
    browser_miniweb=falco_miniweb_parse_viewport(&browser_dom,p,browser_host_gateway?0:browser_resource,browser_base,viewport);
#if defined(FALCON_QEMU_BROWSER_TEST) && defined(FALCON_QUICKJS_WORKER) && defined(FALCON_BEARSSL)
    char fetch_host[201],fetch_path[FH_PATH];
    if(browser_miniweb&&!browser_host_gateway&&fh_split(browser_base,fetch_host,fetch_path)&&!k_strcmp(fetch_host,"falconos.tech")&&!k_strcmp(fetch_path,"/")){
        const char*start="\nFALCO:LIVE-FETCH-START\n";while(*start)outb(0xe9,(u8)*start++);
        const char probe[]="const r=await fetch(location.href,{credentials:'omit'});if(!r.ok||r.status!==200||!r.headers.get('content-length')||(await r.text()).length<64)throw Error('Live HTTPS fetch failed');";
        bool ok=fmw_quickjs_graph(&browser_dom,browser_base,0,probe,sizeof probe-1,0,browser_module_resource,browser_base,true);
        const char*tag=ok?"\nFALCO:LIVE-FETCH-PASS\n":"\nFALCO:LIVE-FETCH-FAIL\n";while(*tag)outb(0xe9,(u8)*tag++);
    }
#endif
#ifdef FALCON_QUICKJS_WORKER
    fmw_quickjs_set_classic_loader(0);fmw_set_module_loader(0,0,0);fmw_quickjs_set_viewport_height(0);
#endif
    if(browser_cancelled)return;
    if(browser_miniweb&&have_frame_policy)browser_load_frames(&frame_policy,p);
    if(browser_cancelled)return;
    if(browser_miniweb)browser_load_images();
    if(browser_cancelled)return;
#ifdef FALCON_QEMU_BROWSER_TEST
    if(!browser_host_gateway&&browser_miniweb){
        const char*prefix="FALCO:CSS rules=";while(*prefix)outb(0xe9,(u8)*prefix++);
        char v[16];k_itoa(browser_dom.css_rules,v,10);for(u32 i=0;v[i];i++)outb(0xe9,(u8)v[i]);
        prefix=" resources=";while(*prefix)outb(0xe9,(u8)*prefix++);
        k_itoa(browser_dom.resources_loaded,v,10);for(u32 i=0;v[i];i++)outb(0xe9,(u8)v[i]);
        prefix=" background=";while(*prefix)outb(0xe9,(u8)*prefix++);
        k_itoa(browser_dom.page_bg,v,16);for(u32 i=0;v[i];i++)outb(0xe9,(u8)v[i]);
        u32 title_px=0,heading_bg=browser_dom.page_bg,opacity=0,box_valid=0,heading_y=0;
        browser_doc_height=fmw_layout_viewport(&browser_dom,(i32)viewport,(i32)FB.height,browser_boxes);browser_layout_width=-1;
        for(u32 i=0;i<browser_dom.count;i++){
            fmw_node_t*n=&browser_dom.nodes[i];if(k_strcmp(n->tag,"h1")||!browser_boxes[i].valid)continue;
            title_px=n->font_px;box_valid=1;heading_y=(u32)browser_boxes[i].y;opacity=255;
            bool has_bg=false;
            for(i32 j=(i32)i;j>=0;j=browser_dom.nodes[j].parent){
                fmw_node_t*p=&browser_dom.nodes[j];
                if(!has_bg&&p->bg!=0xffffffffu){heading_bg=p->bg;has_bg=true;}
                opacity=opacity*p->opacity/255u;
            }
            break;
        }
        prefix=" h1_px=";while(*prefix)outb(0xe9,(u8)*prefix++);
        k_itoa(title_px,v,10);for(u32 i=0;v[i];i++)outb(0xe9,(u8)v[i]);
        prefix=" heading_bg=";while(*prefix)outb(0xe9,(u8)*prefix++);
        k_itoa(heading_bg,v,16);for(u32 i=0;v[i];i++)outb(0xe9,(u8)v[i]);
        prefix=" h1_opacity=";while(*prefix)outb(0xe9,(u8)*prefix++);
        k_itoa(opacity,v,10);for(u32 i=0;v[i];i++)outb(0xe9,(u8)v[i]);
        prefix=" h1_box=";while(*prefix)outb(0xe9,(u8)*prefix++);
        k_itoa(box_valid,v,10);for(u32 i=0;v[i];i++)outb(0xe9,(u8)v[i]);
        prefix=" h1_y=";while(*prefix)outb(0xe9,(u8)*prefix++);
        k_itoa(heading_y,v,10);for(u32 i=0;v[i];i++)outb(0xe9,(u8)v[i]);
        outb(0xe9,'\n');
        prefix="FALCO:PAGE-SCRIPTS css=";while(*prefix)outb(0xe9,(u8)*prefix++);k_itoa(browser_dom.css_failed,v,10);for(u32 i=0;v[i];i++)outb(0xe9,(u8)v[i]);
        prefix=" js=";while(*prefix)outb(0xe9,(u8)*prefix++);k_itoa(browser_dom.js_errors+browser_dom.script_failed,v,10);for(u32 i=0;v[i];i++)outb(0xe9,(u8)v[i]);
        prefix=" modules=";while(*prefix)outb(0xe9,(u8)*prefix++);k_itoa(browser_dom.module_scripts,v,10);for(u32 i=0;v[i];i++)outb(0xe9,(u8)v[i]);outb(0xe9,'\n');
    }
#endif
    i32 n=falco_html_extract(p,browser_text,sizeof browser_text);
    if(n<=0&&!browser_miniweb){
        k_strcpy(browser_status,"No renderable HTML content received");
        return;
    }
    browser_loaded=true;
    browser_scroll=0;browser_started=pit_ms();
    k_strcpy(browser_status,browser_miniweb?
        "Authenticated HTML | MiniWeb/14 | Bounded CSS + JS":
        "Authenticated HTML | SemanticText/2 fallback");
}
/* Direct HTTPS .app.pkg download. CA and redirect policy are checked by
 * the opt-in 18444 host HTTPS companion; the package is transferred through
 * guest VM NAT, then validated as an inert FAPP/1 script BEFORE saving.
 * Download NEVER runs the package; user must double-click it in Files. */
static char app_download_http[FH_RAW];
/* Four committed RAM entries share a bounded 8 MiB pool, rather than four
 * independently oversized buffers. Never expose partial or overwritten files. */
static u8 web_ram_pool[FH_BROWSER_BODY];
static u32 web_ram_used;
static struct {char path[SHFS_PATH];u32 size;bool used;u8*data;} web_ram[4];
static bool web_downloads;static i32 web_dl_cursor,web_dl_scroll;
static i32 web_download_list(i32,char*,u32*,const char**);
static bool browser_download_requested;
/* Current PFS is text-only: refuse binary and CR rather than corrupt bytes. */
typedef struct{char path[56];u32 expected,received;bool opened,small;} web_stream_t;
static bool web_stream_start(u32 length,void*context){
    web_stream_t*s=context;
    s->expected=length;
    if(length<=FH_BODY&&!media_suffix(s->path,".fvid")&&!media_suffix(s->path,".wav")&&!media_suffix(s->path,".mp3")&&!media_suffix(s->path,".mp4")&&!media_suffix(s->path,".aac")){s->small=true;return false;} /* fall back to small-file pipeline */
    s->expected=length;s->received=0;s->opened=lfs_begin(s->path,length);return s->opened;
}
static bool web_stream_write(const u8*p,u32 n,void*context){
    web_stream_t*s=context;
    i32 key;while((key=kbd_poll())!=-1)if(key==KEY_ESC)return false;
    if(!lfs_append(p,n))return false;s->received+=n;
    /* Real progress painted at bounded intervals, never a fake percent. */
    static u32 last;u32 now=pit_ms();
    if(now-last>=500u||s->received==s->expected){
        last=now;char msg[110]="Downloading ",num[16];
        k_itoa(s->received/1024u,num,10);k_strcat(msg,num);k_strcat(msg," / ");
        k_itoa(s->expected/1024u,num,10);k_strcat(msg,num);k_strcat(msg," KiB | Esc cancel");
        i32 w=(i32)FB.width,h=(i32)FB.height;
        if(w>400&&h>160){gfx_round_rect(w/2-210,h/2-42,420,84,12,0x1b314cu);
            gfx_text_centered(w/2,h/2-21,msg,0xffffffu);
            gfx_round_rect(w/2-180,h/2+8,360,13,5,0x45617du);
            i32 filled=(i32)((u64)s->received*360u/s->expected);if(filled)gfx_round_rect(w/2-180,h/2+8,filled,13,5,0x20c1d9u);gfx_present();}
    }return true;
}
static bool verified_file_download(const char*url,const char*dest,char*status,i32 status_cap){
    if(shfs_lookup(dest)||jfs_lookup_size(dest,0)||lfs_exists(dest)){sh_copy_bounded(status,status_cap,"File already exists");return false;}
    for(u32 i=0;i<4;i++)if(web_ram[i].used&&!k_strcmp(web_ram[i].path,dest)){sh_copy_bounded(status,status_cap,"File already exists");return false;}
    if(lfs_ready()){
        web_stream_t stream={0};k_strcpy(stream.path,dest);
        bool ok=native_https_stream(url,web_stream_start,web_stream_write,&stream);
        if(stream.opened){
            if(ok&&stream.received==stream.expected&&lfs_finish()){sh_copy_bounded(status,status_cap,"Large HTTPS file committed to disk | F9 Downloads");return true;}
            lfs_abort();sh_copy_bounded(status,status_cap,ok?"Disk commit failed":native_https_status());return false;
        }
        if(stream.expected>FH_BROWSER_BODY){sh_copy_bounded(status,status_cap,"Large file needs sufficient free dedicated FalconFS disk");return false;}
    }
    /* No disk? Up to 8 MiB total of completed authenticated RAM downloads.
     * Reuse the browser's transient resource buffer only during synchronous
     * explicit download; active page and playing media buffers are separate. */
    if(!native_https_browser_follow(url,browser_asset_response,sizeof browser_asset_response)){
        sh_copy_bounded(status,status_cap,native_https_status());return false;
    }
    u32 total=native_https_response_size();fh_info info={0};
    if(total>=sizeof browser_asset_response||fh_browser_parse(browser_asset_response,total,&info)!=FH_DONE||
       info.head>total||info.len!=total-info.head){sh_copy_bounded(status,status_cap,"Incomplete file response");return false;}
    u32 bytes=info.len;const char*body=browser_asset_response+info.head;
    bool text=bytes<SHFS_FBYTES;
    for(u32 i=0;text&&i<bytes;i++){u8 c=(u8)body[i];if(!c||c==127u||(c<32u&&c!='\n'&&c!='\t'))text=false;}
    if(text){
        (void)shfs_mkdir_abs("/home/falcon/Downloads");shfs_ent_t*file=shfs_open_w_abs(dest,false);
        if(file){k_memcpy(file->data,body,bytes);file->data[bytes]=0;file->len=bytes;sh_copy_bounded(status,status_cap,pfs_mounted()&&pfs_flush_all()?"HTTPS file saved to disk | F9 Downloads":"HTTPS file saved in RAM | F9 Downloads");return true;}
    }
    if(bytes<=FH_BODY&&jfs_ready()&&jfs_write(dest,(const u8*)body,bytes)){sh_copy_bounded(status,status_cap,"HTTPS binary file saved to JFS disk | F9 Downloads");return true;}
    if(bytes<=sizeof web_ram_pool-web_ram_used)for(u32 i=0;i<4;i++)if(!web_ram[i].used){
        k_strcpy(web_ram[i].path,dest);web_ram[i].size=bytes;web_ram[i].data=web_ram_pool+web_ram_used;
        k_memcpy(web_ram[i].data,body,bytes);web_ram_used+=bytes;web_ram[i].used=true;
        sh_copy_bounded(status,status_cap,"HTTPS binary saved in RAM (not persistent) | F9 Downloads");return true;
    }
    sh_copy_bounded(status,status_cap,"RAM download pool full (8 MiB / four files); dedicated FalconFS disk required");return false;
}
static bool browser_download_text(const char*host,const char*path){
    (void)host;char dest[SHFS_PATH];
    if(!download_path_for_url(path,false,dest)){k_strcpy(browser_status,"Invalid or unsafe download filename");return false;}
    return verified_file_download(browser_request,dest,browser_status,sizeof browser_status);
}
/* Native curl-compatible subset. GET only, no unsafe TLS override,
 * credentials, shell expansion of response bytes or automatic execution. */
static i32 curl_command(i32 argc,char argv[][64],char*out,i32 cap){
    const char*url=0,*name=0;bool save=!k_strcmp(argv[0],"wget");
    if(argc==2&&k_strcmp(argv[1],"--help")&&k_strcmp(argv[1],"-h"))url=argv[1];
    else if(!save&&argc==3&&!k_strcmp(argv[1],"-O")){save=true;url=argv[2];}
    else if(!save&&argc==4&&!k_strcmp(argv[1],"-o")){save=true;name=argv[2];url=argv[3];}
    if(!url||!*url){sh_copy_bounded(out,cap,"Usage: curl URL | curl -O URL | curl -o NAME URL | wget URL (HTTPS GET only)");return argc==2&&(!k_strcmp(argv[1],"--help")||!k_strcmp(argv[1],"-h"))?0:1;}
    char host[201],path[FH_PATH];
    if(!fh_split(url,host,path)){sh_copy_bounded(out,cap,"curl: HTTPS URL required; no unsafe redirect or TLS bypass");return 1;}
    if(browser_busy){sh_copy_bounded(out,cap,"curl: browser network operation busy");return 1;}
    if(save){
        char dest[SHFS_PATH];
        if(name){u32 n=k_strlen(name);if(!n||n>32){sh_copy_bounded(out,cap,"curl: filename must be 1-32 safe ASCII characters");return 1;}
            for(u32 i=0;i<n;i++){char c=name[i];if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='.'||c=='-'||c=='_')){sh_copy_bounded(out,cap,"curl: unsafe filename");return 1;}}
        }
        if(!download_path_for_url(name?name:path,false,dest)||download_is_fapp_url(path)||download_is_fapp_url(dest)){
            sh_copy_bounded(out,cap,"curl: invalid filename; use Falco for .app.pkg packages");return 1;
        }
        return verified_file_download(url,dest,out,cap)?0:1;
    }
    if(!native_https_browser_follow(url,browser_asset_response,sizeof browser_asset_response)){
        sh_copy_bounded(out,cap,native_https_status());return 1;
    }
    u32 total=native_https_response_size();fh_info info={0};
    if(total>=sizeof browser_asset_response||fh_browser_parse(browser_asset_response,total,&info)!=FH_DONE||info.head>total||info.len!=total-info.head){
        sh_copy_bounded(out,cap,"curl: invalid HTTP response");return 1;
    }
    const char*body=browser_asset_response+info.head;
    for(u32 i=0;i<info.len;i++){u8 c=(u8)body[i];if(!c||c==127u||(c<32u&&c!='\n'&&c!='\r'&&c!='\t')){sh_copy_bounded(out,cap,"curl: binary response; use curl -O URL");return 1;}}
    if(cap<=0)return 1;
    if(info.len>=(u32)cap){sh_copy_bounded(out,cap,"curl: response exceeds Terminal output; use curl -O URL");return 1;}
    k_memcpy(out,body,info.len);out[info.len]=0;return 0;
}
static bool falco_pkg_download(const char *host,const char *path){
    char destination[SHFS_PATH];
    if(!download_path_for_url(path,true,destination)){
        k_strcpy(browser_status,"Download requires a safe .app.pkg HTTPS path");return false;
    }
    char request[345];
    if(k_strlen(host)+k_strlen(path)+11>=(i32)sizeof request){k_strcpy(browser_status,"Package URL too long");return false;}
    k_strcpy(request,"/download/");k_strcat(request,host);k_strcat(request,path);
    bool native=!browser_host_gateway||native_net_is_wifi();
    if(native){
        if(!native_https_follow(browser_request,app_download_http,sizeof app_download_http,false)){
            k_strcpy(browser_status,native_https_status());return false;
        }
    }else{
        if(!native_http_get_port(net_gateway(),18444u,request,app_download_http,16384u)||
           !sh_contains_ci(app_download_http,"X-Falcon-Pkg-TLS: host-ca-verified")){
            k_strcpy(browser_status,"Host package HTTPS failed");return false;
        }
    }
    char *start=app_download_http;
    if(k_strncmp(start,"HTTP/1.0 200",12)!=0 &&
       k_strncmp(start,"HTTP/1.1 200",12)!=0)return false;
    while(*start&&!(start[0]=='\r'&&start[1]=='\n'&&
                    start[2]=='\r'&&start[3]=='\n'))start++;
    if(!*start)return false;
    char *body=start+4;
    u32 length=(u32)k_strlen(body);
    char length_field[40],digits[16];
    k_itoa(length,digits,10);
    k_strcpy(length_field,"Content-Length: ");
    k_strcat(length_field,digits);
    k_strcat(length_field,"\r\n"); /* exact length, not a 209/2090 prefix */
    if((native&&(u32)(body-app_download_http)+length!=native_https_response_size()) || (!native&&!sh_contains_ci(app_download_http,length_field)) ||
       !market_validate_app_pkg(body,length)){
        k_strcpy(browser_status,"Downloaded package unsafe or incomplete");
#ifdef FALCON_QEMU_UI_GALLERY
        outb(0xE9,'f');outb(0xE9,'X');
#endif
        return false;
    }
    (void)shfs_mkdir_abs("/home/falcon/Downloads");
    if(shfs_lookup(destination)||jfs_lookup_size(destination,0)||lfs_exists(destination)){
        k_strcpy(browser_status,"Package file already exists; no overwrite");return false;
    }
    shfs_ent_t *file=shfs_open_w_abs(destination,false);
    if(!file){k_strcpy(browser_status,"Downloads storage unavailable");return false;}
    k_memcpy(file->data,body,length+1);
    file->len=length;
    bool persisted=pfs_mounted()&&pfs_flush_all();
    if(native) {const char*m="\nPKG:HTTPS-DOWNLOADED\n";while(*m)outb(0xe9,(u8)*m++);
        web_downloads=true;web_dl_cursor=web_download_list(-1,0,0,0)-1;web_dl_scroll=0;
        for(i32 i=0;i<=web_dl_cursor;i++){char p[SHFS_PATH];u32 bytes;const char*where;if(web_download_list(i,p,&bytes,&where)&&k_strcmp(p,destination)==0){web_dl_cursor=i;break;}}
    }
    k_strcpy(browser_status,persisted?"Package saved to disk. Open Files to install.":native?"Native TLS: package saved in Downloads. Open Files to install.":"Host TLS: package saved in Downloads. Open Files to install.");
#ifdef FALCON_QEMU_UI_GALLERY
    outb(0xE9,'f');outb(0xE9,'D');
#endif
    return true;
}
static void web_record(const char*u){
    if(web_replay||!u[0]||(web_pos>=0&&k_strcmp(web_history[web_pos],u)==0))return;
    web_count=web_pos+1;if(web_count==16){for(i32 i=1;i<16;i++)k_strcpy(web_history[i-1],web_history[i]);web_count=15;}
    web_pos=web_count++;k_strcpy(web_history[web_pos],u);
}
static u32 browser_media_detect(const u8*p,u32 n){
    if(n>=12&&fm_four(p+4,"ftyp"))return FH_MEDIA_MP4;
    if(n>=12&&fm_four(p,"RIFF")&&fm_four(p+8,"WAVE"))return FH_MEDIA_WAV;
    if(n>=24&&fm_four(p,"FVID")&&p[4]=='1')return FH_MEDIA_FVID;
    u32 len,rate,ch;if(falco_adts_header(p,n,&len,&rate,&ch)&&len<=n)return FH_MEDIA_AAC;
    if(n>=4&&((p[0]=='I'&&p[1]=='D'&&p[2]=='3')||(p[0]==255u&&(p[1]&0xe0u)==0xe0u)))return FH_MEDIA_MP3;
    return 0;
}
static bool browser_media_fetch(const char*url,u32 want){
#ifdef FALCON_BEARSSL
    if(browser_host_gateway){k_strcpy(browser_status,"Media requires native verified TLS");return false;}
    media_reset();browser_phase="Loading complete HTTPS media (up to 8 MiB)";
    if(!native_https_browser_follow(url,web_media,sizeof web_media)){
        const char*why=native_https_status();sh_copy_bounded(browser_status,sizeof browser_status,sh_contains_ci(why,"limit")||sh_contains_ci(why,"8 MiB")?"Media >8 MiB or transfer limit; F7 saves to disk, F9 opens file":why);return false;
    }
    u32 total=native_https_response_size();fh_info info={0};
    if(total>=sizeof web_media||fh_browser_parse(web_media,total,&info)!=FH_DONE||info.head>total||info.len!=total-info.head||!info.len){
        k_strcpy(browser_status,"Incomplete or invalid media entity");return false;
    }
    u32 kind=browser_media_detect((const u8*)web_media+info.head,info.len);
    if(!kind||(want==FH_MEDIA_VIDEO_AUTO&&kind!=FH_MEDIA_MP4&&kind!=FH_MEDIA_FVID)||
       (want==FH_MEDIA_AUDIO_AUTO&&kind!=FH_MEDIA_MP3&&kind!=FH_MEDIA_WAV&&kind!=FH_MEDIA_AAC)||
       (want<=FH_MEDIA_FVID&&kind!=want)){
        k_strcpy(browser_status,"Unsupported or mismatched media format");return false;
    }
    const char*ext=kind==FH_MEDIA_MP4?".mp4":kind==FH_MEDIA_MP3?".mp3":kind==FH_MEDIA_WAV?".wav":kind==FH_MEDIA_AAC?".aac":".fvid";
    k_strcpy(web_media_path,"/__falco_https/media");k_strcat(web_media_path,ext);
    web_media_at=info.head;web_media_size=info.len;web_media_owner=SET.active_user;
    if(!media_open_path(web_media_path,false)){
        web_media_size=0;web_media_owner=-1;web_media_path[0]=0;
        sh_copy_bounded(browser_status,sizeof browser_status,files_action_status?files_action_status:"Media received, but decoder rejected codec or structure");return false;
    }
    browser_tls_verified=true;k_strcpy(browser_status,"Verified HTTPS media opened in Falcon Media");
    const char*tag="FALCO:HTTPS-MEDIA-OPEN\n";while(*tag)outb(0xe9,(u8)*tag++);
    return true;
#else
    (void)url;(void)want;k_strcpy(browser_status,"Native TLS not built");return false;
#endif
}
static void browser_load_inner(void){
    bool save_file=browser_download_requested;browser_download_requested=false;
    u32 requested_media=browser_media_requested;browser_media_requested=0;
#ifdef FALCON_QEMU_BROWSER_TEST
    outb(0xE9,'b'); /* user pressed Enter inside the real GUI */
    {const char*tag="\nFALCO:NAVIGATION\n";while(*tag)outb(0xe9,(u8)*tag++);}
#endif
    browser_loaded=false;browser_tls_verified=false;browser_miniweb=false;browser_result[0]=0;browser_text[0]=0;falco_image_reset();browser_layout_width=-1;
    if(native_net_is_wifi())browser_host_gateway=false;
    /* Explicit offline self-test, not a spoofed HTTPS page. Opens even when
     * there is no network card, and uses the exact same HTML/CSS/JS parser
     * and framebuffer renderer as external, host-verified HTTPS content. */
    if(k_strcmp(browser_address,"falco.demo")==0 ||
       k_strcmp(browser_address,"falco://demo")==0){
        static const char demo[]=
            "<html><head><title>Falco MiniWeb/3</title>"
            "<style>h1{color:#1265c4;font-size:34px}"
            ".subtitle{color:#485e79;font-size:18px}"
            "#result{background-color:#e3eefc;color:#173b6d;"
            "font-size:22px;text-align:center}"
            "button{background-color:#d2f1e3;color:#135940}</style>"
            "</head><body style='background-color:#f5f9ff'>"
            "<h1>Falco MiniWeb/3</h1>"
            "<p class='subtitle'>Native CSS layout in FalconOS.</p>"
            "<p id='result'>JavaScript is starting...</p>"
            "<button onclick=\"document.getElementById('result').textContent='Clicked in FalconOS'\">Click to change text</button>"
            "<script>document.getElementById('result').textContent='JavaScript DOM updated!';</script>"
            "<p id='modern'>Modern JavaScript pending</p>"
            "<script type='module'>const squares=[1,2,3].map(x=>x*x);"
            "const text=await Promise.resolve(squares.reduce((a,b)=>a+b,0));"
#if defined(FALCON_QEMU_BROWSER_TEST) && defined(FALCON_QUICKJS_WORKER)
            "const memoryProbe=new Uint8Array(96*1024*1024);for(let i=0;i<memoryProbe.length;i+=4096)memoryProbe[i]=37;memoryProbe[memoryProbe.length-1]=51;"
            "if(memoryProbe[0]!==37||memoryProbe[memoryProbe.length-1]!==51)throw Error('native heap probe');"
#endif
            "document.getElementById('modern').textContent='Modern JS: '+text;</script>"
            "</body></html>";
        browser_miniweb=falco_miniweb_parse(&browser_dom,demo);
#ifdef FALCON_QEMU_BROWSER_TEST
        bool modern=false;
        for(u32 i=0;i<browser_dom.count;i++)if(!k_strcmp(browser_dom.nodes[i].id,"modern")&&!k_strcmp(browser_dom.nodes[i].text,"Modern JS: 14"))modern=true;
        const char*trace=modern?"\nFALCO:MODERN-JS-PASS\n":"\nFALCO:MODERN-JS-FAIL\n";while(*trace)outb(0xe9,(u8)*trace++);
#ifdef FALCON_QUICKJS_WORKER
        trace=modern?"\nFALCO:NATIVE-HEAP-96MIB-PASS\n":"\nFALCO:NATIVE-HEAP-96MIB-FAIL\n";while(*trace)outb(0xe9,(u8)*trace++);
#endif
#endif
        browser_loaded=browser_miniweb;
        browser_scroll=0;browser_started=pit_ms();
        k_strcpy(browser_status,"LOCAL falco.demo | CSS + bounded JavaScript | offline");
#ifdef FALCON_QEMU_UI_GALLERY
        outb(0xE9,'w');outb(0xE9,browser_loaded?'Y':'N');
#endif
        return;
    }
    if(!net_present()){
        k_strcpy(browser_status,"No network link: reconnect Wi-Fi or Ethernet.");
        return;
    }
    /* Preserve the valid DHCP lease obtained in the installer. */
    if(native_net_is_wifi()){
        if(k_strcmp(net_ip_addr(),"0.0.0.0")==0||
           k_strcmp(net_gateway(),"0.0.0.0")==0){
            if(!net_dhcp()){k_strcpy(browser_status,"Wi-Fi linked, DHCP route unavailable");return;}
        }
    }else if(!browser_dhcp_attempted){
        browser_dhcp_attempted=true;
        (void)net_dhcp();
    }
    /* Browser-style HTTPS default when the user enters only a hostname.
     * Never downgrade or reinterpret explicit http:// or other schemes. */
    if(k_strncmp(browser_address,"https://",8)!=0){
        if(k_strncmp(browser_address,"http://",7)==0 ||
           sh_contains_ci(browser_address,"://")){
            k_strcpy(browser_status,"HTTPS only; insecure schemes blocked");
            return;
        }
        bool host=false;
        for(u32 i=0;browser_address[i];i++)if(browser_address[i]=='.'||browser_address[i]=='/')host=true;
        bool space=false;for(u32 i=0;browser_address[i];i++)if(browser_address[i]==' ')space=true;
        if((!host||space)&&!save_file&&!browser_request[0]){
            char search[FH_URL];
            if(!fh_search_url(browser_address,search,sizeof search)){k_strcpy(browser_status,"Search text invalid or too long");return;}
            k_strcpy(browser_address,search);browser_address_len=k_strlen(browser_address);
        }
        u32 n=(u32)k_strlen(browser_address);
        if(k_strncmp(browser_address,"https://",8)==0)goto normalized_address;
        if(n<3||n+8>=sizeof browser_address){
            k_strcpy(browser_status,"Enter a valid HTTPS hostname");return;
        }
        for(i32 j=(i32)n;j>=0;j--)browser_address[j+8]=browser_address[j];
        const char *prefix="https://";
        for(i32 j=0;j<8;j++)browser_address[j]=prefix[j];
        browser_address_len+=(i32)8;
    }
normalized_address:;
    if(!browser_request[0])k_strcpy(browser_request,browser_address);
    char hostname[201],path[FH_PATH];
    if(!fh_split(browser_request,hostname,path)){browser_request[0]=0;k_strcpy(browser_status,"Invalid HTTPS URL");return;}
    if(!save_file&&!requested_media&&!fh_media_kind(path)&&fh_youtube_host(hostname)){
        char watch[FH_URL];if(fh_youtube_watch_url(browser_request,watch,sizeof watch)&&k_strcmp(watch,browser_request)){
            k_strcpy(browser_request,watch);k_strcpy(browser_address,watch);browser_address_len=k_strlen(watch);
            if(!fh_split(browser_request,hostname,path)){browser_request[0]=0;return;}
        }
    }
    k_strcpy(browser_base,browser_request);
    if(download_is_fapp_url(path)){
        /* Display the real transport security model, even when the user
         * selected native TLS for ordinary HTML page navigation. */
        /* Keep native TLS selected; explicit FAPP file download, never interpret it as HTML. */
        (void)falco_pkg_download(hostname,path);browser_request[0]=0;
        return;
    }
    if(save_file){(void)browser_download_text(hostname,path);browser_request[0]=0;return;}
    u32 media_kind=requested_media?requested_media:fh_media_kind(path);
    if(media_kind){(void)browser_media_fetch(browser_request,media_kind);browser_request[0]=0;return;}
    browser_phase="Connecting: DNS / TCP / TLS";
    k_strcpy(browser_status,"Connecting: DNS / TCP / TLS / CA certificate...");
    /* User-triggered and synchronous; slow networks can delay this UI.
     * Never execute a network operation while rendering each frame. */
    bool verified=false;
    if(browser_host_gateway){
        browser_request[0]=0;
        char local_path[480];
        u32 used=0;
        const char *prefix="/fetch/";
        for(u32 i=0;prefix[i];i++)local_path[used++]=prefix[i];
        for(u32 i=0;hostname[i]&&used<300u;i++)local_path[used++]=hostname[i];
        for(u32 i=0;path[i]&&used+1<sizeof local_path;i++)
            local_path[used++]=path[i];
        local_path[used]=0;
        verified=native_http_get_port(net_gateway(),18444u,local_path,
                                      browser_result,4096u);
        if(!verified || !sh_contains_ci(browser_result,"X-Falcon-Host-HTTPS-Verified: yes")){
            if(k_strcmp(hostname,"falconos.tech")==0)
                k_strcpy(browser_status,
                   "Site may block CI (403). F8: GitHub docs, not live site.");
            else
                k_strcpy(browser_status,
                   "Host HTTPS failed; inspect gateway diagnostics.");
            return;
        }
    }else{
#ifdef FALCON_BEARSSL
        verified=native_https_browser_follow(browser_request,browser_result,sizeof browser_result);
        if(verified){k_strcpy(browser_base,native_https_effective_url());if(k_strlen(browser_base)<sizeof browser_address){k_strcpy(browser_address,browser_base);browser_address_len=k_strlen(browser_address);}}
        browser_request[0]=0;
        if(!verified){
            k_strcpy(browser_status,native_https_status());
            u32 err=native_https_tls_error();
            if(err){char num[16];k_itoa(err,num,10);k_strcat(browser_status," (");k_strcat(browser_status,num);k_strcat(browser_status,")");}
            const char *tag="FALCON_NATIVE_HTTPS_FAIL\n";
            while(*tag)outb(0xE9,(u8)*tag++);
            return;
        }
#else
        k_strcpy(browser_status,
            "Native TLS not included in this build. Use TLS-enabled preview.");
        return;
#endif
    }
    browser_page_from_http();if(browser_loaded)web_record(browser_base);
#ifdef FALCON_QEMU_BROWSER_TEST
    outb(0xE9,browser_loaded?'Y':'N');
#endif
    if(browser_loaded && browser_host_gateway)
        k_strcpy(browser_status,
            "HOST-verified HTTPS | local VM link plaintext | read-only");
    else if(browser_loaded){
        browser_tls_verified=true;
        k_strcpy(browser_status,browser_miniweb?"NATIVE TLS verified | MiniWeb/15 CSS + JS subset":"NATIVE TLS verified | SemanticText/2 fallback (unsupported HTML)");
        const char *tag="FALCON_NATIVE_HTTPS_OK\n";
        while(*tag)outb(0xE9,(u8)*tag++);
    }

}
/* Browser-only wait scope. This is still a synchronous navigation, but
 * cancellation and a bounded deadline run inside actual TCP/DNS/DHCP
 * wait loops and parser work. Never run UI handlers or recurse from hooks.
 * Long explicit downloads keep their existing separate streaming path. */
static bool browser_work_poll(void){
    if(!browser_busy)return true;
    if(browser_cancelled)return false;
    u32 now=pit_ms();
    i32 key;while((key=kbd_poll())!=-1)if(key==KEY_ESC)browser_cancelled=true;
    if(browser_cancelled)return false;
    if(!browser_long_load_reported&&now-browser_work_start>=60000u){
        browser_long_load_reported=true;
#ifdef FALCON_QEMU_BROWSER_TEST
        const char*tag="\nFALCO:STILL-LOADING-AFTER-60S\n";while(*tag)outb(0xe9,(u8)*tag++);
#endif
    }
    if(now-browser_last_paint>=1000u){
        browser_last_paint=now;
        i32 w=(i32)FB.width,h=(i32)FB.height;
        if(w>=340&&h>=130){
            i32 bw=w<560?w-24:520,bh=104,x=(w-bw)/2,y=(h-bh)/2;
            gfx_round_rect(x,y,bw,bh,12,0x142740u);
            gfx_text_centered(w/2,y+12,browser_phase?browser_phase:"Loading page",0xffffffu);
            char msg[110]="Elapsed: ",num[16];
            k_itoa((now-browser_work_start)/1000u,num,10);k_strcat(msg,num);k_strcat(msg," s  |  Assets: ");k_itoa(browser_asset_count,num,10);k_strcat(msg,num);k_strcat(msg,"  |  Esc: cancel");
            gfx_text_centered(w/2,y+38,msg,0xbad6f2u);
            gfx_round_rect(x+18,y+70,bw-36,10,5,0x314967u);
            i32 track=bw-36,bar=track/4,range=track-bar;
            i32 pos=(i32)((now-browser_work_start)/8u)%(range*2);
            if(pos>range)pos=range*2-pos;
            gfx_round_rect(x+18+pos,y+70,bar,10,5,0x76b8ffu);
            gfx_present();
        }
    }
    return true;
}
/* Service RX during parser/image work, not recursively in protocol hooks. */
static bool browser_parse_work_poll(void){
    if(!browser_work_poll())return false;
    u32 now=pit_ms();
    if(now-browser_last_net_poll>=20u){
        browser_last_net_poll=now;
        if(native_net_is_wifi())native_net_poll();
    }
    return true;
}
static void browser_load(void){
    if(browser_busy)return;
#ifdef FALCON_QUICKJS_WORKER
    fmw_quickjs_clear_media();
#endif
    /* Explicit large-file or reviewed FAPP installation must not inherit
     * the HTML browsing deadline. Existing download cancellation applies. */
    const char*u=browser_request[0]?browser_request:browser_address;
    bool pkg=false;u32 n=(u32)k_strlen(u);
    for(u32 i=0;i+8<=n;i++)if(k_strncmp(u+i,".app.pkg",8)==0&&(i+8==n||u[i+8]=='?'||u[i+8]=='#')){pkg=true;break;}
    if(browser_download_requested||pkg){browser_load_inner();return;}
    browser_busy=true;browser_cancelled=browser_long_load_reported=false;browser_asset_count=0;
    browser_work_start=pit_ms();browser_last_paint=browser_work_start-1000u;browser_last_net_poll=browser_work_start-20u;browser_phase="Preparing page / network";
    native_tcp_set_wait_hook(browser_work_poll);native_net_set_wait_hook(browser_work_poll);native_dhcp_set_wait_hook(browser_work_poll);fmw_set_work_hook(browser_parse_work_poll);
#ifdef FALCON_RING3_TEST
    ring3_set_escape_cancel(true);
#endif
    if(browser_work_poll())browser_load_inner();
#ifdef FALCON_RING3_TEST
    ring3_set_escape_cancel(false);
#endif
    (void)browser_work_poll();
    native_tcp_set_wait_hook(0);native_net_set_wait_hook(0);native_dhcp_set_wait_hook(0);fmw_set_work_hook(0);
    browser_busy=false;
    if(browser_cancelled){
        browser_loaded=false;browser_miniweb=false;browser_tls_verified=false;
        browser_request[0]=0;browser_layout_width=-1;
        k_strcpy(browser_status,"Navigation cancelled. Enter or F5 to retry.");
        const char*tag="\nFALCO:CANCELLED\n";while(*tag)outb(0xe9,(u8)*tag++);
    }else if(browser_loaded&&browser_miniweb&&browser_dom.limits_hit){
        char num[16];k_strcpy(browser_status,"Partial: ");
        if(browser_dom.node_limits)k_strcat(browser_status,"DOM ");
        if(browser_dom.depth_limits)k_strcat(browser_status,"depth ");
        if(browser_dom.css_limits)k_strcat(browser_status,"CSS ");
        if(browser_dom.script_limits)k_strcat(browser_status,"scripts ");
        if(browser_dom.resource_limits)k_strcat(browser_status,"resources ");
        k_strcat(browser_status,"limit | nodes ");k_itoa(browser_dom.count,num,10);k_strcat(browser_status,num);
        k_strcat(browser_status," CSS ");k_itoa(browser_dom.css_rules,num,10);k_strcat(browser_status,num);
    }
    else if(browser_loaded&&browser_miniweb&&(browser_dom.resources_failed||browser_dom.js_errors||browser_dom.script_failed||browser_dom.module_scripts)){
        char num[16];k_strcpy(browser_status,"HTTPS | CSS missing ");
        k_itoa(browser_dom.css_failed,num,10);k_strcat(browser_status,num);
        k_strcat(browser_status," | JS errors ");k_itoa(browser_dom.js_errors+browser_dom.script_failed,num,10);k_strcat(browser_status,num);
        k_strcat(browser_status," | modules failed ");k_itoa(browser_dom.module_scripts,num,10);k_strcat(browser_status,num);
    }
    if(browser_loaded&&!browser_cancelled){
#ifdef FALCON_QEMU_BROWSER_TEST
        if(browser_miniweb){char n[16];const char*tag="\nFALCO:HEAVY nodes=";while(*tag)outb(0xe9,(u8)*tag++);
            k_itoa(browser_dom.count,n,10);for(u32 i=0;n[i];i++)outb(0xe9,(u8)n[i]);
            tag=" limits=";while(*tag)outb(0xe9,(u8)*tag++);
            k_itoa(browser_dom.limits_hit,n,10);for(u32 i=0;n[i];i++)outb(0xe9,(u8)n[i]);
            tag=" main=";while(*tag)outb(0xe9,(u8)*tag++);
            bool main=false;for(u32 i=0;i<browser_dom.count;i++)if(!k_strcmp(browser_dom.nodes[i].tag,"main")&&!browser_dom.nodes[i].hidden)main=true;
            outb(0xe9,main?'1':'0');
            const char*labels[]={" node="," depth="," css="," script="," resource="," css_failed="," js_failed="," modules="," module_loaded="," module_dependencies="};
            const u32 values[]={browser_dom.node_limits,browser_dom.depth_limits,browser_dom.css_limits,browser_dom.script_limits,browser_dom.resource_limits,browser_dom.css_failed,browser_dom.js_errors+browser_dom.script_failed,browser_dom.module_scripts,browser_dom.module_loaded,browser_dom.module_dependencies};
            for(u32 k=0;k<10;k++){tag=labels[k];while(*tag)outb(0xe9,(u8)*tag++);k_itoa(values[k],n,10);for(u32 i=0;n[i];i++)outb(0xe9,(u8)n[i]);}
            outb(0xe9,'\n');}
#endif
        char host[201],path[FH_PATH];
#ifdef FALCON_QUICKJS_WORKER
        const u8*v,*a;u32 vn,an;
        if(fmw_quickjs_media(browser_base,&v,&vn,&a,&an))
            k_strcpy(browser_status,"Web media staged; Ctrl+M validates and opens native player");
        else
#endif
        if(fh_split(browser_base,host,path)&&fh_youtube_host(host))
            k_strcpy(browser_status,"YouTube page: continuous interactive playback not supported");
    }
}
/* Native text-web view is shared by Falco and the Browser, not simulated.
 * F6 in Falco loads the requested site with the same certificate checks.
 * Only HTTPS URLs are allowed; no HTTP downgrade. */
static void falco_navigate(const char *address,bool use_host){
    const char *prefix="https://";
    const char *url=address;
    char normalized[FH_URL];
    if(k_strncmp(address,"http://",7)==0){
        k_strcpy(falco_status,"HTTPS only. HTTP navigation rejected.");
        return;
    }
    if(k_strncmp(address,prefix,8)!=0){
        k_strcpy(normalized,prefix);
        if((u32)k_strlen(address)>=sizeof normalized-8u){
            k_strcpy(falco_status,"Address too long.");return;
        }
        k_strcat(normalized,address);url=normalized;
    }
    if(k_strlen(url)>=sizeof browser_address){
        k_strcpy(falco_status,"Address too long.");return;
    }
    k_strcpy(browser_address,url);
    browser_address_len=k_strlen(browser_address);
    browser_address_focus=true;
    use_host=use_host&&!native_net_is_wifi();
    browser_host_gateway=use_host; /* Host bridge is never used on Wi-Fi. */
    browser_load();
    /* Package download is not a website navigation. Reflect the result in
     * Falco's status line and do not turn it into HTML or auto-run it. */
    if(download_is_fapp_url(browser_address)){
        falco_web_view=true; /* Keep the actual Downloads/setup UI visible. */
        if(k_strlen(browser_status)<(i32)sizeof falco_status)
            k_strcpy(falco_status,browser_status);
        return;
    }
    /* Source authenticity also means verifying the requested site's content.
     * A TLS-authenticated error page, access-denied screen, or GitHub README
     * must not be reported as the FalconOS landing page. No fabricated HTML.
     * This only applies to the explicit falconos.tech destination. */
    bool requested_falconos_site =
        k_strcmp(browser_address,"https://falconos.tech/")==0 ||
        k_strcmp(browser_address,"https://falconos.tech")==0;
    if(requested_falconos_site && browser_loaded){
        if(!sh_contains_ci(browser_text,"FalconOS") ||
           !sh_contains_ci(browser_text,"Contour")){
            browser_loaded=false;
            k_strcpy(browser_status,
               "FalconOS site content not confirmed; refusing false success");
        }else{
            k_strcpy(browser_status,use_host?
                "REAL falconos.tech Contour | host CA-verified HTTPS":
                "REAL falconos.tech Contour | guest BearSSL HTTPS");
#ifdef FALCON_QEMU_BROWSER_TEST
            outb(0xE9,'f');outb(0xE9,'S');
#endif
        }
    }
    if(use_host && browser_loaded &&
       sh_contains_ci(browser_address,"raw.githubusercontent.com/"))
        k_strcpy(browser_status,
                "GitHub README fallback, not live falconos.tech; host HTTPS");
    falco_web_view=true;
#ifdef FALCON_QEMU_BROWSER_TEST
    /* A unique Falco navigation result: 'fY' means an actually loaded
     * verified response, 'fN' means an error. Browser 'bY' alone is
     * not enough to attest that this site was loaded. */
    outb(0xE9,'f');outb(0xE9,browser_loaded?'Y':'N');
#endif
}
static void falco_open_site(const char *address){
#ifdef FALCON_BEARSSL
    falco_navigate(address,false);
#else
    /* No pretend native TLS: host gateway performs verified HTTPS. */
    falco_navigate(address,true);
#endif
}
static void falco_open_site_host(const char *address){falco_navigate(address,true);}
static void web_step(i32 dir){
    i32 i=web_pos+dir;if(i<0||i>=web_count)return;web_pos=i;web_replay=true;k_strcpy(browser_request,web_history[i]);
    if(k_strlen(browser_request)<sizeof browser_address)k_strcpy(browser_address,browser_request);else k_strcpy(browser_address,"https://...");
    browser_address_len=k_strlen(browser_address);browser_address_focus=false;browser_load();browser_request[0]=0;web_replay=false;
}
static void web_foreach_extra(void (*cb)(const char*,bool,u32,void*),void*ctx){
    char p[SHFS_PATH];u32 n;
    for(u32 i=0;i<128;i++)if(jfs_entry_at(i,p,&n)&&k_strncmp(p,"/home/falcon/Downloads/",23)==0&&!shfs_lookup(p))cb(p,false,n,ctx);
    for(u32 i=0;i<LFS_SLOTS;i++)if(lfs_info(i,p,&n)&&!shfs_lookup(p)&&!jfs_lookup_size(p,0))cb(p,false,n,ctx);
    for(u32 i=0;i<4;i++)if(web_ram[i].used&&!shfs_lookup(web_ram[i].path)&&!jfs_lookup_size(web_ram[i].path,0)&&!lfs_exists(web_ram[i].path))cb(web_ram[i].path,false,web_ram[i].size,ctx);
}
static i32 web_download_list(i32 wanted,char*name,u32*bytes,const char**where){
    i32 count=0;char path[SHFS_PATH];u32 n;
    for(i32 i=0;i<SHFS_MAX_ENTRIES;i++){shfs_ent_t*f=shfs_slot(i);if(!f||!f->used||f->is_dir||k_strncmp(f->path,"/home/falcon/Downloads/",23)!=0)continue;if(count++==wanted){k_strcpy(name,f->path);*bytes=f->len;*where="Files";return count;}}
    for(u32 i=0;i<128;i++)if(jfs_entry_at(i,path,&n)&&k_strncmp(path,"/home/falcon/Downloads/",23)==0&&!shfs_lookup(path)){if(count++==wanted){k_strcpy(name,path);*bytes=n;*where="Disk";return count;}}
    for(u32 i=0;i<LFS_SLOTS;i++)if(lfs_info(i,path,&n)&&!shfs_lookup(path)&&!jfs_lookup_size(path,0)){if(count++==wanted){k_strcpy(name,path);*bytes=n;*where="LFS";return count;}}
    for(u32 i=0;i<4;i++)if(web_ram[i].used&&!shfs_lookup(web_ram[i].path)&&!jfs_lookup_size(web_ram[i].path,0)&&!lfs_exists(web_ram[i].path)){if(count++==wanted){k_strcpy(name,web_ram[i].path);*bytes=web_ram[i].size;*where="RAM";return count;}}
    return count;
}
/* No navigation, TLS request, parsing or layout rebuild on tab switch. */
static void web_tab_activate(void){
#ifdef FALCON_QUICKJS_WORKER
    fmw_quickjs_clear_media();
#endif
    falco_image_select(web_order[web_tab]);
    (void)tab_state(web_order[web_tab]);
    browser_request[0]=0;browser_media_requested=0;browser_media_pending[0]=0;
    browser_download_requested=false;web_downloads=false;web_ui_pending=0;
#ifdef FALCON_QEMU_BROWSER_TEST
    char num[16];const char*tag="\nFALCO:TAB cached=";while(*tag)outb(0xe9,(u8)*tag++);
    outb(0xe9,browser_loaded?'1':'0');tag=" slot=";while(*tag)outb(0xe9,(u8)*tag++);
    k_itoa(web_order[web_tab],num,10);for(u32 i=0;num[i];i++)outb(0xe9,(u8)num[i]);
    tag=" scroll=";while(*tag)outb(0xe9,(u8)*tag++);
    k_itoa(browser_scroll,num,10);for(u32 i=0;num[i];i++)outb(0xe9,(u8)num[i]);outb(0xe9,'\n');
#endif
}
static void web_tab_clear(u32 slot){
    k_explicit_bzero(&web_pages[slot],sizeof web_pages[slot]);
    falco_image_select(slot);falco_image_reset();
}
void falco_tabs_clear(void){
#ifdef FALCON_QUICKJS_WORKER
    fmw_quickjs_clear_media();
#endif
    k_explicit_bzero(web_pages,sizeof web_pages);
    k_explicit_bzero(browser_result,sizeof browser_result);
    k_explicit_bzero(browser_request,sizeof browser_request);
    k_explicit_bzero(browser_media_pending,sizeof browser_media_pending);
    falco_image_clear_all();
    for(u32 i=0;i<WEB_TABS;i++)web_order[i]=(u8)i;
    web_tab_count=1;web_tab=0;web_ui_pending=0;
    web_downloads=false;browser_download_requested=false;browser_media_requested=0;
}
static void web_tab_action(i32 action){
    if(browser_busy)return;
    if(action==100){
        if(web_tab_count>=WEB_TABS){k_strcpy(browser_status,"Four-tab memory limit reached");return;}
        bool used[WEB_TABS]={0};for(i32 i=0;i<web_tab_count;i++)used[web_order[i]]=true;
        u32 slot=0;while(slot<WEB_TABS&&used[slot])slot++;
        if(slot==WEB_TABS)return;
        web_tab_clear(slot);web_order[web_tab_count]=(u8)slot;web_tab=web_tab_count++;web_tab_activate();return;
    }
    if(action==101){
        web_tab_clear(web_order[web_tab]);
        if(web_tab_count>1){for(i32 j=web_tab;j+1<web_tab_count;j++)web_order[j]=web_order[j+1];
            web_tab_count--;if(web_tab>=web_tab_count)web_tab=web_tab_count-1;}
        web_tab_activate();return;
    }
    if(action>=1&&action<=web_tab_count&&action!=web_tab+1){web_tab=action-1;web_tab_activate();}
}
static void browser_open_vault(void){
    char host[201],path[FH_PATH];
    if(browser_loaded&&browser_tls_verified&&!browser_host_gateway&&fh_split(browser_base,host,path))fpassword_site(host);
    else fpassword_site(0);
    apps_open(22);
}
/* Explicit Ctrl+C on a verified Publish result page copies exactly one
 * displayed one-time code, never arbitrary HTML, cookies or form secrets. */
static void browser_copy_review_code(void){
    char host[201],path[FH_PATH];
    if(!browser_loaded||browser_busy||!browser_tls_verified||browser_host_gateway||
       !browser_miniweb||!fh_split(browser_base,host,path)||
       k_strcmp(host,"publish.falconos.tech")||k_strcmp(path,"/code"))return;
    const char *code=0;
    for(u32 i=0;i<browser_dom.count;i++){
        fmw_node_t *n=&browser_dom.nodes[i];
        if(!k_strcmp(n->tag,"pre")&&browser_boxes[i].valid&&falcon_review_token_valid(n->text)){
            if(code)return;code=n->text;
        }
    }
    if(code&&fc_clip_set(&os_clip,code,k_strlen(code),1))
        k_strcpy(browser_status,"Review code copied. Codedium F10, Ctrl+V.");
}
static void chrome_input_key(i32 key){
    if(kbd_mod_state()&KMOD_CTRL){
        if(!web_downloads&&browser_address_focus&&clip_field(browser_address,&browser_address_len,sizeof browser_address,key,false)){
            if(key=='v'||key=='V'||key=='x'||key=='X')browser_tls_verified=false;
            return;
        }
        if(!web_downloads&&!browser_address_focus&&(key=='c'||key=='C')){
            browser_copy_review_code();return;
        }
#if defined(FALCON_IMAGE_WORKER) && defined(FALCON_QUICKJS_WORKER)
        if(key=='m'||key=='M'){(void)media_open_web_staged();return;}
#endif
        if(key=='t'||key=='T'){web_tab_action(100);return;}
        if(key=='w'||key=='W'){web_tab_action(101);return;}
        if(key>='1'&&key<='4'){web_tab_action(key-'1'+1);return;}
        if(key==KEY_TAB){web_tab_action((web_tab+1)%web_tab_count+1);return;}
    }
    if(kbd_mod_state()&(1u<<1)){
        if(key=='j'||key=='J'){web_downloads=!web_downloads;web_dl_cursor=web_dl_scroll=0;return;}
        if(key=='p'||key=='P'){browser_open_vault();return;}
        if(key=='s'||key=='S'){if(!web_downloads){browser_request[0]=0;browser_download_requested=true;browser_load();}return;}
    }
    if(web_downloads){
        if(key==KEY_ESC||key==KEY_F9){web_downloads=false;return;}
        if(key==KEY_ENTER||key==KEY_F6){
            char path[SHFS_PATH];u32 size;const char*where;
            if(!web_download_list(web_dl_cursor,path,&size,&where))return;
            if(key==KEY_F6){k_strcpy(browser_status,lfs_exists(path)&&lfs_verify(path)?"Disk payload SHA-256 verified":"No verified LFS payload");return;}
            files_scope=3;files_root[0]=0;files_scroll=0;files_search_mode=false;files_filter_len=0;files_filter[0]=0;
            k_strcpy(files_selected,path);
            if(media_is_file(path)){(void)media_open_path(path,false);return;}
            files_prepare_pkg(path);apps_open(1);return;
        }
        i32 count=web_download_list(-1,0,0,0);
        if(key==KEY_UP&&web_dl_cursor>0)web_dl_cursor--;
        if(key==KEY_DOWN&&web_dl_cursor+1<count)web_dl_cursor++;
        return;
    }
    if(key==KEY_F9){web_downloads=true;web_dl_cursor=web_dl_scroll=0;return;}
    if(key==KEY_F10){web_step(1);return;}
    if((kbd_mod_state() & (1u<<1)) && (key=='l'||key=='L')) {
        browser_address_focus=true;return;
    }
    if((kbd_mod_state() & (1u<<1)) && (key=='r'||key=='R')) {
        browser_load();return;
    }
    if(key==KEY_ESC){browser_address_focus=false;return;}
    if(key==KEY_F8){
        /* Convenient offline CSS+JS self-test independent of TR-Q/US key
         * mapping for ':' and '.' when navigating the Browser address. */
        k_strcpy(browser_address,"falco.demo");
        browser_address_len=k_strlen(browser_address);
        browser_load();browser_address_focus=false;
        return;
    }
    if(key==KEY_F4){
        browser_tls_verified=false;
        browser_address[0]=0;
        browser_address_len=0;
        browser_address_focus=true;
        k_strcpy(browser_status,"Address cleared. Type https://... and press Enter.");
        return;
    }
    if(key==KEY_F6){
        if(native_net_is_wifi()){browser_host_gateway=false;return;}
        browser_host_gateway=!browser_host_gateway;
        browser_loaded=false;browser_tls_verified=false;browser_result[0]=0;
        k_strcpy(browser_status,browser_host_gateway?
            "HOST HTTPS enabled (no guest TLS). Start host gateway first.":
            "NATIVE HTTPS mode - BearSSL checks CA and hostname.");
        return;
    }
    if(key==KEY_UP){if(browser_scroll>0)browser_scroll--;return;}
    if(key==KEY_DOWN){if(!browser_miniweb||browser_scroll*26<browser_doc_height-browser_view_height)browser_scroll++;if(browser_scroll>10000)browser_scroll=10000;return;}
    if(key==KEY_TAB){browser_address_focus=!browser_address_focus;return;}
    if(key==KEY_F5){if(browser_base[0]&&!browser_address_focus)k_strcpy(browser_request,browser_base);else browser_request[0]=0;browser_load();browser_request[0]=0;return;}
    if(key==KEY_F7){browser_request[0]=0;browser_download_requested=true;browser_load();return;}
    if(key==KEY_ENTER){browser_request[0]=0;browser_load();browser_address_focus=false;return;}
    if(!browser_address_focus)return;
    if(key==KEY_BACKSPACE){
        browser_tls_verified=false;
        sh_buf_pop_utf8(browser_address,&browser_address_len);return;
    }
    if((u32)browser_address_len>=sizeof browser_address-4u)return;
    browser_tls_verified=false;
    (void)sh_buf_append_key(browser_address,&browser_address_len,
                            sizeof browser_address,key);
}
/* FalconOS-owned CSS box layout with constrained JS button actions.
 * Rendering is in C, in the guest framebuffer; no browser host pixels.
 * Only supported DOM nodes and declarations from falco_miniweb.c.
 * Element bounds remain clipped to the actual browser content area. */
static bool browser_follow_link(const char*href){
    if(!href||!href[0])return false;
    if(href[0]=='#'){for(u32 i=0;i<browser_dom.count;i++)if(k_strcmp(browser_dom.nodes[i].id,href+1)==0&&browser_boxes[i].valid){browser_scroll=browser_boxes[i].y/26;return true;}return false;}
    char next[FH_URL];if(!fh_resolve(browser_base[0]?browser_base:browser_address,href,next,sizeof next))return false;
    k_strcpy(browser_request,next);if(k_strlen(next)<sizeof browser_address)k_strcpy(browser_address,next);else k_strcpy(browser_address,"https://...");
    browser_address_len=k_strlen(browser_address);browser_address_focus=false;browser_load();browser_request[0]=0;return true;
}
static u32 web_blend(u32 fg,u32 bg,u8 a){
    u32 r=(((fg>>16)&255u)*a+((bg>>16)&255u)*(255u-a))/255u;
    u32 g=(((fg>>8)&255u)*a+((bg>>8)&255u)*(255u-a))/255u;
    u32 b=((fg&255u)*a+(bg&255u)*(255u-a))/255u;
    return (r<<16)|(g<<8)|b;
}
static i32 browser_miniweb_layout(i32 x,i32 y,i32 w,i32 h,bool paint){
    if(w<1||h<1)return 0;
    if(browser_layout_width!=w||browser_layout_height!=h){browser_doc_height=fmw_layout_viewport(&browser_dom,w,h,browser_boxes);fmw_paint_order(&browser_dom,browser_paint_order);browser_layout_width=w;browser_layout_height=h;}
    browser_view_height=h;
    i32 maxscroll=(browser_doc_height>h?(browser_doc_height-h+25)/26:0);
    if(browser_scroll>maxscroll)browser_scroll=maxscroll;
    i32 top=y-browser_scroll*26,mx,my;bool held;mouse_get(&mx,&my,&held);
    u32 elapsed=pit_ms()-browser_started,bg=browser_dom.page_bg;
    if(bg==0xffffffffu)bg=0xffffffu;
    if(!paint)return browser_doc_height;
    if(browser_dom.root.gradient){for(i32 row=0;row<h;row++)gfx_rect(x,y+row,w,1,fmw_bg_color(bg,browser_dom.root.bg_end,(u32)row,(u32)h));}else gfx_rect(x,y,w,h,bg);
    /* Paint positioned sibling layers and their descendants in stable
     * stacking order. The same order is reversed for hit testing. */
#ifdef FALCON_QEMU_BROWSER_TEST
    if(browser_pixel_scroll!=browser_scroll){browser_pixel_scroll=browser_scroll;browser_pixel_mask=0;}
    i32 first_heading=-1,section=-1,first_p=-1,first_link=-1;
    for(u32 j=0;j<browser_dom.count;j++)if(browser_boxes[j].valid&&!k_strcmp(browser_dom.nodes[j].tag,"h1")){
        first_heading=(i32)j;
        for(i32 p=browser_dom.nodes[j].parent;p>=0;p=browser_dom.nodes[p].parent)
            if(!k_strcmp(browser_dom.nodes[p].tag,"section")||!k_strcmp(browser_dom.nodes[p].tag,"article")){section=p;break;}
        break;
    }
    if(first_heading>=0)for(u32 j=(u32)first_heading+1;j<browser_dom.count;j++){
        if(!browser_boxes[j].valid)continue;
        if(section>=0){bool inside=false;for(i32 p=(i32)j;p>=0;p=browser_dom.nodes[p].parent)if(p==section){inside=true;break;}if(!inside)continue;}
        if(first_p<0&&!k_strcmp(browser_dom.nodes[j].tag,"p"))first_p=(i32)j;
        if(first_link<0&&browser_dom.nodes[j].href[0]&&!k_strcmp(browser_dom.nodes[j].tag,"a"))first_link=(i32)j;
        if(first_p>=0&&first_link>=0)break;
    }
#endif
    for(u32 order=0;order<browser_dom.count;order++){
        u32 i=browser_paint_order[order];fmw_node_t*n=&browser_dom.nodes[i];fmw_box_t*b=&browser_boxes[i];if(!b->valid)continue;
        fmw_visual_t v=fmw_visual(&browser_dom,i,elapsed);
        for(i32 parent=n->parent;parent>=0;parent=browser_dom.nodes[parent].parent){
            fmw_visual_t pv=fmw_visual(&browser_dom,(u32)parent,elapsed);v.dx+=pv.dx;v.dy+=pv.dy;v.opacity=(u8)((u32)v.opacity*pv.opacity/255u);
        }
        bool fixed=false;for(i32 p=(i32)i;p>=0;p=browser_dom.nodes[p].parent)if(browser_dom.nodes[p].pos==FMW_FIXED){fixed=true;break;}
        i32 origin_y=fixed?y:top;
        i32 bx=x+b->x+v.dx,by=origin_y+b->y+v.dy,l=bx<x?x:bx,t=by<y?y:by;
        i32 right=bx+b->w>x+w?x+w:bx+b->w,bottom=by+b->h>y+h?y+h:by+b->h;
        for(i32 p=n->parent;p>=0;p=browser_dom.nodes[p].parent)if(browser_dom.nodes[p].clip&&browser_boxes[p].valid){
            fmw_box_t*pb=&browser_boxes[p];i32 px=x+pb->x,py=origin_y+pb->y;
            for(i32 j=p;j>=0;j=browser_dom.nodes[j].parent){fmw_visual_t pv=fmw_visual(&browser_dom,(u32)j,elapsed);px+=pv.dx;py+=pv.dy;}
            if(l<px)l=px;if(t<py)t=py;if(right>px+pb->w)right=px+pb->w;if(bottom>py+pb->h)bottom=py+pb->h;
        }
        if(right<=l||bottom<=t||!v.opacity)continue;
        if(v.bg!=0xffffffffu){
            i32 edge=b->w<b->h?b->w:b->h;
            i32 radius=n->radius_pct?edge*n->radius/100:n->radius;if(radius>edge/2)radius=edge/2;
            if(n->gradient||radius){
                for(i32 row=t;row<bottom;row++){
                    i32 inset=fmw_corner_inset(row-by,b->h,radius),left=bx+inset,rr=bx+b->w-inset;
                    if(left<l)left=l;if(rr>right)rr=right;
                    u32 c=n->gradient?fmw_bg_color(v.bg,n->bg_end,(u32)(row-by),(u32)b->h):v.bg;
                    u32 a0=n->bg_alpha,a1=n->bg_end_alpha;u32 den=b->h>1?(u32)b->h-1u:1u,frac=(u32)(row-by);if(frac>den)frac=den;
                    u8 opacity=(u8)((u32)v.opacity*(a0*(den-frac)+a1*frac)/den/255u);
                    if(rr>left&&opacity)gfx_rect_a(left,row,rr-left,1,c,opacity);
                }
            }else gfx_rect_a(l,t,right-l,bottom-t,v.bg,(u8)((u32)v.opacity*n->bg_alpha/255u));
        }
        const web_frame_preview*frame=browser_frame_at(i);
        if(frame){
            gfx_rect_a(l,t,right-l,bottom-t,0xf5f7fau,v.opacity);
            i32 tx=bx+8,ty=by+8,inside=b->w-16;
            if(inside>10){
                gfx_web_text(tx,ty,"Read-only frame",13,0x315a91u,false,l,t,right,bottom);
                gfx_web_text(tx,ty+18,frame->host,12,0x315a91u,false,l,t,right,bottom);
                char line[224];u32 at=0;
                for(i32 row=0;ty+38+row*18<bottom&&fmw_text_line_px(frame->text,at,inside,14,line,sizeof line,&at);row++)
                    gfx_web_text(tx,ty+38+row*18,line,14,0x243346u,false,l,t,right,bottom);
            }
            continue;
        }
        if(n->svg_count&&n->svg_width&&n->svg_height){
            i32 iw=b->w-n->pad[1]-n->pad[3],ih=b->h-n->pad[0]-n->pad[2];
            /* Bounded vector rendering: cap the raster work, preserve
             * aspect ratio, clip to the actual document viewport. */
            if(iw>192)iw=192;if(ih>192)ih=192;
            if(iw>0&&ih>0){
                i32 ox=bx+n->pad[3],oy=by+n->pad[0];
                i32 real_w=iw,real_h=iw*(i32)n->svg_height/n->svg_width;
                if(real_h>ih){real_h=ih;real_w=ih*(i32)n->svg_width/n->svg_height;}
                if(real_w<1)real_w=1;if(real_h<1)real_h=1;
                ox+=(iw-real_w)/2;oy+=(ih-real_h)/2;
                for(u32 z=0;z<n->svg_count;z++){
                    fmw_svg_path_t*shape=&n->svg[z];u32 opacity=(u32)v.opacity*shape->opacity/255u;
                    for(i32 yy=0;yy<real_h;yy++){if(oy+yy<t||oy+yy>=bottom)continue;
                        for(i32 xx=0;xx<real_w;xx++){if(ox+xx<l||ox+xx>=right)continue;
                            u32 hits=0;
                            for(i32 sy=0;sy<2;sy++)for(i32 sx=0;sx<2;sx++){
                                i32 px=n->svg_x+(i32)((i64)(xx*4+sx*2+1)*n->svg_width/(real_w*4));
                                i32 py=n->svg_y+(i32)((i64)(yy*4+sy*2+1)*n->svg_height/(real_h*4));
                                if(fmw_svg_contains(shape,px,py))hits++;
                            }
                            if(hits)gfx_pixel_a(ox+xx,oy+yy,shape->color,(u8)(opacity*hits/4u));
                        }
                    }
                }
            }continue;
        }
        if(n->image_slot>=0&&n->image_width&&n->image_height){
            i32 iw=b->w-n->pad[1]-n->pad[3];if(!n->width&&iw>n->image_width)iw=n->image_width;
            i32 ih=b->h-n->pad[0]-n->pad[2];
            falco_image_paint(n->image_slot,bx+n->pad[3],by+n->pad[0],iw,ih,l,t,right,bottom,v.opacity);continue;
        }
        if(n->button&&n->bg==0xE2EDFFu&&n->bg_alpha==255&&bx>=x&&by>=y&&right==bx+b->w&&bottom==by+b->h)gfx_round_outline(bx,by,b->w,b->h,6,0x839ABDu);
        i32 step=n->font_px*(i32)n->line_height_pct/100;if(step<8)step=8;
        u32 at=0;char line[224];
        for(i32 row=0;row<b->text_rows&&fmw_text_line_px(n->text,at,b->text_cols,n->font_px,line,sizeof line,&at);row++){
            i32 ty=origin_y+b->text_y+v.dy+row*step;if(ty>=y+h||ty+step<y)continue;
            ty+=(step-(i32)n->font_px)/2;
            i32 tw=gfx_web_text_width(line,n->font_px),tx=bx+n->pad[3];
            if(n->align==1)tx+=(b->text_cols-tw)/2;else if(n->align==2)tx+=b->text_cols-tw;
            u32 backdrop=bg;
            for(i32 p=(i32)i;p>=0;p=browser_dom.nodes[p].parent){if(browser_dom.nodes[p].bg!=0xffffffffu){backdrop=browser_dom.nodes[p].bg;break;}}
            if(v.fg==0xffffffffu&&!n->stroke)continue; /* transparent text */
            u32 fg=web_blend(n->stroke?n->stroke_color:v.fg,backdrop,v.opacity);
            gfx_web_text(tx,ty,line,n->font_px,fg,n->stroke!=0,l,t,right,bottom);
#ifdef FALCON_QEMU_BROWSER_TEST
            /* Log only an actual, clipped, non-outline heading paint run.
             * The VM test inspects these real framebuffer pixels afterward. */
            if(!n->stroke&&tw>0&&v.opacity>=180){
                u8 kind=0;
                for(i32 p=(i32)i;p>=0;p=browser_dom.nodes[p].parent){
                    if(p==first_heading&&n->font_px>=40){kind=1;break;}
                    if(p==first_p){kind=2;break;}
                    if(p==first_link){kind=4;break;}
                }
                i32 x1=tx>l?tx:l,y1=ty>t?ty:t,x2=tx+tw<right?tx+tw:right,y2=ty+n->font_px*3/2<bottom?ty+n->font_px*3/2:bottom;
                if(kind&&!(browser_pixel_mask&kind)&&x2-x1>=30&&y2-y1>=n->font_px/2){
                    const char*tag=kind==1?"\nFALCO:HEADING-PAINT ":kind==2?"\nFALCO:PARAGRAPH-PAINT ":"\nFALCO:LINK-PAINT ";
                    while(*tag)outb(0xe9,(u8)*tag++);
                    u32 vals[]={(u32)x1,(u32)y1,(u32)x2,(u32)y2,fg,(u32)x,(u32)y,(u32)w,(u32)h};
                    for(u32 k=0;k<9;k++){char num[16];k_itoa(vals[k],num,10);for(u32 j=0;num[j];j++)outb(0xe9,(u8)num[j]);outb(0xe9,k==8?'\n':' ');}
                    browser_pixel_mask|=kind;
                }
            }
#endif
        }
    }
#ifdef FALCON_QEMU_BROWSER_TEST
    /* Navigation counters are emitted before painting. A separate frame
     * marker is emitted only after the actual new document's draw pass. */
    if(browser_loaded&&!browser_busy&&!browser_cancelled&&!(browser_pixel_mask&8u)){
        char host[201],path[FH_PATH];
        if(fh_split(browser_base,host,path)&&!k_strcmp(host,"github.com")){
            const char*tag="\nFALCO:GITHUB-FRAME rules=";while(*tag)outb(0xe9,(u8)*tag++);
            char num[16];k_itoa((i32)browser_dom.css_rules,num,10);for(u32 k=0;num[k];k++)outb(0xe9,(u8)num[k]);
            tag=" scroll=";while(*tag)outb(0xe9,(u8)*tag++);
            k_itoa(browser_scroll,num,10);for(u32 k=0;num[k];k++)outb(0xe9,(u8)num[k]);
            outb(0xe9,'\n');browser_pixel_mask|=8u;
        }
    }
#endif
    if(wm_click_enabled()&&mx>=x&&mx<x+w&&my>=y&&my<y+h)for(i32 order=(i32)browser_dom.count-1;order>=0;order--){
        i32 i=browser_paint_order[order];fmw_node_t*n=&browser_dom.nodes[i];fmw_box_t*b=&browser_boxes[i];if(!b->valid||n->ignore_pointer||browser_frame_at((u32)i)||(!n->href[0]&&!n->button&&!n->onclick[0]&&!n->listener[0]))continue;
        fmw_visual_t v=fmw_visual(&browser_dom,(u32)i,elapsed);
        for(i32 parent=n->parent;parent>=0;parent=browser_dom.nodes[parent].parent){fmw_visual_t pv=fmw_visual(&browser_dom,(u32)parent,elapsed);v.dx+=pv.dx;v.dy+=pv.dy;v.opacity=(u8)((u32)v.opacity*pv.opacity/255u);}
        bool fixed=false,clipped=false;
        for(i32 p=i;p>=0;p=browser_dom.nodes[p].parent){if(browser_dom.nodes[p].pos==FMW_FIXED)fixed=true;if(browser_dom.nodes[p].ignore_pointer)clipped=true;}
        i32 origin_y=fixed?y:top;
        for(i32 p=n->parent;p>=0;p=browser_dom.nodes[p].parent)if(browser_dom.nodes[p].clip&&browser_boxes[p].valid){fmw_box_t*pb=&browser_boxes[p];if(mx<x+pb->x||mx>=x+pb->x+pb->w||my<origin_y+pb->y||my>=origin_y+pb->y+pb->h)clipped=true;}
        i32 bx=x+b->x+v.dx,by=origin_y+b->y+v.dy;
        if(clipped||!v.opacity||mx<bx||mx>=bx+b->w||my<by||my>=by+b->h)continue;
        (void)mouse_consume_click();
        if(n->button||n->onclick[0]||n->listener[0])browser_layout_width=-1;
        if((n->button||n->onclick[0]||n->listener[0])&&falco_miniweb_action(&browser_dom,(u32)i)){
            browser_layout_width=-1;
#ifdef FALCON_QEMU_UI_GALLERY
            outb(0xE9,'j');outb(0xE9,'Y');
#endif
        }else if(n->href[0]&&(!k_strcmp(n->tag,"video")||!k_strcmp(n->tag,"audio"))){
            char url[FH_URL];
            if(fh_resolve(browser_base,n->href,url,sizeof url)){
                k_strcpy(browser_media_pending,url);
                browser_media_pending_kind=!k_strcmp(n->tag,"video")?FH_MEDIA_VIDEO_AUTO:FH_MEDIA_AUDIO_AUTO;
                web_ui_pending=115;
            }else k_strcpy(browser_status,"Only a valid HTTPS media link is supported");
        }else if(n->href[0]&&!browser_follow_link(n->href))k_strcpy(browser_status,"Unsupported or unsafe link");
        break;
    }
    return browser_doc_height;
}
static void render_web_downloads(i32 x,i32 y,i32 w,i32 h){
    if(w<220||h<120)return;falco_theme_t st=falco_theme_current();
    gfx_rect(x,y,w,h,st.surface_alt);
    gfx_round_rect(x+12,y+12,w-24,72,15,st.surface);
    gfx_text_lg(x+30,y+24,T("Downloads","Indirilenler"),st.text);
    i32 mx,my;bool held;mouse_get(&mx,&my,&held);(void)held;
    i32 back=x+w-108;aero_chip(back,y+28,82,32,T("Back","Geri"),false);
    if(wm_click_enabled()&&mx>=back&&mx<back+82&&my>=y+28&&my<y+60){(void)mouse_consume_click();web_downloads=false;return;}
    gfx_text(x+30,y+57,"Ctrl+J | Enter: Open / Setup | F6: Verify",st.muted);
    i32 rows=(h-142)/53;if(rows<1)rows=1;i32 count=web_download_list(-1,0,0,0);
    if(web_dl_cursor>=count)web_dl_cursor=count?count-1:0;if(web_dl_cursor<web_dl_scroll)web_dl_scroll=web_dl_cursor;
    if(web_dl_cursor>=web_dl_scroll+rows)web_dl_scroll=web_dl_cursor-rows+1;
    for(i32 k=0;k<rows&&web_dl_scroll+k<count;k++){
        char path[SHFS_PATH],num[20],meta[60];u32 size;const char*where;web_download_list(web_dl_scroll+k,path,&size,&where);
        const char*name=path;for(const char*p=path;*p;p++)if(*p=='/')name=p+1;
        i32 yy=y+94+53*k;bool current=web_dl_scroll+k==web_dl_cursor;
        gfx_round_rect(x+14,yy,w-28,47,12,current?PAL_ACCENT_DIM:st.surface);
        gfx_round_outline(x+14,yy,w-28,47,12,current?st.accent:st.hairline);
        gfx_round_rect(x+24,yy+7,32,33,8,download_is_fapp_url(path)?0x167D61u:st.chrome);
        gfx_text_centered(x+40,yy+16,download_is_fapp_url(path)?"A":"D",download_is_fapp_url(path)?0xffffffu:st.text);
        gfx_web_text(x+68,yy+6,name,16,st.text,false,x+68,yy,x+w-108,yy+24);
        files_size(size,num);k_strcpy(meta,num);k_strcat(meta,"  |  ");k_strcat(meta,where);
        gfx_web_text(x+68,yy+27,meta,13,st.muted,false,x+68,yy+23,x+w-108,yy+45);
        aero_chip(x+w-92,yy+8,66,30,T("Open","Ac"),current);
        if(wm_click_enabled()&&mx>=x+14&&mx<x+w-14&&my>=yy&&my<yy+47){
            bool same=current;web_dl_cursor=web_dl_scroll+k;(void)mouse_consume_click();
            if(mx>=x+w-92||(same&&mouse_consume_double())){chrome_input_key(KEY_ENTER);return;}
        }
    }
    if(!count)gfx_text(x+30,y+112,T("No downloaded files","Indirilen dosya yok"),st.muted);
    gfx_web_text(x+20,y+h-37,browser_status,14,st.muted,false,x+20,y+h-37,x+w-20,y+h-16);
    gfx_text(x+20,y+h-18,"FalconFS: persistent | RAM: temporary",st.muted);
}
static void falco_toolbar_text(i32 x,i32 y,i32 w,const char*label,u32 color){
    if(w<1||!label)return;
    gfx_web_text(x,y,label,16,color,false,x,y,x+w,y+24);
}
static void falco_nav_icon(i32 x,i32 y,i32 dir,u32 color){
    i32 cx=x+16,cy=y+16;
    gfx_line(cx-7,cy,cx+7,cy,color);
    gfx_line(cx+dir*7,cy,cx,cy-6,color);
    gfx_line(cx+dir*7,cy,cx,cy+6,color);
}
static void render_browser(i32 wx,i32 wy,i32 ww,i32 wh,u32 frame){
    (void)frame;
    if(web_downloads){render_web_downloads(wx+8,wy+8,ww-16,wh-16);return;}
    i32 margin=14,bar=wy+48;
    i32 mx,my;bool held;mouse_get(&mx,&my,&held);(void)held;
    const falco_theme_t style=falco_theme_current();
    i32 tabw=(ww-120)/web_tab_count;if(tabw>220)tabw=220;if(tabw<72)tabw=72;
    i32 tabx=wx+margin;
    gfx_rect(wx,wy,ww,42,style.chrome);
    for(i32 j=0;j<web_tab_count;j++){
        i32 x=tabx+j*(tabw+4);
        bool current=j==web_tab,hover=mx>=x&&mx<x+tabw&&my>=wy+5&&my<wy+39;
        gfx_round_rect(x,wy+5,tabw,36,10,current?style.surface: hover?style.tab_hover:style.tab_inactive);
        gfx_circle(x+13,wy+23,4,current?style.accent:style.muted);
        falco_tab_state*tp=tab_state(web_order[j]);
        const char*title=tp->loaded&&tp->miniweb&&tp->dom.title[0]?tp->dom.title:tp->address[0]?tp->address:"New tab";
        falco_toolbar_text(x+24,wy+12,tabw-52,title,style.text);
        if(current){gfx_line(x+tabw-19,wy+19,x+tabw-11,wy+27,style.muted);gfx_line(x+tabw-11,wy+19,x+tabw-19,wy+27,style.muted);}
        if(hover&&wm_click_enabled()){(void)mouse_consume_click();web_ui_pending=current&&mx>=x+tabw-28?101:j+1;return;}
    }
    i32 plus=tabx+web_tab_count*(tabw+4);
    if(plus+30<wx+ww-6){gfx_round_rect(plus,wy+6,30,30,9,style.tab_inactive);
        gfx_line(plus+9,wy+21,plus+21,wy+21,style.text);gfx_line(plus+15,wy+15,plus+15,wy+27,style.text);
        if(wm_click_enabled()&&mx>=plus&&mx<plus+30&&my>=wy+6&&my<wy+36){(void)mouse_consume_click();web_ui_pending=100;return;}}
    gfx_rect(wx,wy+42,ww,60,style.surface);
    i32 nav=wx+margin,button_y=bar+3;
    bool can_back=web_pos>0||active_app==13,can_forward=web_pos>=0&&web_pos+1<web_count;
    for(i32 j=0;j<3;j++){i32 x=nav+j*34;bool hover=mx>=x&&mx<x+30&&my>=button_y&&my<button_y+32;
        if(hover)gfx_round_rect(x,button_y,30,32,10,style.tab_inactive);
        if(hover&&wm_click_enabled()){(void)mouse_consume_click();web_ui_pending=110+j;return;}}
    falco_nav_icon(nav-1,button_y,-1,can_back?style.text:style.muted);
    falco_nav_icon(nav+33,button_y,1,can_forward?style.text:style.muted);
    gfx_circle_outline(nav+83,button_y+16,7,style.text);
    gfx_line(nav+89,button_y+9,nav+89,button_y+16,style.text);
    gfx_line(nav+89,button_y+16,nav+82,button_y+16,style.text);
    i32 sx=wx+margin,sw=ww-margin*2;
    i32 ax=nav+106,aw=wx+ww-margin-114-ax;
    if(aw>45){
      gfx_round_rect(ax,bar,aw,38,17,style.omnibox);
      gfx_round_outline(ax,bar,aw,38,17,browser_address_focus?style.accent:style.hairline);
      gfx_circle(ax+15,bar+19,5,browser_loaded&&browser_tls_verified&&!browser_host_gateway?style.secure:style.muted);
      const char*address=browser_address; i32 room=aw-40;
      if(browser_address_focus)while(*address&&gfx_web_text_width(address,16)>room){address++;while(((u8)*address&0xc0u)==0x80u)address++;}
      falco_toolbar_text(ax+27,bar+9,room,address[0]?address:"Search or enter HTTPS address",address[0]?style.text:style.muted);
      if(browser_address_focus&&(frame/30u)%2u==0&&room>0){i32 adv=gfx_web_text_width(address,16);if(adv<room)gfx_rect(ax+27+adv,bar+11,1,16,style.accent);}
      if(wm_click_enabled()&&mx>=ax&&mx<ax+aw&&my>=bar&&my<bar+38){(void)mouse_consume_click();browser_address_focus=true;return;}
    }
    i32 dl=wx+ww-margin-108;
    const i32 action[3]={114,116,113};
    for(i32 j=0;j<3;j++){i32 x=dl+j*36;bool hot=mx>=x&&mx<x+32&&my>=bar+3&&my<bar+35;
        if(hot)gfx_round_rect(x,bar+3,32,32,10,style.tab_hover);
        if(hot&&wm_click_enabled()){(void)mouse_consume_click();web_ui_pending=action[j];return;}}
    gfx_line(dl+16,bar+10,dl+16,bar+24,style.text);gfx_line(dl+11,bar+19,dl+16,bar+24,style.text);gfx_line(dl+21,bar+19,dl+16,bar+24,style.text);
    gfx_line(dl+9,bar+28,dl+23,bar+28,style.text);
    gfx_circle_outline(dl+48,bar+15,5,style.text);gfx_line(dl+52,bar+19,dl+61,bar+28,style.text);gfx_line(dl+58,bar+25,dl+62,bar+21,style.text);
    gfx_round_outline(dl+81,bar+10,16,19,3,style.text);gfx_line(dl+84,bar+22,dl+94,bar+22,style.text);gfx_line(dl+84,bar+15,dl+94,bar+15,style.text);
    gfx_rect(wx,wy+102,ww,34,style.chrome);
    falco_toolbar_text(wx+margin,wy+106,sw,browser_status,browser_loaded?style.secure:style.muted);
    i32 py=wy+146;
    i32 height=wh-184;
    if(height<70)height=70;
    gfx_round_rect(sx,py,sw,height,12,style.surface);
    gfx_round_outline(sx,py,sw,height,12,style.hairline);
    if(!browser_loaded){
        i32 cx=sx+sw/2,cy=py+height/3;
        gfx_text_lg_centered(cx,cy,"Falco",style.text);
        if(sw>180&&height>160){
            i32 nw=sw-90;if(nw>560)nw=560;
            gfx_round_rect(cx-nw/2,cy+49,nw,48,24,style.omnibox);
            gfx_round_outline(cx-nw/2,cy+49,nw,48,24,style.hairline);
            gfx_text_centered(cx,cy+66,T("Search the web or type an HTTPS address","Web'de ara veya HTTPS adresi yaz"),style.muted);
            if(wm_click_enabled()&&mx>=cx-nw/2&&mx<cx+nw/2&&my>=cy+49&&my<cy+97){(void)mouse_consume_click();chrome_focus_url();return;}
            if(height>245){gfx_text_centered(cx,cy+117,"Ctrl+J Downloads     Ctrl+P Fpassword",style.muted);}
        }
    }else if(browser_miniweb){
        browser_miniweb_layout(sx+1,py+1,sw-2,height-2,true);
    }else{
        i32 chars=(sw-40)/8;
        if(chars<15)chars=15;
        if(chars>120)chars=120;
        i32 rows=(height-24)/19;
        if(rows>60)rows=60;
        char line[128];
        const char *p=browser_text;
        i32 line_no=0,row=0,col=0;
        for(i32 i=0;p[i]&&row<rows;i++){
            char c=p[i];
            if(c=='\n'||col>=chars){
                line[col]=0;
                if(line_no>=browser_scroll){
                    gfx_text(sx+18,py+14+row*19,line,
                             line[0]=='#'?PAL_ACCENT:PAL_TEXT);
                    row++;
                }
                col=0;line_no++;
                if(c=='\n')continue;
            }
            if(col<126)line[col++]=c;
        }
        if(row<rows&&col&&line_no>=browser_scroll){
            line[col]=0;gfx_text(sx+18,py+14+row*19,line,
                                 line[0]=='#'?PAL_ACCENT:PAL_TEXT);
        }
    }
    gfx_text(wx+margin,wy+wh-26,
        "Ctrl+T Tab | Ctrl+J Downloads | Ctrl+P Vault | Ctrl+S Save | Ctrl+M Media",
        PAL_TEXT_FAINT);
}

/* Native file-backed media. No simulated playback or executable codecs. */
static char media_video_path[SHFS_PATH],media_audio_path[SHFS_PATH];
static fvid_info media_video;static fwav_info media_audio;
static u8 media_frame[FAVC_MAX_PIXELS*2u],media_samples[FAVC_INPUT],media_header[4096];
static u32 media_frame_id=0xffffffffu,media_epoch,media_pause,media_audio_pos;
static bool media_video_play,media_background,media_audio_play,media_audio_wait,media_mp3,mp3_decoded,media_mp4,media_loop;
static char media_photo_path[SHFS_PATH];
static u32 media_photo_w,media_photo_h,media_photo_zoom;
#ifdef FALCON_IMAGE_WORKER
static u8 media_photo_input[FI_INPUT_MAX];
static u32 media_photo_pixels[FI_PIXELS];
#endif
#ifdef FALCON_QEMU_BROWSER_TEST
static u32 media_report_frame=0xffffffffu;
#endif
#ifdef FALCON_IMAGE_WORKER
static fmp4_movie mp4_movie;
/* Cached decoded frames, never executable data; bounded to 8 MiB. */
static u8 media_batch[FAVC_BATCH_BYTES];
static u32 media_batch_first,media_batch_count;
static fms_source mux_v,mux_a;
static union {u8 file[FMS_MAX_BYTES];struct {u8 v[FMS_SEPARATE_BYTES],a[FMS_SEPARATE_BYTES];} tracks;} mux_storage;
#define mux_v_bytes (mux_storage.tracks.v)
#define mux_a_bytes (mux_storage.tracks.a)
static bool media_muxed,mux_wait,mux_seek_pending;
static u32 mux_next,mux_pending;
static u64 mux_anchor,mux_last,mux_seek_target;

#endif
#ifdef FALCON_IMAGE_WORKER
static fm3_request mp3_request;
static union {fm3_result mp3;faac_result aac;} compressed_audio;
#define mp3_result compressed_audio.mp3
#define aac_result compressed_audio.aac
static u32 aac_preroll;
static bool media_aac;
static u8 mp3_input[FM3_INPUT];
#endif
static i32 media_owner=-1;
static const char*media_message="Open photos, video or audio from Files";
static void media_stop_current(void);
static bool media_suffix(const char*p,const char*suf){
 if(!p||!suf)return false;i32 n=k_strlen(p),m=k_strlen(suf);if(n<m)return false;
 for(i32 i=0;i<m;i++){char a=p[n-m+i],b=suf[i];if(a>='A'&&a<='Z')a=(char)(a+32);if(b>='A'&&b<='Z')b=(char)(b+32);if(a!=b)return false;}return true;
}
static bool media_is_image(const char*p){return media_suffix(p,".png")||media_suffix(p,".jpg")||media_suffix(p,".jpeg")||media_suffix(p,".webp");}
static bool media_is_file(const char*p){return media_is_image(p)||media_suffix(p,".mp4")||media_suffix(p,".fvid")||media_suffix(p,".mp3")||media_suffix(p,".wav")||media_suffix(p,".aac");}
static bool media_length(const char*p,u32*n){
 if(!p||!n)return false;shfs_ent_t*f=shfs_lookup(p);if(f&&!f->is_dir&&f->len<SHFS_FBYTES){*n=f->len;return true;}
 if(web_media_size&&web_media_owner==SET.active_user&&!k_strcmp(p,web_media_path)){*n=web_media_size;return true;}
 for(u32 j=0;j<LFS_SLOTS;j++){char path[SHFS_PATH];u32 len;if(lfs_info(j,path,&len)&&!k_strcmp(path,p)){*n=len;return true;}}
 if(jfs_lookup_size(p,n))return *n<FH_RAW;
 for(u32 j=0;j<4;j++)if(web_ram[j].used&&!k_strcmp(web_ram[j].path,p)){*n=web_ram[j].size;return true;}
 return false;
}
static bool media_read(const char*p,u32 offset,u8*out,u32 n){
 if(!p||!out)return false;shfs_ent_t*f=shfs_lookup(p);if(f&&!f->is_dir&&f->len<SHFS_FBYTES){if(offset>f->len||n>f->len-offset)return false;k_memcpy(out,f->data+offset,n);return true;}
 if(web_media_size&&web_media_owner==SET.active_user&&!k_strcmp(p,web_media_path)){
  if(offset>web_media_size||n>web_media_size-offset)return false;
  k_memcpy(out,web_media+web_media_at+offset,n);return true;
 }
 if(lfs_exists(p))return lfs_read_at(p,offset,out,n)==(i32)n;
 u32 size;if(jfs_lookup_size(p,&size)&&size<sizeof app_download_http&&offset<=size&&n<=size-offset){
  if(jfs_read(p,(u8*)app_download_http,sizeof app_download_http)!=(i32)size)return false;
  k_memcpy(out,app_download_http+offset,n);return true;}
 for(u32 j=0;j<4;j++)if(web_ram[j].used&&!k_strcmp(web_ram[j].path,p)&&offset<=web_ram[j].size&&n<=web_ram[j].size-offset){k_memcpy(out,web_ram[j].data+offset,n);return true;}
 return false;
}
#ifdef FALCON_IMAGE_WORKER
static bool media_mp4_read(void*ctx,u32 at,u8*p,u32 n){return media_read((const char*)ctx,at,p,n);}
static bool media_cached_frame(u32 id,u32 w,u32 h){
 if(!media_batch_count||id<media_batch_first||id-media_batch_first>=media_batch_count)return false;
 u32 bytes=w*h*2u;k_memcpy(media_frame,media_batch+(id-media_batch_first)*bytes,bytes);return true;
}
static bool media_mp4_frame(const char*path,u32 id){
 if(id>=mp4_movie.count)return false;
 if(mp4_movie.codec==FMP4_AVC){
  if(media_cached_frame(id,mp4_movie.w,mp4_movie.h))return true;
  media_batch_count=0;
  u32 frames=favc_batch_limit(mp4_movie.w,mp4_movie.h);
  if(frames>mp4_movie.count-id)frames=mp4_movie.count-id;
  /* Decode adjacent pictures together; fall back to one frame if the
   * compressed GOP or decoder memory budget cannot admit the whole batch. */
  while(frames){
   u32 n=0,target=0;
   if(fmp4_avc_range(&mp4_movie,media_mp4_read,(void*)path,id,frames,media_samples,sizeof media_samples,&n,&target)){
    favc_request r={FAVC_MAGIC,n,target,mp4_movie.w,mp4_movie.h,frames};
    if(falco_avc_isolated(&r,media_samples,media_batch)){
     media_batch_first=id;media_batch_count=frames;
     return media_cached_frame(id,mp4_movie.w,mp4_movie.h);
    }
   }
   frames/=2u;
  }
  return false;
 }
 fmp4_sample sample=mp4_movie.sample[id];
 if(sample.bytes>sizeof media_samples||!media_read(path,sample.at,media_samples,sample.bytes))return false;
 return falco_jpeg565_isolated(media_samples,sample.bytes,media_frame,mp4_movie.w,mp4_movie.h);
}
#endif
#ifdef FALCON_IMAGE_WORKER
static bool mux_frame(u32 id){
 if(id>=mux_v.count)return false;
 if(media_cached_frame(id,mux_v.w,mux_v.h))return true;
 media_batch_count=0;u32 frames=favc_batch_limit(mux_v.w,mux_v.h);
 if(frames>mux_v.count-id)frames=mux_v.count-id;
 while(frames){
  u32 n,target;
  if(fms_video_range(&mux_v,id,frames,media_samples,sizeof media_samples,&n,&target)){
   favc_request r={FAVC_MAGIC,n,target,mux_v.w,mux_v.h,frames};
   if(falco_avc_isolated(&r,media_samples,media_batch)){
    media_batch_first=id;media_batch_count=frames;return media_cached_frame(id,mux_v.w,mux_v.h);
   }
  }
  frames/=2u;
 }
 return false;
}
static u64 mux_time(void){
 if(mux_wait){u32 n=audio_pcm_frames_played();if(n>mux_pending)n=mux_pending;
  u64 t=mux_anchor+(u64)n*1000000u/48000u;if(t>mux_last)mux_last=t;}
 return mux_last;
}
static bool mux_open(const char*p,u32 len){
 if(len>FMS_MAX_BYTES||audio_pcm_busy())return false;
 /* Local files are immutable during playback; both tracks may share
  * the same complete input, avoiding a second full-file copy. */
 fms_init(&mux_v,mux_storage.file,sizeof mux_storage.file,FMS_VIDEO);
 fms_init(&mux_a,mux_storage.file,sizeof mux_storage.file,FMS_AUDIO);
 if(!media_read(p,0,mux_storage.file,len)||!fms_open_file(&mux_v,len)||!fms_open_file(&mux_a,len))return false;
 u64 vt=fms_us(&mux_v,mux_v.samples[0].pts),at=fms_us(&mux_a,mux_a.samples[mux_a.first_playable].pts);
 if(vt>=fms_us(&mux_a,mux_a.end_ticks)||at>=fms_us(&mux_v,mux_v.end_ticks)||(vt>at?vt-at:at-vt)>250000u||!mux_frame(0))return false;
 media_muxed=true;mux_wait=false;mux_next=mux_a.first_playable;mux_pending=0;
 mux_anchor=mux_last=at;
 media_video=(fvid_info){mux_v.w,mux_v.h,0,mux_v.count,0};
 return true;
}
#ifdef FALCON_QUICKJS_WORKER
/* Explicit user gesture only. The sandbox exports bytes, never decoder
 * pointers or an instruction to autoplay. Parse both tracks in the
 * existing bounded native SourceBuffer parser before starting playback. */
static bool media_open_web_staged(void){
 const u8*v,*a;u32 vn,an;
 if(browser_busy||!browser_loaded||!browser_tls_verified||browser_host_gateway||
    !fmw_quickjs_media(browser_base,&v,&vn,&a,&an)){
    k_strcpy(browser_status,"No verified staged web media in this tab");return false;
 }
 if(audio_pcm_busy()){k_strcpy(browser_status,"Audio busy; try again after playback");return false;}
 media_stop_current();
 fms_init(&mux_v,mux_v_bytes,sizeof mux_v_bytes,FMS_VIDEO);
 fms_init(&mux_a,mux_a_bytes,sizeof mux_a_bytes,FMS_AUDIO);
 if(!fms_append(&mux_v,v,vn)||!fms_append(&mux_a,a,an)||!fms_end(&mux_v)||!fms_end(&mux_a)){
    k_strcpy(browser_status,"MediaSource: malformed or unsupported fMP4");fmw_quickjs_clear_media();return false;
 }
 u64 vt=fms_us(&mux_v,mux_v.samples[0].pts),at=fms_us(&mux_a,mux_a.samples[0].pts);
 u64 ve=fms_us(&mux_v,mux_v.end_ticks),ae=fms_us(&mux_a,mux_a.end_ticks);
 if(vt>=ae||at>=ve||(vt>at?vt-at:at-vt)>250000u||!mux_frame(0)){
    k_strcpy(browser_status,"MediaSource: incompatible timestamps or decode");fmw_quickjs_clear_media();return false;
 }
 media_muxed=true;mux_next=mux_pending=0;mux_anchor=mux_last=at;
 media_video=(fvid_info){mux_v.w,mux_v.h,0,mux_v.count,0};
 k_strcpy(media_video_path,"Web MediaSource (AVC/AAC)");
 media_frame_id=0;media_video_play=true;media_owner=SET.active_user;
 media_message="Web MediaSource | native synchronized AVC + AAC";
 k_strcpy(browser_status,"Verified web media opened in Falcon Media");
 fmw_quickjs_clear_media();apps_open(12);
 return true;
}
#endif
/* Never interrupt an in-flight DMA buffer. Coalesce repeated seek requests
 * and apply at the next completed PCM boundary, retaining AAC preroll. */
static void mux_request_seek(u64 target){
 mux_seek_target=target;mux_seek_pending=true;media_message="Seeking at next audio boundary";
}
static bool mux_apply_seek(void){
 u32 index;u64 actual;
 if(!fms_audio_seek(&mux_a,mux_seek_target,&index,&actual))return false;
 mux_next=index;mux_pending=0;mux_wait=false;mux_anchor=mux_last=actual;
 mux_seek_pending=false;media_message=media_video_play?"Synchronized media playing":"Synchronized media paused";
 return true;
}
static void mux_tick(void){
 if(media_owner!=SET.active_user)return;
 (void)mux_time();
 if(mux_wait){
  if(audio_pcm_busy())return;
  if(!audio_pcm_success()){mux_wait=false;media_video_play=false;media_message=audio_pcm_status();return;}
  mux_wait=false;
 }
 if(mux_seek_pending&&!audio_pcm_busy()&&!mux_apply_seek()){
  mux_seek_pending=false;media_video_play=false;media_message="AAC seek rejected";return;
 }
 if(!media_video_play)return;
 if(mux_next>=mux_a.count){media_video_play=false;media_message="Synchronized media completed";return;}
 if(audio_pcm_busy())return;
 u32 n,count;
 if(!fms_audio_group(&mux_a,mux_next,8,media_samples,sizeof media_samples,&n,&count)){
  media_video_play=false;media_message="AAC source buffer rejected";return;}
 faac_request r={FAAC_MAGIC,n,mux_next!=0};
 if(!falco_aac_isolated(&r,media_samples,&aac_result)||aac_result.consumed!=n||!aac_result.frames){
  media_video_play=false;media_message="AAC decode failed";return;}
 /* The last AAC packet may be padded; play only its container duration. */
 fms_sample last=mux_a.samples[mux_next+count-1u];
 u64 ticks=last.pts+last.duration-mux_a.samples[mux_next].pts;
 u64 expected=(ticks/mux_a.scale)*48000u+(ticks%mux_a.scale)*48000u/mux_a.scale;
 if(!expected){media_video_play=false;media_message="AAC timeline invalid";return;}
 u32 frames=aac_result.frames;if(expected<frames)frames=(u32)expected;
 if(!audio_pcm_play((const u8*)aac_result.pcm,frames*4u,2)){
  media_video_play=false;media_message="PCM output failed";return;}
 mux_anchor=fms_us(&mux_a,mux_a.samples[mux_next].pts);
 mux_pending=frames;mux_next+=count;mux_wait=true;
}
#endif
static void media_wallpaper_clear(void){media_background=false;}
static void media_stop_current(void){
#ifdef FALCON_IMAGE_WORKER
 media_muxed=mux_wait=mux_seek_pending=media_aac=false;media_batch_count=0;
#endif
 media_background=media_video_play=media_audio_play=media_audio_wait=media_mp3=mp3_decoded=media_mp4=media_loop=false;
 media_video_path[0]=media_audio_path[0]=media_photo_path[0]=0;
 media_photo_w=media_photo_h=media_photo_zoom=0;media_frame_id=0xffffffffu;media_owner=-1;
#ifdef FALCON_QEMU_BROWSER_TEST
 media_report_frame=0xffffffffu;
#endif
 media_message="Open photos, video or audio from Files";
}
void media_reset(void){
 media_stop_current();web_media_size=0;web_media_owner=-1;web_media_path[0]=0;
#ifdef FALCON_IMAGE_WORKER
 k_explicit_bzero(media_photo_pixels,sizeof media_photo_pixels);
 k_explicit_bzero(media_photo_input,sizeof media_photo_input);
#endif
}
static bool media_open_path(const char*p,bool wallpaper){
 u32 len;if(!p||!media_is_file(p)||!media_length(p,&len)||!len){files_action_status="Media file missing or unsupported store";return false;}
 u32 n=len<sizeof media_header?len:sizeof media_header;
 if(!media_read(p,0,media_header,n)){files_action_status="Media read failed";return false;}
 if(media_is_image(p)){
#ifdef FALCON_IMAGE_WORKER
  if(wallpaper||len>FI_INPUT_MAX||!falco_image_signature(media_header,n)||!media_read(p,0,media_photo_input,len)){
   files_action_status="Image must be PNG/JPEG/WebP, at most 128 KiB";return false;}
  media_stop_current();
  u32 w=0,h=0;
  bool ok=falco_image_decode_isolated(media_photo_input,len,media_photo_pixels,&w,&h);
  k_explicit_bzero(media_photo_input,len);
  if(!ok||!w||!h||w>FI_DIM||h>FI_DIM){files_action_status="Image decoder rejected file (max 512x512)";return false;}
  media_photo_w=w;media_photo_h=h;k_strcpy(media_photo_path,p);media_owner=SET.active_user;
  media_message="PNG / JPEG / WebP | isolated decoder | Z zoom | R fit";
  files_action_status="Native image viewer opened";apps_open(12);
#ifdef FALCON_QEMU_BROWSER_TEST
  if(!k_strcmp(p,"/home/falcon/mediatest.png")){
   const char*t="\nMEDIA:PHOTO-OPEN\n";while(*t)outb(0xe9,(u8)*t++);
  }
#endif
  return true;
#else
  files_action_status="Image decoder not included in this build";return false;
#endif
 }
 media_stop_current();
 #ifdef FALCON_IMAGE_WORKER
 if(media_suffix(p,".mp4")){
  media_audio_play=false;media_video_play=false;media_background=false;media_video_path[0]=0;media_mp4=false;
  if(!wallpaper&&mux_open(p,len)){
   k_strcpy(media_video_path,p);media_audio_path[0]=0;media_frame_id=0;media_video_play=true;media_owner=SET.active_user;
   media_message=mux_v.classic?"MP4 AVC + AAC | hardware audio clock":"Fragmented AVC + AAC | hardware audio clock";files_action_status="Native synchronized media opened";apps_open(12);return true;
  }
  if(!fmp4_parse(media_mp4_read,(void*)p,len,&mp4_movie)){files_action_status="MP4: needs H264 Baseline <=1920x1080/60fps, or MJPEG <=320x180/24fps";return false;}
  if(!media_mp4_frame(p,0)){files_action_status="MP4: decoder rejected frame, GOP or private RAM limit";return false;}
  media_mp4=true;media_video=(fvid_info){mp4_movie.w,mp4_movie.h,mp4_movie.fps,mp4_movie.count,0};
  k_strcpy(media_video_path,p);media_frame_id=0;media_epoch=pit_ms();media_pause=0;media_video_play=true;media_background=wallpaper;media_owner=SET.active_user;
  media_message=mp4_movie.codec==FMP4_AVC?"MP4/fMP4 H264 Baseline | bounded GOP | silent video":"MP4 Motion JPEG | silent native video";files_action_status=wallpaper?"MP4 video wallpaper enabled":"Native MP4 opened";
  if(!wallpaper)apps_open(12);
#ifdef FALCON_QEMU_BROWSER_TEST
  if(!k_strcmp(p,"/home/falcon/hdtest.mp4")&&mp4_movie.w==1920u&&mp4_movie.h==1080u&&mp4_movie.fps==60u){
    const char*t="\nMEDIA:HD-OPEN\n";while(*t)outb(0xe9,(u8)*t++);
  }
#endif
  return true;
 }
#endif
 if(media_suffix(p,".fvid")){
  media_mp4=false;
  fvid_info info;if(!fvid_parse(media_header,n,len,&info)){files_action_status="Invalid FVID1 RGB565 video";return false;}
  if(!media_read(p,FVID_HEADER,media_frame,info.frame_bytes)){files_action_status="Video frame read failed";return false;}
  media_audio_play=false;media_video=info;k_strcpy(media_video_path,p);media_frame_id=0;media_epoch=pit_ms();media_pause=0;media_video_play=true;media_background=wallpaper;
  media_owner=SET.active_user;media_message="FVID1 RGB565 | Space pause | arrows seek | W wallpaper";
  files_action_status=wallpaper?"Video wallpaper enabled for this session":"Native FVID video opened";
  if(!wallpaper)apps_open(12);return true;
 }
 #ifdef FALCON_IMAGE_WORKER
 if(!wallpaper&&media_suffix(p,".aac")){
  u32 frame,rate,channels;if(!falco_adts_header(media_header,n,&frame,&rate,&channels)||frame>len){files_action_status="Expected AAC-LC ADTS 44.1/48 kHz mono/stereo";return false;}
  media_aac=true;media_mp3=false;media_audio.bytes=len;media_audio.channels=2;media_audio.offset=0;aac_preroll=0;
  k_strcpy(media_audio_path,p);media_audio_pos=0;media_audio_wait=false;media_audio_play=true;media_owner=SET.active_user;
  media_video_path[0]=0;media_background=false;media_message="AAC-LC ADTS | isolated decoder | AC97/HDA";apps_open(12);return true;
 }
 if(!wallpaper&&media_suffix(p,".mp3")){
  media_aac=false;
  media_mp3=true;mp3_decoded=false;media_audio.bytes=len;media_audio.channels=2;media_audio.offset=0;
  k_memset(&mp3_request,0,sizeof mp3_request);mp3_request.magic=FM3_MAGIC;mp3_request.reset=1;
  k_strcpy(media_audio_path,p);media_audio_pos=0;media_audio_wait=false;media_audio_play=true;media_owner=SET.active_user;
  media_video_path[0]=0;media_background=false;
  media_message="MP3 Layer III | isolated decoder | AC97/HDA output";
  files_action_status="MP3 file opened";apps_open(12);return true;
 }
#endif
 if(!wallpaper&&media_suffix(p,".wav")){
  media_mp3=false;
#ifdef FALCON_IMAGE_WORKER
  media_aac=false;
#endif
  media_video_path[0]=0;media_background=false;
  fwav_info info;if(!fwav_parse(media_header,n,len,&info)){files_action_status="Only exact RIFF PCM 48 kHz 16-bit mono/stereo supported";return false;}
  media_audio=info;k_strcpy(media_audio_path,p);media_audio_pos=0;media_audio_wait=false;media_audio_play=true;media_owner=SET.active_user;
  media_message="WAV PCM | Space pause/resume | AC97/HDA output";
  files_action_status="WAV parsed; playback needs admitted AC97";apps_open(12);return true;
 }
 return false;
}
void media_tick(void){
#ifdef FALCON_IMAGE_WORKER
 if(media_muxed){mux_tick();return;}
#endif
 if(!media_audio_play||media_owner!=SET.active_user)return;
 if(audio_pcm_busy())return;
 if(media_audio_wait&&!audio_pcm_success()){media_audio_play=false;media_audio_wait=false;media_message=audio_pcm_status();return;}
 media_audio_wait=false;
 if(media_audio_pos>=media_audio.bytes){media_audio_play=false;media_message=media_mp3&&!mp3_decoded?"No decodable MP3 samples":"Audio playback completed";return;}
#ifdef FALCON_IMAGE_WORKER
 if(media_aac){
  u32 begin=media_audio_pos?aac_preroll:0,n=media_audio.bytes-begin;if(n>sizeof media_samples)n=sizeof media_samples;
  faac_request r={FAAC_MAGIC,n,media_audio_pos!=0};
  if(!media_read(media_audio_path,begin,media_samples,n)||!falco_aac_isolated(&r,media_samples,&aac_result)||begin+aac_result.consumed<=media_audio_pos){
   media_audio_play=false;media_message="AAC malformed, unsupported or sandbox refused";return;}
  aac_preroll=begin+aac_result.last_offset;media_audio_pos=begin+aac_result.consumed;
  if(!audio_pcm_play((const u8*)aac_result.pcm,aac_result.frames*4u,2)){media_audio_play=false;media_message=audio_pcm_status();return;}
  media_audio_wait=true;return;
 }
 if(media_mp3){
  u32 n=media_audio.bytes-media_audio_pos;if(n>sizeof mp3_input)n=sizeof mp3_input;
  mp3_request.size=n;mp3_request.final=(n==media_audio.bytes-media_audio_pos);
  if(!media_read(media_audio_path,media_audio_pos,mp3_input,n)||!falco_mp3_isolated(&mp3_request,mp3_input,&mp3_result)){
   media_audio_play=false;media_message="MP3 malformed, truncated or sandbox refused";return;}
  media_audio_pos+=mp3_result.consumed;mp3_request.reset=0;mp3_request.phase=mp3_result.phase;mp3_request.rate=mp3_result.rate;k_memcpy(mp3_request.state,mp3_result.state,FM3_STATE);
  if(!mp3_result.frames)return;
  mp3_decoded=true;
  if(!audio_pcm_play((const u8*)mp3_result.pcm,mp3_result.frames*4u,2)){media_audio_play=false;media_message=audio_pcm_status();return;}
  media_audio_wait=true;return;
 }
#endif
 u32 n=media_audio.bytes-media_audio_pos,cap=24000u*media_audio.channels*2u;if(n>cap)n=cap;
 if(!media_read(media_audio_path,media_audio.offset+media_audio_pos,media_samples,n)||!audio_pcm_play(media_samples,n,media_audio.channels)){
  media_audio_play=false;media_message=audio_pcm_status();return;}
 media_audio_pos+=n;media_audio_wait=true;
}
static bool media_video_paint(i32 x,i32 y,i32 w,i32 h){
 if(!media_video_path[0]||media_owner!=SET.active_user||w<=0||h<=0)return false;
 u32 id;
#ifdef FALCON_IMAGE_WORKER
 if(media_muxed){if(!fms_at(&mux_v,mux_time(),&id))id=0;}
 else
#endif
 {u32 t=media_video_play?pit_ms()-media_epoch:media_pause;
  u32 duration=fmedia_duration(media_video.frames,media_video.fps);
  bool loop=media_loop||media_background;
  if(!duration)return false;
  if(media_video_play&&!loop&&t>=duration){media_pause=duration;media_video_play=false;media_message="Video completed | Space replay";}
  id=fmedia_frame(t,media_video.frames,media_video.fps,loop);
 }
 if(id!=media_frame_id){
  bool ok;
#ifdef FALCON_IMAGE_WORKER
  if(media_muxed)ok=mux_frame(id);else if(media_mp4)ok=media_mp4_frame(media_video_path,id);else
#endif
  ok=media_read(media_video_path,FVID_HEADER+id*media_video.frame_bytes,media_frame,media_video.frame_bytes);
  if(!ok){
    media_video_play=media_background=false;media_video_path[0]=0;media_message="Video frame read failed";return false;
  }
  media_frame_id=id;
 }
 gfx_media_rgb565(media_frame,media_video.w,media_video.h,x,y,w,h);
#ifdef FALCON_QEMU_BROWSER_TEST
 if(media_report_frame!=id&&!k_strcmp(media_video_path,"/home/falcon/mediatest.fvid")){
  media_report_frame=id;const char*t="\nMEDIA:FRAME ";while(*t)outb(0xe9,(u8)*t++);char b[16];k_itoa(id,b,10);for(u32 i=0;b[i];i++)outb(0xe9,(u8)b[i]);outb(0xe9,'\n');
 }
#endif
 return true;
}
bool media_wallpaper_paint(void){return media_background&&media_video_paint(0,0,(i32)FB.width,(i32)FB.height);}
static u32 media_silent_time(void){return media_video_play?pit_ms()-media_epoch:media_pause;}
static void video_input_key(i32 key){
 if(key=='o'||key=='O'){apps_open(1);return;}
 if(key=='s'||key=='S'){media_stop_current();return;}
 if(media_photo_path[0]){
  if(key=='z'||key=='Z'||key==' ')media_photo_zoom=(media_photo_zoom+1u)%3u;
  else if(key=='r'||key=='R')media_photo_zoom=0;
  return;
 }
#ifdef FALCON_IMAGE_WORKER
 if(media_muxed){
  if(key==' '){
   if(!media_video_play&&mux_next>=mux_a.count&&!mux_seek_pending)mux_request_seek(0);
   media_video_play=!media_video_play;media_message=media_video_play?"Resuming synchronized media":"Pause after submitted PCM chunk";
  }else if(key==KEY_LEFT||key==KEY_RIGHT||key==KEY_HOME){
   u64 t=mux_seek_pending?mux_seek_target:mux_time(),end=fms_us(&mux_a,mux_a.end_ticks);
   if(t>end)t=end;
   if(key==KEY_HOME)t=0;else if(key==KEY_LEFT)t=t>1500000u?t-1500000u:0;else t=end-t<1500000u?end:t+1500000u;
   mux_request_seek(t);
  }
  return;
 }
#endif
 if(key=='w'||key=='W'){if(media_video_path[0])media_background=!media_background;return;}
 if(key=='l'||key=='L'){if(media_video_path[0]){media_loop=!media_loop;media_message=media_loop?"Video repeat enabled":"Video repeat disabled";}return;}
 if(key==' '){
  if(media_video_path[0]){
   u32 duration=fmedia_duration(media_video.frames,media_video.fps);
   if(media_video_play)media_pause=fmedia_position(media_silent_time(),duration,media_loop||media_background);
   else{if(media_pause>=duration)media_pause=0;media_epoch=pit_ms()-media_pause;}
   media_video_play=!media_video_play;
   media_message=media_video_play?"Video playing":"Video paused";
  }else if(media_audio_path[0]){if(media_audio_pos>=media_audio.bytes){media_audio_pos=0;
#ifdef FALCON_IMAGE_WORKER
    if(media_mp3){mp3_decoded=false;k_memset(&mp3_request,0,sizeof mp3_request);mp3_request.magic=FM3_MAGIC;mp3_request.reset=1;}
    if(media_aac)aac_preroll=0;
#endif
    }media_audio_play=!media_audio_play;}
  return;
 }
 if(media_video_path[0]&&(key==KEY_LEFT||key==KEY_RIGHT||key==KEY_HOME)){
  u32 duration=fmedia_duration(media_video.frames,media_video.fps);
  u32 t=fmedia_position(media_silent_time(),duration,media_loop||media_background);
  if(key==KEY_HOME)t=0;else if(key==KEY_LEFT)t=t>1500u?t-1500u:0;else t=duration-t<1500u?duration:t+1500u;
  media_pause=t;if(media_video_play)media_epoch=pit_ms()-t;
 }
}
#ifdef FALCON_IMAGE_WORKER
static void media_photo_paint(i32 x,i32 y,i32 w,i32 h){
 fmedia_rect r;if(media_owner!=SET.active_user||!media_photo_path[0]||
   !fmedia_geometry(media_photo_w,media_photo_h,x,y,w,h,media_photo_zoom,&r))return;
 for(i32 yy=r.top;yy<r.bottom;yy++){
  u32 sy=(u32)((u64)(yy-r.y)*media_photo_h/(u32)r.h);
  for(i32 xx=r.left;xx<r.right;xx++){
   u32 sx=(u32)((u64)(xx-r.x)*media_photo_w/(u32)r.w);
   u32 color=media_photo_pixels[sy*media_photo_w+sx];u8 a=(u8)(color>>24);
   if(a!=255)gfx_pixel(xx,yy,(((xx-x)/12+(yy-y)/12)&1)?0x263241u:0x425268u);
   if(a==255)gfx_pixel(xx,yy,color&0xffffffu);else if(a)gfx_pixel_a(xx,yy,color&0xffffffu,a);
  }
 }
}
#endif
static void media_control(i32 x,i32 y,i32 w,const char*label,i32 key,bool*click,i32 mx,i32 my){
 if(w<40)return;
 bool hover=mx>=x&&mx<x+w&&my>=y&&my<y+30;
 aero_card(x,y,w,30,7,hover);gfx_text_centered(x+w/2,y+8,label,aero_text());
 if(*click&&hover){*click=false;(void)mouse_consume_click();video_input_key(key);}
}
static void render_video(i32 x,i32 y,i32 w,i32 h,u32 frame){
 (void)frame;gfx_rect(x,y,w,h,aero_dark()?0x152337u:0xedf4fcu);
 bool photo=media_photo_path[0]&&media_owner==SET.active_user;
 gfx_text_lg(x+20,y+18,photo?"Falcon Photos":"Falcon Media",aero_text());
 market_trim(x+20,y+57,media_message,(w-40)/8,aero_dim());
 i32 vx=x+20,vy=y+86,vw=w-40,vh=h-207;
 if(vh>40&&vw>40){
  gfx_round_rect(vx,vy,vw,vh,12,0x0d1118u);
#ifdef FALCON_IMAGE_WORKER
  if(photo)media_photo_paint(vx,vy,vw,vh);
  else
#endif
  if(media_video_path[0]&&media_video.w&&media_video.h){
   fmedia_rect r;if(fmedia_geometry(media_video.w,media_video.h,vx,vy,vw,vh,0,&r))
    (void)media_video_paint(r.x,r.y,r.w,r.h);
  }else{
   gfx_text_centered(x+w/2,vy+vh/2-12,media_audio_path[0]?(media_audio_play?"Audio playing":"Audio paused / completed"):"Open PNG, JPEG, WebP, MP4 or audio",0xffffffu);
  }
 }
 i32 fy=y+h-111;
 const char*path=photo?media_photo_path:media_video_path[0]?media_video_path:media_audio_path;
 market_trim(x+20,fy,path,(w-40)/8,aero_dim());
 char detail[96]="";char num[16];
 if(photo){k_itoa(media_photo_w,num,10);k_strcat(detail,num);k_strcat(detail," x ");k_itoa(media_photo_h,num,10);k_strcat(detail,num);k_strcat(detail,media_photo_zoom==0?" | Fit":media_photo_zoom==1?" | 100%":" | 200%");}
 else if(media_video_path[0]){
  u32 elapsed=0,duration=0;
#ifdef FALCON_IMAGE_WORKER
  if(media_muxed){elapsed=(u32)(mux_time()/1000u);duration=(u32)(fms_us(&mux_v,mux_v.end_ticks)/1000u);}
  else
#endif
  {duration=fmedia_duration(media_video.frames,media_video.fps);elapsed=fmedia_position(media_silent_time(),duration,media_loop||media_background);}
  if(duration&&w>40){gfx_round_rect(x+20,fy+20,w-40,7,3,aero_soft());i32 filled=(i32)((u64)(w-40)*(elapsed>duration?duration:elapsed)/duration);if(filled>0)gfx_round_rect(x+20,fy+20,filled,7,3,aero_accent());
   i32 tx,ty;bool held;mouse_get(&tx,&ty,&held);(void)held;
   if(wm_click_enabled()&&tx>=x+20&&tx<x+w-20&&ty>=fy+14&&ty<fy+30){
    (void)mouse_consume_click();u32 target=(u32)((u64)(tx-x-20)*duration/(u32)(w-40));
#ifdef FALCON_IMAGE_WORKER
    if(media_muxed)mux_request_seek((u64)target*1000u);else
#endif
    {media_pause=target;if(media_video_play)media_epoch=pit_ms()-target;}
   }
  }
  k_itoa(elapsed/1000u,num,10);k_strcat(detail,num);k_strcat(detail,"s / ");k_itoa(duration/1000u,num,10);k_strcat(detail,num);k_strcat(detail,media_video_play?"s | Playing":"s | Paused");
 }else if(media_audio_path[0]){k_strcpy(detail,media_audio_play?"Audio playing":"Audio paused / completed");}
 if(detail[0])gfx_text(x+20,fy+31,detail,aero_dim());
 i32 mx,my;bool held;mouse_get(&mx,&my,&held);(void)held;bool click=wm_click_enabled();
 i32 bw=(w-48)/5,by=y+h-49,bx=x+20;
 media_control(bx,by,bw-5,"Files",'o',&click,mx,my);
 media_control(bx+bw,by,bw-5,photo?"Zoom":(media_video_play||media_audio_play)?"Pause":"Play",photo?'z':' ',&click,mx,my);
 media_control(bx+2*bw,by,bw-5,photo?"Fit":"-1.5s",photo?'r':KEY_LEFT,&click,mx,my);
 media_control(bx+3*bw,by,bw-5,photo?"100/200%":"+1.5s",photo?'z':KEY_RIGHT,&click,mx,my);
 media_control(bx+4*bw,by,bw-5,photo?"Clear":"Stop",'s',&click,mx,my);
}
#ifdef FALCON_QEMU_BROWSER_TEST
#include "media_test_fixture.h"
#include "media-hd-fixture.inc"
/* Actual binary local fixtures, never included in non-test builds. */
static bool media_test_seed(void){
 u32 a,b,c,d;
 __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1u),"c"(0u));
 if(!(c&(1u<<31)))return false;
 __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(0x40000000u),"c"(0u));
 if(b!=0x54474354u||c!=0x43544743u||d!=0x47435447u)return false;
 if(shfs_lookup("/home/falcon/mediatest.png")||shfs_lookup("/home/falcon/mediatest.fvid"))return false;
 shfs_ent_t*f=shfs_open_w_abs("/home/falcon/mediatest.png",false);if(!f)return false;
 k_memcpy(f->data,media_fixture_png,sizeof media_fixture_png);f->len=sizeof media_fixture_png;f->data[f->len]=0;
 f=shfs_open_w_abs("/home/falcon/mediatest.fvid",false);if(!f)return false;
 const u8 header[24]={'F','V','I','D','1',0,0,0,16,0,12,0,1,0,0,0,8,0,0,0,0,0,0,0};
 const u16 colors[4]={0xf800u,0x07e0u,0x001fu,0xffe0u};
 k_memcpy(f->data,header,sizeof header);
 for(u32 j=0;j<8;j++)for(u32 k=0;k<16u*12u;k++){u32 p=24+(j*16u*12u+k)*2u;f->data[p]=(char)colors[j/2];f->data[p+1]=(char)(colors[j/2]>>8);}
 f->len=24+8*16*12*2;f->data[f->len]=0;
 /* Generated real AVC Baseline 1080p frame; same normal file-open path. */
 if(shfs_lookup("/home/falcon/hdtest.mp4"))return false;
 f=shfs_open_w_abs("/home/falcon/hdtest.mp4",false);if(!f)return false;
 if(sizeof media_fixture_hd>=sizeof f->data)return false;
 k_memcpy(f->data,media_fixture_hd,sizeof media_fixture_hd);f->len=sizeof media_fixture_hd;f->data[f->len]=0;
 const char*t="\nMEDIA:FIXTURES-READY\n";while(*t)outb(0xe9,(u8)*t++);return true;
}
#endif
/* --- Heroic Launcher (Linux app bridge mock) ----------------------------- */
static i32 heroic_sel = 0;
static const char *HERO_GAMES[] = {
    "Hades", "Celeste", "Dead Cells", "Vampire Survivors", "Hollow Knight"
};

static void heroic_input_key(i32 key)
{
    i32 n = (i32)(sizeof(HERO_GAMES) / sizeof(HERO_GAMES[0]));
    if (key == KEY_UP && heroic_sel > 0) heroic_sel--;
    if (key == KEY_DOWN && heroic_sel < n - 1) heroic_sel++;
}

static void render_heroic(i32 wx, i32 wy, i32 ww, i32 wh, u32 frame)
{
    (void)frame;
    section(wx, wy,
            T("Heroic Launcher", "Heroic Başlatıcı"),
            T("Compatibility layer demo", "Uyumluluk katmanı (demo)"));
    i32 n = (i32)(sizeof(HERO_GAMES) / sizeof(HERO_GAMES[0]));
    i32 lx = wx + 24, ly = wy + 62, lw = ww - 48;
    for (i32 i = 0; i < n; i++) {
        i32 y = ly + i * 36;
        bool sel = (i == heroic_sel);
        gfx_round_rect_a(lx, y, lw, 30, 8, sel ? PAL_ACCENT_DIM : PAL_PANEL_DEEP, 255);
        gfx_round_outline(lx, y, lw, 30, 8, sel ? PAL_ACCENT : PAL_HAIRLINE);
        gfx_text(lx + 12, y + 8, HERO_GAMES[i], PAL_TEXT);
        gfx_text(lx + lw - 140, y + 8, "Epic/GOG bridge", PAL_TEXT_DIM);
    }
    gfx_text(wx + 24, wy + wh - 26,
             "Note: runtime bridge only, no native Linux ELF execution yet.",
             PAL_TEXT_FAINT);
}


/* ---- Marketplace: actual release catalogue + verified FAPP/1 script launch --- */
static i32 market_cursor;
static bool market_first_frame = true;
static bool market_publish_armed;
static bool market_review_requested;
static i32 market_publish_armed_cursor;
/* Discover has an actual filtered view, while IDs remain stable for package
 * installation and the terminal/prg inventory. No placeholder catalog. */
#define MARKET_VIEW_CAP 48
static i32 market_view[MARKET_VIEW_CAP],market_view_count,market_category;
static char market_query[40];
static i32 market_query_len;
static bool market_search_mode;
#define MARKET_FILTERS 7
static const char *market_kind_label(i32 type){
    static const char *names[]={"Utilities","System","Developer","Productivity","Design"};
    return names[type<0||type>4?0:type];
}
static i32 market_kind(i32 i){
    const char *id=market_id(i);
    if(k_strcmp(id,"storage-center")==0||
       k_strcmp(id,"system-info")==0||
       k_strcmp(id,"device-doctor")==0||
       k_strcmp(id,"iso-studio")==0)return 1;
    if(k_strcmp(id,"codedium-studio")==0||
       k_strcmp(id,"code-lab")==0||
       k_strcmp(id,"developer-kit")==0)return 2;
    if(k_strcmp(id,"calendar-desk")==0||
       k_strcmp(id,"workspace-hub")==0||
       k_strcmp(id,"focus-desk")==0)return 3;
    if(k_strcmp(id,"theme-creator")==0||
       k_strcmp(id,"design-studio")==0)return 4;
    return 0;
}
static const char *market_summary_known(i32 i){
    const char *id=market_id(i);
    if(k_strcmp(id,"device-doctor")==0)return "Live hardware, memory, storage and system checks";
    if(k_strcmp(id,"calendar-desk")==0)return "Real calendar, local time and session uptime";
    if(k_strcmp(id,"code-lab")==0)return "Open native Codedium and inspect workspace";
    if(k_strcmp(id,"workspace-hub")==0)return "Read-only file and work session shortcuts";
    if(k_strcmp(id,"design-studio")==0)return "Open FalconOS theme designer and OS details";
    if(k_strcmp(id,"system-info")==0)return "System configuration and runtime information";
    if(k_strcmp(id,"storage-center")==0)return "Native read-only storage diagnostics";
    if(k_strcmp(id,"theme-creator")==0)return "Native FalconOS personalization tools";
    if(k_strcmp(id,"codedium-studio")==0)return "Native app development tools";
    if(k_strcmp(id,"iso-studio")==0)return "FalconOS image tools";
    return "Reviewed FAPP/1 app, bounded allowlisted commands";
}
static void market_trim(i32 x,i32 y,const char *s,i32 chars,u32 color){
    char text[92];i32 n=0;
    if(chars>87)chars=87;
    if(chars<0)chars=0;
    while(s&&s[n]&&n<chars){text[n]=s[n];n++;}
    if(s&&s[n]&&n>3){text[n-3]='.';text[n-2]='.';text[n-1]='.';}
    text[n]=0;
    gfx_text(x,y,text,color);
}
static bool market_match(const char *haystack,const char *needle){
    if(!needle[0])return true;
    for(i32 i=0;haystack[i];i++){
        i32 j=0;
        while(needle[j]&&haystack[i+j]){
            char a=haystack[i+j],b=needle[j];
            if(a>='A'&&a<='Z')a+=32;
            if(b>='A'&&b<='Z')b+=32;
            if(a!=b)break;
            j++;
        }
        if(!needle[j])return true;
    }
    return false;
}
static void market_update_view(void){
    market_view_count=0;
    for(i32 i=0;i<market_count()&&market_view_count<MARKET_VIEW_CAP;i++){
        if(market_category==1&&!market_installed(i))continue;
        if(market_category==2&&!market_has_update(i))continue;
        if(market_category>=3 && market_kind(i)!=market_category-2)continue;
        if(!market_match(market_name(i),market_query))continue;
        market_view[market_view_count++]=i;
    }
    bool found=false;
    for(i32 j=0;j<market_view_count;j++)if(market_view[j]==market_cursor)found=true;
    if(!found)market_cursor=market_view_count?market_view[0]:-1;
}
static i32 market_selected_row(void){
    for(i32 j=0;j<market_view_count;j++)
        if(market_view[j]==market_cursor)return j;
    return 0;
}

static void market_launch(i32 i)
{
    /* Discover now opens the exact installed and validated FAPP package in
     * its own native application window, the same path as Files double-click.
     * Never bypass manifest / allowlist checks with ad-hoc shell execution. */
    if(!market_installed(i))return;
    char path[SHFS_PATH];
    if(!market_installed_path(i,path))return;
    files_launch_pkg_for(path,builtin_app_count()+i);
#ifdef FALCON_QEMU_UI_GALLERY
    outb(0xE9,'R');
#endif
}
/* File association for FalconOS .app.pkg documents: the entire package
 * must be validated BEFORE any line executes. This is NOT Windows EXE,
 * Linux ELF, untrusted native machine code, or an executable host archive.
 * It is a bounded FalconOS FAPP/1 program with allowlisted shell commands. */
/* Safe declarative GUI syntax in a FAPP/1 script body:
 * #ui:title=Heading
 * #ui:text=Supporting text
 * #ui:button=Button label|echo Allowed action
 * These are inert comments in older FalconOS builds. The already validated
 * FAPP/1 package is then checked a SECOND time for UI directives, and a
 * button command only runs on the user's own click or Enter. */
static void fapp_gui_reset(void){
    fapp_button_count=0;fapp_button_selected=0;fapp_gui_custom=false;
    fapp_gui_heading[0]=0;fapp_gui_description[0]=0;
    k_memset(fapp_buttons,0,sizeof fapp_buttons);
    k_memset(&FAPP_CTX->sdk,0,sizeof FAPP_CTX->sdk);
    k_memset(&FAPP_CTX->ui,0,sizeof FAPP_CTX->ui);
    FAPP_CTX->ui_page=FAPP_CTX->widget_cursor=FAPP_CTX->result_cursor=FAPP_CTX->action_status=FAPP_CTX->input_focus=0;
}
static bool fapp_gui_field(const char *start,i32 length,char *dest,i32 capacity){
    if(length<=0||length>=capacity)return false;
    for(i32 i=0;i<length;i++){
        u8 c=(u8)start[i];
        if(c<32||c>126||c=='|'||c=='<'||c=='>'||c=='&'||c==36)
            return false;
    }
    k_memcpy(dest,start,(u32)length);dest[length]=0;
    return true;
}
static bool fapp_gui_directive(const char *line,i32 size){
    i32 modern=fui_parse(&FAPP_CTX->ui,line,(u32)size);
    if(modern){if(modern<0)return false;fapp_gui_custom=true;return true;}
    const char *title="#ui:title=";
    const char *desc="#ui:text=";
    const char *button="#ui:button=";
    if(size>=10&&k_strncmp(line,title,10)==0){
        if(!fapp_gui_field(line+10,size-10,fapp_gui_heading,
                           sizeof fapp_gui_heading))return false;
        fapp_gui_custom=true;return true;
    }
    if(size>=9&&k_strncmp(line,desc,9)==0){
        if(!fapp_gui_field(line+9,size-9,fapp_gui_description,
                           sizeof fapp_gui_description))return false;
        fapp_gui_custom=true;return true;
    }
    if(size>=11&&k_strncmp(line,button,11)==0){
        if(fapp_button_count>=(i32)FAPP_GUI_BUTTONS)return false;
        const char *value=line+11; i32 length=size-11,i=0;
        while(i<length&&value[i]!='|')i++;
        if(i<=0||i>=length-1)return false;
        fapp_gui_button_t *b=&fapp_buttons[fapp_button_count];
        if(!fapp_gui_field(value,i,b->caption,sizeof b->caption))return false;
        i32 n=length-i-1;
        if(n<=0||n>=sizeof b->command ||
           !market_line_allowed(value+i+1,n))return false;
        k_memcpy(b->command,value+i+1,(u32)n);b->command[n]=0;
        fapp_button_count++;fapp_gui_custom=true;return true;
    }
    return false; /* unknown directives rejected, never silently executed */
}
static bool fapp_gui_parse(const char *script){
    fapp_gui_reset();
    for(const char *line=script;*line;){
        const char *end=line;
        while(*end&&*end!='\n')end++;
        i32 n=(i32)(end-line);
        if(n>=4&&k_strncmp(line,"#ui:",4)==0 &&
           !fapp_gui_directive(line,n)){
            fapp_gui_reset();
            return false;
        }
        line=*end?end+1:end;
    }
    return fui_init_inputs(&FAPP_CTX->ui,&FAPP_CTX->sdk);
}
/* SDK arithmetic is interpreted before the limited shell allowlist.
 * No variable can become a shell command or change the global shell state. */
static bool fapp_command(const char*line,fsdk_state*state){
    i32 length=k_strlen(line);
    if(!market_line_allowed(line,length)){term_push("FAPP: command blocked");return false;}
    i32 sdk=fsdk_exec(state,line,(u32)length,term_push);
    if(sdk){
        if(sdk<0)term_push("SDK error: unknown variable, quota, division by zero or overflow");
        return sdk>0;
    }
    if(length>=4&&!k_strncmp(line,"echo",4)&&(length==4||line[4]==' ')){
        const char*p=line+4;while(*p==' ')p++;term_push(p);return true;
    }
    char argv[8][64],out[2048];i32 argc=sh_tokenise(line,argv,8);
    if(!fapp_argv_allowed(argc,argv)){term_push("FAPP: arguments denied; use trusted system UI");return false;}
    out[0]=0;i32 status=sh_run_argv(argc,argv,out,sizeof out);
    const char*p=out;while(*p){char row[TERM_COLS];i32 n=0;while(*p&&*p!='\n'){if(n<TERM_COLS-1)row[n++]=*p;p++;}row[n]=0;if(n)term_push(row);if(*p)p++;}
    return status==0;
}
static void fapp_gui_run_action(i32 index){
    if(index<0||index>=fapp_button_count)return;
    const char *command=fapp_buttons[index].command;
    if(!market_line_allowed(command,(i32)k_strlen(command)))return;
    term_init();
    term_push("FalconOS FAPP/1: user-initiated button");
    FAPP_CTX->action_status=fapp_command(command,&FAPP_CTX->sdk)?1:-1;
    FAPP_CTX->result_cursor=0;
#ifdef FALCON_QEMU_BROWSER_TEST
    if(!k_strcmp(fapp_running_source,"CodeDium in-memory preview")){
        const char*t=FAPP_CTX->action_status>0?"\nCODEDIUM:UI-ACTION-OK\n":"\nCODEDIUM:UI-ACTION-FAIL\n";while(*t)outb(0xe9,(u8)*t++);
    }
#endif
    for(i32 i=0;i<TERM_LINES;i++)
        k_strcpy(fapp_running_output[i],term_buf[i]);
    fapp_running_output_frozen=true;
#ifdef FALCON_QEMU_UI_GALLERY
    outb(0xE9,'f');outb(0xE9,'B'); /* real user action executed */
#endif
}
static void fapp_gui_input(i32 key){
    if(FAPP_CTX->input_focus>0){
        i32 i=FAPP_CTX->input_focus-1;
        if(i>=FAPP_CTX->ui.count||key==KEY_ENTER||key==KEY_TAB||key==KEY_ESC){FAPP_CTX->input_focus=0;return;}
        if(!(kbd_mod_state()&KMOD_CTRL)&&fsdk_text_edit(&FAPP_CTX->sdk,FAPP_CTX->ui.widgets[i].operand,key)){
#ifdef FALCON_QEMU_BROWSER_TEST
            if(!k_strcmp(fapp_running_source,"CodeDium in-memory preview")){const char*t="\nCODEDIUM:TEXT-EDITED\n";while(*t)outb(0xe9,(u8)*t++);}
#endif
        }
        return;
    }
    if(fui_active(&FAPP_CTX->ui)){
        if(key==KEY_F4&&FAPP_CTX->ui_page==0){
            for(u32 n=0;n<FAPP_CTX->ui.count;n++){
                u32 i=(FAPP_CTX->widget_cursor+n)%FAPP_CTX->ui.count;
                if(FAPP_CTX->ui.widgets[i].kind==FUI_INPUT){FAPP_CTX->widget_cursor=(i32)i;FAPP_CTX->input_focus=(i32)i+1;break;}
            }
            return;
        }
        if(key==KEY_TAB){FAPP_CTX->ui_page=(FAPP_CTX->ui_page+1)%3;return;}
        if(FAPP_CTX->ui_page==0){
            i32 n=FAPP_CTX->ui.count;
            if(n&&key==KEY_DOWN)FAPP_CTX->widget_cursor=(FAPP_CTX->widget_cursor+1)%n;
            else if(n&&key==KEY_UP)FAPP_CTX->widget_cursor=(FAPP_CTX->widget_cursor+n-1)%n;
            else if(fapp_button_count){
                i32 quick=fapp_button_count>1?2:1;
                if(key==KEY_LEFT||key==KEY_RIGHT)fapp_button_selected=(fapp_button_selected+1)%quick;
                else if(key==KEY_ENTER||key==' ')fapp_gui_run_action(fapp_button_selected%quick);
            }
            return;
        }
        if(FAPP_CTX->ui_page==2){
            if(key==KEY_UP&&FAPP_CTX->result_cursor>0)FAPP_CTX->result_cursor--;
            if(key==KEY_DOWN&&FAPP_CTX->result_cursor<TERM_LINES-1)FAPP_CTX->result_cursor++;
            return;
        }
    }
    if(!fapp_button_count)return;
    if(key==KEY_DOWN||key==KEY_RIGHT){
        fapp_button_selected=(fapp_button_selected+1)%fapp_button_count;
    }else if(key==KEY_UP||key==KEY_LEFT){
        fapp_button_selected=(fapp_button_selected+fapp_button_count-1)%
                              fapp_button_count;
    }else if(key==KEY_ENTER || key==' '){
        fapp_gui_run_action(fapp_button_selected);
    }
}
static void files_prepare_pkg(const char *path){
    shfs_ent_t *file=path&&path[0]?shfs_lookup(path):NULL;
    if(!path||!path[0]){files_action_status="Select a file first";return;}
    if(file&&file->is_dir){k_strcpy(files_root,path);files_scroll=0;files_selected[0]=0;files_filter[0]=0;files_filter_len=0;files_search_mode=false;files_action_status="Folder opened | Backspace: parent";return;}
    if(media_is_file(path)){(void)media_open_path(path,false);return;}
    if(!file||!market_validate_app_pkg(file->data,file->len)){
        if(lfs_exists(path)){files_action_status="Large disk file | F6 verifies SHA-256 | Not a native installer";return;}
        if(file){files_action_status="Stored file; not a native FalconOS installer";return;}
        i32 count=web_download_list(-1,0,0,0);
        for(i32 i=0;i<count;i++){char p[SHFS_PATH];u32 n;const char*where;if(web_download_list(i,p,&n,&where)&&k_strcmp(p,path)==0){
            k_strcpy(files_detail,where);k_strcat(files_detail," | ");char size[20];files_size(n,size);k_strcat(files_detail,size);
            k_strcat(files_detail," | Stored binary; no native execution");files_action_status=files_detail;return;}}
        files_action_status="File not found";return;
    }
    k_strcpy(setup_path,path);
    files_action_status="Setup: F8 Install | F9 Run once | F7 Cancel (owner approves shared install)";
    {const char*s="\nPKG:SETUP-OPEN\n";while(*s)outb(0xe9,(u8)*s++);}
}
static bool fapp_launch_data(const char*,i32,const char*,u32);
static void files_launch_pkg(const char *path){files_launch_pkg_for(path,FAPP_RUNNER_APP_ID);}
static void files_launch_pkg_for(const char *path,i32 app){
    fapp_select_context(app);
    if(!path||!path[0]){files_action_status="Select a .app.pkg file first";return;}
    u32 n=(u32)k_strlen(path);
    bool installed=app>=builtin_app_count()&&k_strncmp(path,"/home/falcon/apps/",18)==0;
    if(!installed&&(n<8u||(k_strcmp(path+n-8u,".app.pkg")!=0&&k_strcmp(path+n-8u,".app.kkg")!=0))){
        files_action_status="No runnable .app.pkg selected";return;
    }
    shfs_ent_t *file=shfs_lookup(path);
    if(!file||file->is_dir){files_action_status="Invalid FAPP/1 file";return;}
    (void)fapp_launch_data(path,app,file->data,file->len);
}
static bool fapp_launch_data(const char *path,i32 app,const char *data,u32 bytes){
    if(!data||!market_validate_app_pkg(data,bytes)){
        files_action_status="Invalid or unsafe FAPP/1 file: execution blocked";
#ifdef FALCON_QEMU_UI_GALLERY
        outb(0xE9,'f');outb(0xE9,'X');
#endif
        return false;
    }
    const char *script=NULL;
    for(u32 k=0;k+1<bytes;k++){
        if(data[k]=='\n'&&data[k+1]=='\n'){
            script=data+k+2;break;
        }
    }
    if(!script)return false;
    fapp_select_context(app);
    /* Validate and build GUI state before running any script command. */
    if(!fapp_gui_parse(script)){
        files_action_status="Rejected unsafe FAPP/1 GUI directive";
#ifdef FALCON_QEMU_UI_GALLERY
        outb(0xE9,'f');outb(0xE9,'X');
#endif
        return false;
    }
#ifdef FALCON_QEMU_UI_GALLERY
    outb(0xE9,'f');outb(0xE9,fapp_gui_custom?'g':'t');
#endif
    /* Program metadata is shown in its OWN FalconOS application window.
     * The commands still run through the existing safe FAPP interpreter;
     * this is NOT an ELF process and never executes host machine code. */
    k_strcpy(fapp_running_title,"FalconOS application");
    const char *name=data+7; /* FAPP/1 + newline */
    for(i32 header=0;header<4&&*name;header++){
        const char *begin=name;
        while(*name&&*name!='\n')name++;
        if(header==1 && (name-begin)>5 && k_strncmp(begin,"name=",5)==0){
            i32 take=(i32)(name-begin)-5;
            if(take>0&&take<(i32)sizeof fapp_running_title){
                k_memcpy(fapp_running_title,begin+5,(u32)take);
                fapp_running_title[take]=0;
            }
        }
        if(*name=='\n')name++;
    }
    k_strcpy(fapp_running_source,path);
    fapp_running_valid=true;
    term_init();
    term_push("FAPP/1: bounded FalconOS application launched");
    bool completed=true;
    while(*script){
        char line[184];i32 used=0;
        while(script[used]&&script[used]!='\n'&&used<182)used++;
        if(used>=182&&script[used]!='\n'){
            term_push("Package rejected: line too long");return false;
        }
        k_memcpy(line,script,(u32)used);line[used]=0;
        if(used&&line[0]!='#'){
            if(!fapp_command(line,&FAPP_CTX->sdk)){completed=false;break;}
        }
        script+=used;
        if(*script=='\n')script++;
    }
    /* Keep the visible app's own output stable when a second Terminal
     * command executes. The package window is an independent GUI surface. */
    for(i32 row=0;row<TERM_LINES;row++)
        k_strcpy(fapp_running_output[row],term_buf[row]);
    fapp_running_output_frozen=true;
    FAPP_CTX->action_status=completed?0:-1;
    files_action_status=completed?"FAPP/1 launched in its own FalconOS window":"FAPP/1 stopped on runtime error";
#ifdef FALCON_QEMU_UI_GALLERY
    outb(0xE9,'f');outb(0xE9,'R');
#endif
    apps_open_window(app); /* independent native app window */
    {const char*m="\nPKG:FAPP-LAUNCHED\n";while(*m)outb(0xe9,(u8)*m++);}
    return completed;
}
static void market_input_key(i32 key)
{
    market_update_view();
    if(key==KEY_F11){
#ifdef FALCON_NATIVE_MARKET
        apps_open_window(CODEDIUM_APP_ID);return; /* F10 in Codedium requests explicit review */
#endif
        market_publish_armed=true;
        market_publish_armed_cursor=-1; /* exported Desktop/code.app.pkg */
        return;
    }
    if(key=='p'||key=='P'){
#ifdef FALCON_NATIVE_MARKET
        apps_open_window(CODEDIUM_APP_ID);return;
#endif
        market_publish_armed=true;
        market_publish_armed_cursor=market_cursor;
        return;
    }
    if(key==KEY_F10&&market_publish_armed){
        market_publish_armed=false;
        if(market_publish_armed_cursor>=0)
            (void)market_publish_installed(market_publish_armed_cursor);
        else {
            shfs_ent_t *file=shfs_lookup("/home/falcon/Desktop/code.app.pkg");
            if(file&&!file->is_dir)(void)market_publish_package(file->data,file->len);
        }
        return;
    }
    if(key==KEY_ESC){market_publish_armed=false;return;}
    if(key==KEY_F4){market_search_mode=!market_search_mode;return;}
    if(key==KEY_F8){
        market_category=(market_category+1)%MARKET_FILTERS;
        market_update_view();return;
    }
    if(key==KEY_F9){
        market_query_len=0;market_query[0]=0;market_category=0;
        market_update_view();return;
    }
    if(market_search_mode){
        if(key==KEY_BACKSPACE){
            if(market_query_len>0)market_query[--market_query_len]=0;
        }else{
            char bytes[4];i32 count=key_to_utf8(key,bytes);
            if(count>0&&market_query_len+count<(i32)sizeof market_query){
                for(i32 j=0;j<count;j++)market_query[market_query_len++]=bytes[j];
                market_query[market_query_len]=0;
            }
        }
        market_update_view();
#ifdef FALCON_QEMU_UI_GALLERY
        outb(0xE9,'q');outb(0xE9,(u8)('0'+market_view_count));
#endif
        return;
    }
    if(key=='r'||key=='R'||key==KEY_F5){
        market_refresh();market_update_view();return;
    }
    if(key=='c'||key=='C'){apps_open(18);return;}
    if(market_view_count==0)return;
    i32 row=market_selected_row();
    if(key==KEY_UP&&row>0)market_cursor=market_view[row-1];
    if(key==KEY_DOWN&&row+1<market_view_count)
        market_cursor=market_view[row+1];
    if(key=='d'||key=='D'){market_uninstall(market_cursor);return;}
    if(key=='u'||key=='U'){market_download(market_cursor);return;}
    if(key==KEY_ENTER){
        if(market_has_update(market_cursor))
            market_download(market_cursor);
        else if(market_installed(market_cursor))
            market_launch(market_cursor);
        else market_download(market_cursor);
    }
}
static void render_market(i32 wx,i32 wy,i32 ww,i32 wh,u32 frame)
{
    (void)frame;
    if(market_first_frame){outb(0xE9,'M');market_first_frame=false;}
    const i32 inset=20,rx=wx+inset,content=ww-2*inset;
    i32 mx,my;bool held;mouse_get(&mx,&my,&held);(void)held;
    bool clicked=wm_click_enabled();
    /* Top hero. UI reports real catalog state, not invented ratings or
     * install totals. This is not a native .exe / unrestricted app store. */
    aero_panel(rx,wy+8,content,87,17);
    gfx_round_rect(rx+16,wy+24,51,51,15,0x1AA68Eu);
    gfx_text_lg_centered(rx+41,wy+32,"+",0xFFFFFFu);
    gfx_text_lg(rx+82,wy+20,T("Discover","Kesfet"),aero_text());
    gfx_text(rx+84,wy+55,
        T("Curated FalconOS applications","FalconOS icin guvenli uygulamalar"),
        aero_dim());
    const i32 total=market_count();
    i32 installed=0,updates=0;
    for(i32 i=0;i<total;i++){
        if(market_installed(i))installed++;
        if(market_has_update(i))updates++;
    }
    char meter[30],tmp[12];
    k_itoa((u32)total,meter,10);k_strcat(meter," APPS");
    gfx_text(rx+content-160,wy+23,meter,aero_text());
    k_itoa((u32)installed,tmp,10);
    gfx_text(rx+content-160,wy+46,tmp,aero_accent());
    gfx_text(rx+content-143,wy+46,T(" installed"," kurulu"),aero_dim());

    const i32 search_y=wy+107;
    aero_card(rx,search_y,content,44,13,market_search_mode);
    gfx_circle_outline(rx+19,search_y+21,7,aero_accent());
    gfx_line(rx+24,search_y+26,rx+29,search_y+31,aero_accent());
    const char *hint=market_query_len?market_query:
        T("Search verified apps (F4)","Uygulama ara (F4)");
    market_trim(rx+38,search_y+13,hint,(content-230)/8,
                market_query_len?aero_text():aero_dim());
    const i32 add_x=rx+content-174;
    aero_chip(add_x,search_y+5,163,34,
        T("+ Review  F11","+ Inceleme F11"),false);
    if(clicked&&mx>=rx&&mx<add_x-6&&my>=search_y&&my<search_y+44){
        market_search_mode=true;(void)mouse_consume_click();clicked=false;
    }
    if(clicked&&mx>=add_x&&mx<add_x+163&&my>=search_y&&my<search_y+44){
        (void)mouse_consume_click();clicked=false;
#ifdef FALCON_NATIVE_MARKET
        market_review_requested=true;
#else
        market_publish_armed=true;market_publish_armed_cursor=-1;
#endif
    }

    const char *filters[]={"All","Installed","Updates","System","Dev","Work","Design"};
    const i32 tab_y=wy+161,gap=7,tab_w=(content-(MARKET_FILTERS-1)*gap)/MARKET_FILTERS;
    for(i32 i=0;i<MARKET_FILTERS;i++){
        i32 tx=rx+i*(tab_w+gap);
        aero_chip(tx,tab_y,tab_w,32,filters[i],market_category==i);
        if(clicked&&mx>=tx&&mx<tx+tab_w&&my>=tab_y&&my<tab_y+32){
            market_category=i;(void)mouse_consume_click();clicked=false;
        }
    }
    market_update_view();
    const i32 list_y=wy+207;
    i32 list_h=wh-295;
    if(list_h<89)list_h=89;
    const bool wide=ww>=870;
    const i32 list_w=wide?(content*56)/100:content;
    const i32 count=market_view_count;
    const i32 row_h=60;
    i32 visible=list_h/row_h;
    if(visible<1)visible=1;
    i32 current=market_selected_row();
    i32 first=current-visible/2;
    if(first<0)first=0;
    if(first>count-visible)first=count-visible;
    if(first<0)first=0;
    if(!count){
        aero_card(rx,list_y,list_w,94,14,false);
        gfx_text(rx+17,list_y+18,total?
            T("No matching applications","Eslesen uygulama yok"):
            T("Catalog unavailable or not synced","Katalog bagli degil"),aero_text());
        market_trim(rx+17,list_y+49,
            total?"Change the category or clear search (F9).":
                  "Connect QEMU Marketplace bridge, then refresh (F5).",
            (list_w-28)/8,aero_dim());
    }
    for(i32 row=first;row<count&&row<first+visible;row++){
        const i32 i=market_view[row],y=list_y+(row-first)*row_h;
        const bool selected=market_cursor==i;
        const bool hovered=clicked&&mx>=rx&&mx<rx+list_w&&
                           my>=y&&my<y+row_h-5;
        aero_card(rx,y,list_w,row_h-6,13,selected);
        const i32 tint=(market_kind(i)==1?0x238DC6u:
                       market_kind(i)==2?0x756BE8u:
                       market_kind(i)==3?0xE7A84Bu:
                       market_kind(i)==4?0xC478C5u:0x23AA81u);
        gfx_round_rect(rx+11,y+9,38,36,11,tint);
        gfx_text_centered(rx+30,y+17,"F",0xFFFFFFu);
        market_trim(rx+59,y+8,market_name(i),
                    (list_w-(wide?174:147))/8,aero_text());
        market_trim(rx+59,y+30,market_kind_label(market_kind(i)),
                    (list_w-(wide?174:147))/8,aero_dim());
        const char *action=market_has_update(i)?"UPDATE":
                           market_installed(i)?"OPEN":"GET";
        i32 bx=rx+list_w-86;
        aero_chip(bx,y+12,74,31,action,selected);
        if(hovered){
            market_cursor=i;
            if(mx>=bx&&mx<bx+74) {
                if(market_has_update(i)||!market_installed(i))market_download(i);
                else market_launch(i);
            }
            (void)mouse_consume_click();clicked=false;
        }
    }
    if(wide){
        const i32 dx=rx+list_w+14,dw=content-list_w-14;
        aero_panel(dx,list_y,dw,list_h>280?list_h:280,17);
        const i32 pick=market_cursor;
        if(pick>=0 && pick<total){
            const i32 kind=market_kind(pick);
            u32 color=kind==1?0x238DC6u:kind==2?0x756BE8u:
                      kind==3?0xE7A84Bu:kind==4?0xC478C5u:0x23AA81u;
            gfx_round_rect(dx+23,list_y+21,57,56,17,color);
            gfx_text_lg_centered(dx+51,list_y+32,"F",0xFFFFFFu);
            market_trim(dx+23,list_y+94,market_name(pick),(dw-42)/9,aero_text());
            gfx_text(dx+23,list_y+126,market_kind_label(kind),aero_accent());
            gfx_rect(dx+22,list_y+155,dw-44,1,aero_line());
            gfx_text(dx+23,list_y+170,T("ABOUT THIS APP","UYGULAMA HAKKINDA"),aero_dim());
            market_trim(dx+23,list_y+194,market_summary_known(pick),
                        (dw-45)/8,aero_text());
            gfx_text(dx+23,list_y+223,T("Version","Surum"),aero_dim());
            market_trim(dx+92,list_y+223,market_version(pick),14,aero_text());
            if(list_h>=365) {
                gfx_text(dx+23,list_y+259,"FAPP/1  |  SHA-256",aero_accent());
                gfx_text(dx+23,list_y+284,
                    T("Verified package. Limited command policy.",
                      "Dogrulanan paket. Sinirli komutlar."),aero_dim());
            }
            const i32 by=list_y+(list_h>320?list_h-61:297);
            const bool ready=market_installed(pick);
            const char *btn=market_has_update(pick)?
                T("Update selected","Secileni guncelle"):
                ready?T("Open application","Uygulamayi ac"):
                      T("Install application","Uygulamayi yukle");
            aero_chip(dx+22,by,dw-44,40,btn,true);
            if(clicked&&mx>=dx+22&&mx<dx+dw-22&&my>=by&&my<by+40){
                if(market_has_update(pick)||!ready)market_download(pick);
                else market_launch(pick);
                (void)mouse_consume_click();clicked=false;
            }
        }else{
            gfx_text(dx+24,list_y+29,T("SELECT AN APP","UYGULAMA SEC"),aero_dim());
        }
    }
    gfx_rect(rx,wy+wh-71,content,1,aero_line());
    const char *status=market_publish_armed?
       (market_publish_armed_cursor<0?
        "Publish Desktop/code.app.pkg? F10 confirm / Esc cancel":
        "Publish installed package? F10 confirm / Esc cancel"):
        market_status();
    market_trim(rx,wy+wh-58,status,(content-15)/8,aero_dim());
    gfx_text(rx,wy+wh-31,
        T("F5 Refresh   F4 Search   F8 Filter   Enter Install/Open   F9 Clear",
          "F5 Yenile   F4 Ara   F8 Filtre   Enter Yukle/Ac   F9 Temizle"),
        aero_dim());
#ifdef FALCON_QEMU_UI_GALLERY
    outb(0xE9,'m');outb(0xE9,'V');
#endif
}
/* ---- Codedium: native editable FAPP/1 source, file save and script preview --- */
#define CODE_CAP (FAPP_MAX_BYTES+1u)
static char code_text[CODE_CAP];
static i32 code_len, code_cursor,code_anchor=-1;
static bool code_ready,code_dirty,code_publish_armed,code_template_armed;
static bool code_review_input;
static char code_review_token[256];
static u32 code_review_len;
static bool code_pair_active;
static u32 code_pair_started;
static u8 code_pair_qr[qrcodegen_BUFFER_LEN_FOR_VERSION(12)];
static char code_pair_app[33],code_pair_digest[65];
static void code_review_wipe(void){
    k_explicit_bzero(code_review_token,sizeof code_review_token);code_review_len=0;code_review_input=false;
    code_pair_active=false;code_pair_started=0;k_memset(code_pair_qr,0,sizeof code_pair_qr);
    k_memset(code_pair_app,0,sizeof code_pair_app);k_memset(code_pair_digest,0,sizeof code_pair_digest);
}
/* Accept the 32-hex suffix as well as the canonical fp_ token. This
 * avoids the need to type an underscore on unusual keyboard layouts. */
static bool code_review_normalize(void){
    if(code_review_len==32){
        for(i32 i=31;i>=0;i--)code_review_token[i+3]=code_review_token[i];
        code_review_token[0]='f';code_review_token[1]='p';code_review_token[2]='_';code_review_len=35;code_review_token[35]=0;
    }
    for(u32 i=0;i<code_review_len;i++)if(code_review_token[i]>='A'&&code_review_token[i]<='Z')code_review_token[i]=(char)(code_review_token[i]+32);
    return falcon_review_token_valid(code_review_token);
}
static char code_undo[CODE_CAP], code_redo[CODE_CAP];
static i32 code_undo_len,code_redo_len,code_undo_cursor,code_redo_cursor;
static bool code_undo_valid,code_redo_valid;
static void code_checkpoint(void) {
    k_memcpy(code_undo,code_text,code_len+1);
    code_undo_len=code_len;code_undo_cursor=code_cursor;
    code_undo_valid=true;code_redo_valid=false;
}
static void code_history_apply(bool undo) {
    if(undo&&!code_undo_valid)return;
    if(!undo&&!code_redo_valid)return;
    char *src=undo?code_undo:code_redo;
    char *dst=undo?code_redo:code_undo;
    i32 *sl=undo?&code_undo_len:&code_redo_len;
    i32 *sc=undo?&code_undo_cursor:&code_redo_cursor;
    i32 *dl=undo?&code_redo_len:&code_undo_len;
    i32 *dc=undo?&code_redo_cursor:&code_undo_cursor;
    k_memcpy(dst,code_text,code_len+1);*dl=code_len;*dc=code_cursor;
    k_memcpy(code_text,src,*sl+1);code_len=*sl;code_cursor=*sc;code_anchor=-1;
    if(undo){code_undo_valid=false;code_redo_valid=true;}
    else{code_redo_valid=false;code_undo_valid=true;}
    code_dirty=true;
}
static const char *code_status = "F5 Save | F6 Run | F7 Export | F9 Preview | F11 Template";
static void code_init(void)
{
    if (code_ready) return;
    code_ready = true;
    shfs_init();
    shfs_ent_t *file = shfs_lookup("/home/falcon/Desktop/project.fsh");
    const char *sample = "# app-id: codedium-demo\n# app-name: Codedium Demo\n# app-version: 1.0.0\n# app-summary: Built inside FalconOS\nclear\necho Hello from Codedium\nuname\n";
    const char *source = (file && !file->is_dir) ? file->data : sample;
    i32 disklen = codedium_project_load(code_text, CODE_CAP);
    if (disklen > 0) source = code_text;
    i32 n = k_strlen(source);
    if (n >= CODE_CAP) n = CODE_CAP - 1;
    k_memcpy(code_text, source, n);
    code_text[n] = 0;
    code_cursor = code_len = n;
#ifdef FALCON_QEMU_BROWSER_TEST
    {const char*tag="\nCODEDIUM:EDITOR-READY\n";while(*tag)outb(0xe9,(u8)*tag++);}
#endif
}
static void code_save(void)
{
    shfs_ent_t *file = shfs_open_w_abs("/home/falcon/Desktop/project.fsh", false);
    if (!file) { code_status = "Save error: RAM file system is full"; return; }
    k_memcpy(file->data, code_text, code_len + 1);
    file->len = code_len;
    code_dirty=false;
    code_status = codedium_project_save(code_text, code_len)
        ? "Saved project to RAM and safe FalconOS disk"
        : "Saved in RAM only (no safe disk selected)";
}
static void code_run(void)
{
    /* Preview has its own variables; validate every line before executing. */
    if(!fapp_ui_validate(code_text,(u32)code_len)){code_status="Invalid GUI directive";return;}
    fsdk_state preview={0};fui_spec ui={0};
    for(i32 at=0;at<code_len;){i32 end=at;while(end<code_len&&code_text[end]!='\n')end++;
        if(fui_parse(&ui,code_text+at,(u32)(end-at))<0){code_status="Invalid UI directive";return;}
        at=end+1;
    }
    if(!fui_init_inputs(&ui,&preview)){code_status="Text field initialization failed";return;}
    for(i32 pass=0;pass<2;pass++){
        if(pass==1)term_init();
        for(i32 at=0;at<code_len;){
            char line[184];i32 n=0;
            while(at+n<code_len && code_text[at+n]!='\n' && n<182)n++;
            if(at+n<code_len && code_text[at+n]!='\n'){
                code_status="Script line exceeds 182 chars";return;
            }
            k_memcpy(line,code_text+at,n);line[n]=0;
            if(n && line[0]!='#'){
                if(pass==0 && !market_line_allowed(line,n)){
                    code_status="Unsafe command denied before execution";return;
                }
                if(pass==1&&!fapp_command(line,&preview)){code_status="SDK runtime error: execution stopped";apps_open(5);return;}
            }
            at+=n;
            if(at<code_len && code_text[at]=='\n')at++;
        }
    }
    code_status="Validated and executed in built-in Terminal";
    apps_open(5);
}
static bool code_export(void)
{
    static char pkg[SHFS_FBYTES];
    u32 bytes=0;
    if (!codedium_build_pkg(code_text,(u32)code_len,pkg,
                            sizeof pkg,&bytes)) {
        code_status = "Export failed: check # app-* metadata, commands or 8 KiB limit";
#ifdef FALCON_QEMU_BROWSER_TEST
        {const char*tag="\nCODEDIUM:EXPORT-INVALID\n";while(*tag)outb(0xe9,(u8)*tag++);}
#endif
        return false;
    }
    shfs_ent_t *file = shfs_open_w_abs("/home/falcon/Desktop/code.app.pkg", false);
    if (!file) {
        code_status = "Export failed: guest RAM file system is full"; return false;
    }
    k_memcpy(file->data,pkg,bytes+1);
    file->len=bytes;
#ifdef FALCON_QEMU_BROWSER_TEST
    {u8 digest[32];char hex[65];sha256_hash((const u8*)pkg,bytes,digest);hex_encode(digest,32,hex);const char*tag="\nCODEDIUM:EXPORTED sha256=";while(*tag)outb(0xe9,(u8)*tag++);for(u32 j=0;hex[j];j++)outb(0xe9,(u8)hex[j]);outb(0xe9,'\n');}
#endif
    code_status = pfs_mounted()&&pfs_flush_all()?"Exported code.app.pkg to Desktop and disk":"Exported code.app.pkg to Desktop (RAM only)";
#ifdef FALCON_QEMU_UI_GALLERY
    outb(0xE9,'E'); /* package actually built and written */
#endif
    return true;
}
/* Generate a device-only 128-bit verifier. QR contains only its hash and
 * the exact exported public package identity. No credential travels to phone. */
static bool code_pair_start(void){
    code_review_wipe();code_review_input=true;
    if(!code_export())return false;
    shfs_ent_t*f=shfs_lookup("/home/falcon/Desktop/code.app.pkg");
    if(!f||f->is_dir||!market_validate_app_pkg(f->data,f->len)){code_status="Invalid application package";return false;}
    u8 entropy[16],hash[32];char id[65],url[256];static u8 temp[qrcodegen_BUFFER_LEN_FOR_VERSION(12)];
    if(!fp_entropy(entropy,sizeof entropy)){code_status="Secure random unavailable; use manual code";return false;}
    k_strcpy(code_review_token,"fp_");hex_encode(entropy,sizeof entropy,code_review_token+3);
    k_explicit_bzero(entropy,sizeof entropy);code_review_len=35;
    sha256_hash((const u8*)code_review_token,35,hash);hex_encode(hash,32,id);
    sha256_hash((const u8*)f->data,f->len,hash);hex_encode(hash,32,code_pair_digest);
    k_explicit_bzero(hash,sizeof hash);
    u32 n=0;for(const char*p=f->data+10;*p&&*p!='\n'&&n<32;p++)code_pair_app[n++]=*p;code_pair_app[n]=0;
    k_strcpy(url,"https://publish.falconos.tech/pair?id=");k_strcat(url,id);k_strcat(url,"&pkg=");k_strcat(url,code_pair_digest);k_strcat(url,"&app=");k_strcat(url,code_pair_app);
    if(!qrcodegen_encodeText(url,temp,code_pair_qr,qrcodegen_Ecc_MEDIUM,1,12,qrcodegen_Mask_AUTO,false)){
        code_review_wipe();code_review_input=true;code_status="QR encoding failed; use manual code";return false;
    }
    code_pair_active=true;code_pair_started=pit_ms();code_status="Scan QR, approve on phone, then press Enter.";
    return true;
}
static const char code_dashboard_template[]=
"# app-id: dashboard-studio\n"
"# app-name: Dashboard Studio\n"
"# app-version: 1.3.0\n"
"# app-summary: Native live dashboard\n"
"#ui:theme=midnight\n"
"#ui:accent=teal\n"
"#ui:layout=grid\n"
"#ui:badge=LOCAL WORKSPACE\n"
"#ui:title=Project Dashboard\n"
"#ui:text=Track tasks and progress in real time.\n"
"#ui:card=Completed tasks|@done\n"
"#ui:card=Total tasks|100\n"
"#ui:progress=Project progress|@done|100\n"
"#ui:note=All state remains inside this application.\n"
"#ui:button=Complete 25 tasks|add done 25\n"
"#ui:button=Reset progress|let done 25\n"
"#ui:button=Limit to 100|clamp done 0 100\n"
"#ui:button=Show values|vars\n"
"let done 25\n"
"echo Dashboard ready\n";
static void code_preview_gui(void){
    static char package[SHFS_FBYTES];u32 bytes=0;
    if(!codedium_build_pkg(code_text,(u32)code_len,package,sizeof package,&bytes)){
        code_status="Preview rejected: check metadata, GUI directives and commands";return;
    }
    code_status=fapp_launch_data("CodeDium in-memory preview",FAPP_RUNNER_APP_ID,package,bytes)?
        "Preview launched (not saved or published)":"Preview stopped on validation/runtime error";
}
static void code_load_template(void){
    if(!code_template_armed){code_template_armed=true;code_status="F11 again replaces editor text; Ctrl+Z restores it";return;}
    code_template_armed=false;code_checkpoint();
    k_memcpy(code_text,code_dashboard_template,sizeof code_dashboard_template);
    code_cursor=code_len=(i32)sizeof code_dashboard_template-1;code_anchor=-1;code_dirty=true;
    code_status="Dashboard template loaded | F9 opens native preview";
#ifdef FALCON_QEMU_BROWSER_TEST
    {const char*t="\nCODEDIUM:TEMPLATE-LOADED\n";while(*t)outb(0xe9,(u8)*t++);}
#endif
}
/* Source-backed component designer: every change passes the package builder. */
#define CODE_DESIGN_ITEMS (FUI_WIDGETS+FSDK_BUTTONS)
typedef struct {i32 start,end;char label[65];} code_design_item;
static bool code_design_scan(fui_spec*u,code_design_item*items,i32*count){
    k_memset(u,0,sizeof *u);*count=0;
    for(i32 at=0;at<code_len;){
        i32 end=at;while(end<code_len&&code_text[end]!='\n')end++;
        i32 n=end-at;u32 before=u->count;
        if(fui_parse(u,code_text+at,(u32)n)<0)return false;
        bool button=n>11&&!k_strncmp(code_text+at,"#ui:button=",11);
        if(u->count!=before||button){
            if(*count>=(i32)CODE_DESIGN_ITEMS)return false;
            code_design_item*item=&items[(*count)++];item->start=at;item->end=end<code_len?end+1:end;
            if(button){
                i32 len=0;while(11+len<n&&code_text[at+11+len]!='|'&&len<64)len++;
                k_memcpy(item->label,code_text+at+11,(u32)len);item->label[len]=0;
            }else k_strcpy(item->label,u->widgets[before].label);
        }at=end+1;
    }return true;
}
static char design_candidate[CODE_CAP],design_package[SHFS_FBYTES];
static bool code_design_commit(i32 n){
    u32 bytes=0;
    if(n<1||n>=(i32)sizeof design_candidate)return false;
    design_candidate[n]=0;
    if(!codedium_build_pkg(design_candidate,(u32)n,design_package,sizeof design_package,&bytes)){
        code_status="Drop rejected: source, package or component limit";return false;
    }
    code_checkpoint();k_memcpy(code_text,design_candidate,(u32)n+1);
    code_cursor=code_len=n;code_anchor=-1;code_dirty=true;code_status="Design updated | F9 Preview | Ctrl+Z Undo";
#ifdef FALCON_QEMU_BROWSER_TEST
    {const char*t="\nCODEDIUM:DESIGN-UPDATED\n";while(*t)outb(0xe9,(u8)*t++);}
#endif
    return true;
}
static void code_design_add(i32 kind){
    static const char*const palette[]={
      "#ui:card=Value|0\n","#ui:progress=Progress|25|100\n",NULL,
      "#ui:canvas=Drawing\n#ui:rect=100|100|350|650|#3478E6\n#ui:circle=720|500|200|#E87945\n#ui:line=50|900|950|900|#50D8B0\n",
      "#ui:note=Your application note\n","#ui:button=Action|echo Action selected\n"};
    if(kind<0||kind>=6)return;
    fui_spec u;code_design_item items[CODE_DESIGN_ITEMS];i32 count;
    if(!code_design_scan(&u,items,&count)){code_status="Fix existing UI directives in source";return;}
    char field[80];const char*text=palette[kind];
    if(kind==2){
        if(u.input_count>=FSDK_TEXT_FIELDS){code_status="Four text fields maximum";return;}
        bool found=false;
        for(i32 num=1;num<=4;num++){
            char name[]="field1";name[5]=(char)('0'+num);bool used=false;
            for(u32 i=0;i<u.count;i++)if(u.widgets[i].kind==FUI_INPUT&&!k_strcmp(u.widgets[i].operand,name))used=true;
            if(!used){k_strcpy(field,"#ui:input=Text input|");k_strcat(field,name);k_strcat(field,"\n");found=true;break;}
        }
        if(!found)return;text=field;
    }
    i32 n=code_len,add=k_strlen(text);
    if(n+add+2>=(i32)CODE_CAP){code_status="Source capacity reached";return;}
    k_memcpy(design_candidate,code_text,(u32)n);
    if(n&&design_candidate[n-1]!='\n')design_candidate[n++]='\n';
    k_memcpy(design_candidate+n,text,(u32)add);
    (void)code_design_commit(n+add);
}
static void code_design_swap(i32 first,i32 second){
    fui_spec u;code_design_item items[CODE_DESIGN_ITEMS];i32 count;
    if(!code_design_scan(&u,items,&count)||first<0||second<0||first>=count||second>=count||first==second)return;
    if(first>second){i32 tmp=first;first=second;second=tmp;}
    code_design_item a=items[first],b=items[second];
    if(code_text[a.end-1]!='\n'||code_text[b.end-1]!='\n'){code_status="Add newline before moving last component";return;}
    i32 n=0;
    k_memcpy(design_candidate+n,code_text,(u32)a.start);n+=a.start;
    k_memcpy(design_candidate+n,code_text+b.start,(u32)(b.end-b.start));n+=b.end-b.start;
    k_memcpy(design_candidate+n,code_text+a.end,(u32)(b.start-a.end));n+=b.start-a.end;
    k_memcpy(design_candidate+n,code_text+a.start,(u32)(a.end-a.start));n+=a.end-a.start;
    k_memcpy(design_candidate+n,code_text+b.end,(u32)(code_len-b.end));n+=code_len-b.end;
    (void)code_design_commit(n);
}
static void code_range(i32 *first,i32 *last){
    i32 a=code_anchor>=0&&code_anchor<=code_len?code_anchor:code_cursor;
    *first=a<code_cursor?a:code_cursor;*last=a>code_cursor?a:code_cursor;
}
static bool code_replace(i32 first,i32 last,const char *src,i32 n){
    if(!fc_edit_fits(code_len,CODE_CAP,first,last,src,n,1,1))return false;
    code_checkpoint();
    if(!fc_edit_replace(code_text,&code_len,CODE_CAP,first,last,src,n,1,1))return false;
    code_cursor=first+n;code_anchor=-1;code_dirty=true;return true;
}
static void code_input_key(i32 key)
{
    code_init();
    if(key!=KEY_F11)code_template_armed=false;
    if(code_review_input){
        if(key==KEY_F4){(void)code_pair_start();return;}
        if(code_pair_active&&key==KEY_ESC){code_review_wipe();code_status="Review cancelled";return;}
        if(code_pair_active&&key!=KEY_ENTER)return;
        if(code_pair_active&&(u32)(pit_ms()-code_pair_started)>=600000u){
            code_review_wipe();code_review_input=true;code_status="QR expired. Press F4 for a new QR.";return;
        }
        if(kbd_mod_state()&KMOD_CTRL){
            if(key=='v'||key=='V'){
                if(!fc_review_code(os_clip.text,os_clip.len)){
                    code_status="Clipboard does not contain a valid review code";return;
                }
                k_explicit_bzero(code_review_token,sizeof code_review_token);
                k_memcpy(code_review_token,os_clip.text,(u32)os_clip.len);
                code_review_len=(u32)os_clip.len;code_review_token[code_review_len]=0;
                fc_clip_clear(&os_clip);
                code_status="Code pasted. Press Enter to submit.";
            }else if(key=='a'||key=='A'){
                k_explicit_bzero(code_review_token,sizeof code_review_token);code_review_len=0;
            }
            return; /* Never copy or log the masked token. */
        }
        if(key==KEY_ESC){code_review_wipe();code_status="Review cancelled";return;}
        if(key==KEY_BACKSPACE){if(code_review_len)code_review_token[--code_review_len]=0;return;}
        if(key==KEY_ENTER){
            if(!code_review_normalize()){
                code_status="Enter a 10-character code or a legacy fp_ code";
#ifdef FALCON_QEMU_BROWSER_TEST
                {const char*tag="\nCODEDIUM:CODE-INVALID\n";while(*tag)outb(0xe9,(u8)*tag++);}
#endif
                return;
            }
            if(code_export()){
                shfs_ent_t*file=shfs_lookup("/home/falcon/Desktop/code.app.pkg");
                if(file&&!file->is_dir){
                    code_status="Submitting public review over verified TLS...";
                    gfx_present();
                    bool sent=market_review_submit(file->data,file->len,code_review_token);
                    code_status=market_review_status();
                    if(code_pair_active&&!sent){code_status="Not submitted. Approve on phone and retry Enter, or Esc.";return;}
#ifdef FALCON_QEMU_BROWSER_TEST
                    /* Only a result marker. Never log code, request or response. */
                    const char*tag=sent?"\nCODEDIUM:REVIEW-CREATED\n":"\nCODEDIUM:REVIEW-FAILED\n";while(*tag)outb(0xe9,(u8)*tag++);
                    if(!sent){tag="CODEDIUM:REVIEW-STATUS ";while(*tag)outb(0xe9,(u8)*tag++);tag=code_status;for(u32 i=0;i<100&&tag&&tag[i];i++)outb(0xe9,(u8)tag[i]);outb(0xe9,'\n');}
#else
                    (void)sent;
#endif
                }
            }
            code_review_wipe();return;
        }
        if(code_review_len<35u&&((key>='a'&&key<='z')||(key>='A'&&key<='Z')||(key>='0'&&key<='9')||key=='_')){
            code_review_token[code_review_len++]=(char)key;code_review_token[code_review_len]=0;
        }
        return;
    }
    if((kbd_mod_state()&KMOD_CTRL)&&(key=='d'||key=='D')){code_designer=!code_designer;code_drag=-1;return;}
    if(key==KEY_ESC&&code_designer){code_designer=false;code_drag=-1;return;}
    if (key == KEY_F5) { code_save(); return; }
    if (key == KEY_F6) { code_run(); return; }
    if (key == KEY_F7) { (void)code_export(); return; }
    if (key == KEY_F9) { code_preview_gui(); return; }
    if (key == KEY_F11) { code_load_template(); return; }
    if (key == KEY_F8) { fsdk_state help={0};term_init();(void)fsdk_exec(&help,"sdkhelp",7,term_push);apps_open(5);return; }
    if (key == KEY_F10) {
#ifdef FALCON_NATIVE_MARKET
        code_review_wipe();code_review_input=true;code_status="F4: phone QR pairing | or enter a manual code";
#ifdef FALCON_QEMU_BROWSER_TEST
        {const char*tag="\nCODEDIUM:REVIEW-FORM\n";while(*tag)outb(0xe9,(u8)*tag++);}
#endif
        return;
#else
        if(!code_publish_armed){
            code_publish_armed=true;
            code_status="Publish to GitHub Releases? Press F10 again to confirm.";
        }else{
            code_publish_armed=false;
            if(code_export()){
                shfs_ent_t *file=shfs_lookup("/home/falcon/Desktop/code.app.pkg");
                if(file&&!file->is_dir&&market_publish_package(file->data,file->len))
                    code_status="Upload submitted to host bridge. See Discover status.";
                else code_status=market_publish_status();
            }
        }
        return;
#endif
    }
    if (key == KEY_ESC && code_publish_armed) {
        code_publish_armed=false;
        code_status="GitHub publish cancelled.";return;
    }
    u32 mods=kbd_mod_state();
    if(!code_designer&&(mods&KMOD_CTRL)){
        i32 first,last;code_range(&first,&last);
        if(key=='a'||key=='A'){code_anchor=0;code_cursor=code_len;return;}
        if(key=='c'||key=='C'||key=='x'||key=='X'){
            if(last>first&&fc_clip_set(&os_clip,code_text+first,last-first,0)){
                if(key=='x'||key=='X')(void)code_replace(first,last,"",0);
                code_status=(key=='x'||key=='X')?"Selection cut":"Selection copied";
            }else code_status="Select text with Shift+arrows or Ctrl+A";
            return;
        }
        if(key=='v'||key=='V'){
            if(os_clip.len&&!os_clip.sensitive&&code_replace(first,last,os_clip.text,os_clip.len))
                code_status="Clipboard pasted";
            else code_status="Clipboard empty, protected, invalid or too large";
            return;
        }
    }
    bool move=key==KEY_UP||key==KEY_DOWN||key==KEY_LEFT||key==KEY_RIGHT||key==KEY_HOME||key==KEY_END;
    if(move){if(mods&KMOD_SHIFT){if(code_anchor<0)code_anchor=code_cursor;}else code_anchor=-1;}
    if(mods & KMOD_CTRL) {
        if(key=='z'||key=='Z'){code_history_apply(true);return;}
        if(key=='y'||key=='Y'){code_history_apply(false);return;}
        if(key=='s'||key=='S'){code_save();return;}
        if(key==KEY_HOME){code_cursor=0;return;}
        if(key==KEY_END){code_cursor=code_len;return;}
    }
    if(code_designer){if(key>='1'&&key<='6')code_design_add(key-'1');return;}
    if (key == KEY_UP || key == KEY_DOWN) {
        i32 start = code_cursor;
        while (start > 0 && code_text[start - 1] != '\n') start--;
        i32 column = code_cursor - start;
        if (key == KEY_UP && start > 0) {
            i32 previous_end = start - 1;
            i32 previous_start = previous_end;
            while (previous_start > 0 && code_text[previous_start - 1] != '\n')
                previous_start--;
            i32 width = previous_end - previous_start;
            code_cursor = previous_start + (column < width ? column : width);
        } else if (key == KEY_DOWN) {
            i32 end = code_cursor;
            while (end < code_len && code_text[end] != '\n') end++;
            if (end < code_len) {
                i32 next_start = end + 1, next_end = next_start;
                while (next_end < code_len && code_text[next_end] != '\n') next_end++;
                i32 width = next_end - next_start;
                code_cursor = next_start + (column < width ? column : width);
            }
        }
        return;
    }
    if (key == KEY_LEFT && code_cursor > 0) { code_cursor--; return; }
    if (key == KEY_RIGHT && code_cursor < code_len) { code_cursor++; return; }
    if (key == KEY_HOME) {
        while (code_cursor > 0 && code_text[code_cursor - 1] != '\n') code_cursor--;
        return;
    }
    if (key == KEY_END) {
        while (code_cursor < code_len && code_text[code_cursor] != '\n') code_cursor++;
        return;
    }
    i32 first,last;code_range(&first,&last);
    if(key==KEY_BACKSPACE){
        if(first==last&&first>0)first--;
        if(first<last)(void)code_replace(first,last,"",0);
        return;
    }
    if(key==KEY_DEL){
        if(first==last&&last<code_len)last++;
        if(first<last)(void)code_replace(first,last,"",0);
        return;
    }
    if(mods&KMOD_CTRL)return;
    char c=0;
    if(key==KEY_ENTER)c='\n';
    else if(key==KEY_TAB)c=' ';
    else if(key>=32&&key<127)c=(char)key;
    if(c)(void)code_replace(first,last,&c,1);
}
static void code_designer_render(i32 wx,i32 wy,i32 ww,i32 wh){
    i32 left=wx+20,top=wy+90,bottom=wy+wh-44;
    i32 pw=ww>=640?182:136,rx=left+pw+12,rw=ww-pw-52;
    if(rw<120||bottom-top<160)return;
    gfx_round_rect(left,top,pw,bottom-top,10,0x192531);
    gfx_round_rect(rx,top,rw,bottom-top,10,0x101820);
    gfx_text(left+12,top+10,"COMPONENTS",0xB4C4D5);
    gfx_text(rx+12,top+10,"LAYOUT - drag to reorder",0xDCEBFA);
    i32 mx,my;bool held;mouse_get(&mx,&my,&held);
    bool interactive=!wm_passive_paint&&!wm_modal&&active_app==CODEDIUM_APP_ID;
    bool click=interactive&&wm_click_enabled();
    const char*const labels[]={"1 Card","2 Progress","3 Text input","4 Canvas","5 Note","6 Button"};
    i32 row=(bottom-top-40)/6;if(row>40)row=40;
    for(i32 i=0;i<6;i++){
        i32 y=top+33+i*row;bool hover=mx>=left+8&&mx<left+pw-8&&my>=y&&my<y+row-4;
        gfx_round_rect(left+8,y,pw-16,row-4,6,hover||code_drag==i?0x246A83:0x263846);
        market_trim(left+15,y+6,labels[i],(pw-30)/8,0xFFFFFF);
        if(click&&hover){(void)mouse_consume_click();click=false;code_drag=i;}
    }
    fui_spec u;code_design_item items[CODE_DESIGN_ITEMS];i32 count=0;
    bool valid=code_design_scan(&u,items,&count);
    i32 cols=rw>=420?2:1,cell=(rw-24-(cols-1)*8)/cols;
    i32 rows=(count+cols-1)/cols;if(rows<1)rows=1;
    i32 rh=(bottom-top-48)/rows;if(rh>48)rh=48;if(rh<20)rh=20;
    i32 target=-1;
    if(valid){
        for(i32 i=0;i<count;i++){
            i32 x=rx+12+(i%cols)*(cell+8),y=top+34+(i/cols)*rh;
            if(y+rh>bottom-4)break;
            bool hover=mx>=x&&mx<x+cell&&my>=y&&my<y+rh-4;
            if(hover)target=i;
            gfx_round_rect(x,y,cell,rh-4,6,hover||code_drag==100+i?0x24556C:0x243646);
            market_trim(x+8,y+4,items[i].label,(cell-16)/8,0xF1F6FC);
            if(click&&hover){(void)mouse_consume_click();click=false;code_drag=100+i;}
        }
        if(!count)gfx_text(rx+15,top+54,"Drop a component here",0xB4C4D5);
    }else gfx_text(rx+15,top+54,"Fix UI syntax in source",0xE88C9A);
    if(interactive&&code_drag>=0){
        if(held){
            if(mx>=rx&&mx<rx+rw&&my>=top&&my<bottom)gfx_round_outline(rx+3,top+3,rw-6,bottom-top-6,8,0x2DD4BF);
        }else{
            i32 drag=code_drag;code_drag=-1;
            if(mx>=rx&&mx<rx+rw&&my>=top&&my<bottom){
                if(drag<6)code_design_add(drag);
                else if(target>=0)code_design_swap(drag-100,target);
            }
        }
    }
    market_trim(left,bottom+10,code_status,(ww-40)/8,PAL_TEXT_DIM);
}
static void render_codedium(i32 wx,i32 wy,i32 ww,i32 wh,u32 frame)
{
    (void)frame;
    code_init();
    section(wx,wy,"Codedium Studio","SDK 1.4 | Ctrl+A/C/X/V | Ctrl+D Designer | F9 Preview");
    if(code_review_input&&!wm_passive_paint){
        i32 x=wx+24,y=wy+60,w=ww-48;
        if(code_pair_active){
            i32 available=wh-150;if(available<100)available=100;
            i32 size=qrcodegen_getSize(code_pair_qr),scale=available/(size+8);
            if(scale>5)scale=5;if(scale<1)scale=1;
            if((size+8)*scale>w-32)scale=(w-32)/(size+8);
            if(scale<1)scale=1;
            i32 side=(size+8)*scale,qx=x+(w-side)/2,qy=y+70;
            gfx_round_rect(x,y,w,wh-75,12,0x14243Bu);
            gfx_text_lg(x+16,y+10,"Scan to approve on phone",0xFFFFFFu);
            gfx_text(x+16,y+39,code_pair_app,0xD5E7FFu);
            gfx_rect(qx,qy,side,side,0xFFFFFFu);
            for(i32 yy=0;yy<size;yy++)for(i32 xx=0;xx<size;xx++)if(qrcodegen_getModule(code_pair_qr,xx,yy))
                gfx_rect(qx+(xx+4)*scale,qy+(yy+4)*scale,scale,scale,0);
            gfx_text(x+16,qy+side+8,"After phone approval: Enter submits | Esc cancels",0xD5E7FFu);
            gfx_text(x+16,qy+side+28,code_status,0xB9D1EAu);
            return;
        }
        gfx_round_rect(x,y,w,204,12,0x14243Bu);
        gfx_text_lg(x+16,y+12,"Submit application for review",0xFFFFFFu);
        gfx_text(x+16,y+47,"PUBLIC source on FalconOS-Marketplace.",0xD5E7FFu);
        gfx_text(x+16,y+68,"F4: scan phone QR | Manual: publish.falconos.tech",0xB9D1EAu);
        gfx_round_rect(x+16,y+94,w-32,34,7,0x253C59u);
        char masked[49];u32 n=code_review_len>48?48:code_review_len;
        for(u32 i=0;i<n;i++)masked[i]='*';masked[n]=0;
        gfx_text(x+23,y+104,masked,0xFFFFFFu);
        gfx_text(x+16,y+143,"Ctrl+V: paste code  |  Enter: submit  |  Esc: cancel",0xD5E7FFu);
        gfx_text(x+16,y+169,code_status,0xB9D1EAu);return;
    }
    if(code_designer){
        i32 mx,my;bool held;mouse_get(&mx,&my,&held);(void)held;
        gfx_round_rect(wx+20,wy+47,128,32,8,0x3478E6);gfx_text(wx+28,wy+56,"Source Ctrl+D",0xFFFFFF);
        gfx_round_rect(wx+160,wy+47,128,32,8,0x187DB6);gfx_text(wx+168,wy+56,"Preview F9",0xFFFFFF);
        if(wm_click_enabled()&&my>=wy+47&&my<wy+79){
            if(mx>=wx+20&&mx<wx+148){(void)mouse_consume_click();code_designer=false;code_drag=-1;return;}
            if(mx>=wx+160&&mx<wx+288){(void)mouse_consume_click();code_drag=-1;code_preview_gui();return;}
        }
        code_designer_render(wx,wy,ww,wh);return;
    }
    /* Toolbar performs real actions; not placeholder or static artwork. */
    const char *names[]={"Save F5","Run F6","Export F7","Preview F9","Template F11","Design ^D","Review F10"};
    const u32 tones[]={0x3478E6u,0x19A680u,0x8862D7u,0x187DB6u,0x7857B3u,0x246A83u,0x167B54u};
    i32 mx,my;bool held;mouse_get(&mx,&my,&held);(void)held;
    bool clicked=wm_click_enabled();
    i32 columns=ww>=900?7:ww>=650?4:3,cell=(ww-42)/columns;if(cell>136)cell=136;
    for(i32 i=0;i<7;i++){
        i32 x=wx+21+(i%columns)*cell, y=wy+47+(i/columns)*39;
        bool hover=mx>=x&&mx<x+cell-6&&my>=y&&my<y+34;
        gfx_round_rect_a(x,y,cell-6,34,8,hover?PAL_ACCENT:tones[i],255);
        gfx_text_centered(x+(cell-6)/2,y+11,names[i],0xFFFFFFu);
        if(clicked&&hover){
            (void)mouse_consume_click();clicked=false;
            if(i!=4)code_template_armed=false;
            if(i==0)code_save();
            else if(i==1)code_run();
            else if(i==2)(void)code_export();
            else if(i==3)code_preview_gui();
            else if(i==4)code_load_template();
            else if(i==5){code_designer=true;code_drag=-1;}
            else code_input_key(KEY_F10);
        }
    }
    i32 offset=((7+columns-1)/columns-1)*39;
    i32 top=wy+91+offset;
    i32 area=wh-149-offset;if(area<40)area=40;
    gfx_round_rect(wx+18,top,ww-36,area,10,0x101A2Cu);
    gfx_rect(wx+20,top+2,38,area-4,0x1B2942u);
    i32 line=0,cursor_line=0,cursor_col=0;
    for(i32 j=0;j<code_cursor;j++){
        if(code_text[j]=='\n'){cursor_line++;cursor_col=0;}
        else cursor_col++;
    }
    i32 visible=(area-13)/19;
    if(visible<1)visible=1;
    i32 first=cursor_line>=visible?cursor_line-visible+1:0;
    char buf[184];
    i32 max_chars=(ww-102)/8;if(max_chars<1)max_chars=1;
    if(max_chars>=(i32)sizeof buf)max_chars=(i32)sizeof buf-1;
    for(i32 start=0;start<=code_len;){
        i32 end=start;while(end<code_len&&code_text[end]!='\n')end++;
        if(line>=first&&line<first+visible){
            i32 y=top+9+(line-first)*19;
            i32 skip=line==cursor_line&&cursor_col>=max_chars?cursor_col-max_chars+1:0;
            i32 n=end-start-skip;if(n<0)n=0;if(n>max_chars)n=max_chars;
            if(n)k_memcpy(buf,code_text+start+skip,(u32)n);buf[n]=0;
            if(line==cursor_line)gfx_rect_a(wx+59,y-2,ww-80,19,0x306ABBu,58);
            i32 sel_a,sel_b;code_range(&sel_a,&sel_b);
            i32 vis_a=start+skip,vis_b=vis_a+n;
            if(sel_a<vis_a)sel_a=vis_a;if(sel_b>vis_b)sel_b=vis_b;
            if(sel_b>sel_a)gfx_rect_a(wx+66+(sel_a-vis_a)*8,y-2,(sel_b-sel_a)*8,19,0x246ABBu,220);
            char num[12];k_itoa(line+1,num,10);gfx_text(wx+27,y,num,PAL_TEXT_FAINT);
            u32 syntax=code_text[start]=='#'?0x78B69Au:0xDDE7FFu;
            if(end-start>=4&&!k_strncmp(code_text+start,"#ui:",4))syntax=0x9BC9FFu;
            gfx_text(wx+66,y,buf,syntax);
            if(line==cursor_line){i32 x=wx+66+(cursor_col-skip)*8;if(x<wx+ww-27)gfx_rect(x,y+15,8,2,PAL_ACCENT);}
        }
        if(end==code_len)break;
        start=end+1;line++;
    }
    /* Bottom status follows the real cursor and unsaved-project state. */
    i32 footer=wy+wh-43;
    gfx_rect(wx+19,footer,ww-38,1,PAL_HAIRLINE);
    char line_text[16],col_text[16],bytes_text[16];
    k_itoa(cursor_line+1,line_text,10);
    k_itoa(cursor_col+1,col_text,10);
    k_itoa(code_len,bytes_text,10);
    market_trim(wx+23,footer+9,code_status,(ww-(ww>=750?230:45))/8,PAL_TEXT_DIM);
    if(ww>=750){
        gfx_text(wx+ww-199,footer+9,"Ln",PAL_TEXT_FAINT);
        gfx_text(wx+ww-170,footer+9,line_text,PAL_TEXT);
        gfx_text(wx+ww-135,footer+9,"Col",PAL_TEXT_FAINT);
        gfx_text(wx+ww-98,footer+9,col_text,PAL_TEXT);
        gfx_text(wx+ww-61,footer+9,bytes_text,PAL_TEXT_FAINT);
        gfx_text(wx+ww-33,footer+9,"B",PAL_TEXT_FAINT);
    }
}

/* Dedicated application window for downloaded executable .app.pkg files.
 * Independently composited by Contour WM, with user app name, icon,
 * actual interpreter output, app source and Close button. */
/* Native declarative dashboard. Live components read only local SDK values. */
typedef struct {u32 bg,surface,sub,text,muted,accent,ink,line;} fapp_colors;
static fapp_colors fapp_modern_colors(const fui_spec*u){
    bool dark=u->theme==2||(u->theme!=3&&aero_dark());
    const u32 bright[]={0x58A6FFu,0x2DD4BFu,0xC4A2FFu,0xFBBF24u,0xFB8AA8u};
    const u32 deep[]={0x155CC0u,0x08766Bu,0x7140C4u,0x995900u,0xB72B57u};
    u32 n=u->accent?u->accent-1:0;if(n>4)n=0;
    if(dark)return (fapp_colors){0x101820,0x192531,0x243646,0xF1F6FC,0xADBDCC,bright[n],0x101820,0x324452};
    return (fapp_colors){0xEFF4F8,0xFFFFFF,0xE3ECF2,0x182A3A,0x526474,deep[n],0xFFFFFF,0xCBD8E2};
}
static bool fapp_modern_button(i32 x,i32 y,i32 w,i32 h,const char*label,bool selected,fapp_colors c,bool*click,i32 mx,i32 my){
    if(w<32||h<20)return false;
    bool hover=mx>=x&&mx<x+w&&my>=y&&my<y+h;
    gfx_round_rect(x,y,w,h,9,selected?c.accent:hover?c.sub:c.surface);
    if(!selected)gfx_round_outline(x,y,w,h,9,c.line);
    i32 chars=(w-18)/8;if(chars<1)chars=1;
    market_trim(x+9,y+(h-16)/2,label,chars,selected?c.ink:c.text);
    if(*click&&hover){*click=false;(void)mouse_consume_click();return true;}return false;
}
static void fapp_draw_canvas(const fui_spec*u,i32 x,i32 y,i32 w,i32 h){
    if(w<2||h<2)return;gfx_rect(x,y,w,h,0x0D141C);
    i32 side=w<h?w:h;side--;x+=(w-side-1)/2;y+=(h-side-1)/2;
    for(u32 i=0;i<u->shape_count;i++){
        const fui_shape*s=&u->shapes[i];
        i32 sx=x+s->x*side/1000,sy=y+s->y*side/1000;
        if(s->kind==FUI_RECT){i32 ex=x+(s->x+s->a)*side/1000,ey=y+(s->y+s->b)*side/1000;gfx_rect(sx,sy,ex-sx+1,ey-sy+1,s->color);}
        else if(s->kind==FUI_LINE)gfx_line(sx,sy,x+s->a*side/1000,y+s->b*side/1000,s->color);
        else if(s->kind==FUI_CIRCLE){i32 radius=s->a*side/1000;if(radius>0)gfx_circle(sx,sy,radius,s->color);}
    }
}
static void fapp_modern_widget(const fui_widget*w,i32 index,i32 x,i32 y,i32 width,i32 height,fapp_colors c){
    if(width<60||height<56)return;
    gfx_round_rect(x,y,width,height,11,c.surface);
    gfx_round_rect(x+8,y+12,3,height-24,1,c.accent);
    i32 v=0;bool known=fui_value(&FAPP_CTX->sdk,w,&v);
    char num[16];
    if(w->kind==FUI_INPUT){
        bool focus=FAPP_CTX->input_focus==index+1;
        market_trim(x+21,y+7,w->label,(width-36)/8,c.muted);
        gfx_round_rect(x+17,y+26,width-29,height-33,7,c.sub);
        if(focus)gfx_round_outline(x+17,y+26,width-29,height-33,7,c.accent);
        const char*value=fsdk_text_get(&FAPP_CTX->sdk,w->operand);if(!value)value="";
        i32 chars=(width-49)/8;if(chars<1)chars=1;
        u32 n=fsdk_length(value);if(focus&&n>(u32)chars)value+=n-(u32)chars;
        market_trim(x+23,y+32,value[0]?value:focus?"Type text":"Click or F4 to edit",chars,value[0]?c.text:c.muted);
        return;
    }
    if(w->kind==FUI_CANVAS){
        market_trim(x+21,y+7,w->label,(width-36)/8,c.muted);
        fapp_draw_canvas(&FAPP_CTX->ui,x+17,y+25,width-29,height-32);return;
    }
    if(w->kind==FUI_NOTE){
        gfx_text(x+21,y+8,"NOTE",c.muted);
        market_trim(x+21,y+30,w->label,(width-36)/8,c.text);return;
    }
    market_trim(x+21,y+8,w->label,(width-36)/8,c.muted);
    if(known)fsdk_decimal(v,num);else k_strcpy(num,"--");
    if(w->kind==FUI_CARD){
        if(height>=76)gfx_text_lg(x+21,y+33,num,c.text);
        else gfx_text(x+21,y+30,num,c.text);
    }else{
        u32 pct=known?fui_percent(v,w->maximum):0;
        char text[48],max[16];fsdk_decimal(w->maximum,max);
        k_strcpy(text,num);k_strcat(text," / ");k_strcat(text,max);
        market_trim(x+21,y+26,text,(width-36)/8,c.text);
        i32 bar=width-42;
        if(bar>0){gfx_round_rect(x+21,y+height-14,bar,8,4,c.sub);
            i32 fill=(i32)((u64)(u32)bar*pct/100u);
            if(fill>0)gfx_round_rect(x+21,y+height-14,fill,8,4,c.accent);}
    }
}
static void render_fapp_modern(i32 x,i32 y,i32 w,i32 h){
    fui_spec*u=&FAPP_CTX->ui;fapp_colors c=fapp_modern_colors(u);
    gfx_rect(x,y,w,h,c.bg);
    i32 left=x+20,wide=w-40;
    if(wide<120||h<200)return;
    gfx_round_rect(left,y+12,wide,62,12,c.surface);
    gfx_round_rect(left+10,y+24,36,36,9,c.accent);
    gfx_text_lg_centered(left+28,y+28,"A",c.ink);
    i32 title_chars=(wide-64)/8;
    if(u->badge[0]&&wide>=550)title_chars=(wide-250)/8;
    market_trim(left+58,y+21,fapp_gui_heading[0]?fapp_gui_heading:fapp_running_title,title_chars,c.text);
    market_trim(left+58,y+45,fapp_gui_description[0]?fapp_gui_description:"Native application",title_chars,c.muted);
    if(u->badge[0]&&wide>=550){
        gfx_round_rect(left+wide-176,y+30,164,25,8,c.sub);
        market_trim(left+wide-166,y+35,u->badge,19,c.accent);
    }
    i32 mx,my;bool held;mouse_get(&mx,&my,&held);(void)held;bool click=wm_click_enabled();
    const char*tabs[]={"Dashboard","Actions","Results"};
    i32 tw=(wide-16)/3;
    for(i32 i=0;i<3;i++)if(fapp_modern_button(left+i*(tw+8),y+83,tw,29,tabs[i],FAPP_CTX->ui_page==i,c,&click,mx,my)){FAPP_CTX->ui_page=i;FAPP_CTX->input_focus=0;}
    i32 top=y+122,bottom=y+h-27,footer_width=wide;
    if(FAPP_CTX->ui_page==0){
        i32 quick=fapp_button_count>2?2:fapp_button_count;
        i32 available=bottom-top-(quick?44:0);
        if(available>=56){
            fui_layout grid=fui_grid(wide,available,u->layout==2);
            i32 first=(FAPP_CTX->widget_cursor/grid.per_page)*grid.per_page;
            i32 shown=(i32)u->count-first;if(shown>grid.per_page)shown=grid.per_page;
            for(i32 i=0;i<shown;i++){
                i32 wx=left+(i%grid.cols)*(grid.cell_w+12),wy=top+(i/grid.cols)*(grid.cell_h+8);
                i32 index=first+i;
                if(click&&u->widgets[index].kind==FUI_INPUT&&mx>=wx&&mx<wx+grid.cell_w&&my>=wy&&my<wy+grid.cell_h){
                    click=false;(void)mouse_consume_click();FAPP_CTX->input_focus=index+1;FAPP_CTX->widget_cursor=index;
                }
                fapp_modern_widget(&u->widgets[index],index,wx,wy,grid.cell_w,grid.cell_h,c);
            }
            if(!u->count)gfx_text(left+8,top+12,"Choose an action to begin.",c.muted);
            if(u->count>grid.per_page&&wide>=360){
                footer_width-=138;
                if(fapp_modern_button(left+wide-132,y+h-24,62,21,"Prev",false,c,&click,mx,my))FAPP_CTX->widget_cursor=first?first-grid.per_page:((u->count-1)/grid.per_page)*grid.per_page;
                if(fapp_modern_button(left+wide-62,y+h-24,62,21,"Next",false,c,&click,mx,my))FAPP_CTX->widget_cursor=first+grid.per_page<u->count?first+grid.per_page:0;
            }
        }
        if(quick){
            i32 bw=(wide-(quick-1)*8)/quick;
            for(i32 i=0;i<quick;i++)if(fapp_modern_button(left+i*(bw+8),bottom-34,bw,31,fapp_buttons[i].caption,fapp_button_selected%quick==i,c,&click,mx,my)){
                FAPP_CTX->input_focus=0;fapp_button_selected=i;fapp_gui_run_action(i);
            }
        }
    }else if(FAPP_CTX->ui_page==1){
        i32 available=bottom-top-26;
        i32 cols=wide>=500?2:1,rows=available/44;if(rows<1)rows=1;if(rows>6)rows=6;
        i32 page=cols*rows,first=fapp_button_selected/page*page,bw=(wide-(cols-1)*10)/cols;
        for(i32 i=0;i<page&&first+i<fapp_button_count;i++){
            i32 ix=first+i,bx=left+(i%cols)*(bw+10),by=top+(i/cols)*44;
            if(by+36>bottom-24)break;
            if(fapp_modern_button(bx,by,bw,36,fapp_buttons[ix].caption,fapp_button_selected==ix,c,&click,mx,my)){fapp_button_selected=ix;fapp_gui_run_action(ix);}
        }
        if(fapp_button_count>page&&available>=36){
            if(fapp_modern_button(left,bottom-25,88,23,"Previous",false,c,&click,mx,my))fapp_button_selected=first?first-page:((fapp_button_count-1)/page)*page;
            if(fapp_modern_button(left+wide-88,bottom-25,88,23,"Next",false,c,&click,mx,my))fapp_button_selected=first+page<fapp_button_count?first+page:0;
        }
    }else{
        gfx_round_rect(left,top,wide,bottom-top,10,c.surface);
        i32 yy=top+8;
        for(i32 i=FAPP_CTX->result_cursor;i<TERM_LINES&&yy+22<bottom;i++){
            const char*line=fapp_running_output[i];
            if(line[0]){market_trim(left+12,yy,line,(wide-24)/8,c.text);yy+=22;}
        }
    }
    const char*status=FAPP_CTX->action_status<0?"Action failed | Results for details":FAPP_CTX->ui_page==0?"Up/Down cards | Tab views | Enter action":"Tab switches views | Enter runs selected action";
    market_trim(left,y+h-21,status,(footer_width-5)/8,FAPP_CTX->action_status<0?0xE66C80u:c.muted);
#ifdef FALCON_QEMU_UI_GALLERY
    outb(0xE9,'f');outb(0xE9,'W');outb(0xE9,'f');outb(0xE9,'G');
#endif
}
static void render_fapp_runner(i32 wx,i32 wy,i32 ww,i32 wh,u32 frame){
    (void)frame;
    if(fui_active(&FAPP_CTX->ui)){render_fapp_modern(wx,wy,ww,wh);return;}
    const i32 ix=wx+19,iw=ww-38;
    aero_panel(ix,wy+13,iw,83,17);
    gfx_round_rect(ix+13,wy+26,48,48,15,0x1DAE82u);
    gfx_text_lg_centered(ix+37,wy+33,"A",0xFFFFFFu);
    market_trim(ix+78,wy+25,fapp_running_title,(iw-100)/16,aero_text());
    gfx_text(ix+78,wy+59,"FAPP/1  /  SDK 1.2",aero_dim());
    i32 body_h=wh-169;
    if(body_h<122)body_h=122;
    aero_card(ix,wy+105,iw,body_h,15,false);
    i32 output_top=wy+158;
    if(fapp_gui_custom){
        market_trim(wx+38,wy+121,
                    fapp_gui_heading[0]?fapp_gui_heading:fapp_running_title,
                    (ww-80)/16,aero_text());
        if(fapp_gui_description[0])
            market_trim(wx+38,wy+166,fapp_gui_description,(ww-80)/8,aero_dim());
        const i32 top=wy+207;
        i32 bw=(ww-104)/2;
        if(bw>306)bw=306;
        if(bw<80)bw=80;
        i32 mx,my;bool held;mouse_get(&mx,&my,&held);(void)held;
        bool click=wm_click_enabled();
        i32 first_button=(fapp_button_selected/4)*4;
        i32 shown=fapp_button_count-first_button;if(shown>4)shown=4;
        for(i32 slot=0;slot<shown;slot++){
            i32 i=first_button+slot;
            const i32 bx=wx+38+(slot%2)*(bw+18);
            const i32 by=top+(slot/2)*59;
            const bool active=i==fapp_button_selected;
            aero_card(bx,by,bw,45,12,active);
            gfx_round_rect(bx+10,by+11,23,23,8,
                           active?aero_accent():0x217E76u);
            gfx_text_centered(bx+21,by+14,">",active?aero_accent_ink():0xFFFFFFu);
            market_trim(bx+42,by+14,fapp_buttons[i].caption,
                        (bw-52)/8,aero_text());
            if(click&&mx>=bx&&mx<bx+bw&&my>=by&&my<by+45){
                (void)mouse_consume_click();click=false;
                fapp_button_selected=i;
                fapp_gui_run_action(i);
            }
        }
        output_top=top+((shown+1)/2)*59+38;
        if(fapp_button_count>4){
            i32 py=top+112,px=wx+38,pw=2*bw+18;
            aero_card(px,py,50,27,8,false);
            aero_card(px+pw-50,py,50,27,8,false);
            gfx_text_centered(px+25,py+7,"Prev",aero_text());
            gfx_text_centered(px+pw-25,py+7,"Next",aero_text());
            char label[32]="Page ",num[12];
            k_itoa(first_button/4+1,num,10);k_strcat(label,num);k_strcat(label," / ");
            k_itoa((fapp_button_count+3)/4,num,10);k_strcat(label,num);
            gfx_text_centered(px+pw/2,py+7,label,aero_dim());
            if(click&&my>=py&&my<py+27){
                if(mx>=px&&mx<px+50){(void)mouse_consume_click();fapp_button_selected=first_button?first_button-4:((fapp_button_count-1)/4)*4;}
                else if(mx>=px+pw-50&&mx<px+pw){(void)mouse_consume_click();fapp_button_selected=first_button+4<fapp_button_count?first_button+4:0;}
            }
            output_top=top+173;
        }
    }else{
        gfx_text(wx+38,wy+122,fapp_running_valid?
            "APP OUTPUT / VERIFIED FAPP/1":"No active application",
            aero_accent());
    }
    if(output_top+35<wy+wh-72)
        gfx_text(wx+38,output_top-23,T("RESULTS","SONUCLAR"),aero_accent());
    i32 y=output_top;
    for(i32 i=0;i<TERM_LINES&&y+23<wy+wh-72;i++){
        const char *line=fapp_running_output_frozen?
                         fapp_running_output[i]:term_buf[i];
        if(line[0]){
            gfx_round_rect(wx+32,y-3,ww-64,23,6,aero_soft());
            market_trim(wx+42,y+2,line,(ww-85)/8,aero_text());
            y+=26;
        }
    }
    gfx_rect(wx+24,wy+wh-57,ww-48,1,aero_line());
    market_trim(wx+26,wy+wh-49,fapp_running_source,(ww-56)/8,aero_dim());
    gfx_text(wx+26,wy+wh-26,
        T("Arrows select  /  Enter run  /  Close window to exit",
          "Oklar sec  /  Enter calistir  /  Pencereyi kapat"),aero_dim());
#ifdef FALCON_QEMU_UI_GALLERY
    outb(0xE9,'f');outb(0xE9,'W');
    if(fapp_gui_custom){outb(0xE9,'f');outb(0xE9,'G');}
#endif
}
static void icon_fapp_runner(i32 cx,i32 cy){
    gfx_round_rect(cx-16,cy-16,32,32,9,0x208D66u);
    gfx_round_outline(cx-16,cy-16,32,32,9,0x95F0CCu);
    gfx_text_centered(cx,cy-7,"A",0xFFFFFFu);
}

/* ===== app table & dispatch ============================================= */
typedef void (*app_render_fn)(i32 x, i32 y, i32 w, i32 h, u32 f);
typedef void (*app_input_fn)(i32 key);

typedef struct {
    const char     *name;
    const char     *subtitle;
    u32             tint;
    app_render_fn   render;
    app_input_fn    input;       /* may be NULL */
    void          (*draw_icon)(i32 cx, i32 cy);
} app_def_t;

/* First-class desktop Wi-Fi/network control. Explicit scan may drop current
 * link because the single-channel RTL8723BE cannot roam while associated. */
static i32 nc_selected,nc_scroll,nc_pass_len;
static bool nc_edit;
static char nc_pass[64];
static void nc_wipe(void){k_explicit_bzero(nc_pass,sizeof nc_pass);nc_pass_len=0;nc_edit=false;}
static void nc_input(i32 key){
    if(key==KEY_ESC){nc_wipe();return;}
    if(key==KEY_F5){nc_wipe();nc_selected=nc_scroll=0;(void)network_center_scan();return;}
    if(key==KEY_F6){nc_wipe();network_center_disconnect();return;}
    if(key==KEY_F7){nc_wipe();(void)network_center_wired();return;}
    struct falcon_wifi_station*s=falcon_rtl_native_station();
    if(nc_edit){
        if(key==KEY_BACKSPACE&&nc_pass_len){nc_pass[--nc_pass_len]=0;return;}
        if(key==KEY_ENTER){if(nc_pass_len<8)return;(void)network_center_connect((u32)nc_selected,(const u8*)nc_pass,(u32)nc_pass_len);nc_wipe();return;}
        if(key>=32&&key<127&&nc_pass_len<63){nc_pass[nc_pass_len++]=(char)key;nc_pass[nc_pass_len]=0;}return;
    }
    if(!s||!network_center_can_select()||s->state!=FWS_SCAN_DONE||!s->count)return;
    if(key==KEY_UP&&nc_selected>0)nc_selected--;
    if(key==KEY_DOWN&&nc_selected+1<(i32)s->count)nc_selected++;
    if(key==KEY_ENTER){nc_wipe();nc_edit=true;}
}
static void render_network_center(i32 x,i32 y,i32 w,i32 h,u32 frame){
    (void)frame;gfx_rect(x+2,y,w-4,h-3,aero_dark()?0x172435u:0xEDF4FCu);
    gfx_text_lg(x+20,y+16,T("Network Center","Ag Merkezi"),aero_text());
    gfx_text(x+20,y+52,network_center_status(),aero_dim());
    const char*dma=falcon_rtl_native_stop_detail();
    gfx_text(x+20,y+74,dma&&dma[0]?dma:net_present()?net_ip_addr():"0.0.0.0",aero_accent());
    const char*actions[]={T("Scan / F5","Tara / F5"),T("Disconnect / F6","Kes / F6"),T("Ethernet / F7","Ethernet / F7")};
    i32 bw=(w-56)/3,mx,my;bool held;mouse_get(&mx,&my,&held);
    for(i32 i=0;i<3;i++){i32 bx=x+16+i*(bw+8),by=y+100;aero_card(bx,by,bw,36,9,false);gfx_text_centered(bx+bw/2,by+10,actions[i],aero_text());
        if(wm_click_enabled()&&mx>=bx&&mx<bx+bw&&my>=by&&my<by+36){(void)mouse_consume_click();nc_input(KEY_F5+i);return;}}
    struct falcon_wifi_station*s=falcon_rtl_native_station();
    if(nc_edit&&!network_center_can_select())nc_wipe();
    if(nc_edit){
        char stars[33];i32 n=nc_pass_len<32?nc_pass_len:32;for(i32 i=0;i<n;i++)stars[i]='*';stars[n]=0;
        gfx_text(x+20,y+160,T("Enter WPA2 password (8-63 characters)","WPA2 parolasi (8-63 karakter)"),aero_text());
        aero_card(x+20,y+190,w-40,44,9,true);gfx_text(x+34,y+204,stars,aero_text());
        gfx_text(x+20,y+250,T("Enter: Connect | Esc: Cancel","Enter: Baglan | Esc: Iptal"),aero_dim());return;
    }
    i32 rows=(h-190)/32;if(rows<1)rows=1;
    if(s&&s->state==FWS_SCAN_DONE){
        if(nc_selected>=(i32)s->count)nc_selected=0;
        if(nc_selected<nc_scroll)nc_scroll=nc_selected;
        if(nc_selected>=nc_scroll+rows)nc_scroll=nc_selected-rows+1;
        for(i32 i=0;i<rows&&i+nc_scroll<(i32)s->count;i++){
            i32 at=i+nc_scroll,yy=y+152+i*32;char name[33];
            const struct falcon_wifi_ap*a=&s->aps[at].ap;u32 n=a->ssid_len;if(n>32)n=32;
            for(u32 j=0;j<n;j++){u8 c=a->ssid[j];name[j]=(c>=32&&c<127)?(char)c:'?';}name[n]=0;
            aero_card(x+16,yy,w-32,29,7,at==nc_selected);gfx_text(x+26,yy+6,name,aero_text());
            gfx_text(x+w-126,yy+6,a->rsn&&a->psk&&a->ccmp?"WPA2":"Unsupported",aero_dim());
            if(wm_click_enabled()&&mx>=x+16&&mx<x+w-16&&my>=yy&&my<yy+29){(void)mouse_consume_click();nc_selected=at;nc_input(KEY_ENTER);return;}
        }
    }else if(s&&s->state==FWS_SCAN){char n[16],msg[64]="Scanning channel ";k_itoa(s->channel,n,10);k_strcat(msg,n);gfx_text(x+20,y+158,msg,aero_text());}
    else if(network_center_has_lease())gfx_text(x+20,y+158,native_net_is_wifi()?T("WPA2 and DHCP connected","WPA2 ve DHCP bagli"):T("Ethernet and DHCP connected","Ethernet ve DHCP bagli"),aero_text());
    gfx_text(x+20,y+h-24,T("F6 disconnects before a new scan. Passwords stay in RAM.","Yeni tarama icin F6 ile baglantiyi kesin. Parola diske yazilmaz."),aero_dim());
}

/* Stable built-in slot 22: native encrypted password vault. */
static void render_fpassword(i32 x,i32 y,i32 w,i32 h,u32 frame){
 if(!wm_passive_paint)capture_studio_privacy_pause();
 if(wm_passive_paint){gfx_rect(x+3,y,w-6,h-4,PAL_PANEL);gfx_text_lg(x+20,y+20,"Fpassword - locked",PAL_TEXT);return;}
 fpassword_render(x,y,w,h,frame);
}
static void audio_center_input(i32 key){if(key==KEY_F5||key==KEY_ENTER)(void)audio_pcm_start();}
static void render_audio_center(i32 x,i32 y,i32 w,i32 h,u32 frame){
 (void)frame;gfx_rect(x+2,y,w-4,h-3,aero_dark()?0x172435u:0xEDF4FCu);
 gfx_text_lg(x+20,y+16,T("Audio Center","Ses Merkezi"),aero_text());
 gfx_text(x+20,y+56,audio_pcm_status(),aero_dim());gfx_text(x+20,y+82,"48 kHz PCM / AC97 virtual / experimental HDA",aero_text());
 aero_card(x+20,y+114,w-40,38,8,false);gfx_text_centered(x+w/2,y+125,T("Play test tone [F5]","Test sesi [F5]"),aero_text());
 i32 mx,my;bool held;mouse_get(&mx,&my,&held);
 if(wm_click_enabled()&&mx>=x+20&&mx<x+w-20&&my>=y+114&&my<y+152){(void)mouse_consume_click();audio_center_input(KEY_F5);return;}
 gfx_text(x+20,y+177,"Detected audio controllers (PCI vendor:device):",aero_dim());i32 row=0;
 for(u32 i=0;i<pci_inventory_count()&&row<6;i++){
  u32 cls=pci_inventory_field(i,1),id=pci_inventory_field(i,0);if((cls>>16)!=4u)continue;if(y+205+row*24>y+h-45)break;
  char label[96],num[16];k_itoa(id&65535u,num,16);k_strcpy(label,num);k_strcat(label,":");k_itoa(id>>16,num,16);k_strcat(label,num);
  k_strcat(label,(cls>>8)==0x0403u?" HDA: experimental PCM candidate":id==0x24158086u?" AC97: virtual PCM test":" Unsupported");
  gfx_text(x+20,y+205+row*24,label,aero_text());row++;
 }if(!row)gfx_text(x+20,y+205,"No PCI audio device",aero_dim());
}
static void render_fmail(i32 x,i32 y,i32 w,i32 h,u32 frame){
 if(wm_passive_paint){gfx_rect(x+2,y,w-4,h-2,PAL_PANEL);gfx_text_lg(x+18,y+18,"Fmail - private window",PAL_TEXT);return;}
 fmail_render(x,y,w,h,frame);
}
static app_def_t APPS[] = {
    { "Home",       "quick links",         0x3070FF, render_home,     NULL,             icon_home     },
    { "Files",      "live guest RAM files", 0xF59F1A, render_files,    files_input_key,  icon_files    },
    { "Store",      "GitHub Releases apps",  0x2BB673, render_market,   market_input_key, icon_store    },
    { "Settings",   "system + theme",      0x6E7884, render_settings, set_input_key,    icon_settings },
    { "Updater", "System and application updates", 0x05B897, render_updates,
      updates_input_key, icon_updates },
    { "Terminal",   "POSIX shell + prg",   0x14181F, render_term,     term_input_key,   icon_term     },
    { "Calculator", "+ - * /",             0xA45EE5, render_calc,     calc_input_key,   icon_calc     },
    { "Notes",      "free-form pad",       0xFFB547, render_notes,    notes_input_key,  icon_notes    },
    { "Clock",      "PIT analog dial",     0x16B5A8, render_clock,    NULL,             icon_clock    },
    { "Stats",      "system telemetry",    0xE53935, render_stats,    NULL,             icon_stats    },
    { "Calendar",   "real RTC month view", 0x3070FF, render_calendar, calendar_input_key, icon_calendar },
    { "Gallery",    "palette swatches",    0xC084FC, render_gallery,  NULL,             icon_gallery  },
    { "Video",      "PNG/JPEG/WebP | MP4 / audio",     0x16B5A8, render_video,    video_input_key,  icon_video    },
    { "Falco",      "native web search",   0x2A66F5, render_falco,    falco_input_key,  icon_falco    },
    { "Browser",    "Native TLS 1.2 text web", 0x4285F4, render_browser, chrome_input_key, icon_browser },
    { "Heroic",     "linux game launcher", 0x6D5BFF, render_heroic,  heroic_input_key, icon_heroic   },
    { "Jarvis",     "AI assistant",        0x6D5BFF, jarvis_render,  jarvis_input,     jarvis_icon   },
    { "About",      FALCON_RELEASE_LABEL, 0xA45EE5, render_about, NULL, icon_about },
    { "Codedium",   "native app editor",   0x367DF8, render_codedium, code_input_key,   icon_term     },
    { "FAPP Runner","user-launched .app.pkg",0x208D66,render_fapp_runner,fapp_gui_input,icon_fapp_runner },
    { "Capture Studio","first-party screen recorder",0x346DDA,capture_studio_render,capture_studio_input,capture_studio_icon },
    { "Network Center","Wi-Fi and Ethernet",0x087EC2,render_network_center,nc_input,icon_settings },
    { "Fpassword","Private encrypted password vault",0x6757C9,render_fpassword,fpassword_input,icon_settings },
    { "Audio Center","PCM audio diagnostic",0xAE397C,render_audio_center,audio_center_input,icon_settings },
    { "Fmail","Unified mail | Microsoft OAuth",0x2969E7,render_fmail,fmail_input,fmail_icon },
};

static i32 builtin_app_count(void) { return (i32)(sizeof APPS / sizeof *APPS); }
/* ChromeOS-style launcher catalog: native functions only, stable original
 * app IDs for desktop pins, Store receipts and automation compatibility.
 * Demo video/palette gallery, Heroic (no Linux ABI) and Jarvis (not a
 * connected AI) are deliberately absent rather than mislabeled as working.
 * USB UVC camera is not yet implemented and is never faked.
 */
static const i32 LAUNCH_FAVORITES[] = {1,14,24,21,22,2,4,13,18,7,3,5,20,12};
static const i32 LAUNCH_SYSTEM[] = {21,23,22,3,9,4,17,18,20,5};
static const i32 LAUNCH_ALL[] = {1,14,24,21,23,22,13,20,6,7,3,5,2,8,9,4,17,18,10};
i32 apps_launcher_count(i32 group) {
    if(group==0) return (i32)(sizeof LAUNCH_FAVORITES/sizeof *LAUNCH_FAVORITES);
    if(group==1) return (i32)(sizeof LAUNCH_SYSTEM/sizeof *LAUNCH_SYSTEM);
    i32 installed=0;
    for(i32 i=0;i<market_count();i++)
        if(market_installed(i))installed++;
    return (i32)(sizeof LAUNCH_ALL/sizeof *LAUNCH_ALL)+installed;
}
i32 apps_launcher_id(i32 group,i32 index) {
    i32 count=apps_launcher_count(group);
    if(index<0||index>=count)return -1;
    if(group==0)return LAUNCH_FAVORITES[index];
    if(group==1)return LAUNCH_SYSTEM[index];
    i32 count_builtin=(i32)(sizeof LAUNCH_ALL/sizeof *LAUNCH_ALL);
    if(index<count_builtin)return LAUNCH_ALL[index];
    i32 slot=index-count_builtin;
    for(i32 i=0;i<market_count();i++){
        if(!market_installed(i))continue;
        if(slot--==0)return builtin_app_count()+i;
    }
    return -1;
}

i32 apps_count(void) { return builtin_app_count() + market_count(); }
bool apps_shortcut_key(i32 i,char *out){
    if(i<0||i>=apps_count()||!out||i==FAPP_RUNNER_APP_ID)return false;
    if(i<builtin_app_count()){k_strcpy(out,"b:");char num[16];k_itoa(i,num,10);k_strcat(out,num);}
    else {k_strcpy(out,"p:");k_strcat(out,market_id(i-builtin_app_count()));}
    return true;
}
const char *apps_name(i32 i) {
    if (i < 0 || i >= apps_count()) return "?";
    return i < builtin_app_count() ? APPS[i].name : market_name(i - builtin_app_count());
}
const char *apps_subtitle(i32 i) {
    if (i < 0 || i >= apps_count()) return "";
    return i < builtin_app_count() ? APPS[i].subtitle :
        (market_installed(i - builtin_app_count()) ? "Downloaded FAPP app" : "Download from Store");
}

const char *apps_display_name(i32 i)
{
    if (i < 0 || i >= apps_count()) return "?";
    if(i==FAPP_RUNNER_APP_ID&&FAPP_CONTEXTS[0].valid)
        return FAPP_CONTEXTS[0].title;
    if (i >= builtin_app_count()) return market_name(i - builtin_app_count());
    /* User-facing brand: Keşfet / Discover; stable internal ID remains Store. */
    if (i == 2) return T("Discover","Keşfet");
    if (SET.lang != LANG_TR)
        return APPS[i].name;
    switch (i) {
        case 0:  return "Ana Sayfa";
        case 1:  return "Dosyalar";
        case 2:  return "Mağaza";
        case 3:  return "Ayarlar";
        case 4:  return "Sistem Güncellemeleri";
        case 5:  return "Terminal";
        case 6:  return "Hesap Makinesi";
        case 7:  return "Notlar";
        case 8:  return "Saat";
        case 9:  return "İstatistik";
        case 10: return "Takvim";
        case 11: return "Galeri";
        case 12: return "Video";
        case 13: return "Falco";
        case 14: return "Tarayıcı";
        case 15: return "Heroic";
        case 16: return "Jarvis";
        case 17: return "Hakkında";
        case 20: return "Capture Studio";
        case 21: return "Ag Merkezi";
        case 22: return "Fpassword";
        case 23: return "Ses Merkezi";
        case 24: return "Fmail";
        default: return APPS[i].name;
    }
}

const char *apps_display_subtitle(i32 i)
{
    if (i < 0 || i >= apps_count()) return "";
    if(i==FAPP_RUNNER_APP_ID&&FAPP_CONTEXTS[0].valid)
        return "FalconOS .app.pkg";
    if (i >= builtin_app_count())
        return market_installed(i - builtin_app_count())
            ? T("Installed FAPP/1", "Yüklü FAPP/1") : T("Get app from Store", "Mağazadan indir");
    if (SET.lang != LANG_TR)
        return APPS[i].subtitle;
    switch (i) {
        case 0:  return "Hızlı bağlantılar";
        case 1:  return "Gerçek RAM dosyaları";
        case 2:  return "prg paket merkezi";
        case 3:  return "sistem + tema";
        case 4:  return "prg + FalconFS özeti";
        case 5:  return "POSIX kabuğu + prg";
        case 6:  return "+ − × ÷";
        case 7:  return "Serbest not";
        case 8:  return "Analog saat";
        case 9:  return "RAM / CPU / ekran";
        case 10: return "Ay görünümü";
        case 11: return "Renk paleti";
        case 12: return "Yazılım oynatıcı";
        case 13: return "Yerel indeks arama";
        case 14: return "Doğrulanmış HTTPS metin görünümü";
        case 15: return "Oyun başlatıcı (uyum)";
        case 16: return "Yapay asistan";
        case 17: return "FalconOS bilgisi";
        case 20: return "Gerçek ekran kaydı ve canlı önizleme";
        default: return APPS[i].subtitle;
    }
}

u32 apps_tint(i32 i) {
    if (i < 0 || i >= apps_count()) return 0x2BB673;
    return i < builtin_app_count() ? APPS[i].tint : 0x2BB673;
}
/* Material-symbol family: all first-party app icons share one 36px optical
 * grid, restrained rounded geometry and legible white vector strokes.
 * No borrowed Chromebook brand icon files or giant decorative fake apps.
 */
void apps_draw_icon(i32 i,i32 cx,i32 cy){
    if(i<0||i>=apps_count())return;
    const u32 white=0xFFFFFFu,shadow=0xECF3FFu;
    u32 col=apps_tint(i);
    if(i==5)col=0x1C304Eu;
    if(i==14)col=0x2865E8u;
    if(i==1)col=0xECA847u;
    gfx_round_rect(cx-18,cy-18,36,36,12,col);
    /* Inner letterforms are high-contrast and consistent at shelf size. */
    switch(i){
    case 1: /* Files */
        gfx_round_rect(cx-12,cy-9,13,5,2,white);
        gfx_round_rect(cx-12,cy-5,24,17,4,shadow);
        gfx_line(cx-9,cy+3,cx+9,cy+3,0xD59C42u);
        break;
    case 14: /* Browser: globe, not deceptive Chrome logo */
        gfx_circle_outline(cx,cy,12,white);
        gfx_line(cx-11,cy,cx+11,cy,white);
        gfx_line(cx,cy-12,cx,cy+12,white);
        gfx_circle_outline(cx,cy,5,shadow);
        break;
    case 13: /* Falco search */
        gfx_circle_outline(cx-2,cy-3,9,white);
        gfx_line(cx+5,cy+4,cx+13,cy+12,white);
        gfx_circle(cx-2,cy-3,3,0xCAE5FFu);
        break;
    case 6: /* Calculator */
        gfx_round_rect(cx-10,cy-13,20,26,4,white);
        gfx_rect(cx-7,cy-9,14,5,0x5A4BC4u);
        for(i32 y=0;y<2;y++)for(i32 x=0;x<3;x++)
            gfx_circle(cx-5+x*5,cy+3+y*5,2,0x8479E8u);
        break;
    case 7: /* Notes */
        gfx_round_rect(cx-10,cy-12,20,26,4,white);
        gfx_rect(cx-6,cy-6,12,2,0xBC9447u);
        gfx_rect(cx-6,cy,12,2,0xBC9447u);
        gfx_rect(cx-6,cy+6,8,2,0xBC9447u);
        break;
    case 3: /* Settings: slider controls */
        gfx_line(cx-11,cy-8,cx+11,cy-8,white);
        gfx_line(cx-11,cy,cx+11,cy,white);
        gfx_line(cx-11,cy+8,cx+11,cy+8,white);
        gfx_circle(cx+4,cy-8,3,0xBED5FFu);
        gfx_circle(cx-5,cy,3,0xBED5FFu);
        gfx_circle(cx+6,cy+8,3,0xBED5FFu);
        break;
    case 5: case 18: /* Terminal and code */
        gfx_round_rect(cx-13,cy-11,26,22,5,0x121D2Cu);
        gfx_text(cx-9,cy-6,i==18?"{}":">_",0xB2FCDEu);
        break;
    case 2: /* Store */
        gfx_round_rect(cx-11,cy-7,22,21,4,white);
        gfx_line(cx-7,cy-6,cx-7,cy-13,white);
        gfx_line(cx+7,cy-6,cx+7,cy-13,white);
        gfx_line(cx-7,cy-13,cx+7,cy-13,white);
        gfx_text_centered(cx,cy-1,"+",0x20A372u);
        break;
    case 8: /* Clock */
        gfx_circle_outline(cx,cy,12,white);
        gfx_line(cx,cy,cx,cy-8,white);
        gfx_line(cx,cy,cx+7,cy+4,white);
        break;
    case 9: /* Telemetry */
        gfx_line(cx-12,cy+11,cx+12,cy+11,white);
        gfx_rect(cx-10,cy,5,10,white);
        gfx_rect(cx-2,cy-8,5,18,white);
        gfx_rect(cx+6,cy-3,5,13,white);
        break;
    case 4: /* Update */
        gfx_circle_outline(cx,cy,12,white);
        gfx_line(cx,cy-9,cx,cy+6,white);
        gfx_line(cx-6,cy+2,cx,cy+8,white);
        gfx_line(cx+6,cy+2,cx,cy+8,white);
        break;
    case 21: /* Network Center */
        for(i32 j=0;j<4;j++)gfx_rect(cx-11+j*6,cy+9-j*5,4,5+j*5,white);
        break;
    case 24: /* Fmail */
        gfx_round_rect(cx-12,cy-9,24,18,3,white);gfx_line(cx-11,cy-7,cx,cy+2,0x2969E7u);gfx_line(cx,cy+2,cx+11,cy-7,0x2969E7u);
        if(fmail_unseen()){gfx_circle(cx+13,cy-13,7,0xd83c42u);gfx_circle(cx+13,cy-13,3,white);}break;
    case 22: /* Fpassword */
        gfx_round_rect(cx-11,cy-3,22,14,4,white);gfx_circle_outline(cx,cy-5,7,white);gfx_circle(cx,cy+3,2,0x6740b0u);break;
    case 20: /* FalconOS Capture Studio */
        gfx_round_rect(cx-12,cy-8,20,16,5,white);
        gfx_circle(cx-2,cy,5,0x204176u);
        gfx_circle(cx+12,cy-9,4,0xFF6678u);
        break;
    case 17: /* Information */
        gfx_circle_outline(cx,cy,12,white);
        gfx_text_centered(cx,cy-6,"i",white);
        break;
    case 10: /* Calendar */
        gfx_round_rect(cx-12,cy-11,24,23,5,white);
        gfx_rect(cx-12,cy-8,24,6,0x5B84CDu);
        gfx_circle(cx-4,cy+5,3,0x5B84CDu);
        break;
    default:
        if(i>=builtin_app_count()){
            gfx_text_centered(cx,cy-7,"P",white);
        }else if(APPS[i].draw_icon)APPS[i].draw_icon(cx,cy);
    }
}

void apps_input_active(i32 key)
{
    if (active_app < 0) return;
    /* OS-level Alt+Tab rotates the existing real window stack; it does not
     * open a replacement application or destroy any document state. */
    if (key==KEY_TAB && (kbd_mod_state() & (1u<<2)) && wm_slot_count>1) {
        apps_window_cycle();
        return;
    }
    /* Accessible window actions when PS/2 pointer grab is unavailable. */
    if ((kbd_mod_state() & (1u<<2)) && key==KEY_F4) {
        apps_close();return;
    }
    if ((kbd_mod_state() & (1u<<2)) && key==KEY_F9) {
        wm_minimize_top();return;
    }
    if ((kbd_mod_state() & (1u<<2)) && key==KEY_F10) {
        wm_max=!wm_max;return;
    }
    if ((kbd_mod_state() & (1u<<2)) && (key==KEY_LEFT||key==KEY_RIGHT||key==KEY_UP||key==KEY_DOWN)) {
        extern void apps_window_snap(i32 side);
        if(key==KEY_DOWN)wm_minimize_top();
        else if(key==KEY_UP)wm_max=true;
        else apps_window_snap(key==KEY_LEFT?-1:1);
        return;
    }
    if(active_app==CODEDIUM_APP_ID&&(code_review_input||(code_designer&&key==KEY_ESC))){code_input_key(key);return;}
    if(key==KEY_ESC&&(active_app>=builtin_app_count()||active_app==FAPP_RUNNER_APP_ID)){
        fapp_select_context(active_app);if(FAPP_CTX->input_focus){fapp_gui_input(key);return;}
    }
    if(key==KEY_ESC&&active_app==24){fmail_input(key);return;}
    if (key == KEY_ESC) { if(active_app==22)fpassword_lock();if(active_app==21&&nc_edit){nc_wipe();return;}if((active_app==14||active_app==13)&&web_downloads){web_downloads=false;return;}if(active_app==21)nc_wipe();apps_close(); return; }
    if(active_app>=builtin_app_count()||active_app==FAPP_RUNNER_APP_ID){fapp_select_context(active_app);fapp_gui_input(key);return;}
    if (APPS[active_app].input) APPS[active_app].input(key);
}

/* Compute the active window's rect, taking the WM state into account.
 * Returns false when the rect is invalid (no active app).             */
void apps_mouse_wheel(i32 delta){
    if(!delta||wm_modal||active_app<0)return;
    i32 wx,wy,ww,wh,mx,my;bool held;
    if(!wm_window_rect(&wx,&wy,&ww,&wh))return;
    mouse_get(&mx,&my,&held);(void)held;
    if(mx<wx||mx>=wx+ww||my<wy+44||my>=wy+wh)return;
    i32 key=delta<0?KEY_UP:KEY_DOWN;
    i32 steps=delta<0?-delta:delta;if(steps>4)steps=4;steps*=3;
    for(i32 i=0;i<steps;i++){
        if(active_app==1&&!files_search_mode&&!setup_path[0])files_input_key(key);
        else if(active_app==14&&!browser_busy)chrome_input_key(key);
        else if(active_app==18&&!code_review_input)code_input_key(key);
        else break;
    }
}
static bool wm_window_rect(i32 *out_x, i32 *out_y, i32 *out_w, i32 *out_h)
{
    if (active_app < 0) return false;
    i32 W = (i32)FB.width, H = (i32)FB.height;
    if (wm_max) {
        *out_x=4;*out_y=34;
        *out_w=W-8;*out_h=H-102; /* new full-width taskbar remains visible */
        return true;
    }
    i32 ww = W - 280; if (ww > 1180) ww = 1180; if (ww < 600) ww = 600;
    i32 wh = H - 220; if (wh > 760) wh = 760; if (wh < 380) wh = 380;
    ww += wm_dw; wh += wm_dh;
    if (ww < 480) ww = 480;
    if (wh < 300) wh = 300;
    if (ww > W - 32) ww = W - 32;
    if (wh > H - 102) wh = H - 102;
    i32 wx = (W - ww) / 2 + wm_dx;
    i32 wy = (H - wh) / 2 - 10 + wm_dy;
    if (wx < 4)  wx = 4;
    if (wy < 32) wy = 32;
    if (wx + ww > W - 4) wx = W - 4 - ww;
    if (wy + wh > H - 68) wy = H - 68 - wh;
    *out_x = wx; *out_y = wy; *out_w = ww; *out_h = wh;
    return true;
}

/* Convert a visible rectangle back to the native per-window offsets,
 * preserving the actual top-left when resizing and dragging at edges. */
static void wm_set_rect(i32 x,i32 y,i32 w,i32 h){
    i32 W=(i32)FB.width,H=(i32)FB.height;
    i32 basew=W-280;if(basew>1180)basew=1180;if(basew<600)basew=600;
    i32 baseh=H-220;if(baseh>760)baseh=760;if(baseh<380)baseh=380;
    if(w<480)w=480;
    if(h<300)h=300;
    if(w>W-32)w=W-32;
    if(h>H-102)h=H-102;
    if(x<4)x=4;
    if(y<32)y=32;
    if(x+w>W-4)x=W-4-w;
    if(y+h>H-68)y=H-68-h;
    wm_max=false;wm_dw=w-basew;wm_dh=h-baseh;
    wm_dx=x-(W-w)/2;wm_dy=y-(H-h)/2+10;
}
void apps_window_snap(i32 side){
    if(active_app<0)return;
    i32 W=(i32)FB.width,H=(i32)FB.height,w=(W-36)/2;
    wm_set_rect(side<0?12:W-12-w,38,w,H-112);
    wm_dragging=wm_resizing=false;
}

/* Mouse-driven window manager. Called once per frame from main.c right
 * after mouse_get(). Handles title-bar drag, corner resize and traffic
 * lights. Returns true when it consumed the click (so the underlying
 * app shouldn't see it).                                              */
/* Focus lower windows only when the pointer is not occluded by a
 * window above them; clicks on background chrome go to the WM. */
static i32 wm_hit_slot(i32 mx,i32 my) {
    if(!wm_slot_count)return -1;
    wm_store_top();
    i32 selected=-1;
    for(i32 j=wm_slot_count-1;j>=0;j--) {
        const wm_slot_t *w=&wm_slots[j];
        if(w->minimized)continue;
        active_app=w->app;wm_dx=w->dx;wm_dy=w->dy;
        wm_dw=w->dw;wm_dh=w->dh;wm_max=w->maximized;
        i32 x,y,wid,hei;
        if(wm_window_rect(&x,&y,&wid,&hei) &&
           mx>=x&&mx<x+wid&&my>=y&&my<y+hei) {
            selected=j;break;
        }
    }
    wm_load_top();
    return selected;
}
bool apps_window_hit(i32 mx,i32 my){return wm_hit_slot(mx,my)>=0;}
static bool wm_focus_click(i32 mx,i32 my){
    i32 selected=wm_hit_slot(mx,my);
    if(selected>=0&&selected<wm_slot_count-1) {
        wm_raise(selected);return true;
    }
    return false;
}

static i32 wm_target(i32 mx,i32 my){
    i32 W=(i32)FB.width,H=(i32)FB.height;
    if(H>=730&&W>=1024){
        if(mx<24&&my<72)return 3;if(mx>W-24&&my<72)return 4;
        if(mx<24&&my>H-108)return 5;if(mx>W-24&&my>H-108)return 6;
    }
    if(my<38)return 7;if(mx<20)return 1;if(mx>W-20)return 2;return 0;
}
static void wm_target_rect(i32 hint,i32*x,i32*y,i32*w,i32*h){
    i32 W=(i32)FB.width,H=(i32)FB.height;
    *x=12;*y=38;*w=(W-36)/2;*h=H-112;
    if(hint==2||hint==4||hint==6)*x=W-12-*w;
    if(hint>=3&&hint<=6){*h=(H-118)/2;if(hint>=5)*y=H-74-*h;}
    if(hint==7){*x=4;*y=34;*w=W-8;*h=H-102;}
}
bool apps_wm_handle_mouse(i32 mx, i32 my, bool left_held, bool click_edge)
{
    if (active_app < 0) return false;

    i32 wx, wy, ww, wh;
    if (!wm_window_rect(&wx, &wy, &ww, &wh)) return false;

    /* Continue an in-flight gesture first.                              */
    if (wm_dragging) {
        if (!left_held) {
            wm_dragging=false;i32 target=wm_target(mx,my);wm_snap_hint=0;
            if(target==7)wm_max=true;
            else if(target){i32 x,y,w,h;wm_target_rect(target,&x,&y,&w,&h);wm_set_rect(x,y,w,h);}
            return true;
        }
        wm_set_rect(wx+mx-wm_drag_grab_x,wy+my-wm_drag_grab_y,ww,wh);
        wm_drag_grab_x = mx; wm_drag_grab_y = my;wm_snap_hint=wm_target(mx,my);
        return true;
    }
    if (wm_resizing) {
        if (!left_held) { wm_resizing = false; return true; }
        i32 dx=mx-wm_resize_grab_x,dy=my-wm_resize_grab_y;
        i32 x=wm_resize_left,y=wm_resize_top,w=wm_resize_start_w,h=wm_resize_start_h;
        if(wm_resize_edges&1){if(dx>w-480)dx=w-480;x+=dx;w-=dx;}
        if(wm_resize_edges&2)w+=dx;
        if(wm_resize_edges&4){if(dy>h-300)dy=h-300;y+=dy;h-=dy;}
        if(wm_resize_edges&8)h+=dy;
        wm_set_rect(x,y,w,h);
        return true;
    }

    if (!click_edge) return false;
#ifdef FALCON_QEMU_UI_GALLERY
    /* Emit actual guest PS/2 pointer coordinates on rising-edge clicks.
     * This proves whether QEMU's synthetic click reached window manager. */
    outb(0xE9,'k');outb(0xE9,'P');
    char mx_s[16], my_s[16];
    k_itoa(mx,mx_s,10); k_itoa(my,my_s,10);
    for(i32 j=0;mx_s[j];j++)outb(0xE9,(u8)mx_s[j]);
    outb(0xE9,',');
    for(i32 j=0;my_s[j];j++)outb(0xE9,(u8)my_s[j]);
    outb(0xE9,';');
#endif
    /* Focus background windows on first click; the next click manipulates
     * their titlebar. The gesture may also start over any visible header. */
    if (wm_focus_click(mx,my)) {if(!wm_window_rect(&wx,&wy,&ww,&wh))return true;}

    /* Match the *painted* titlebar hitboxes, including rounded corners:
     * paint uses y+7..y+37. Earlier y+5..y+35 left the bottom edge dead.
     * The full chrome row is available even on small-screen profiles. */
    if(my>=wy+5 && my<wy+42) {
        if(mx>=wx+ww-48 && mx<wx+ww-6) {
#ifdef FALCON_QEMU_UI_GALLERY
            outb(0xE9,'k');outb(0xE9,'X');
#endif
            apps_close();return true;
        }
        if(mx>=wx+ww-90 && mx<wx+ww-48) {
            wm_max=!wm_max;return true;
        }
        if(mx>=wx+ww-134 && mx<wx+ww-90) {
            wm_minimize_top();return true;
        }
    }

    /* Eight-way edge/corner resize. All hit targets use actual geometry. */
    if(!wm_max&&mx>=wx&&mx<wx+ww&&my>=wy&&my<wy+wh){
        u8 edge=0;if(mx<wx+9)edge|=1;if(mx>=wx+ww-9)edge|=2;
        if(my<wy+5)edge|=4;if(my>=wy+wh-10)edge|=8;
        if(mx>=wx+ww-25&&my>=wy+wh-25)edge|=10;
        if(edge){wm_resizing=true;wm_resize_edges=edge;wm_resize_grab_x=mx;wm_resize_grab_y=my;wm_resize_start_w=ww;wm_resize_start_h=wh;wm_resize_left=wx;wm_resize_top=wy;return true;}
    }

    /* Drag from the complete titlebar, including its app name. Additional
     * Alt+left-drag anywhere inside the window allows recovery when the
     * titlebar is covered or the pointer cannot reach a tiny target. */
    bool alt_held=(kbd_mod_state() & (1u<<2))!=0;
    bool in_title=my>=wy && my<wy+43 &&
                  mx>=wx+48 && mx<wx+ww-134;
    bool alt_drag=alt_held && mx>=wx && mx<wx+ww &&
                              my>=wy && my<wy+wh;
    if(in_title&&mouse_consume_double()){
        wm_max=!wm_max;return true;
    }
    if ((in_title || alt_drag) && left_held) {
        if(wm_max){
            wm_max=false;
            i32 x,y,w,h;wm_window_rect(&x,&y,&w,&h);
            wm_set_rect(mx-w/2,my-20,w,h);
        }
        wm_dragging=true;
        wm_drag_grab_x=mx;wm_drag_grab_y=my;
        return true;
    }

    return false;
}

/* Draw all native windows bottom-to-top. Hidden windows are not interactive:
 * wm_passive_paint suppresses app mouse click inspection until the topmost
 * focused window is rendered. */
static void wm_paint_window(u32 frame,bool focused) {
    if(active_app<0)return;
    bool package=active_app>=builtin_app_count()||active_app==FAPP_RUNNER_APP_ID;
    if(package)fapp_select_context(active_app);
    const app_def_t *a=&APPS[package?FAPP_RUNNER_APP_ID:active_app];
    i32 wx,wy,ww,wh;
    if(!wm_window_rect(&wx,&wy,&ww,&wh))return;
    /* Geometry must match the WM's hit-test on every frame. Animated
     * visual offsets previously made traffic lights impossible to click
     * during the first 200ms after focusing or opening a window. */
    /* AeroFlow top-level chrome. WM targets stay byte-for-byte aligned with
     * the original 40px hit rectangles; native application ABI unchanged. */
    aero_panel(wx,wy,ww,wh,12);
    gfx_round_rect(wx+4,wy+4,ww-8,38,10,focused?(aero_dark()?0x242830u:0xF4F7FCu):(aero_dark()?0x20242bu:0xEEF1F6u));
    gfx_rect(wx+13,wy+42,ww-26,1,aero_line());
    gfx_round_rect(wx+12,wy+6,32,32,8,a->tint);
    apps_draw_icon(active_app,wx+28,wy+22);
    gfx_text(wx+54,wy+13,apps_display_name(active_app),
             focused?aero_text():aero_dim());
    if(focused)gfx_round_rect(wx+8,wy+8,3,28,1,aero_accent());
    i32 mx,my;bool down;mouse_get(&mx,&my,&down);(void)down;
    const bool hover_min=focused && mx>=wx+ww-134&&mx<wx+ww-90&&
                         my>=wy+5&&my<wy+42;
    const bool hover_max=focused && mx>=wx+ww-90&&mx<wx+ww-48&&
                         my>=wy+5&&my<wy+42;
    const bool hover_close=focused && mx>=wx+ww-48&&mx<wx+ww-6&&
                           my>=wy+5&&my<wy+42;
    aero_card(wx+ww-124,wy+7,38,30,10,hover_min);
    gfx_text_centered(wx+ww-105,wy+14,"_",hover_min?aero_accent():aero_dim());
    aero_card(wx+ww-84,wy+7,38,30,10,hover_max);
    gfx_text_centered(wx+ww-65,wy+13,wm_max?"o":"[]",
                      hover_max?aero_accent():aero_dim());
    gfx_round_rect(wx+ww-44,wy+7,35,30,10,
                   hover_close?0xD94556u:(aero_dark()?0x643847u:0xFBE5E9u));
    gfx_text_centered(wx+ww-26,wy+14,"x",
                      hover_close?0xFFFFFFu:
                      (aero_dark()?0xFFBAC2u:0x9C4453u));
    a->render(wx,wy+44,ww,wh-44,frame);
    if(!wm_max){
        i32 hx=wx+ww-14,hy=wy+wh-14;
        for(i32 j=0;j<3;j++)gfx_rect(hx-j*4,hy+j*4,3,3,PAL_TEXT_FAINT);
    }
    /* Controls remain in the title bar and Help drawer. Do not paint a
     * generic hint over app-specific footer text (Files/Browser/Codedium). */
}
void apps_render_active(u32 frame) {
    if(wm_slot_count<=0||active_app<0)return;
    wm_store_top();
    /* The procedural wallpaper is already smooth. Individual glass surfaces
     * retain local blur; avoid a redundant screen-sized pass each frame. */
    /* Keep background visible for spatial awareness and pointer targeting. */
    gfx_rect_a(0,0,FB.width,FB.height,COL_SHADOW,10);
    const i32 count=wm_slot_count;
    for(i32 j=0;j<count;j++) {
        const wm_slot_t *w=&wm_slots[j];
        if(w->minimized)continue;
        active_app=w->app;wm_dx=w->dx;wm_dy=w->dy;
        wm_dw=w->dw;wm_dh=w->dh;wm_max=w->maximized;
        wm_passive_paint=(j!=count-1);
        wm_paint_window(frame,!wm_passive_paint);
    }
    wm_passive_paint=false;
    wm_load_top();
    if(market_review_requested){market_review_requested=false;apps_open_window(CODEDIUM_APP_ID);}
    if(web_ui_pending){i32 action=web_ui_pending;web_ui_pending=0;
        if(action==110){if(web_pos>0)web_step(-1);else if(active_app==13)falco_web_view=false;}
        else if(action==111)web_step(1);
        else if(action==112){if(browser_base[0])k_strcpy(browser_request,browser_base);browser_load();browser_request[0]=0;}
        else if(action==113)chrome_input_key(KEY_F7);
        else if(action==114)chrome_input_key(KEY_F9);
        else if(action==116)browser_open_vault();
        else if(action==115){
            if(!browser_busy&&browser_media_pending[0]){
                browser_media_requested=browser_media_pending_kind;
                k_strcpy(browser_request,browser_media_pending);
                k_strcpy(browser_address,browser_media_pending);
                browser_address_len=k_strlen(browser_address);
                browser_media_pending[0]=0;browser_load();browser_request[0]=0;
            }
        }
        else web_tab_action(action);
    }
    if(wm_dragging&&wm_snap_hint){i32 x,y,w,h;wm_target_rect(wm_snap_hint,&x,&y,&w,&h);gfx_round_rect_a(x,y,w,h,8,0x278CFFu,48);gfx_round_outline(x,y,w,h,8,0x3FA8FFu);}
}
