/* Local opt-in password vault. No automatic page interception, cloud,
 * clipboard, shell command, logging or plaintext persistence. */
#include "fpassword.h"
#include "shfs.h"
#include "aeroflow.h"
#define FP_APP 22
static fp_contents vault;
static u8 key[48],salt[16];
static char master[64],confirm[64],draft[3][FP_FIELD],hint[FP_FIELD],path[SHFS_PATH];
static char encoded[FP_TEXT];
static i32 owner=-1,focus=0,selected=0;
static bool unlocked,editing,creating;
static u32 reveal,activity,blocked;
static const char*msg="Unlock with your separate master passphrase.";
static bool present(void){shfs_ent_t*f=shfs_lookup(path);return f&&!f->is_dir;}
static void path_for(void){
 char num[16];k_strcpy(path,"/home/falcon/.fpassword-");k_itoa((u32)SET.active_user,num,10);k_strcat(path,num);k_strcat(path,".vault");
}
static void wipe_draft(void){fp_wipe(draft,sizeof draft);editing=false;focus=0;reveal=0;}
void fpassword_lock(void){
 fp_wipe(&vault,sizeof vault);fp_wipe(key,sizeof key);fp_wipe(salt,sizeof salt);
 fp_wipe(master,sizeof master);fp_wipe(confirm,sizeof confirm);fp_wipe(encoded,sizeof encoded);
 wipe_draft();fp_wipe(hint,sizeof hint);owner=-1;unlocked=creating=false;selected=0;
 msg="Vault locked. Enter your master passphrase.";
}
void fpassword_tick(void){
 if(owner>=0&&(owner!=SET.active_user||apps_active()!=FP_APP||!lockscreen_is_unlocked()||
    (u32)(pit_ms()-activity)>120000u))fpassword_lock();
}
void fpassword_site(const char*host){fpassword_lock();if(host&&!fp_host(host,hint))fp_wipe(hint,sizeof hint);}
static void enter(void){
 if(owner==SET.active_user)return;
 /* Preserve only the validated host handed over by Falco. */
 char site[FP_FIELD];k_memcpy(site,hint,sizeof site);fpassword_lock();k_memcpy(hint,site,sizeof site);fp_wipe(site,sizeof site);
 if(SET.active_user<0||SET.active_user>=FALCON_MAX_USERS)return;
 owner=SET.active_user;path_for();activity=pit_ms();
 creating=!present();msg=creating?"Create a separate passphrase (12-63 ASCII characters).":"Enter your master passphrase.";
}
static bool persist(void){
 u8 nonce[12];if(!fp_entropy(nonce,sizeof nonce)){msg="Secure hardware entropy unavailable; save refused.";return false;}
 if(!fp_seal(&vault,key,salt,nonce,encoded)){fp_wipe(nonce,sizeof nonce);return false;}
 fp_wipe(nonce,sizeof nonce);
 shfs_ent_t*f=shfs_open_w_abs(path,false);
 if(!f){fp_wipe(encoded,sizeof encoded);msg="Vault storage full.";return false;}
 k_memcpy(f->data,encoded,FP_TEXT);f->len=FP_TEXT-1;fp_wipe(encoded,sizeof encoded);
 msg=pfs_mounted()&&pfs_flush_all()?"Encrypted vault saved to disk.":"Encrypted vault saved for this session only.";
 return true;
}
static void unlock(void){
 if(blocked&&(i32)(pit_ms()-blocked)<0)return;blocked=0;
 bool ok=false;
 if(creating){
  if(k_strlen(master)<12||k_strcmp(master,confirm)){msg="Passphrases must match and be at least 12 characters.";goto done;}
  if(!fp_entropy(salt,16)||!fp_key(master,salt,key)){msg="Secure entropy or key derivation failed.";goto done;}
  fp_wipe(&vault,sizeof vault);ok=persist();if(ok)creating=false;
 }else{
  shfs_ent_t*f=shfs_lookup(path);
  ok=f&&!f->is_dir&&fp_open(f->data,f->len,master,&vault,key,salt);
  if(!ok){msg="Wrong passphrase or damaged vault. Retry in 3 seconds.";blocked=pit_ms()+3000u;}
 }
 if(ok){unlocked=true;focus=0;msg="Vault unlocked. F2 Add/Edit | F6 Reveal | Del Remove | F9 Lock";}
 else {fp_wipe(key,sizeof key);fp_wipe(salt,sizeof salt);fp_wipe(&vault,sizeof vault);}
done:fp_wipe(master,sizeof master);fp_wipe(confirm,sizeof confirm);focus=0;
}
static void edit_begin(void){
 wipe_draft();editing=true;
 fp_entry*e=&vault.entry[selected];k_memcpy(draft[0],e->host,FP_FIELD);k_memcpy(draft[1],e->login,FP_FIELD);k_memcpy(draft[2],e->secret,FP_FIELD);
 if(!draft[0][0]&&hint[0])k_memcpy(draft[0],hint,FP_FIELD);
 msg="Enter hostname, account and password; F8 saves encrypted.";
}
static void edit_save(void){
 fp_entry e={0},old=vault.entry[selected];
 if(!fp_host(draft[0],e.host)||!draft[1][0]||!draft[2][0]){msg="Enter a valid hostname, account and password.";goto done;}
 k_memcpy(e.login,draft[1],FP_FIELD);k_memcpy(e.secret,draft[2],FP_FIELD);
 vault.entry[selected]=e;if(persist())wipe_draft();else vault.entry[selected]=old;
done:fp_wipe(&e,sizeof e);fp_wipe(&old,sizeof old);
}
static void type(char*s,i32 k){
 i32 n=k_strlen(s);if(k==KEY_BACKSPACE){if(n)s[n-1]=0;return;}
 if(k>=32&&k<127&&n<FP_FIELD-1){s[n]=(char)k;s[n+1]=0;}
}
void fpassword_input(i32 k){
 enter();if(owner<0)return;activity=pit_ms();
 if(k==KEY_ESC||k==KEY_F9){fpassword_lock();return;}
 if(!unlocked){if(k==KEY_TAB&&creating){focus^=1;return;}if(k==KEY_ENTER){if(creating&&!focus){focus=1;return;}unlock();return;}type(focus?confirm:master,k);return;}
 if(editing){if(k==KEY_TAB){focus=(focus+1)%3;return;}if(k==KEY_F8||k==KEY_ENTER){edit_save();return;}type(draft[focus],k);return;}
 if(k==KEY_UP&&selected>0){selected--;reveal=0;}else if(k==KEY_DOWN&&selected<FP_ENTRIES-1){selected++;reveal=0;}
 else if(k==KEY_F2||k==KEY_ENTER)edit_begin();
 else if(k==KEY_F6&&vault.entry[selected].host[0]&&!capture_studio_recording())reveal=pit_ms()+10000u;
 else if(k==KEY_DEL&&vault.entry[selected].host[0]){fp_entry old=vault.entry[selected];fp_wipe(&vault.entry[selected],sizeof old);if(!persist())vault.entry[selected]=old;fp_wipe(&old,sizeof old);reveal=0;}
}
static void label(i32 x,i32 y,i32 w,const char*s,u32 c){if(w>0)gfx_web_text(x,y,s,16,c,false,x,y,x+w,y+22);}
static void field(i32 x,i32 y,i32 w,const char*name,const char*value,bool hide,bool current){
 label(x,y,w,name,aero_dim());gfx_round_rect(x,y+23,w,42,10,aero_soft());
 gfx_round_outline(x,y+23,w,42,10,current?aero_accent():aero_line());
 char mask[64];const char*s=value;if(hide){u32 n=(u32)k_strlen(value);for(u32 i=0;i<n;i++)mask[i]='*';mask[n]=0;s=mask;}
 label(x+12,y+35,w-24,s,aero_text());fp_wipe(mask,sizeof mask);
}
void fpassword_render(i32 x,i32 y,i32 w,i32 h,u32 frame){
 (void)frame;enter();if(w<320||h<280)return;
 gfx_rect(x+3,y,w-6,h-4,aero_layer());gfx_round_rect(x+20,y+17,48,48,14,aero_accent());
 gfx_circle_outline(x+42,y+37,8,aero_accent_ink());gfx_line(x+49,y+43,x+57,y+51,aero_accent_ink());
 gfx_text_lg(x+82,y+19,"Fpassword",aero_text());label(x+82,y+49,w-105,"Private local password vault",aero_dim());
 if(owner<0)return;
 i32 mx,my;bool held;mouse_get(&mx,&my,&held);(void)held;
 bool click=fpassword_click_enabled();
 if(!unlocked){
  field(x+24,y+90,w-48,"Master passphrase",master,true,focus==0);
  if(creating)field(x+24,y+166,w-48,"Confirm passphrase",confirm,true,focus==1);
  i32 by=y+(creating?244:170);if(by+38<y+h-30){
   aero_chip(x+24,by,w-48,38,creating?"Create encrypted vault":"Unlock",true);
   if(click&&mx>=x+24&&mx<x+w-24&&my>=by&&my<by+38){(void)mouse_consume_click();unlock();}
  }
  if(click&&mx>=x+24&&mx<x+w-24){if(my>=y+113&&my<y+155){focus=0;(void)mouse_consume_click();}else if(creating&&my>=y+189&&my<y+231){focus=1;(void)mouse_consume_click();}}
 }else if(editing){
  const char*names[]={"Website hostname (no path)","Account / username","Password"};
  for(i32 i=0;i<3;i++){i32 fy=y+82+i*69;if(fy+65>y+h-32)break;field(x+24,fy,w-48,names[i],draft[i],i==2,focus==i);
   if(click&&mx>=x+24&&mx<x+w-24&&my>=fy&&my<fy+65){focus=i;(void)mouse_consume_click();}}
  if(h>340){aero_chip(x+24,y+294,w-48,36,"Save encrypted [F8]",true);
   if(click&&mx>=x+24&&mx<x+w-24&&my>=y+294&&my<y+330){(void)mouse_consume_click();edit_save();}}
 }else{
  i32 listw=w/2-24;if(listw<130)listw=130;
  i32 visible=(h-142)/33;if(visible<1)visible=1;if(visible>FP_ENTRIES)visible=FP_ENTRIES;
  i32 first=selected>=visible?selected-visible+1:0;
  for(i32 i=first;i<first+visible&&i<FP_ENTRIES;i++){i32 yy=y+85+(i-first)*33;
   aero_card(x+18,yy,listw,30,8,i==selected);label(x+28,yy+6,listw-20,vault.entry[i].host[0]?vault.entry[i].host:"+ Empty slot",aero_text());
   if(click&&mx>=x+18&&mx<x+18+listw&&my>=yy&&my<yy+30){selected=i;activity=pit_ms();reveal=0;(void)mouse_consume_click();}}
  const fp_entry*e=&vault.entry[selected];i32 rx=x+listw+37,rw=w-listw-56;
  field(rx,y+85,rw,"Account",e->login,false,false);
  field(rx,y+160,rw,"Password",e->secret,!(reveal&&(i32)(reveal-pit_ms())>0),false);
  if(h>300){aero_chip(rx,y+235,rw,34,"Add / edit [F2]",true);if(click&&mx>=rx&&mx<rx+rw&&my>=y+235&&my<y+269){(void)mouse_consume_click();edit_begin();}}
 }
 label(x+22,y+h-27,w-44,msg,aero_dim());
}
