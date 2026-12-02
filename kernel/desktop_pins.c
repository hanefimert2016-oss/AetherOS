/* FalconOS shell shortcuts. Store stable IDs, not volatile catalogue indices.
 * Per-account preference file is persisted by FalconFS when a safe disk is mounted.
 * This is shell configuration, not an OS security boundary. */
#include "falcon.h"
#include "shfs.h"
#define LIMIT 32
typedef struct {char key[36],label[48];u8 flags;} pin_t;
static pin_t pins[LIMIT];
static i32 owner=-999;
static char config[SHFS_PATH];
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
    owner=SET.active_user;k_memset(pins,0,sizeof pins);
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
    const i32 defaults[]={1,14,21,22,2,4,18,7,3};
    for(i32 i=0;i<9;i++)if(apps_shortcut_key(defaults[i],pins[i].key))pins[i].flags=2;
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
void desktop_pins_render(u32 frame){
    (void)frame;load();i32 slot=0;
    for(i32 i=0;i<LIMIT;i++)if(pins[i].flags&1){
        i32 id=id_for(&pins[i]);if(id<0)continue;
        i32 x,y;geometry(slot++,&x,&y);if(x+108>(i32)FB.width)break;
        gfx_round_rect_a(x+20,y+3,64,56,11,PAL_PANEL,220);
        apps_draw_icon(id,x+52,y+31);
        char label[14];const char *name=desktop_pin_label(id);i32 n=0;
        while(name[n]&&n<12){label[n]=name[n];n++;}label[n]=0;
        gfx_round_rect_a(x,y+62,108,20,5,0x182C48u,180);
        gfx_text_centered(x+54,y+64,label,0xFFFFFFu);
    }
}
bool desktop_pins_input_click(i32 mx,i32 my){
    load();i32 slot=0;
    for(i32 i=0;i<LIMIT;i++)if(pins[i].flags&1){
        i32 id=id_for(&pins[i]);if(id<0)continue;
        i32 x,y;geometry(slot++,&x,&y);
        if(mx>=x&&mx<x+108&&my>=y&&my<y+84){apps_open(id);return true;}
    }
    return false;
}
