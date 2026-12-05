/* Fmail v0.1 native desktop client. Real Microsoft delegated OAuth and
 * Graph requests; Gmail authorization is intentionally not represented as
 * working yet. Credentials, mail, and drafts are session RAM only. */
#include "fmail_core.h"
#include "aeroflow.h"
#ifndef FMAIL_MS_CLIENT_ID
#define FMAIL_MS_CLIENT_ID ""
#endif
static fm_account accounts[FM_ACCOUNTS];
static char account_client[FM_ACCOUNTS][37],client[37]=FMAIL_MS_CLIENT_ID;
static fm_device device;
static fm_tokens pending_tokens;
static fm_profile profile;
static fm_inbox snapshot;
static char response[FM_HTTP_CAP],form[FM_FORM_CAP],text_stage[FM_BODY_CAP];
static fm_ref refs[FM_ACCOUNTS*FM_MESSAGES];
static char to[FM_EMAIL_CAP],subject[FM_SUBJECT_CAP],body[FM_BODY_CAP];
static char detail_id[FM_ID_CAP],detail_title[FM_SUBJECT_CAP],detail_sender[FM_EMAIL_CAP],detail_body[FM_BODY_CAP];
static const char*status="Add a Microsoft / Hotmail account [F6]";
static u32 next_http,next_poll,deadline,pending_expiry,selection,scroll,round_robin,detail_scroll;
static i32 view=-1,from=-1,detail_account=-1,edit_field;
static bool edit_client,compose,detail,send_armed,send_pending,detail_pending,remove_armed;
static u8 login; /* 1=request code, 2=poll, 3=verify identity */
static bool due(u32 now,u32 when){return (i32)(now-when)>=0;}
static bool same(const char*a,const char*b){return k_strcmp(a,b)==0;}
static u32 count_accounts(void){u32 n=0;for(u32 i=0;i<FM_ACCOUNTS;i++)n+=accounts[i].used;return n;}
static i32 first_account(void){for(u32 i=0;i<FM_ACCOUNTS;i++)if(accounts[i].used)return (i32)i;return -1;}
static i32 next_account(i32 old){for(u32 k=1;k<=FM_ACCOUNTS;k++){u32 i=(u32)(old+1+(i32)k-1)%FM_ACCOUNTS;if(accounts[i].used)return (i32)i;}return -1;}
static bool available(i32 n){return n>=0&&n<(i32)FM_ACCOUNTS&&accounts[n].used&&!accounts[n].reauth;}
static void cancel_login(void){login=0;next_poll=deadline=pending_expiry=0;k_explicit_bzero(&device,sizeof device);k_explicit_bzero(&pending_tokens,sizeof pending_tokens);k_explicit_bzero(&profile,sizeof profile);}
static void clear_draft(void){compose=send_armed=send_pending=false;edit_field=0;k_explicit_bzero(to,sizeof to);k_explicit_bzero(subject,sizeof subject);k_explicit_bzero(body,sizeof body);}
static void clear_detail(void){detail=detail_pending=false;detail_account=-1;detail_scroll=0;k_explicit_bzero(detail_id,sizeof detail_id);k_explicit_bzero(detail_title,sizeof detail_title);k_explicit_bzero(detail_sender,sizeof detail_sender);k_explicit_bzero(detail_body,sizeof detail_body);}
void fmail_reset(void){
 cancel_login();clear_draft();clear_detail();k_explicit_bzero(accounts,sizeof accounts);
 k_explicit_bzero(account_client,sizeof account_client);k_explicit_bzero(&snapshot,sizeof snapshot);
 k_explicit_bzero(response,sizeof response);k_explicit_bzero(form,sizeof form);k_explicit_bzero(text_stage,sizeof text_stage);
 k_explicit_bzero(client,sizeof client);const char *cfg=FMAIL_MS_CLIENT_ID;if(fm_client_id(cfg))k_strcpy(client,cfg);
 view=from=-1;selection=scroll=round_robin=next_http=0;edit_client=remove_armed=false;status="Add a Microsoft / Hotmail account [F6]";
}
u32 fmail_unseen(void){u32 n=0;for(u32 i=0;i<FM_ACCOUNTS;i++)if(accounts[i].used)n+=accounts[i].new_count;return n;}
static bool request(u32 op,const char*id,const char*token,const char*data,u32*code,u32*bytes){
 *code=*bytes=0;k_explicit_bzero(response,sizeof response);
#ifdef FALCON_BEARSSL
 if(native_fmail_http(op,id,token,data,response,sizeof response,code)){*bytes=native_https_response_size();if(*bytes<sizeof response)return true;}
#else
 (void)op;(void)id;(void)token;(void)data;
#endif
 return false;
}
static void finish_request(void){k_explicit_bzero(response,sizeof response);k_explicit_bzero(form,sizeof form);next_http=pit_ms()+1200u;}
static void reauth(i32 i){accounts[i].reauth=true;k_explicit_bzero(&accounts[i].tokens,sizeof accounts[i].tokens);accounts[i].expiry=0;status="Account authorization expired; add it again";}
static void begin_login(void){
 if(login){status="Complete or cancel the current sign-in";return;}
 if(!fm_client_id(client)){edit_client=true;status="Enter the registered Microsoft public application ID";return;}
 edit_client=false;login=1;next_poll=pit_ms();status="Requesting a Microsoft device code";
}
static void login_step(u32 now){
 u32 code=0,n=0;
 if(login==1){
  if(!fm_device_request(client,form,sizeof form)||!request(FM_MS_DEVICE,0,0,form,&code,&n)||code!=200||!fm_parse_device(response,n,&device)){
   cancel_login();status="Device login failed. Check app ID, registration and connection.";
  }else{login=2;deadline=pit_ms()+device.expires*1000u;next_poll=pit_ms()+device.interval*1000u;status="Open microsoft.com/devicelogin on your phone";}
 }else if(login==2){
  if(due(now,deadline)){cancel_login();status="Device code expired; press F6 to retry";return;}
  if(!fm_token_request(client,device.device,false,form,sizeof form)||!request(FM_MS_TOKEN,0,0,form,&code,&n)){
   next_poll=pit_ms()+device.interval*1000u;status="Login temporarily offline; will retry";
  }else if(code==200&&fm_parse_tokens(response,n,&pending_tokens)){
   pending_expiry=pit_ms()+pending_tokens.expires*1000u;login=3;next_poll=pit_ms();k_explicit_bzero(&device,sizeof device);status="Checking authorized account identity";
  }else if(code==400){
   char err[64];
   if(fm_parse_error(response,n,err,sizeof err)&&(same(err,"authorization_pending")||same(err,"slow_down"))){
    if(same(err,"slow_down")&&device.interval<55)device.interval+=5;
    next_poll=pit_ms()+device.interval*1000u;status="Waiting for Microsoft authorization";
   }else{cancel_login();status="Authorization declined or expired";}
  }else if(code==429||code>=500){next_poll=pit_ms()+60000u;status="Microsoft rate limit; will retry";}
  else{cancel_login();status="Authorization rejected; check Microsoft registration";}
 }else if(login==3){
  if(!request(FM_MS_PROFILE,0,pending_tokens.access,0,&code,&n)||code!=200||!fm_parse_profile(response,n,&profile)){
   cancel_login();status="Account identity could not be verified";
  }else{
   i32 slot=-1,free_slot=-1;
   for(u32 i=0;i<FM_ACCOUNTS;i++){if(accounts[i].used&&same(accounts[i].profile.id,profile.id))slot=(i32)i;else if(!accounts[i].used&&free_slot<0)free_slot=(i32)i;}
   if(slot<0)slot=free_slot;
   if(slot<0){cancel_login();status="Six accounts already connected; disconnect one";}
   else{
    fm_account*a=&accounts[slot];if(!a->used)k_memset(a,0,sizeof *a);else k_explicit_bzero(&a->tokens,sizeof a->tokens);
    a->used=true;a->reauth=false;a->provider=FM_MICROSOFT;a->profile=profile;a->tokens=pending_tokens;
    a->expiry=pending_expiry;a->next_sync=pit_ms();k_strcpy(account_client[slot],client);
    view=slot;from=slot;selection=scroll=0;cancel_login();status="Account connected; synchronizing inbox";
   }
  }
 }
 finish_request();
}
static bool refresh(i32 i){
 fm_account*a=&accounts[i];u32 code=0,n=0;
 if(!a->tokens.refresh[0]){reauth(i);finish_request();return false;}
 if(!fm_token_request(account_client[i],a->tokens.refresh,true,form,sizeof form)){reauth(i);finish_request();return false;}
 bool ok=request(FM_MS_TOKEN,0,0,form,&code,&n);
 if(ok&&code==200&&fm_parse_tokens(response,n,&pending_tokens)){
  k_explicit_bzero(a->tokens.access,sizeof a->tokens.access);k_strcpy(a->tokens.access,pending_tokens.access);
  if(pending_tokens.refresh[0]){k_explicit_bzero(a->tokens.refresh,sizeof a->tokens.refresh);k_strcpy(a->tokens.refresh,pending_tokens.refresh);}
  a->expiry=pit_ms()+pending_tokens.expires*1000u;a->tokens.expires=pending_tokens.expires;
  k_explicit_bzero(&pending_tokens,sizeof pending_tokens);finish_request();return true;
 }
 k_explicit_bzero(&pending_tokens,sizeof pending_tokens);
 if(ok&&code==400)reauth(i);else {a->next_sync=pit_ms()+60000u;status="Account refresh temporarily unavailable";}
 finish_request();return false;
}
static void sync_step(i32 i){
 fm_account*a=&accounts[i];u32 code=0,n=0;
 if(due(pit_ms()+60000u,a->expiry)){if(!refresh(i))return; /* one request per tick */ return;}
 bool ok=request(FM_MS_INBOX,0,a->tokens.access,0,&code,&n);
 if(ok&&code==200&&fm_parse_inbox(response,n,&snapshot)){
  u32 fresh=fm_commit_inbox(a,&snapshot);status=fresh?"New mail received":"Inbox synchronized";a->next_sync=pit_ms()+60000u;
 }else if(ok&&code==401){a->expiry=pit_ms();a->next_sync=pit_ms()+5000u;status="Renewing expired authorization";}
 else{a->next_sync=pit_ms()+120000u;status=code==429?"Provider rate limit; retry in two minutes":"Inbox refresh failed; cached messages retained";}
 k_explicit_bzero(&snapshot,sizeof snapshot);finish_request();
}
static void send_step(void){
 if(!compose||!available(from)||!fm_address(to)){send_pending=false;status="Draft not sent: select an authorized sender and valid recipient";return;}
 fm_account*a=&accounts[from];if(due(pit_ms()+30000u,a->expiry)){if(!refresh(from)){send_pending=false;status="Draft retained; authorize account and confirm send again";}return;}
 if(!fm_send_json(to,subject,body,form,sizeof form)){send_pending=false;status="Draft invalid or too large";finish_request();return;}
 u32 code=0,n=0;bool ok=request(FM_MS_SEND,0,a->tokens.access,form,&code,&n);send_pending=false;
 if(ok&&code==202){clear_draft();status="Microsoft accepted message for delivery";}
 else {if(ok&&code==401)a->expiry=pit_ms();status="Send not confirmed. Check Sent Items before retrying."; }
 finish_request();
}
static void detail_step(void){
 detail_pending=false;if(!detail||!available(detail_account))return;
 fm_account*a=&accounts[detail_account];if(due(pit_ms()+30000u,a->expiry)){detail_pending=refresh(detail_account);return;}
 u32 code=0,n=0;
 if(request(FM_MS_MESSAGE,detail_id,a->tokens.access,0,&code,&n)&&code==200&&fm_parse_text(response,n,text_stage,sizeof text_stage)){k_explicit_bzero(detail_body,sizeof detail_body);k_strcpy(detail_body,text_stage);detail_scroll=0;status="Plain-text message loaded";}
 else status="Full text unavailable; showing cached preview";
 k_explicit_bzero(text_stage,sizeof text_stage);finish_request();
}
void fmail_tick(void){
 if(!lockscreen_is_unlocked()||!native_net_ready()||audio_pcm_busy())return;
 u32 now=pit_ms();if(!due(now,next_http))return;
 if(login&&due(now,next_poll)){login_step(now);return;}
 if(send_pending){send_step();return;}
 if(detail_pending){detail_step();return;}
 if(login==3)return;
 for(u32 k=0;k<FM_ACCOUNTS;k++){u32 i=(round_robin+k)%FM_ACCOUNTS;if(available((i32)i)&&due(now,accounts[i].next_sync)){round_robin=(i+1)%FM_ACCOUNTS;sync_step((i32)i);return;}}
}
static void select_view(i32 i){view=i;selection=scroll=0;remove_armed=false;if(i>=0&&accounts[i].used)accounts[i].new_count=0;else if(i<0)for(u32 j=0;j<FM_ACCOUNTS;j++)accounts[j].new_count=0;}
static void manual_sync(void){
 if(view>=0&&accounts[view].used&&!accounts[view].reauth)accounts[view].next_sync=pit_ms();
 else for(u32 i=0;i<FM_ACCOUNTS;i++)if(available((i32)i))accounts[i].next_sync=pit_ms();
 status="Inbox refresh scheduled";
}
static void open_message(void){
 u32 n=fm_view(accounts,view,refs,FM_ACCOUNTS*FM_MESSAGES);if(selection>=n)return;
 fm_ref r=refs[selection];fm_message*m=&accounts[r.account].inbox.items[r.index];clear_detail();
 detail=true;detail_account=r.account;detail_pending=true;k_strcpy(detail_id,m->id);k_strcpy(detail_title,m->subject);k_strcpy(detail_sender,m->sender);k_strcpy(detail_body,m->preview);status="Loading plain-text message";
}
static void remove_account(void){
 if(view<0||!accounts[view].used){status="Select an individual account first";return;}
 if(!remove_armed){remove_armed=true;status="Press F8 again to disconnect this account";return;}
 i32 i=view;if(from==i)clear_draft();if(detail_account==i)clear_detail();
 k_explicit_bzero(&accounts[i],sizeof accounts[i]);k_explicit_bzero(account_client[i],sizeof account_client[i]);from=first_account();select_view(-1);status="Account disconnected locally; session token erased";
}
static void input_text(char*s,u32 cap,i32 key,bool multiline){
 u32 n=(u32)k_strlen(s);if(key==KEY_BACKSPACE){if(n){do{n--;}while(n&&((u8)s[n]&0xc0u)==0x80u);s[n]=0;}return;}
 if(multiline&&key==KEY_ENTER){if(n+1<cap){s[n]='\n';s[n+1]=0;}return;}
 char utf[4];i32 len=key_to_utf8(key,utf);if(len>0&&n+(u32)len<cap){for(i32 i=0;i<len;i++)s[n+i]=utf[i];s[n+len]=0;}
}
void fmail_input(i32 key){
 if(key==KEY_ESC){
  if(edit_client){edit_client=false;return;}if(login){cancel_login();status="Sign-in cancelled";return;}
  if(compose){clear_draft();status="Draft discarded";return;}if(detail){clear_detail();return;}apps_close();return;
 }
 if(edit_client){if(key==KEY_ENTER){if(fm_client_id(client))begin_login();else status="Application ID must be a 36-character GUID";}else input_text(client,sizeof client,key,false);return;}
 if(key==KEY_F4&&!compose&&!detail&&!login){edit_client=true;status="Change public Microsoft app ID (F6 to sign in)";return;}
 if(key==KEY_F6&&!compose&&!detail){begin_login();return;}
 if(login){return;}
 if(compose){
  if(send_pending)return;
  if(key==KEY_F9){if(!available(from)||!fm_address(to)){send_armed=false;status="Choose a valid sender and recipient";return;}
   if(!send_armed){send_armed=true;status="Confirm sender, recipient and draft; press F9 again";}else{send_armed=false;send_pending=true;status="Sending confirmed draft";}return;}
  send_armed=false;
  if(key==KEY_F3){from=next_account(from);return;}
  if(key==KEY_TAB){edit_field=(edit_field+1)%3;return;}
  if(edit_field==0)input_text(to,sizeof to,key,false);else if(edit_field==1)input_text(subject,sizeof subject,key,false);else input_text(body,sizeof body,key,true);
  return;
 }
 if(detail){if(key==KEY_DOWN&&detail_scroll<1023u)detail_scroll++;else if(key==KEY_UP&&detail_scroll)detail_scroll--;else if(key==KEY_F5)detail_pending=true;return;}
 if(key!=KEY_F8)remove_armed=false;
 if(key==KEY_F5){manual_sync();return;}if(key==KEY_F8){remove_account();return;}
 if(key==KEY_F7){from=view>=0?view:first_account();if(!available(from)){status="Connect and select an authorized account first";return;}clear_draft();compose=true;status="Draft only: F9 then F9 to send";return;}
 if(key==KEY_TAB||key==KEY_F3){i32 next=-1;for(i32 i=view+1;i<(i32)FM_ACCOUNTS;i++)if(accounts[i].used){next=i;break;}select_view(next);return;}
 u32 n=fm_view(accounts,view,refs,FM_ACCOUNTS*FM_MESSAGES);
 if(key==KEY_UP&&selection)selection--;else if(key==KEY_DOWN&&selection+1<n)selection++;else if(key==KEY_ENTER)open_message();
}
void fmail_icon(i32 cx,i32 cy){gfx_round_rect(cx-12,cy-9,24,18,3,0xffffffu);gfx_line(cx-11,cy-7,cx,cy+2,0x2969e7u);gfx_line(cx,cy+2,cx+11,cy-7,0x2969e7u);}
static bool tr(void){return SET.lang==LANG_TR;}
static void trim(i32 x,i32 y,i32 width,const char*s,u32 color){
 if(width<8||!s)return;char line[260];u32 n=0;while(*s&&n<sizeof line-1){u8 c=(u8)*s;if(c=='\n'||c=='\r')break;u32 bytes=c<128?1:c<224?2:c<240?3:4;if(n+bytes>=sizeof line)break;bool full=true;for(u32 j=0;j<bytes;j++)if(!s[j]){full=false;break;}if(!full)break;for(u32 j=0;j<bytes;j++)line[n+j]=s[j];n+=bytes;s+=bytes;line[n]=0;if(gfx_text_width(line)>width){n-=bytes;break;}}line[n]=0;gfx_text(x,y,line,color);
}
static bool click(i32 x,i32 y,i32 w,i32 h){i32 mx,my;bool held;mouse_get(&mx,&my,&held);(void)held;if(fmail_click_enabled()&&mx>=x&&mx<x+w&&my>=y&&my<y+h){(void)mouse_consume_click();return true;}return false;}
static bool button(i32 x,i32 y,i32 w,i32 h,const char*label,bool primary){if(w<42)return false;aero_card(x,y,w,h,7,primary);trim(x+8,y+8,w-16,label,aero_text());return click(x,y,w,h);}
static u32 wrap(i32 x,i32 y,i32 w,i32 h,const char*s,u32 skip){
 u32 row=0,shown=0;char line[260];u32 n=0;u32 max=(u32)(w/8);if(max>250)max=250;if(max<4)return 0;
 while(*s&&row<1024){u8 c=(u8)*s;if(c=='\n'||n>=max){line[n]=0;if(row>=skip&&shown<(u32)(h/17)){trim(x,y+(i32)shown*17,w,line,aero_text());shown++;}row++;n=0;if(c=='\n'){s++;continue;}}
  u32 bytes=c<128?1:c<224?2:c<240?3:4;if(n+bytes>=sizeof line)break;bool ok=true;for(u32 j=0;j<bytes;j++)if(!s[j]){ok=false;break;}if(!ok)break;
  for(u32 j=0;j<bytes;j++)line[n++]=s[j];s+=bytes;
 }
 if(n){if(row>=skip&&shown<(u32)(h/17)){line[n]=0;trim(x,y+(i32)shown*17,w,line,aero_text());}row++;}
 return row;
}
static void field_box(i32 x,i32 y,i32 w,const char*label,const char*value,i32 id){
 gfx_text(x,y,label,aero_dim());aero_card(x,y+18,w,32,6,edit_field==id);
 trim(x+9,y+26,w-18,value,aero_text());if(click(x,y+18,w,32)){edit_field=id;send_armed=false;}
}
void fmail_render(i32 x,i32 y,i32 w,i32 h,u32 frame){
 (void)frame;capture_studio_privacy_pause();gfx_rect(x+2,y,w-4,h-2,aero_layer());
 if(w<350||h<230){gfx_text(x+16,y+16,"Fmail: enlarge window",aero_text());return;}
 gfx_text_lg(x+18,y+14,"Fmail",aero_text());gfx_text(x+18,y+43,tr()?"Birlesik posta kutusu":"Unified inbox",aero_dim());
 if(button(x+w-126,y+15,108,30,tr()?"Hesap ekle":"Add account",false)&&!compose&&!detail)begin_login();
 i32 bottom=y+h-28;trim(x+18,bottom,w-36,status,aero_dim());
 if(edit_client){
  if(h<280){gfx_text(x+18,y+84,"Maximize Fmail to set up an account",aero_text());return;}
  gfx_text_lg(x+18,y+83,"Microsoft / Hotmail",aero_text());gfx_text(x+18,y+117,"Public application (client) ID",aero_dim());aero_card(x+18,y+140,w-36,36,8,true);trim(x+28,y+150,w-56,client,aero_text());
  if(button(x+18,y+186,130,32,"Continue",true))fmail_input(KEY_ENTER);
  trim(x+18,y+230,w-36,"Use a registered public client. No password or client secret.",aero_dim());return;
 }
 if(login){
  if(h<330){gfx_text(x+18,y+84,"Maximize Fmail to see the device code",aero_text());return;}
  gfx_text_lg(x+18,y+84,"Microsoft sign-in",aero_text());
  if(login==2){gfx_text(x+18,y+122,"Open this address on your phone or PC:",aero_text());gfx_text(x+18,y+147,"https://microsoft.com/devicelogin",aero_accent());gfx_text_lg(x+18,y+183,device.code,aero_text());gfx_text(x+18,y+222,"Sign in and authorize mail access; Fmail checks automatically.",aero_dim());}
  else gfx_text(x+18,y+120,login==1?"Requesting device code...":"Verifying account identity...",aero_dim());
  if(button(x+18,y+252,120,32,"Cancel",false))fmail_input(KEY_ESC);return;
 }
 if(compose){
  if(h<410){gfx_text(x+18,y+84,"Maximize Fmail to compose",aero_text());return;}
  i32 sx=x+18,sw=w-36;gfx_text_lg(sx,y+78,tr()?"Yeni ileti":"New message",aero_text());
  gfx_text(sx,y+111,"From",aero_dim());aero_card(sx,y+130,sw,31,7,false);
  trim(sx+8,y+138,sw-110,available(from)?accounts[from].profile.email:"No authorized sender",aero_text());
  if(button(sx+sw-100,y+130,100,31,"Switch",false))fmail_input(KEY_F3);
  field_box(sx,y+173,sw,"To",to,0);field_box(sx,y+229,sw,"Subject",subject,1);
  i32 by=y+286,bh=h-360;if(bh<30)bh=30;
  gfx_text(sx,by,"Message",aero_dim());aero_card(sx,by+18,sw,bh,7,edit_field==2);
  if(click(sx,by+18,sw,bh)){edit_field=2;send_armed=false;}
  (void)wrap(sx+8,by+26,sw-16,bh-12,body,0);
  if(button(sx,bottom-38,send_armed?180:122,30,send_armed?"Confirm send":"Send [F9]",true))fmail_input(KEY_F9);
  if(button(sx+190,bottom-38,116,30,"Discard",false))fmail_input(KEY_ESC);
  return;
 }
 if(detail){
  gfx_text_lg(x+18,y+78,"Message",aero_text());
  if(button(x+w-115,y+70,97,30,"Back",false)){clear_detail();return;}
  trim(x+18,y+111,w-36,detail_title[0]?detail_title:"(no subject)",aero_text());trim(x+18,y+135,w-36,detail_sender,aero_dim());
  i32 sh=h-205;if(sh>15){u32 rows=wrap(x+18,y+163,w-36,sh,detail_body,detail_scroll);if(detail_scroll>=rows)detail_scroll=rows?rows-1:0;}
  return;
 }
 i32 top=y+80,side=w>=660?208:142,rx=x+side+28,rw=w-side-46;
 gfx_rect(x+12,top,side,h-117,aero_soft());
 if(button(x+20,top+8,side-16,32,tr()?"Tum hesaplar":"All accounts",view<0))select_view(-1);
 i32 ay=top+48;
 for(u32 i=0;i<FM_ACCOUNTS;i++)if(accounts[i].used){
  if(ay+40>bottom-24)break;fm_account*a=&accounts[i];aero_card(x+20,ay,side-16,39,7,view==(i32)i);
  trim(x+27,ay+5,side-30,a->profile.email,aero_text());char num[16],caption[48]="Unread ";k_itoa((i32)a->unread,num,10);k_strcat(caption,num);
  trim(x+27,ay+22,side-30,a->reauth?"Reauthorize":caption,aero_dim());if(click(x+20,ay,side-16,39))select_view((i32)i);ay+=43;
 }
 if(ay+47<bottom){trim(x+24,ay+7,side-24,"Gmail",aero_dim());trim(x+24,ay+23,side-24,"OAuth pending",aero_dim());}
 i32 bw=(rw-10)/2;if(button(rx,top,bw,32,tr()?"Yeni ileti":"Compose",true))fmail_input(KEY_F7);
 if(button(rx+bw+10,top,bw,32,tr()?"Yenile":"Refresh",false))manual_sync();
 u32 n=fm_view(accounts,view,refs,FM_ACCOUNTS*FM_MESSAGES);if(selection>=n)selection=n?n-1:0;
 i32 ly=top+43,rows=(bottom-ly-6)/58;if(rows<1)return;
 if(selection<scroll)scroll=selection;if(selection>=scroll+(u32)rows)scroll=selection-(u32)rows+1;
 if(!n){trim(rx+5,ly+12,rw-10,count_accounts()?"No cached messages yet":"Add a Microsoft account to begin",aero_dim());return;}
 for(i32 j=0;j<rows&&scroll+(u32)j<n;j++){u32 k=scroll+(u32)j;fm_ref r=refs[k];fm_message*m=&accounts[r.account].inbox.items[r.index];i32 yy=ly+j*58;
  aero_card(rx,yy,rw,53,7,k==selection);
  if(!m->read)gfx_circle(rx+9,yy+12,3,aero_accent());
  trim(rx+17,yy+5,rw-26,m->subject[0]?m->subject:"(no subject)",aero_text());
  trim(rx+17,yy+22,rw-26,m->sender,aero_dim());trim(rx+17,yy+37,rw-26,accounts[r.account].profile.email,aero_dim());
  if(click(rx,yy,rw,53)){selection=k;open_message();return;}
 }
}
