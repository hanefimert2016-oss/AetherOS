/* FalconOS Aura desktop: lightweight Chromebook-inspired shell.
 * Actual applications, not 19 constantly-visible demo widgets.
 * Top: ambient live status. Center: actionable cards.
 * Bottom: floating Shelf with launcher, favorites and actual app state.
 * All drawing is deterministic CPU framebuffer code; no GPU required.
 */
#include "falcon.h"
#include "aeroflow.h"
#define SHELF_SLOTS 7
/* Files, Falco, Browser, Codedium, Discover, Notes and Settings. */
static const i32 SHELF_APPS[SHELF_SLOTS]={1,13,14,18,2,7,3};
static i32 shelf_cursor;
static i32 shelf_ids[64];
static i32 shelf_first;
static i32 shelf_count;
static void shelf_collect(void){
    shelf_count=0;
    for(i32 id=0;id<apps_count()&&shelf_count<64;id++)if(taskbar_pin_is_pinned(id))shelf_ids[shelf_count++]=id;
    for(i32 j=0;j<apps_window_count()&&shelf_count<64;j++){
        i32 id=apps_window_id(j);bool present=false;
        for(i32 i=0;i<shelf_count;i++)if(shelf_ids[i]==id)present=true;
        if(!present&&id>=0)shelf_ids[shelf_count++]=id;
    }
    if(shelf_cursor>=shelf_count)shelf_cursor=shelf_count?shelf_count-1:0;
}
static bool window_overview;
static i32 window_selected;
static void overview_set(bool open){window_overview=open;window_selected=apps_window_count()-1;if(window_selected<0)window_selected=0;apps_window_modal(open);}
static bool within(i32 px,i32 py,i32 x,i32 y,i32 w,i32 h){
    return px>=x&&px<x+w&&py>=y&&py<y+h;
}
static bool is_dark(void){return SET.theme==THEME_DARK;}
static u32 ink(void){return is_dark()?0xF0F5FFu:0x172E53u;}
static u32 muted(void){return is_dark()?0xB1BCD0u:0x637794u;}
static u32 surface(void){return is_dark()?0x29344Cu:0xFBFDFFu;}
static void use_app(i32 id){if(id>=0&&id<apps_count())apps_open(id);}
void mode_personal_reset(void){media_reset();desktop_pins_reset();overview_set(false);}
void mode_personal_input(i32 key){
    if(desktop_menu_input(key))return;
    if(key==KEY_F3){overview_set(!window_overview);return;}
    if((kbd_mod_state()&(KMOD_CTRL|KMOD_ALT))==(KMOD_CTRL|KMOD_ALT)&&(key=='d'||key=='D')){
        overview_set(false);apps_show_desktop();return;
    }
    if(key==KEY_TAB&&(kbd_mod_state()&(1u<<2))){
        overview_set(false);apps_window_cycle();return;
    }
    if(window_overview){
        i32 n=apps_window_count();
        if(key==KEY_ESC){overview_set(false);return;}
        if((key==KEY_LEFT||key==KEY_UP)&&window_selected>0)window_selected--;
        if((key==KEY_RIGHT||key==KEY_DOWN)&&window_selected+1<n)window_selected++;
        if(key==KEY_ENTER&&n>0){apps_window_focus(window_selected);overview_set(false);}
        return;
    }
    if(apps_active()>=0){apps_input_active(key);return;}
    if(desktop_pins_key(key))return;
    shelf_collect();
    if(key==KEY_LEFT&&shelf_cursor>0)shelf_cursor--;
    if(key==KEY_RIGHT&&shelf_cursor<shelf_count-1)shelf_cursor++;
    if((key==KEY_ENTER||key==' ')&&shelf_count)use_app(shelf_ids[shelf_cursor]);
}
/* AeroFlow desktop header; real activity and clock only. */
static void backdrop(void){
    const i32 w=(i32)FB.width,h=(i32)FB.height;
    /* AeroFlow wallpaper artwork: Falcon wing-lines (native vector pixels,
     * no wallpaper bitmap or fake Windows background). Hide on narrow
     * screens so the functional cards always get priority. */
    if(w>=1350&&SET.widgets_shown){
        const i32 ax=w-575, ay=h-335;
        for(i32 i=0;i<8;i++){
            gfx_line(ax+9*i,ay+12*i,w-156+7*i,h-485+11*i,PAL_BG_HINT);
            gfx_line(w-156+7*i,h-485+11*i,w-94+5*i,h-524+7*i,
                     PAL_ACCENT_DIM);
        }
        if(SET.widgets_shown)gfx_text_lg(w-385,h-304,"AeroFlow",PAL_TEXT_DIM);
        gfx_rect(w-385,h-268,210,3,PAL_ACCENT_DIM);
        gfx_text(w-383,h-250,T("FALCONOS VISUAL SYSTEM",
                               "FALCONOS GORSEL SISTEM"),PAL_TEXT_DIM);
    }
    if(!SET.widgets_shown||apps_active()>=0)return;
    aero_panel(31,53,w-62,113,24);
    gfx_round_rect(53,76,61,61,20,aero_accent());
    gfx_text_lg_centered(83,86,"F",aero_accent_ink());
    gfx_text_lg(132,72,"FalconOS",aero_text());
    gfx_text(133,111,T("Your creative workspace / V2 Beta",
                        "Uretim alanin / V2 Beta"),aero_dim());
    gfx_rect(130,134,190,3,aero_accent());
    if(apps_window_count()>0){
        char buf[12];k_itoa((u32)apps_window_count(),buf,10);
        gfx_text(w/2-132,91,T("Open windows","Acik pencereler"),aero_dim());
        gfx_round_rect(w/2+5,85,40,32,12,aero_soft());
        gfx_text_centered(w/2+25,93,buf,aero_text());
    }else if(w>1360){
        gfx_text_centered(w/2+115,93,
            T("DESIGNED TO EXPLORE  /  BUILT TO CREATE",
              "KESFETMEK ICIN TASARLANDI / URETMEK ICIN"),aero_dim());
    }
    rtc_time_t now;rtc_local(&now);
    char clock[18],tmp[12];k_itoa(now.hour,tmp,10);
    k_strcpy(clock,now.hour<10?"0":"");k_strcat(clock,tmp);k_strcat(clock,":");
    k_itoa(now.min,tmp,10);if(now.min<10)k_strcat(clock,"0");
    k_strcat(clock,tmp);
    gfx_text_lg(w-185,81,clock,aero_text());
    gfx_circle(w-177,129,5,net_connected()?0x22BA93u:0xE7A453u);
    gfx_text(w-164,121,net_connected()?
        T("Network","Ag bagli"):T("Offline","Cevrimdisi"),aero_dim());
}
/* Real calendar and runtime status widgets. No placeholder weather/CPU. */
static void real_status_widgets(bool input){
    const i32 W=(i32)FB.width,H=(i32)FB.height;
    if(W<1660)return; /* keep smaller monitors uncluttered */
    const i32 x=32, y=214, w=296;
    rtc_time_t now;rtc_local(&now);
    aero_panel(x,y,w,206,22);
    gfx_text(x+22,y+18,T("TODAY","BUGUN"),aero_dim());
    char d[14],date[42],yr[16];
    k_itoa(now.day,d,10);k_itoa(now.year,yr,10);
    k_strcpy(date,d);k_strcat(date," ");k_strcat(date,loc_month_short(now.month));
    k_strcat(date," ");k_strcat(date,yr);
    gfx_text_lg(x+22,y+45,date,aero_text());
    gfx_rect(x+22,y+84,w-44,2,aero_accent());
    gfx_text(x+22,y+104,T("Calendar follows your timezone.",
                          "Takvim yerel saati kullanir."),aero_dim());
    aero_chip(x+22,y+147,w-44,39,
              T("Open calendar >","Takvimi ac >"),false);
    i32 mx,my;bool held;mouse_get(&mx,&my,&held);(void)held;
    if(input&&mouse_peek_click()&&within(mx,my,x+22,y+147,w-44,39)){
        (void)mouse_consume_click();use_app(10);return;
    }
    aero_panel(x,y+221,w,164,22);
    gfx_text(x+22,y+240,T("SYSTEM STATUS","SISTEM DURUMU"),aero_dim());
    gfx_circle(x+28,y+280,6,net_connected()?0x20B890u:0xE7A453u);
    gfx_text(x+44,y+272,net_connected()?
        T("Network connected","Ag bagli"):
        T("Network not connected","Ag bagli degil"),aero_text());
    gfx_rect(x+22,y+312,w-44,1,aero_line());
    char ram[40],n[16];k_itoa((u32)(RAM_TOTAL_BYTES/(1024u*1024u)),n,10);
    k_strcpy(ram,"RAM: ");k_strcat(ram,n);k_strcat(ram," MiB");
    gfx_text(x+22,y+327,ram,aero_text());
    gfx_text(x+22,y+352,T("Real firmware memory map","Gercek bellek haritasi"),aero_dim());
}
static void quick_cards(bool input){
    if(window_overview||!SET.widgets_shown||apps_active()>=0||launchpad_is_open())return;
    const i32 W=(i32)FB.width,H=(i32)FB.height;
    real_status_widgets(input);
    i32 content=W-88;
    if(content>1050)content=1050;
    const i32 x=(W-content)/2;
    i32 y=H/2-153;
    if(y<206)y=206;
    gfx_text_lg(x,y-54,T("Your workspace","Calisma alanin"),aero_text());
    gfx_text(x,y-16,T("FAST ACCESS  /  NATIVE FALCONOS APPS",
                      "HIZLI ERISIM  /  YEREL FALCONOS UYGULAMALARI"),aero_dim());
    const char *titles[6]={"Files","Falco","Codedium","Discover","Notes","Settings"};
    const char *sub[6]={"Local files","Web tools","Build packages",
                        "App catalogue","Text editor","Personalize"};
    const i32 ids[6]={1,13,18,2,7,3};
    const i32 gap=13;
    const i32 tw=(content-gap*5)/6;
    i32 mx,my;bool held;mouse_get(&mx,&my,&held);(void)held;
    bool click=input&&mouse_peek_click();
    for(i32 i=0;i<6;i++){
        const i32 bx=x+i*(tw+gap);
        const bool hover=within(mx,my,bx,y+15,tw,161);
        aero_panel(bx,y+15,tw,161,20);
        if(hover){
            gfx_round_outline(bx,y+15,tw,161,20,aero_accent());
            gfx_rect(bx+23,y+17,tw-46,2,aero_accent());
        }
        gfx_round_rect(bx+19,y+31,58,58,18,apps_tint(ids[i]));
        apps_draw_icon(ids[i],bx+48,y+60);
        gfx_text(bx+19,y+104,titles[i],aero_text());
        gfx_text(bx+19,y+133,sub[i],aero_dim());
        if(hover&&click){
            (void)mouse_consume_click();use_app(ids[i]);return;
        }
    }
    const i32 by=y+212;
    aero_panel(x,by,content,90,22);
    gfx_round_rect(x+20,by+21,45,45,15,
                   net_connected()?0x147D6Bu:0xA86B25u);
    gfx_circle(x+42,by+43,9,0xFFFFFFu);
    gfx_text(x+82,by+20,T("System is ready","Sistem hazir"),aero_text());
    gfx_text(x+82,by+48,net_connected()?
        T("Ethernet is connected. HTTPS features depend on their backend.",
          "Ethernet bagli. HTTPS ozellikleri arka servise baglidir."):
        T("Offline mode. Open Settings for connection and hardware details.",
          "Cevrimdisi. Baglanti bilgileri icin Ayarlar'i ac."),aero_dim());
    const i32 bx=x+content-154;
    aero_chip(bx,by+25,133,39,T("Settings >","Ayarlar >"),true);
    if(click&&within(mx,my,bx,by+25,133,39))
        {(void)mouse_consume_click();use_app(3);}
}
/* Windows-style full width taskbar; paged pins/running apps, real tray. */
static void shelf(bool input,bool right){
    i32 W=(i32)FB.width,H=(i32)FB.height,y=H-64;shelf_collect();
    i32 mx,my;bool held;mouse_get(&mx,&my,&held);bool click=input&&!window_overview&&!launchpad_is_open()&&mouse_peek_click();
    u32 bg=aero_dark()?0x171D27u:0xF3F6FBu;
    gfx_rect(0,y,W,64,bg);gfx_rect(0,y,W,1,aero_line());
    gfx_round_rect_a(5,y+4,W-10,56,15,PAL_PANEL,160);
    bool hot=within(mx,my,8,y+7,48,49);
    gfx_round_rect(8,y+7,48,49,14,hot?0x3289E8u:0x1765CEu);
    gfx_text_lg_centered(32,y+16,"F",0xffffffu);
    if(click&&hot){(void)mouse_consume_click();launchpad_open();click=false;}
    bool overview=within(mx,my,62,y+7,44,49);
    aero_card(62,y+7,44,49,7,overview||window_overview);
    gfx_round_outline(72,y+19,18,14,3,aero_text());gfx_round_outline(78,y+26,18,14,3,aero_text());
    if(click&&overview){(void)mouse_consume_click();overview_set(true);click=false;}
    i32 tray=W-176,tile=52,gap=4,left=136,room=tray-left-26,visible=room/(tile+gap);
    if(visible<1)visible=1;
    if(shelf_first>0&&shelf_first>=shelf_count)shelf_first=0;
    if(shelf_cursor<shelf_first)shelf_first=shelf_cursor;
    if(shelf_cursor>=shelf_first+visible)shelf_first=shelf_cursor-visible+1;
    if(shelf_first<0)shelf_first=0;
    if(shelf_count>visible){
        aero_card(110,y+12,24,40,5,within(mx,my,110,y+12,24,40));
        gfx_text_centered(122,y+24,"<",aero_text());
        aero_card(tray-24,y+12,24,40,5,within(mx,my,tray-24,y+12,24,40));
        gfx_text_centered(tray-12,y+24,">",aero_text());
        if(click&&within(mx,my,110,y+12,24,40)){(void)mouse_consume_click();shelf_cursor=shelf_first>0?shelf_first-1:0;click=false;}
        if(click&&within(mx,my,tray-24,y+12,24,40)){(void)mouse_consume_click();shelf_cursor=shelf_first+visible<shelf_count?shelf_first+visible:shelf_count-1;click=false;}
    }
    for(i32 k=0;k<visible&&shelf_first+k<shelf_count;k++){
        i32 i=shelf_first+k,bx=left+k*(tile+gap),id=shelf_ids[i];bool hover=within(mx,my,bx,y+5,tile,54),running=apps_is_open(id);
        if(hover||running||i==shelf_cursor)aero_card(bx,y+5,tile,54,13,hover||apps_active()==id);
        apps_draw_icon(id,bx+tile/2,y+28);
        if(running){i32 width=apps_active()==id?24:10;gfx_round_rect(bx+tile/2-width/2,y+55,width,4,2,apps_active()==id?0x178CFFu:aero_dim());}
        if(input&&hover&&!window_overview&&!launchpad_is_open()){
            const char*name=apps_display_name(id);i32 tw=gfx_text_width(name)+24;if(tw>240)tw=240;
            i32 tx=bx+tile/2-tw/2;if(tx<0)tx=0;if(tx+tw>W)tx=W-tw;
            gfx_round_rect(tx,y-33,tw,29,6,aero_dark()?0x344961u:0xffffffu);
            gfx_text_centered(tx+tw/2,y-27,name,aero_text());
            if(right){desktop_menu_show(id,mx,y-12);click=false;right=false;}
        }
        if(hover&&click){(void)mouse_consume_click();shelf_cursor=i;if(apps_active()==id)apps_window_minimize();else use_app(id);click=false;}
    }
    gfx_rect(tray,y+10,1,44,aero_line());
    bool nhot=within(mx,my,tray+5,y+7,44,49);
    if(nhot)aero_card(tray+5,y+7,44,49,7,true);
    u32 c=net_connected()?0x20ad81u:0xc98732u;
    for(i32 i=0;i<4;i++)gfx_rect(tray+13+i*7,y+42-i*6,5,6+i*6,c);
    if(click&&nhot){(void)mouse_consume_click();use_app(21);click=false;}
    rtc_time_t now;rtc_local(&now);char clock[16],hh[8],mm[8];k_itoa(now.hour,hh,10);k_itoa(now.min,mm,10);
    k_strcpy(clock,now.hour<10?"0":"");k_strcat(clock,hh);k_strcat(clock,":");if(now.min<10)k_strcat(clock,"0");k_strcat(clock,mm);
    char date[24],num[8];k_itoa(now.day,num,10);k_strcpy(date,num);k_strcat(date," ");k_strcat(date,loc_month_short(now.month));
    gfx_text_centered(tray+94,y+15,clock,aero_text());gfx_text_centered(tray+94,y+36,date,aero_dim());
    if(click&&within(mx,my,tray+50,y+4,99,54)){(void)mouse_consume_click();use_app(10);click=false;}
    if(capture_studio_recording())gfx_circle(tray+145,y+9,4,COL_ERR);
    gfx_rect(W-15,y+8,1,48,aero_line());
    if(within(mx,my,W-14,y,14,64)){gfx_rect_a(W-14,y,14,64,0x388FE9u,70);if(click){(void)mouse_consume_click();apps_show_desktop();}}
}
/* Native, live window overview: each card refers to an existing window,
 * including minimized apps outside the pinned shelf. No fake thumbnails. */
