#include <assert.h>
#include <string.h>
#include "native_clipboard.h"
int main(void){
    fc_clipboard c={0};char buf[16]="abcDEFghi";int n=9;
    assert(fc_clip_set(&c,"123",3,0));
    assert(fc_edit_replace(buf,&n,sizeof buf,3,6,c.text,c.len,0,1));
    assert(n==9&&!strcmp(buf,"abc123ghi"));
    assert(fc_edit_replace(buf,&n,sizeof buf,3,6,"",0,0,1));
    assert(n==6&&!strcmp(buf,"abcghi"));
    assert(fc_edit_replace(buf,&n,sizeof buf,3,3,"xyz",3,0,1));
    assert(n==9&&!strcmp(buf,"abcxyzghi"));
    assert(!fc_edit_replace(buf,&n,sizeof buf,0,0,"0123456789",10,0,1));
    assert(!fc_edit_replace(buf,&n,sizeof buf,0,0,"\nreboot",7,0,1));
    assert(n==9&&!strcmp(buf,"abcxyzghi"));
    assert(fc_clip_set(&c,"hello\nworld",11,0));
    assert(!fc_edit_replace(buf,&n,sizeof buf,0,n,c.text,c.len,0,0));
    assert(fc_edit_replace(buf,&n,sizeof buf,0,n,c.text,c.len,1,1));
    assert(n==11&&!strcmp(buf,"hello\nworld"));
    assert(fc_clip_set(&c,"fp_0123456789abcdef0123456789abcdef",35,1));
    assert(c.sensitive&&fc_review_code(c.text,c.len));
    assert(fc_review_code("123abCxyz9",10));
    assert(fc_short_review_code("123abcxyz9",10,0));
    assert(!fc_short_review_code("123abCxyz9",10,0));
    assert(!fc_review_code("123ab0xyz9",10));
    assert(!fc_review_code("123abiXYZ9",10));
    assert(!fc_review_code("123abcxyz",9));
    assert(fc_review_code(c.text+3,32));assert(!fc_review_code(c.text,34));
    assert(!fc_review_code("fp_0123456789abcdef0123456789abcdeg",35));
    assert(!fc_clip_set(&c,"x\0y",3,0));assert(c.sensitive);
    fc_clip_clear(&c);assert(c.len==0&&!c.sensitive);
    for(int i=0;i<FC_CLIP_CAP;i++)assert(c.text[i]==0);
    char max[FC_CLIP_CAP];memset(max,'a',sizeof max);max[sizeof max-1]=0;
    assert(fc_clip_set(&c,max,FC_CLIP_CAP-1,0));
    assert(!fc_clip_set(&c,max,FC_CLIP_CAP,0));
    return 0;
}
