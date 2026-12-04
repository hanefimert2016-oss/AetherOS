#ifndef FALCON_NATIVE_CLIPBOARD_H
#define FALCON_NATIVE_CLIPBOARD_H
/* In-memory clipboard. Never persists or executes a pasted line.
 * Copy and replacement are all-or-nothing; no partial UTF-8 truncation. */
#define FC_CLIP_CAP 8192
typedef struct { char text[FC_CLIP_CAP]; int len; int sensitive; } fc_clipboard;
static inline void fc_clip_clear(fc_clipboard *c) {
    volatile char *p=c->text;
    for(int i=0;i<FC_CLIP_CAP;i++)p[i]=0;
    c->len=0;c->sensitive=0;
}
static inline int fc_text_ok(const char *s,int n,int lines,int ascii) {
    if(!s||n<0||n>=FC_CLIP_CAP)return 0;
    for(int i=0;i<n;i++){
        unsigned char b=(unsigned char)s[i];
        if(b==127||(!lines&&(b=='\n'||b=='\t'))||
           (b<32&&b!='\n'&&b!='\t')||(ascii&&b>=128))return 0;
    }
    return 1;
}
static inline int fc_clip_set(fc_clipboard *c,const char *s,int n,int sensitive) {
    if(n<=0||!fc_text_ok(s,n,1,0))return 0;
    fc_clip_clear(c);
    for(int i=0;i<n;i++)c->text[i]=s[i];
    c->text[n]=0;c->len=n;c->sensitive=sensitive!=0;return 1;
}
static inline int fc_edit_fits(int len,int cap,int first,int last,const char *s,int n,int lines,int ascii) {
    return len>=0&&cap>0&&len<cap&&first>=0&&first<=last&&last<=len&&
           fc_text_ok(s,n,lines,ascii)&&n<cap-(len-(last-first));
}
/* src is a separate buffer, not a pointer into dst. */
static inline int fc_edit_replace(char *dst,int *len,int cap,int first,int last,const char *src,int n,int lines,int ascii) {
    if(!dst||!len||!fc_edit_fits(*len,cap,first,last,src,n,lines,ascii))return 0;
    int delta=n-(last-first);
    if(delta>0){for(int i=*len;i>=last;i--)dst[i+delta]=dst[i];}
    else if(delta<0){for(int i=last;i<=*len;i++)dst[i+delta]=dst[i];}
    for(int i=0;i<n;i++)dst[first+i]=src[i];
    *len+=delta;dst[*len]=0;return 1;
}
/* 32 unambiguous symbols, ten positions = 50 random bits.
 * Legacy long tokens remain supported. */
static inline int fc_short_review_code(const char *s,int n,int uppercase) {
    if(!s||n!=10)return 0;
    for(int i=0;i<n;i++){
        char c=s[i];
        if(uppercase&&c>='A'&&c<='Z')c=(char)(c+32);
        if(!((c>='1'&&c<='9')||(c>='a'&&c<='z'&&c!='i'&&c!='l'&&c!='o')))return 0;
    }
    return 1;
}
static inline int fc_review_code(const char *s,int n) {
    if(fc_short_review_code(s,n,1))return 1;
    if(!s||(n!=32&&n!=35))return 0;
    int at=0;
    if(n==35){if(s[0]!='f'||s[1]!='p'||s[2]!='_')return 0;at=3;}
    for(;at<n;at++){
        char c=s[at];
        if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F')))return 0;
    }
    return 1;
}
#endif
