/* FalconOS shell shortcuts. Store stable IDs, not volatile catalogue indices.
 * Per-account preference file is persisted by FalconFS when a safe disk is mounted.
 * This is shell configuration, not an OS security boundary. */
#include "falcon.h"
#include "shfs.h"
#include "aeroflow.h"
#define LIMIT 32
typedef struct {char key[36],label[48];u8 flags;} pin_t;
static pin_t pins[LIMIT];
static i32 owner=-999;
static i32 selected=-1,last_click=-1;
static u32 click_ms;
static i32 popup, target=-1, choice, px,py,pw,ph;
static bool menu_reported;
static char rename[48];static i32 rename_len;
static char config[SHFS_PATH];
static char selected_file[SHFS_PATH];
static u32 file_click_ms;
static bool desktop_child(const shfs_ent_t*f){
    const char*prefix=SHFS_DESKTOP "/";u32 n=sizeof(SHFS_DESKTOP "/")-1;
    if(!f||!f->used||k_strncmp(f->path,prefix,n)||!f->path[n])return false;
    for(const char*p=f->path+n;*p;p++)if(*p=='/')return false;
    return true;
}
static bool printable(const char *s,u32 cap){for(u32 i=0;i<cap;i++){u8 c=s[i];if(!c)return i>0;if(c<32||c==127)return false;}return false;}
static void save(void){
    shfs_ent_t *f=shfs_open_w_abs(config,false);if(!f)return;
    /* Store a text-safe representation; binary NULs broke PFS replay. */
    u32 at=0;const char*magic="FSC2\n";while(*magic)f->data[at++]=*magic++;
    for(i32 i=0;i<LIMIT;i++)if(pins[i].flags){f->data[at++]=(char)('0'+pins[i].flags);f->data[at++]='|';
        const char*k=pins[i].key;while(*k)f->data[at++]=*k++;f->data[at++]='|';
        const char*l=pins[i].label;while(*l)f->data[at++]=*l=='|'?'_':*l,l++;f->data[at++]='\n';}
    f->len=at;f->data[at]=0;
}
static void load(void){
    if(owner==SET.active_user)return;
    owner=SET.active_user;selected=last_click=-1;selected_file[0]=0;popup=0;k_memset(pins,0,sizeof pins);
    char num[16];k_itoa(owner>=0?(u32)owner:0,num,10);
    k_strcpy(config,"/home/falcon/.shortcuts-");k_strcat(config,num);
    shfs_ent_t*f=shfs_lookup(config);
    if(f&&!f->is_dir&&f->len>=5&&f->len<SHFS_FBYTES&&k_strncmp(f->data,"FSC2\n",5)==0){
        const char*p=f->data+5,*end=f->data+f->len;i32 slot=0;
        while(p<end&&slot<LIMIT){pin_t*q=&pins[slot];if(end-p<4||*p<'1'||*p>'3'||p[1]!='|')break;q->flags=(u8)(*p-'0');p+=2;
            u32 n=0;while(p<end&&*p!='|'&&*p!='\n'&&n+1<sizeof q->key)q->key[n++]=*p++;
            if(p==end||*p++!='|'){k_memset(q,0,sizeof *q);break;}q->key[n]=0;n=0;
            while(p<end&&*p!='\n'&&n+1<sizeof q->label)q->label[n++]=*p++;
            if(p==end||*p++!='\n'){k_memset(q,0,sizeof *q);break;}q->label[n]=0;
            if(!printable(q->key,sizeof q->key)||(q->label[0]&&!printable(q->label,sizeof q->label)))k_memset(q,0,sizeof *q);else slot++;
        }return;
    }
    if(f&&!f->is_dir&&f->len==4+sizeof pins&&k_strncmp(f->data,"FSC1",4)==0){
        k_memcpy(pins,f->data+4,sizeof pins);
        for(i32 i=0;i<LIMIT;i++)if(pins[i].flags>3||
            !printable(pins[i].key,sizeof pins[i].key)||
            (pins[i].label[0]&&!printable(pins[i].label,sizeof pins[i].label)))k_memset(&pins[i],0,sizeof pins[i]);
        return;
    }
    const i32 defaults[]={1,13,21,22,2,4,18,7,3};
    for(i32 i=0;i<9;i++)if(apps_shortcut_key(defaults[i],pins[i].key))pins[i].flags=(i<3)?3:2;
}
static i32 find(i32 id,bool create){
    load();char key[36];if(!apps_shortcut_key(id,key))return -1;
    i32 free_slot=-1;
    for(i32 i=0;i<LIMIT;i++){
        if(pins[i].flags&&k_strcmp(pins[i].key,key)==0)return i;
        if(!pins[i].flags&&free_slot<0)free_slot=i;
    }
    if(create&&free_slot>=0){k_memset(&pins[free_slot],0,sizeof pins[free_slot]);k_strcpy(pins[free_slot].key,key);return free_slot;}
    return -1;
}
static bool toggle(i32 id,u8 flag){
    i32 i=find(id,true);if(i<0)return false;
    pins[i].flags^=flag;bool on=(pins[i].flags&flag)!=0;
    if(!pins[i].flags)k_memset(&pins[i],0,sizeof pins[i]);
    save();return on;
}
bool desktop_pin_toggle(i32 id){return toggle(id,1);}
bool taskbar_pin_toggle(i32 id){return toggle(id,2);}
bool desktop_pin_is_pinned(i32 id){i32 i=find(id,false);return i>=0&&(pins[i].flags&1);}
bool taskbar_pin_is_pinned(i32 id){i32 i=find(id,false);return i>=0&&(pins[i].flags&2);}
const char* desktop_pin_label(i32 id){i32 i=find(id,false);return i>=0&&pins[i].label[0]?pins[i].label:apps_display_name(id);}
bool desktop_pin_rename(i32 id,const char *label){
    if(!label||!printable(label,48))return false;
    for(const char *s=label;*s;s++)if(*s=='|')return false;
    i32 i=find(id,true);if(i<0)return false;
    pins[i].flags|=1;k_strcpy(pins[i].label,label);save();return true;
}
static void geometry(i32 slot,i32*x,i32*y){
    i32 top=SET.widgets_shown?180:50,rows=((i32)FB.height-112-top)/94;if(rows<1)rows=1;
    *x=18+(slot/rows)*116;*y=top+(slot%rows)*94;
}
static i32 id_for(pin_t*p){char key[36];for(i32 id=0;id<apps_count();id++)
    if(apps_shortcut_key(id,key)&&k_strcmp(key,p->key)==0)return id;
    return -1;}
