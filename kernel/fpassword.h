#ifndef FALCON_FPASSWORD_H
#define FALCON_FPASSWORD_H
#include "falcon.h"
#define FP_ENTRIES 8
#define FP_FIELD 64
#define FP_PAYLOAD (FP_ENTRIES*FP_FIELD*3)
#define FP_BINARY (4+16+12+FP_PAYLOAD+32)
#define FP_TEXT (FP_BINARY*2+1)
#define FP_ROUNDS 600000u
typedef struct {char host[FP_FIELD],login[FP_FIELD],secret[FP_FIELD];} fp_entry;
typedef struct {fp_entry entry[FP_ENTRIES];} fp_contents;
/* Format FPV1, PBKDF2-SHA256 (AES-128 + HMAC-SHA256 independent keys),
 * AES-CTR, encrypt-then-MAC over header and ciphertext. */
void fp_wipe(void*,u32);
bool fp_entropy(u8*,u32);
bool fp_key(const char*,const u8[16],u8[48]);
bool fp_seal(const fp_contents*,const u8[48],const u8[16],const u8[12],char[FP_TEXT]);
bool fp_open(const char*,u32,const char*,fp_contents*,u8[48],u8[16]);
bool fp_host(const char*,char[FP_FIELD]);
void fpassword_lock(void);
void fpassword_tick(void);
void fpassword_site(const char*);
void fpassword_input(i32);
void fpassword_render(i32,i32,i32,i32,u32);
bool fpassword_click_enabled(void);
#endif
