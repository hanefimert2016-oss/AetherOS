/* Strict bounded manifest parser. The digest is authenticated by the pinned
 * HTTPS repository origin, not an independent release signature. */
#include "update_manifest.h"
static bool field(const char**p,const char*end,const char*key,char*out,u32 cap){
    u32 k=0;while(key[k]){if(*p==end||*(*p)++!=key[k++])return false;}
    u32 n=0;while(*p<end&&**p!='\n'){char c=*(*p)++;if(c<33||c>126||n+1>=cap)return false;out[n++]=c;}
    if(!n||*p==end)return false;(*p)++;out[n]=0;return true;
}
bool fos_parse(const char*body,u32 n,u8 channel,fos_manifest*out){
    if(!body||!out||n<80||n>1200||channel>2||k_strncmp(body,"FOSUP/1\n",8)!=0)return false;
    fos_manifest m={0};char size[12],tag[29],asset[48];const char*p=body+8,*end=body+n;
    if(!field(&p,end,"version=",m.version,sizeof m.version)||!field(&p,end,"tag=",m.tag,sizeof m.tag)||
       !field(&p,end,"asset=",m.asset,sizeof m.asset)||!field(&p,end,"sha256=",m.sha,sizeof m.sha)||
       !field(&p,end,"bytes=",size,sizeof size)||p!=end||!market_version_valid(m.version))return false;
    const char*pre=m.version;while(*pre&&*pre!='-')pre++;
    if((channel==0&&*pre)||(channel==1&&k_strcmp(pre,"-beta")!=0)||(channel==2&&k_strcmp(pre,"-alpha")!=0))return false;
    k_strcpy(tag,"os-v");k_strcat(tag,m.version);
    k_strcpy(asset,"FalconOS-");k_strcat(asset,m.version);k_strcat(asset,".iso");
    if(k_strcmp(tag,m.tag)||k_strcmp(asset,m.asset)||k_strlen(m.asset)>32||k_strlen(m.sha)!=64)return false;
    for(u32 i=0;i<64;i++)if(!((m.sha[i]>='0'&&m.sha[i]<='9')||(m.sha[i]>='a'&&m.sha[i]<='f')))return false;
    if(size[0]=='0')return false;
    u32 v=0;for(u32 i=0;size[i];i++){if(size[i]<'0'||size[i]>'9'||v>134217728u/10u)return false;v=v*10u+(u32)(size[i]-'0');}
    if(v<1048576u||v>134217728u)return false;m.bytes=v;*out=m;return true;
}
