#ifndef FALCO_MP3_ABI_H
#define FALCO_MP3_ABI_H
#define FM3_MAGIC 0x4d503346u
#define FM3_OK 0x50434d33u
#define FM3_INPUT 32768u
#define FM3_STATE 8192u
#define FM3_FRAMES 24000u
typedef struct {unsigned magic,size,final,reset,phase,rate;unsigned char state[FM3_STATE];} fm3_request;
typedef struct {unsigned status,consumed,frames,phase,rate;unsigned char state[FM3_STATE];short pcm[FM3_FRAMES*2u];} fm3_result;
#endif