static i32 pinned_count(void){i32 n=0;for(i32 i=0;i<LIMIT;i++)if((pins[i].flags&1)&&id_for(&pins[i])>=0)n++;return n;}
static const char* file_hit(i32 mx,i32 my){
    i32 slot=pinned_count();for(i32 i=0;i<SHFS_MAX_ENTRIES;i++){
        shfs_ent_t*f=shfs_slot(i);if(!desktop_child(f))continue;
        i32 x,y;geometry(slot++,&x,&y);if(x+108>(i32)FB.width)break;
        if(mx>=x&&mx<x+108&&my>=y&&my<y+84)return f->path;
    }return 0;
}
void desktop_pins_render(u32 frame){
    (void)frame;load();i32 slot=0;
    for(i32 i=0;i<LIMIT;i++)if(pins[i].flags&1){
        i32 id=id_for(&pins[i]);if(id<0)continue;
        i32 x,y;geometry(slot++,&x,&y);if(x+108>(i32)FB.width)break;
        if(id==selected){gfx_round_rect_a(x,y,108,85,13,0x3C7DCCu,105);gfx_round_outline(x,y,108,85,13,0x94CBFFu);}
        gfx_round_rect_a(x+22,y+5,60,54,15,0x152840u,62);
        gfx_round_rect_a(x+23,y+2,58,54,15,PAL_PANEL,242);
        apps_draw_icon(id,x+52,y+31);
        char label[48];const char *name=desktop_pin_label(id);i32 n=0;
        while(name[n]&&n<47){label[n]=name[n];n++;}label[n]=0;
        while(n>0&&gfx_text_width(label)>104){do{n--;}while(n>0&&((u8)label[n]&0xC0u)==0x80u);label[n]=0;}
        gfx_round_rect_a(x+2,y+62,104,21,9,0x182C48u,142);
        gfx_text_centered(x+54,y+64,label,0xFFFFFFu);
    }
    slot=pinned_count();
    for(i32 i=0;i<SHFS_MAX_ENTRIES;i++){
        shfs_ent_t*f=shfs_slot(i);if(!desktop_child(f))continue;
        i32 x,y;geometry(slot++,&x,&y);if(x+108>(i32)FB.width)break;
        if(k_strcmp(selected_file,f->path)==0){gfx_round_rect_a(x,y,108,85,13,0x3C7DCCu,105);gfx_round_outline(x,y,108,85,13,0x94CBFFu);}
        gfx_round_rect_a(x+22,y+5,60,54,15,0x152840u,62);
        gfx_round_rect_a(x+23,y+2,58,54,15,PAL_PANEL,242);
        apps_draw_icon(1,x+52,y+31);
        char label[SHFS_PATH];k_strcpy(label,f->path+sizeof(SHFS_DESKTOP "/")-1);
        i32 n=k_strlen(label);while(n>0&&gfx_text_width(label)>104){do{n--;}while(n>0&&((u8)label[n]&0xc0u)==0x80u);label[n]=0;}
        gfx_round_rect_a(x+2,y+62,104,21,9,0x182C48u,142);gfx_text_centered(x+54,y+64,label,0xFFFFFFu);
    }
}
i32 desktop_pins_hit(i32 mx,i32 my){
    load();i32 slot=0;
    for(i32 i=0;i<LIMIT;i++)if(pins[i].flags&1){
        i32 id=id_for(&pins[i]);if(id<0)continue;
        i32 x,y;geometry(slot++,&x,&y);
        if(mx>=x&&mx<x+108&&my>=y&&my<y+84)return id;
    }
    return -1;
}

