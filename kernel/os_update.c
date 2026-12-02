/* FalconOS V2 native System Updater. Separate COM2 channel from
 * Marketplace's COM1. Only QEMU host updater can replace the guest ISO.
 * No direct production disk writes. Auto-CHECK by default, optional
 * auto-STAGE, ALWAYS reboot via normal Power menu. Never fake success.
 */
#include "falcon.h"
#include "version.h"
#include "shfs.h"
static char feed[8192];
static i32 app_updates;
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
    if(next>2||installing||staged||next==channel)return;
    channel=next;SET.update_channel=next;
    (void)diskdb_save();
    has_update=false;checking=false;next_version[0]=0;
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
    status("System Updates","Checking automatically after desktop opens. Manual check: C.");
}
static void native_update_check(void){
    checking=true;last_check=pit_ms();has_update=false;app_updates=0;next_version[0]=0;
    market_refresh();
    for(i32 i=0;i<market_count();i++)if(market_has_update(i))app_updates++;
    has_update=app_updates>0;
    const char *paths[]={"/hanefimert2016-oss/FalconOS-Marketplace/updates/os/stable/latest.fosup",
        "/hanefimert2016-oss/FalconOS-Marketplace/updates/os/latest.fosup",
        "/hanefimert2016-oss/FalconOS-Marketplace/updates/os/alpha/latest.fosup"};
    bool ok=native_https_get("raw.githubusercontent.com",paths[channel],feed,sizeof feed);
    checking=false;
    if(!ok){status("Native update feed unavailable",app_updates?"App updates available: open Discover":"No verified OS feed; open Discover for apps");return;}
    const char *p=feed;while(*p&&!(p[0]=='\r'&&p[1]=='\n'&&p[2]=='\r'&&p[3]=='\n'))p++;
    if(!*p||k_strncmp(p+4,"FOSUP/1\nversion=",16)!=0){status("Invalid update manifest","No update installed");return;}
    p+=20;char version[25];i32 n=0;
    while(*p&&*p!='\n'&&n<24)version[n++]=*p++;version[n]=0;
    if(*p!='\n'||!market_version_valid(version)){status("Invalid update version","No update installed");return;}
    copy(next_version,sizeof next_version,version);
    bool newer=market_version_compare(version,FALCON_RELEASE_SEMVER)>0;
    status(newer?"New OS version advertised":"OS feed checked",
        app_updates?"App updates available: Install applies apps only":"Native HTTPS feed; OS image replacement not implemented");
    if(app_updates)has_update=true;
}
void os_update_check(void){
    if(installing)return;
    /* A manual check may refresh an in-flight automatic check. The timer
     * only auto-dispatches when idle, so this cannot create background
     * polling floods. Keep staged media unchanged until reboot. */
    if(staged||installing)return;
    if(native_net_is_wifi()){native_update_check();return;}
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
    if(native_net_is_wifi()){
        i32 attempted=0,done=0;for(i32 i=0;i<market_count();i++)if(market_has_update(i)){attempted++;market_download(i);if(!market_has_update(i))done++;}
        status(attempted&&done==attempted?"Application updates installed":"No OS image installed",
            attempted&&done!=attempted?"Some app updates failed; retry Discover":"System boot media replacement requires a separate verified installer");
        has_update=false;app_updates=0;return;
    }
    send("INSTALL|");send(next_version);send("\n");
    installing=true;status("Update downloading",
       "New ISO will be verified on host and loaded into virtual CD-ROM.");
    outb(0xE9,'u');outb(0xE9,'I');
}
void os_update_poll(void){
    if(native_net_is_wifi())return; /* user-driven HTTPS check, no blocking boot or COM2 */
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
    if(native_net_is_wifi()){status("Manual updates on physical Wi-Fi","No automatic OS image writes");return;}
    if(!owner_can_apply()){status("Owner approval required","Only primary account may change update mode");return;}
    auto_stage=!auto_stage;
    SET.update_auto_install=auto_stage;
    (void)diskdb_save();
    status(auto_stage?"Automatic install ON":"Automatic install OFF",
        "Checks happen automatically. Auto-install is opt-in. Restart is manual.");
    if(auto_stage&&has_update&&!staged)os_update_apply();
}
