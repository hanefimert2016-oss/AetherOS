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
