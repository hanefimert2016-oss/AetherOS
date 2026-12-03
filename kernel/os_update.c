/* FalconOS V2 native System Updater. Separate COM2 channel from
 * Marketplace's COM1. Only QEMU host updater can replace the guest ISO.
 * No direct production disk writes. Auto-CHECK by default, optional
 * auto-STAGE, ALWAYS reboot via normal Power menu. Never fake success.
 */
#include "falcon.h"
#include "version.h"
#include "shfs.h"
#include "update_manifest.h"
#include "largefs.h"
#include "falco_http.h"
static char feed[8192];
static i32 app_updates;
static fos_manifest candidate;
static bool os_candidate,iso_saved;
static char saved_version[28];
static bool native_mode(void){
#ifdef FALCON_NATIVE_MARKET
    return true;
#else
    return native_net_is_wifi();
#endif
}
static bool owner_can_apply(void){return SET.active_user>=0&&SET.active_user==SET.default_user;}
#define UPDATE_PORT 0x2F8
#define UPDATE_LINE 136
static char line[UPDATE_LINE],label[48],details[120];
static i32 line_len;
static u32 last_check,launch_ms;
static bool auto_stage,has_update,staged,checking,installing,boot_started;
static u8 channel; /* 0 Stable, 1 Beta, 2 Alpha */
static char next_version[28];
static void status(const char *s,const char *d);
static void send_char(char c){
    u32 watchdog=40000;
    while(watchdog-- && !(inb(UPDATE_PORT+5)&0x20)){}
    if(watchdog)outb(UPDATE_PORT,(u8)c);
}
static void send(const char *message){
    while(*message)send_char(*message++);
}
const char *os_update_channel_name(void){
    return channel==0?"Stable":channel==2?"Alpha":"Beta";
}
u8 os_update_channel(void){return channel;}
void os_update_set_channel(u8 next){
    if(!owner_can_apply()||next>2||installing||staged||next==channel)return;
    channel=next;SET.update_channel=next;
    (void)diskdb_save();
    has_update=false;checking=false;next_version[0]=0;os_candidate=iso_saved=false;
    status("Release channel changed",
        "Stable, Beta and Alpha have different verified update feeds.");
    os_update_check();
}
static bool token_version(const char *p,i32 max){
    i32 n=0;bool digit=false;
    if(!p||!p[0])return false;
    while(p[n]){
        char c=p[n];
        if((c>='0'&&c<='9'))digit=true;
        else if(c!='.'&&c!='-'&&!(c>='a'&&c<='z'))return false;
        if(++n>=max)return false;
    }
    return digit;
}
static void copy(char *dst,i32 cap,const char *src){
    i32 n=0;
    if(!cap)return;
    while(src[n]&&n<cap-1){dst[n]=src[n];n++;}
    dst[n]=0;
}
static void status(const char *s,const char *d){
    copy(label,sizeof label,s);
    copy(details,sizeof details,d);
}
static void accept(const char *packet){
    if(k_strncmp(packet,"AVAILABLE|",10)==0){
        const char *v=packet+10;
        if(!token_version(v,sizeof next_version))return;
        copy(next_version,sizeof next_version,v);
        has_update=true;checking=false;
        status("Update available","Verified update candidate found. Select Install.");
        outb(0xE9,'u');outb(0xE9,'A');
        if(auto_stage)os_update_apply();
    }else if(k_strncmp(packet,"CURRENT|",8)==0){
        checking=false;has_update=false;
        status("Up to date","No newer approved FalconOS ISO available.");
        outb(0xE9,'u');outb(0xE9,'C');
    }else if(k_strncmp(packet,"EMPTY|",6)==0){
        checking=false;has_update=false;next_version[0]=0;
        status("No published build",
            "This program has no approved ISO yet. No update installed.");
        outb(0xE9,'u');outb(0xE9,'N');
    }else if(k_strncmp(packet,"STAGED|",7)==0){
        if(token_version(packet+7,sizeof next_version)){
            checking=false;installing=false;staged=true;
            copy(next_version,sizeof next_version,packet+7);
            status("Restart required","Verified ISO inserted into QEMU virtual CD. Restart to boot new OS.");
            outb(0xE9,'u');outb(0xE9,'S');
        }
    }else if(k_strncmp(packet,"BUSY|",5)==0){
        status("Update downloading","Fetching and verifying ISO on host. Keep VM running.");
    }else if(k_strncmp(packet,"ERROR|",6)==0){
        installing=false;checking=false;
        status("Update failed",packet+6);
        outb(0xE9,'u');outb(0xE9,'E');
    }
}
void os_update_init(void){
    outb(UPDATE_PORT+1,0);
    outb(UPDATE_PORT+3,0x80);
    outb(UPDATE_PORT+0,1);outb(UPDATE_PORT+1,0);
    outb(UPDATE_PORT+3,3);outb(UPDATE_PORT+2,0xC7);
    outb(UPDATE_PORT+4,3);
    auto_stage=SET.update_auto_install;
    channel=SET.update_channel<=2?SET.update_channel:1;
    last_check=launch_ms=pit_ms();
    status("System Updates",native_mode()?"Connect network, then C/F5 to check the selected channel":"Checking automatically after desktop opens. Manual check: C.");
}
static void native_update_check(void){
    checking=true;last_check=pit_ms();has_update=os_candidate=false;app_updates=0;next_version[0]=0;
    if(!net_connected()){checking=false;status("Network unavailable","Connect Wi-Fi or Ethernet in Network Center");return;}
    market_refresh();
    if(market_catalog_fresh())for(i32 i=0;i<market_count();i++)if(market_has_update(i))app_updates++;
    const char *paths[]={"/hanefimert2016-oss/FalconOS-Marketplace/updates/os/stable/latest.fosup",
        "/hanefimert2016-oss/FalconOS-Marketplace/updates/os/latest.fosup",
        "/hanefimert2016-oss/FalconOS-Marketplace/updates/os/alpha/latest.fosup"};
    bool ok=native_https_get("raw.githubusercontent.com",paths[channel],feed,sizeof feed);
    checking=false;has_update=app_updates>0;
    u32 len=ok?native_https_response_size():0,at=0;
    while(at+3<len&&!(feed[at]=='\r'&&feed[at+1]=='\n'&&feed[at+2]=='\r'&&feed[at+3]=='\n'))at++;
    if(!ok||at+3>=len||!fos_parse(feed+at+4,len-at-4,channel,&candidate)){
        status(!ok?"OS feed HTTPS unavailable":"OS feed missing or invalid",app_updates?"Reviewed app updates available":"No verified manifest for this channel; no disk writes");return;
    }
    copy(next_version,sizeof next_version,candidate.version);
    os_candidate=market_version_compare(candidate.version,FALCON_RELEASE_SEMVER)>0;
    if(iso_saved&&k_strcmp(saved_version,candidate.version)==0)os_candidate=false;
    has_update=app_updates>0||os_candidate;
    status(os_candidate?"New OS version available":app_updates?"Application updates available":"No newer OS in selected channel",
        os_candidate?"Download verified ISO to FalconFS; physical boot remains manual":iso_saved?"Verified ISO staged; install from recovery media":"Native HTTPS; application updates use reviewed catalog");
    const char*m="\nUPDATE:MANIFEST-PASS\n";while(*m)outb(0xe9,(u8)*m++);
}
/* Only stage a verified ISO file on an already authorized FalconFS data
 * partition. Never touch GPT, ESP or a live boot volume. */
