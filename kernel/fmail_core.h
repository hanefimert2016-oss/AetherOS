#ifndef FALCON_FMAIL_CORE_H
#define FALCON_FMAIL_CORE_H
#include "falcon.h"
#define FM_ACCOUNTS 6u
#define FM_MESSAGES 20u
#define FM_TOKEN_CAP 8193u
#define FM_ID_CAP 257u
#define FM_EMAIL_CAP 161u
#define FM_SUBJECT_CAP 257u
#define FM_PREVIEW_CAP 513u
#define FM_BODY_CAP 4097u
#define FM_HTTP_CAP (128u*1024u)
#define FM_FORM_CAP 25088u
enum { FM_MS_DEVICE=1,FM_MS_TOKEN,FM_MS_PROFILE,FM_MS_INBOX,FM_MS_MESSAGE,FM_MS_SEND };
enum { FM_MICROSOFT=1,FM_GOOGLE=2 };
typedef struct {char id[FM_ID_CAP],sender[FM_EMAIL_CAP],subject[FM_SUBJECT_CAP],date[40],preview[FM_PREVIEW_CAP];bool read;} fm_message;
typedef struct {u32 count;fm_message items[FM_MESSAGES];} fm_inbox;
typedef struct {char id[FM_ID_CAP],email[FM_EMAIL_CAP];} fm_profile;
typedef struct {char device[FM_TOKEN_CAP],code[40];u32 expires,interval;} fm_device;
typedef struct {char access[FM_TOKEN_CAP],refresh[FM_TOKEN_CAP];u32 expires;} fm_tokens;
typedef struct {bool used,reauth;u8 provider;fm_profile profile;fm_tokens tokens;fm_inbox inbox;u32 expiry,next_sync,unread,new_count;bool synced;} fm_account;
typedef struct {u8 account,index;} fm_ref;
bool fm_client_id(const char*);
bool fm_bearer(const char*);
bool fm_address(const char*);
bool fm_target(u32,const char*,char*,u32,const char**,bool*,bool*);
bool fm_device_request(const char*,char*,u32);
bool fm_token_request(const char*,const char*,bool,char*,u32);
bool fm_parse_device(const char*,u32,fm_device*);
bool fm_parse_tokens(const char*,u32,fm_tokens*);
bool fm_parse_profile(const char*,u32,fm_profile*);
bool fm_parse_inbox(const char*,u32,fm_inbox*);
bool fm_parse_text(const char*,u32,char*,u32);
bool fm_parse_error(const char*,u32,char*,u32);
bool fm_send_json(const char*,const char*,const char*,char*,u32);
u32 fm_commit_inbox(fm_account*,const fm_inbox*);
u32 fm_view(const fm_account*,i32,fm_ref*,u32);
#endif