/* The selected shortcut is independent of application/window focus. */
bool desktop_pins_input_click(i32 mx,i32 my){
    i32 id=desktop_pins_hit(mx,my);u32 now=pit_ms();
    if(id<0){
        selected=last_click=-1;const char*path=file_hit(mx,my);
        if(!path){selected_file[0]=0;return false;}
        bool open=k_strcmp(selected_file,path)==0&&now-file_click_ms<=450u;
        k_strcpy(selected_file,path);file_click_ms=now;(void)mouse_consume_double();
        if(open){apps_open_desktop_file(selected_file);selected_file[0]=0;}return true;
    }
    selected_file[0]=0;
    bool open=id==selected&&id==last_click&&now-click_ms<=450u;
    selected=id;last_click=open?-1:id;click_ms=now;
    (void)mouse_consume_double();
    if(open)apps_open(id);
    return true;
}
bool desktop_menu_active(void){return popup!=0;}
void desktop_menu_close(void){menu_reported=false;popup=0;target=-1;choice=0;rename_len=0;rename[0]=0;last_click=-1;}
void desktop_pins_reset(void){desktop_menu_close();selected=-1;selected_file[0]=0;}
static i32 rows(void){return target<0?5:(apps_is_open(target)?5:4);}
static void place(i32 x,i32 y,i32 w,i32 h){
    pw=w;ph=h;if(pw>(i32)FB.width-12)pw=(i32)FB.width-12;
    px=x;py=y;if(px+pw>(i32)FB.width-6)px=(i32)FB.width-pw-6;
    if(py+ph>(i32)FB.height-70)py=(i32)FB.height-70-ph;
    if(px<6)px=6;if(py<36)py=36;
}
void desktop_menu_show(i32 id,i32 mx,i32 my){
    load();desktop_menu_close();target=id;
    if(id>=0&&desktop_pin_is_pinned(id))selected=id;
    popup=1;place(mx,my,250,42+rows()*34+8);
}
static void begin_rename(i32 id){
    target=id;popup=2;rename_len=0;const char*s=desktop_pin_label(id);
    while(*s&&rename_len<47)rename[rename_len++]=*s++;
    rename[rename_len]=0;
    place(((i32)FB.width-400)/2,((i32)FB.height-158)/2,400,158);
}
static const char* item(i32 i){
    if(target<0){switch(i){
        case 0:return T("Open launcher","Uygulamalari ac");
        case 1:return T("Settings","Ayarlar");
        case 2:return T("Network center","Ag merkezi");
        case 3:return T("Show desktop","Masaustunu goster");
        default:return T("Next wallpaper","Arka plani degistir");
    }}
    switch(i){
        case 0:return T("Open","Ac");
        case 1:return desktop_pin_is_pinned(target)?T("Remove shortcut","Kisayolu kaldir"):T("Add desktop shortcut","Masaustune kisayol ekle");
        case 2:return taskbar_pin_is_pinned(target)?T("Unpin from taskbar","Gorev cubugundan kaldir"):T("Pin to taskbar","Gorev cubuguna sabitle");
        case 3:return T("Rename shortcut","Kisayolu yeniden adlandir");
        default:return T("Close window","Pencereyi kapat");
    }
}
static void action(i32 i){
    i32 id=target;
    if(id>=0&&i==3){begin_rename(id);return;}
    desktop_menu_close();
    if(id<0){if(i==0)launchpad_open();else if(i==1)apps_open(3);else if(i==2)apps_open(21);else if(i==3)apps_show_desktop();else{media_reset();SET.wallpaper_style=(SET.wallpaper_style+1u)%8u;(void)diskdb_save();}return;}
    if(i==0)apps_open(id);
    else if(i==1){if(!desktop_pin_toggle(id)&&selected==id)selected=-1;}
    else if(i==2)(void)taskbar_pin_toggle(id);
    else if(i==4)(void)apps_close_id(id);
}
bool desktop_menu_input(i32 key){
    if(!popup)return false;
    if(key==KEY_ESC){desktop_menu_close();return true;}
    if(popup==2){
        if(key==KEY_ENTER){if(rename_len&&desktop_pin_rename(target,rename)){selected=target;desktop_menu_close();}return true;}
        if((key=='a'||key=='A')&&(kbd_mod_state()&KMOD_CTRL)){rename_len=0;rename[0]=0;return true;}
        if(key==KEY_BACKSPACE){if(rename_len){do{rename_len--;}while(rename_len&&((u8)rename[rename_len]&0xC0u)==0x80u);rename[rename_len]=0;}return true;}
        char b[4];i32 n=key_to_utf8(key,b);
        if(n>0&&rename_len+n<48&&b[0]!='|'&&(u8)b[0]>=32){for(i32 j=0;j<n;j++)rename[rename_len++]=b[j];rename[rename_len]=0;}
        return true;
    }
    if(key==KEY_UP)choice=(choice+rows()-1)%rows();
    else if(key==KEY_DOWN)choice=(choice+1)%rows();
    else if(key==KEY_ENTER)action(choice);
    return true;
}
bool desktop_pins_key(i32 key){
    load();if(selected_file[0]&&key==KEY_ENTER){apps_open_desktop_file(selected_file);selected_file[0]=0;return true;}
    if(selected<0||!desktop_pin_is_pinned(selected))return false;
    if(key==KEY_ENTER){apps_open(selected);return true;}
    if(key==KEY_F4){begin_rename(selected);return true;}
    if(key==KEY_DEL){(void)desktop_pin_toggle(selected);selected=last_click=-1;return true;}
    return false;
}
void desktop_menu_pointer(i32 mx,i32 my,bool click,bool right){
    if(!popup)return;
    if(right){desktop_menu_close();return;}
    if(!click)return;
    if(mx<px||mx>=px+pw||my<py||my>=py+ph){desktop_menu_close();return;}
    if(popup==1&&my>=py+42&&my<py+42+rows()*34){action((my-py-42)/34);}
    else if(popup==2&&my>=py+112){if(mx>=px+pw/2)desktop_menu_input(KEY_ENTER);else desktop_menu_close();}
}
void desktop_menu_render(void){
    if(!popup)return;
    aero_panel(px,py,pw,ph,12);
    if(!menu_reported){const char*s="\nSHELL:MENU\n";while(*s)outb(0xE9,(u8)*s++);menu_reported=true;}
    if(popup==2){
        gfx_text(px+16,py+14,T("Rename shortcut","Kisayol adi"),aero_text());
        aero_card(px+14,py+44,pw-28,43,7,true);
        const char*s=rename;while(*s&&gfx_text_width(s)>pw-52){s++;while(((u8)*s&0xC0u)==0x80u)s++;}
        gfx_text(px+25,py+58,s,aero_text());
        aero_chip(px+14,py+112,pw/2-20,34,T("Cancel","Iptal"),false);
        aero_chip(px+pw/2+4,py+112,pw/2-18,34,T("Save","Kaydet"),true);
        return;
    }
    gfx_text(px+16,py+14,target<0?T("Desktop","Masaustu"):apps_display_name(target),aero_text());
    gfx_rect(px+12,py+38,pw-24,1,aero_line());
    i32 mx,my;bool held;mouse_get(&mx,&my,&held);(void)held;
    for(i32 i=0;i<rows();i++){
        i32 y=py+42+i*34;
        bool hot=(mx>=px&&mx<px+pw&&my>=y&&my<y+34);
        if(hot||i==choice)aero_card(px+5,y,pw-10,32,6,hot||i==choice);
        gfx_text(px+15,y+8,item(i),aero_text());
    }
}
