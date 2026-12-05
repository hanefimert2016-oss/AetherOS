#include "fmail_core.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static fm_account a[FM_ACCOUNTS];static fm_inbox b;static fm_device dev;static fm_tokens tok;static char buf[FM_FORM_CAP];
#define CHECK(fn,s,out) assert(fn(s,(u32)strlen(s),out))
int main(void){
 const char*client="12345678-1234-1234-1234-123456789abc";
 assert(fm_client_id(client)&&!fm_client_id("bad"));assert(fm_device_request(client,buf,sizeof buf)&&strstr(buf,"Mail.Read%20Mail.Send"));
 assert(fm_token_request(client,"a+b/&=",true,buf,sizeof buf)&&strstr(buf,"a%2Bb%2F%26%3D"));
 assert(fm_bearer("abc.def-_/+=")&&!fm_bearer("abc\r\nX: yes"));
 const char *host;bool post,auth;assert(fm_target(FM_MS_MESSAGE,"a/b?x=1",buf,sizeof buf,&host,&post,&auth)&&!strcmp(host,"graph.microsoft.com")&&strstr(buf,"a%2Fb%3Fx%3D1")&&auth&&!post);
 assert(!fm_target(99,"evil",buf,sizeof buf,&host,&post,&auth));assert(!fm_target(FM_MS_MESSAGE,"bad\r\n",buf,sizeof buf,&host,&post,&auth));
 const char*device="{\"device_code\":\"abc+/=\",\"user_code\":\"ABCD-EFGH\",\"verification_uri\":\"https://microsoft.com/devicelogin\",\"expires_in\":900,\"interval\":5}";
 CHECK(fm_parse_device,device,&dev);assert(dev.interval==5&&dev.expires==900);
 const char*baddev="{\"device_code\":\"abc\",\"user_code\":\"ABCD\",\"verification_uri\":\"https://evil.example/\",\"expires_in\":900,\"interval\":5}";assert(!fm_parse_device(baddev,strlen(baddev),&dev)&&!dev.device[0]);
 const char*token="{\"token_type\":\"Bearer\",\"access_token\":\"abc.def\",\"refresh_token\":\"abc+/=\",\"expires_in\":3600}";CHECK(fm_parse_tokens,token,&tok);assert(!strcmp(tok.access,"abc.def"));
 const char*badtoken="{\"token_type\":\"Bearer\",\"access_token\":\"abc\\r\\nInjected\",\"expires_in\":3600}";assert(!fm_parse_tokens(badtoken,strlen(badtoken),&tok)&&!tok.access[0]);
 const char*profile="{\"id\":\"id-1\",\"mail\":null,\"userPrincipalName\":\"alice@outlook.com\"}";CHECK(fm_parse_profile,profile,&a[0].profile);a[0].used=true;
 const char*first="{\"value\":[{\"id\":\"m1\",\"receivedDateTime\":\"2026-12-01T12:00:00Z\",\"isRead\":false,\"subject\":\"Hello \\u00e7\",\"bodyPreview\":\"text\",\"from\":{\"emailAddress\":{\"address\":\"sender@example.org\"}}}]}";
 CHECK(fm_parse_inbox,first,&b);assert(b.count==1&&strstr(b.items[0].subject,"\xc3\xa7")&&fm_commit_inbox(&a[0],&b)==0&&a[0].unread==1);
 const char*second="{\"value\":[{\"id\":\"m2\",\"receivedDateTime\":\"2026-12-03T12:00:00Z\",\"isRead\":false,\"subject\":\"New\"},{\"id\":\"m1\",\"receivedDateTime\":\"2026-12-01T12:00:00Z\",\"isRead\":true}]}";
 CHECK(fm_parse_inbox,second,&b);assert(fm_commit_inbox(&a[0],&b)==1&&a[0].unread==1&&fm_commit_inbox(&a[0],&b)==0);
 const char*other="{\"value\":[{\"id\":\"m2\",\"receivedDateTime\":\"2026-12-02T12:00:00Z\",\"isRead\":false}]}";a[1].used=true;CHECK(fm_parse_inbox,other,&b);fm_commit_inbox(&a[1],&b);fm_ref refs[FM_ACCOUNTS*FM_MESSAGES];assert(fm_view(a,-1,refs,FM_ACCOUNTS*FM_MESSAGES)==3&&refs[0].account==0&&refs[1].account==1&&refs[2].account==0);assert(fm_view(a,1,refs,1)==1&&refs[0].account==1);
 const char*duplicate="{\"value\":[{\"id\":\"m1\",\"receivedDateTime\":\"2026-12-01T12:00:00Z\",\"isRead\":false},{\"id\":\"m1\",\"receivedDateTime\":\"2026-12-01T12:00:00Z\",\"isRead\":true}]}";assert(!fm_parse_inbox(duplicate,strlen(duplicate),&b)&&a[0].inbox.count==2);
 assert(!fm_parse_inbox("{\"value\":[],}",13,&b));const char*html="{\"body\":{\"contentType\":\"html\",\"content\":\"<script>bad</script>\"}}";assert(!fm_parse_text(html,strlen(html),buf,sizeof buf));const char*plain="{\"body\":{\"contentType\":\"text\",\"content\":\"Hello\\nworld\"}}";assert(fm_parse_text(plain,strlen(plain),buf,sizeof buf)&&!strcmp(buf,"Hello\nworld"));
 assert(!fm_send_json("x@example.org\r\nBcc:x@y.com","s","b",buf,sizeof buf));assert(fm_send_json("x@example.org","hello\"","line\nnext",buf,sizeof buf)&&strstr(buf,"hello\\\"")&&strstr(buf,"line\\u000anext"));
 puts("PASS Fmail provider routing, device OAuth validation, token handling, merged mail, new-message dedup, plain text, send JSON and malformed response rejection");
 return 0;
}
