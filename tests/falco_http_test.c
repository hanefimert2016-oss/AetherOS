#include "falco_http.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
void k_memset(void*d,u8 v,u32 n){memset(d,v,n);}
i32 k_strlen(const char*s){return(i32)strlen(s);}
int main(void){
    static char data[FH_RAW],url[FH_URL],host[201],path[FH_PATH];fh_info i;
    strcpy(data,"HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello");u32 n=(u32)strlen(data);
    assert(fh_parse(data,n-1,&i)==FH_MORE);assert(fh_parse(data,n,&i)==FH_DONE&&i.len==5);assert(fh_parse(data,n+1,&i)==FH_BAD);
    strcpy(data,"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n2\r\nde\r\n0\r\nX-Test: yes\r\n\r\n");n=(u32)strlen(data);
    assert(fh_parse(data,n-1,&i)==FH_MORE);assert(fh_parse(data,n,&i)==FH_DONE&&i.len==5&&i.chunked);
    assert(fh_finish(data,&n,sizeof data,&i));assert(fh_parse(data,n,&i)==FH_DONE&&!i.chunked&&i.len==5&&memcmp(data+i.head,"abcde",5)==0);
    strcpy(data,"HTTP/1.1 200 OK\r\nContent-Length: 1\r\nTransfer-Encoding: chunked\r\n\r\nx");assert(fh_parse(data,strlen(data),&i)==FH_BAD);
    strcpy(data,"HTTP/1.1 302 Found\r\nLocation: https://example.org/file\r\n\r\n");assert(fh_parse(data,strlen(data),&i)==FH_REDIRECT&&strcmp(i.location,"https://example.org/file")==0);
    strcpy(data,"HTTP/1.1 200 OK\r\nContent-Length: 3\r\n\r\n");n=(u32)strlen(data);data[n]=0;data[n+1]=0xff;data[n+2]=13;assert(fh_parse(data,n+3,&i)==FH_DONE&&i.len==3);
    assert(fh_resolve("https://example.com/a/b/page","../file?q=1#x",url,sizeof url)&&strcmp(url,"https://example.com/a/file?q=1#x")==0);
    assert(fh_resolve("https://example.com/a/b","//other.example/path",url,sizeof url)&&strcmp(url,"https://other.example/path")==0);
    assert(fh_resolve("https://example.com/a/b?old=1","?new=2",url,sizeof url)&&strcmp(url,"https://example.com/a/b?new=2")==0);
    assert(!fh_resolve("https://example.com/","http://bad.example/",url,sizeof url));assert(!fh_resolve("https://example.com/","javascript:alert(1)",url,sizeof url));assert(!fh_split("https://user@example.com/",host,path));
    assert(fh_split("https://example.com/file?q=1#anchor",host,path)&&strcmp(path,"/file?q=1")==0);
    strcpy(data,"HTTP/1.0 200 OK\r\nContent-Type: text/html\r\n\r\n<p>hello</p>");n=(u32)strlen(data);
    assert(fh_parse(data,n,&i)==FH_MORE);
    assert(!fh_finish_tls_close(data,&n,sizeof data,false));
    assert(fh_finish_tls_close(data,&n,sizeof data,true));
    assert(fh_parse(data,n,&i)==FH_DONE&&i.length&&i.len==12&&!memcmp(data+i.head,"<p>hello</p>",12));
    strcpy(data,"HTTP/1.1 200 OK\r\nContent-Length: 8\r\n\r\nabc");n=(u32)strlen(data);
    assert(!fh_finish_tls_close(data,&n,sizeof data,true));
    strcpy(data,"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n");n=(u32)strlen(data);
    assert(!fh_finish_tls_close(data,&n,sizeof data,true));
    strcpy(data,"HTTP/1.0 200 OK\r\nContent-Encoding: gzip\r\n\r\nabc");n=(u32)strlen(data);
    assert(!fh_finish_tls_close(data,&n,sizeof data,true));
    strcpy(data,"HTTP/1.1 200 OK\r\n\r\n");n=(u32)strlen(data);memset(data+n,'x',FH_BODY+1);n+=FH_BODY+1;
    assert(!fh_finish_tls_close(data,&n,sizeof data,true));
    strcpy(data,"HTTP/1.1 201 Created\r\nContent-Length: 2\r\n\r\n{}");n=(u32)strlen(data);
    assert(fh_parse(data,n,&i)==FH_BAD);
    assert(fh_parse_expected(data,n,&i,201)==FH_DONE&&fh_finish(data,&n,sizeof data,&i));
    strcpy(data,"HTTP/1.1 201 Created\r\nTransfer-Encoding: chunked\r\n\r\n2\r\n{}\r\n0\r\n\r\n");n=(u32)strlen(data);
    assert(fh_parse_expected(data,n,&i,201)==FH_DONE&&fh_finish(data,&n,sizeof data,&i)&&fh_parse_expected(data,n,&i,201)==FH_DONE);
    strcpy(data,"HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\n{}");n=(u32)strlen(data);
    assert(fh_parse_expected(data,n,&i,201)==FH_BAD);
    /* Browser-only large fixed, chunked, close-delimited and oversized bodies. */
    static char large[FH_BROWSER_RAW];u32 body=3u*1024u*1024u;
    n=(u32)sprintf(large,"HTTP/1.1 200 OK\r\nContent-Length: %u\r\n\r\n",body);
    memset(large+n,'x',body);n+=body;large[n]=0;
    assert(fh_browser_parse(large,n-1,&i)==FH_MORE);
    assert(fh_browser_parse(large,n,&i)==FH_DONE&&i.len==body);
    assert(fh_browser_finish(large,&n,sizeof large,&i));
    assert(fh_parse(large,n,&i)==FH_BAD);
    n=(u32)sprintf(large,"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n%x\r\n",body);
    memset(large+n,'z',body);n+=body;strcpy(large+n,"\r\n0\r\n\r\n");n+=7;
    assert(fh_browser_parse(large,n,&i)==FH_DONE&&i.len==body);
    assert(fh_browser_finish(large,&n,sizeof large,&i));
    assert(fh_browser_parse(large,n,&i)==FH_DONE&&i.len==body&&large[i.head+body-1]=='z');
    n=(u32)sprintf(large,"HTTP/1.1 200 OK\r\n\r\n");
    memset(large+n,'a',body);n+=body;large[n]=0;
    assert(!fh_browser_finish_tls_close(large,&n,sizeof large,false));
    assert(fh_browser_finish_tls_close(large,&n,sizeof large,true));
    assert(fh_browser_parse(large,n,&i)==FH_DONE&&i.len==body);
    n=(u32)sprintf(large,"HTTP/1.1 200 OK\r\nContent-Length: %u\r\n\r\n",FH_BROWSER_BODY+1u);
    assert(fh_browser_parse(large,n,&i)==FH_BAD);
    strcpy(large,"HTTP/1.1 200 OK\r\nContent-Length: 4294966784\r\n\r\n");
    assert(fh_headers(large,strlen(large),&i)==FH_DONE&&i.len==FH_STREAM_MAX);
    assert(fh_parse(large,strlen(large),&i)==FH_BAD);
    strcpy(large,"HTTP/1.1 200 OK\r\nContent-Length: 4294967296\r\n\r\n");
    assert(fh_headers(large,strlen(large),&i)==FH_BAD);
    strcpy(large,"HTTP/1.1 200 OK\r\nContent-Length: 4294966785\r\n\r\n");
    assert(fh_headers(large,strlen(large),&i)==FH_BAD);
    assert(fh_search_url("Falcon OS & wifi",url,sizeof url)&&strstr(url,"Falcon%20OS%20%26%20wifi"));
    assert(!fh_search_url("   ",url,sizeof url));assert(!fh_search_url("text",url,8));
    assert(fh_search_url("yt FalconOS video & test",url,sizeof url)&&!strcmp(url,"https://www.youtube.com/results?search_query=FalconOS%20video%20%26%20test"));
    assert(fh_youtube_host("www.youtube.com")&&fh_youtube_host("youtu.be")&&!fh_youtube_host("youtube.com.attacker.invalid"));
    assert(fh_media_kind("/clips/film.mp4?key=1")==FH_MEDIA_MP4);
    assert(fh_media_kind("/film.MP4")==FH_MEDIA_MP4);
    assert(fh_media_kind("/film.mp4/page")==0&&fh_media_kind("/page?x=.mp4")==0);
    assert(fh_media_kind("/sound.aac")==FH_MEDIA_AAC);
    puts("PASS: YouTube search URLs and exact native media routing");
    puts("PASS: 3 MiB browser framing, 4 GiB minus 512 stream length, safe search encoding");
    puts("PASS: HTTP exact framing, chunk decoding, binary bytes, secure redirects, authenticated browser EOF and truncation rejection");return 0;
}
