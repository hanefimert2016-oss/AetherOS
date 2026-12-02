#include "download_name.h"
static const char*basename_end(const char*path,const char**end){
    if(!path)return 0;const char*name=path;u32 n=0;
    while(path[n]&&path[n]!='?'&&path[n]!='#'){if(n>=2047)return 0;if(path[n]=='/')name=path+n+1;n++;}
    *end=path+n;return name;
}
bool download_is_fapp_url(const char*path){
    const char*end;const char*name=basename_end(path,&end);
    return name&&end-name>=8&&k_strncmp(end-8,".app.pkg",8)==0;
}
bool download_path_for_url(const char*path,bool pkg,char dest[SHFS_PATH]){
    const char*end;const char*name=basename_end(path,&end);if(!name||!dest||name==end)return false;
    u32 n=(u32)(end-name);if((n==1&&name[0]=='.')||(n==2&&name[0]=='.'&&name[1]=='.'))return false;
    for(u32 i=0;i<n;i++){char c=name[i];if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='.'||c=='-'||c=='_'))return false;}
    if(pkg&&!download_is_fapp_url(path))return false;
    k_strcpy(dest,"/home/falcon/Downloads/");char*out=dest+k_strlen(dest);
    if(n<=32){k_memcpy(out,name,n);out[n]=0;return true;}
    u32 suffix=pkg?8:0;if(!pkg){for(u32 k=n;k>0&&n-k<8;k--)if(name[k-1]=='.'){suffix=n-k+1;break;}}
    u8 sum[32];char hex[65];sha256_hash((const u8*)name,n,sum);hex_encode(sum,32,hex);
    u32 prefix=32u-13u-suffix;k_memcpy(out,name,prefix);out[prefix]='-';k_memcpy(out+prefix+1,hex,12);
    if(suffix)k_memcpy(out+prefix+13,end-suffix,suffix);out[32]=0;return true;
}
