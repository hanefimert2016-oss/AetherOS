/* One shared command policy for FAPP/1 builder, loader and execution. */
#include "falcon.h"

bool market_line_allowed(const char *line, i32 size) {
    static const char *allowed[] = {
        "echo", "date", "uname", "uptime", "whoami", "pwd", "ls",
        "help", "cal", "hwinfo", "free", "df", "clear", "doctor",
        "isostudio", "storagecenter", "themecreator", "codedium",
        "update", NULL
    };
    if (size <= 0 || size > 180) return false;
    for (i32 i = 0; i < size; i++) {
        char c = line[i];
        if (c < 32 || c > 126 || c == ';' || c == '|' || c == '>' ||
            c == '<' || c == '$' || c == '\\' || c == 96 ||
            c == '&') return false;
    }
    for (i32 j = 0; allowed[j]; j++) {
        i32 n = k_strlen(allowed[j]);
        if (size >= n && k_strncmp(line, allowed[j], n) == 0 &&
            (size == n || line[n] == ' ')) return true;
    }
    return false;
}

/* Apply parsed argv policy separately from source validation. */
bool fapp_argv_allowed(i32 argc,char argv[][64]){
    if(argc<1||argc>8||!market_line_allowed(argv[0],k_strlen(argv[0])))return false;
    if(k_strcmp(argv[0],"echo")==0)return true;
    if(k_strcmp(argv[0],"update")==0)return argc==1||(argc==2&&k_strcmp(argv[1],"status")==0);
    return argc==1;
}

static bool ui_text(const char*p,u32 n,u32 cap){
 if(!n||n>=cap)return false;
 for(u32 i=0;i<n;i++){u8 ch=p[i];if(ch<32||ch>126||ch=='|'||ch=='<'||ch=='>'||ch=='&'||ch=='$')return false;}return true;
}
bool fapp_ui_validate(const char*script,u32 bytes){
 if(!script||bytes>4095)return false;
 u32 title=0,desc=0,buttons=0;
 for(u32 pos=0;pos<bytes;){u32 start=pos;while(pos<bytes&&script[pos]!='\n')pos++;u32 n=pos-start;const char*p=script+start;
  if(pos<bytes)pos++;
  if(n<4||k_strncmp(p,"#ui:",4))continue;
  if(n>=10&&!k_strncmp(p,"#ui:title=",10)){if(title++||!ui_text(p+10,n-10,70))return false;}
  else if(n>=9&&!k_strncmp(p,"#ui:text=",9)){if(desc++||!ui_text(p+9,n-9,164))return false;}
  else if(n>=11&&!k_strncmp(p,"#ui:button=",11)){
   if(buttons++>=4)return false;u32 at=11;while(at<n&&p[at]!='|')at++;
   if(at==n||!ui_text(p+11,at-11,30)||!market_line_allowed(p+at+1,(i32)(n-at-1)))return false;
  }else return false;
 }
 return true;
}