static void draw_window_overview(void){
    i32 W=(i32)FB.width,H=(i32)FB.height,n=apps_window_count();
    i32 w=W-96;if(w>1024)w=1024;
    i32 cols=4,rows=(n+cols-1)/cols;if(rows<1)rows=1;
    i32 h=126+rows*112,x=(W-w)/2,y=(H-h)/2;
    gfx_rect_a(0,30,W,H-30,0x000000u,104);
    aero_panel(x,y,w,h,24);
    gfx_text_lg(x+26,y+18,T("Open windows","Acik pencereler"),aero_text());
    gfx_text(x+27,y+58,T("F3 / Esc to close   |   Alt+Tab to switch","F3 / Esc kapat   |   Alt+Tab gecis"),aero_dim());
    if(n==0)gfx_text_centered(W/2,y+110,T("No windows open","Acik pencere yok"),aero_text());
    i32 mx,my;bool held;mouse_get(&mx,&my,&held);(void)held;
    bool click=mouse_peek_click();
    i32 tile=(w-60)/cols;
    for(i32 j=0;j<n;j++){
        i32 ax=x+24+(j%cols)*tile,ay=y+92+(j/cols)*112;
        bool hover=within(mx,my,ax,ay,tile-12,100);
        aero_card(ax,ay,tile-12,100,15,hover||j==window_selected);
        i32 id=apps_window_id(j);
        apps_draw_icon(id,ax+32,ay+32);
        gfx_text(ax+12,ay+58,apps_display_name(id),aero_text());
        gfx_text(ax+12,ay+80,apps_window_hidden(j)?T("Minimized","Simge durumunda"):T("Open","Acik"),aero_dim());
        if(click&&hover){(void)mouse_consume_click();apps_window_focus(j);overview_set(false);return;}
    }
    if(click){(void)mouse_consume_click();if(!within(mx,my,x,y,w,h))overview_set(false);}
}
void mode_personal_render(u32 frame){
    static bool previous_held;
    i32 mx,my;bool held;mouse_get(&mx,&my,&held);
    bool pending=mouse_peek_click(),edge=pending||(held&&!previous_held);
    previous_held=held;
    bool overlay=launchpad_is_open()||power_menu_is_open()||helppanel_is_open();
    bool popup=desktop_menu_active(),blocked=overlay||popup||window_overview;
    bool right=false;
    if(!overlay)right=mouse_consume_right();
    else if(!launchpad_is_open())(void)mouse_consume_right();
    if(popup&&!overlay){
        if(pending)(void)mouse_consume_click();
        desktop_menu_pointer(mx,my,pending,right);
        right=false;
    }
    apps_window_modal(blocked);
    backdrop();
    if(!blocked&&my>=34&&my<(i32)FB.height-64&&!apps_window_hit(mx,my)){
        if(right){desktop_menu_show(desktop_pins_hit(mx,my),mx,my);right=false;blocked=true;}
        else if(pending&&desktop_pins_input_click(mx,my)){(void)mouse_consume_click();edge=false;}
    }
    quick_cards(!blocked);
    if(!window_overview)desktop_pins_render(frame);
    if(!blocked&&apps_active()>=0){
        bool wm_used=apps_wm_handle_mouse(mx,my,held,edge&&(!pending||mouse_peek_click()));
        if(edge&&wm_used)(void)mouse_consume_click();
    }
    apps_window_modal(blocked||desktop_menu_active());
    apps_render_active(frame);
    shelf(!blocked,right);
    if(window_overview)draw_window_overview();
    static bool overview_reported=false;
    if(window_overview&&!overview_reported){const char*s="\nSHELL:OVERVIEW\n";while(*s)outb(0xE9,(u8)*s++);}
    overview_reported=window_overview;
    if(desktop_menu_active()&&!overlay)desktop_menu_render();
    if(!overlay&&pending&&mouse_peek_click())(void)mouse_consume_click();
}
