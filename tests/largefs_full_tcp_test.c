/* Full-size TCP -> FalconOS LFS -> host file -> remount / SHA256.
 * No raw devices. The temporary file is unlinked before the first write. */
#define _FILE_OFFSET_BITS 64
#include "largefs.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <errno.h>
#include <fcntl.h>
settings_t SET;volatile u32 g_ticks;
static int fd=-1;
static const u32 capacity=LFS_START+LFS_MAX_BYTES/512u+16u;
u64 rdtsc(void){return 1234;}
void k_memcpy(void*a,const void*b,u32 n){memcpy(a,b,n);}
void k_memset(void*a,u8 c,u32 n){memset(a,c,n);}
char*k_strcpy(char*a,const char*b){return strcpy(a,b);}
i32 k_strcmp(const char*a,const char*b){return strcmp(a,b);}
u32 diskdb_store_capacity(void){return SET.install_disk==0?capacity:0;}
bool diskdb_store_io(u32 s,u8*p,u32 n,bool w){
 if(fd<0||SET.install_disk!=0||s<LFS_START||s>=capacity||!n||n>10u||n>capacity-s)return false;
 size_t len=(size_t)n*512u;off_t at=(off_t)s*512;
 while(len){ssize_t done=w?pwrite(fd,p,len,at):pread(fd,p,len,at);if(done<0&&errno==EINTR)continue;if(done<=0)return false;at+=done;p+=done;len-=(size_t)done;}
 return true;
}
static u8 buf[65536],expect[65536];
static u8 pattern(u64 i){return (u8)((i*37u+(i>>16)*11u+(i>>24))&255u);}
static void fill(u8*p,u32 n,u64 at){for(u32 j=0;j<n;j++)p[j]=pattern(at+j);}
static void sender(struct sockaddr_in addr){
 int sock=socket(AF_INET,SOCK_STREAM,0);if(sock<0||connect(sock,(struct sockaddr*)&addr,sizeof addr))_exit(2);
 u64 at=0;while(at<LFS_MAX_BYTES){
  u32 n=(u32)((u64)LFS_MAX_BYTES-at>sizeof buf?sizeof buf:(u64)LFS_MAX_BYTES-at);fill(buf,n,at);
  u32 sent=0;while(sent<n){ssize_t done=send(sock,buf+sent,n-sent,0);if(done<0&&errno==EINTR)continue;if(done<=0)_exit(3);sent+=(u32)done;}at+=n;
 }
 close(sock);_exit(0);
}
int main(void){
 char tmp[]="/tmp/falcon-lfs-full-XXXXXX";fd=mkstemp(tmp);assert(fd>=0);assert(!unlink(tmp));
 assert(!ftruncate(fd,(off_t)capacity*512));SET.install_disk=0;assert(lfs_mount()&&lfs_ready());
 const char*name="/home/falcon/Downloads/full-size.bin";
 assert(!lfs_begin(name,LFS_MAX_BYTES+1u));assert(lfs_begin(name,LFS_MAX_BYTES));
 int server=socket(AF_INET,SOCK_STREAM,0);assert(server>=0);
 struct sockaddr_in addr={.sin_family=AF_INET,.sin_addr={htonl(INADDR_LOOPBACK)},.sin_port=0};
 assert(!bind(server,(struct sockaddr*)&addr,sizeof addr)&&!listen(server,1));
 socklen_t alen=sizeof addr;assert(!getsockname(server,(struct sockaddr*)&addr,&alen));
 pid_t child=fork();assert(child>=0);if(!child){close(server);close(fd);sender(addr);}
 int sock=accept(server,0,0);assert(sock>=0);close(server);u64 at=0;
 while(at<LFS_MAX_BYTES){
  u32 n=(u32)((u64)LFS_MAX_BYTES-at>sizeof buf?sizeof buf:(u64)LFS_MAX_BYTES-at);
  ssize_t got=recv(sock,buf,n,0);if(got<0&&errno==EINTR)continue;assert(got>0);
  assert(lfs_append(buf,(u32)got));at+=(u32)got;
  if((at>>30)!=((at-(u32)got)>>30))printf("Transferred %llu MiB over TCP\n",at>>20);
 }
 assert(recv(sock,buf,1,0)==0);close(sock);int status;assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
 assert(at==LFS_MAX_BYTES&&lfs_finish()&&!fsync(fd));assert(lfs_mount()&&lfs_exists(name)&&lfs_verify(name));
 u32 len;char path[56];assert(lfs_info(0,path,&len)&&len==LFS_MAX_BYTES&&!strcmp(path,name));
 const u32 offsets[]={0,65535,0x7ffffffeu,0x80000000u,LFS_MAX_BYTES-4096u};
 for(unsigned j=0;j<sizeof offsets/sizeof offsets[0];j++){fill(expect,4096,offsets[j]);assert(lfs_read_at(name,offsets[j],buf,4096)==4096&&!memcmp(buf,expect,4096));}
 close(fd);printf("PASS: %llu actual TCP bytes, file-backed LFS remount and full SHA256 verification\n",at);return 0;
}