typedef struct {const fos_manifest*info;char path[56];sha256_ctx hash;u32 received;bool opened;} os_sink;
static bool iso_begin(u32 n,void*ctx){
    os_sink*s=ctx;if(n!=s->info->bytes)return false;s->opened=lfs_begin(s->path,n);if(s->opened)sha256_init(&s->hash);return s->opened;
}
static bool iso_write(const u8*p,u32 n,void*ctx){
    os_sink*s=ctx;int key;while((key=kbd_poll())!=-1)if(key==KEY_ESC)return false;
    if(n>s->info->bytes-s->received||!lfs_append(p,n))return false;
    sha256_update(&s->hash,p,n);s->received+=n;
    static u32 last;u32 now=pit_ms();if(now-last>=250u||s->received==s->info->bytes){
        last=now;i32 w=(i32)FB.width,h=(i32)FB.height;if(w>460&&h>160){char msg[96]="Verified ISO download: ",num[16];k_itoa((u32)((u64)s->received*100u/s->info->bytes),num,10);k_strcat(msg,num);k_strcat(msg,"% | Esc cancel");
        gfx_round_rect(w/2-220,h/2-40,440,80,12,0x172d44u);gfx_text_centered(w/2,h/2-20,msg,0xffffffu);gfx_rect(w/2-190,h/2+10,380,8,0x52667du);gfx_rect(w/2-190,h/2+10,(i32)((u64)s->received*380u/s->info->bytes),8,0x26b9d8u);gfx_present();}}
    return true;
}
static bool saved_matches(const char*path,const fos_manifest*info){
    u32 size=0;bool found=false;for(u32 i=0;i<LFS_SLOTS;i++){char p[SHFS_PATH];if(lfs_info(i,p,&size)&&!k_strcmp(p,path)){found=true;break;}}
    if(!found||size!=info->bytes)return false;
    static u8 part[4096];sha256_ctx hash;sha256_init(&hash);
    for(u32 at=0;at<size;){u32 n=size-at;if(n>sizeof part)n=sizeof part;
        if(lfs_read_at(path,at,part,n)!=(i32)n)return false;sha256_update(&hash,part,n);at+=n;}
    u8 digest[32];char hex[65];sha256_final(&hash,digest);hex_encode(digest,32,hex);return !k_strcmp(hex,info->sha);
}
static bool native_stage_iso(void){
    if(!lfs_ready()){status("OS download needs FalconFS","Choose an authorized data partition; no automatic formatting");return false;}
    os_sink sink={0};sink.info=&candidate;
    k_strcpy(sink.path,"/home/falcon/Downloads/");k_strcat(sink.path,candidate.asset);
    if(lfs_exists(sink.path)){
        if(!saved_matches(sink.path,&candidate)){status("Existing ISO rejected","Wrong size or digest. Existing file unchanged.");return false;}
        iso_saved=true;os_candidate=false;copy(saved_version,sizeof saved_version,candidate.version);
        status("Verified ISO already staged","Existing file matches release manifest. Physical boot remains manual.");return true;
    }
    static char url[256];k_strcpy(url,"https://github.com/hanefimert2016-oss/FalconOS-Marketplace/releases/download/");
    k_strcat(url,candidate.tag);k_strcat(url,"/");k_strcat(url,candidate.asset);
    bool ok=native_https_stream(url,iso_begin,iso_write,&sink);
    u8 digest[32];char hex[65];if(sink.opened){sha256_final(&sink.hash,digest);hex_encode(digest,32,hex);}
    if(!ok||!sink.opened||sink.received!=candidate.bytes||k_strcmp(hex,candidate.sha)!=0){if(sink.opened)lfs_abort();status("OS download rejected","Transfer incomplete, cancelled or digest mismatch; no commit");return false;}
    if(!lfs_finish()){status("OS download commit failed","No boot media changed");return false;}
    iso_saved=true;os_candidate=false;copy(saved_version,sizeof saved_version,candidate.version);status("Verified ISO staged","Downloads contains verified ISO; install via recovery media. Current OS unchanged.");
    return true;
}
void os_update_check(void){
    if(installing)return;
    /* A manual check may refresh an in-flight automatic check. The timer
     * only auto-dispatches when idle, so this cannot create background
     * polling floods. Keep staged media unchanged until reboot. */
    if(staged||installing)return;
    if(native_mode()){native_update_check();return;}
    send("CHECK|" FALCON_RELEASE_SEMVER "|");
    send(channel==0?"stable":channel==2?"alpha":"beta");
    send("\n");
    checking=true;
    last_check=pit_ms();
    status("Checking for updates","Request sent to read-only QEMU update bridge.");
    outb(0xE9,'u');outb(0xE9,'Q');
}
void os_update_apply(void){
    if(!has_update||installing||staged)return;
    if(!owner_can_apply()){status("Owner approval required","Sign in to the primary account to install updates");return;}
    if(native_mode()){
        installing=true;i32 failed=0;for(i32 i=0;i<market_count();i++)if(market_has_update(i)){market_download(i);if(market_has_update(i))failed++;}
        app_updates=failed;
        if(os_candidate)(void)native_stage_iso();
        else status(failed?"Some app updates failed":"Application updates installed",failed?"Retry after refreshing Discover":"No OS boot media changed");
        installing=false;has_update=os_candidate||app_updates>0;return;
    }
    send("INSTALL|");send(next_version);send("\n");
    installing=true;status("Update downloading",
       "New ISO will be verified on host and loaded into virtual CD-ROM.");
    outb(0xE9,'u');outb(0xE9,'I');
}
void os_update_poll(void){
    if(native_mode()){
        /* No unsolicited serial replies. Never update while locked or from
         * another user's session. Automatic transfers are opt-in. */
        if(!lockscreen_is_unlocked()||!owner_can_apply()||!net_connected()||checking||installing||apps_active()>=0||launchpad_is_open()||capture_studio_recording())return;
        u32 now=pit_ms();
        if((!boot_started&&(u32)(now-launch_ms)>30000u)||(boot_started&&(u32)(now-last_check)>21600000u)){
            boot_started=true;native_update_check();
            if(auto_stage&&has_update&&(!os_candidate||lfs_ready()))os_update_apply();
        }
        return;
    }
    i32 budget=192;
    while(budget-- >0 && (inb(UPDATE_PORT+5)&1)){
        u8 c=inb(UPDATE_PORT);
        if(c=='\r')continue;
        if(c=='\n'){
            line[line_len]=0;
            accept(line);line_len=0;
        }else if(c>=32&&c<=126){
            if(line_len<UPDATE_LINE-1)line[line_len++]=(char)c;
            else line_len=0;
        }
    }
    u32 now=pit_ms();
    /* Timed automatic checks are non-privileged. Existing work is never
     * discarded by a surprise reboot. Auto-stage is explicitly opt-in. */
    if(!boot_started){
        if((u32)(now-launch_ms)>15000u){
            boot_started=true;os_update_check();
        }
    }else if((u32)(now-last_check)>21600000u&&!checking&&!installing)
        os_update_check();
    if(checking&&(u32)(now-last_check)>65000u){
        checking=false;status("Updater offline",
            "Start make run to enable HTTPS update bridge.");
    }
}
const char *os_update_status(void){return label;}
const char *os_update_details(void){return details;}
const char *os_update_version(void){return next_version;}
bool os_update_available(void){return has_update;}
bool os_update_staged(void){return staged;}
bool os_update_checking(void){return checking;}
bool os_update_installing(void){return installing;}
bool os_update_auto_stage(void){return auto_stage;}
void os_update_toggle_auto(void){
    if(!owner_can_apply()){status("Owner approval required","Only primary account may change update mode");return;}
    auto_stage=!auto_stage;
    SET.update_auto_install=auto_stage;
    (void)diskdb_save();
    status(auto_stage?"Automatic download ON":"Automatic download OFF",
        native_mode()?"Opt-in verified staging only. No automatic reboot or boot partition writes.":"Checks happen automatically. Auto-stage is opt-in. Restart is manual.");
    if(auto_stage&&has_update&&!staged&&(!native_mode()||!os_candidate||lfs_ready()))os_update_apply();
}
