/* FalconOS Marketplace: persistent, integrity-checked 0xFA partition slots.
 * This is NOT a general disk filesystem. It is 48 fixed-size, safely
 * bounded records for <=4095-byte interpreted FAPP/1 packages.
 */
#include "falcon.h"
#include "shfs.h"

#define MARKET_SLOTS 48
#define SLOT_SECTORS 10u
#define SLOT_BASE 16u
#define SLOT2_SECTORS 18u
#define SLOT2_BASE 13056u
#define WORKSPACE2_BASE (SLOT2_BASE+MARKET_SLOTS*SLOT2_SECTORS)
#define RECORD_BYTES (SLOT2_SECTORS*512u)
typedef char market2_region_check[(WORKSPACE2_BASE+SLOT2_SECTORS<=16384u)?1:-1];
#define PACKAGE_OFFSET 80u

static u8 REC[RECORD_BYTES];
static bool extended_store(void){return diskdb_store_io(WORKSPACE2_BASE+SLOT2_SECTORS-1u,REC,1,false);}
static bool rec_io(u32 base,bool big,bool write){
    if(write&&big&&!diskdb_store_io(base+10,REC+5120,8,true))return false;
    if(!diskdb_store_io(base,REC,10,write))return false;
    return write||!big||diskdb_store_io(base+10,REC+5120,8,false);
}
static u32 slot_base(u32 i,bool big){return big?SLOT2_BASE+i*SLOT2_SECTORS:SLOT_BASE+i*SLOT_SECTORS;}
static bool slot_magic(bool big){return REC[0]=='F'&&REC[1]=='P'&&REC[2]=='K'&&REC[3]==(big?'2':'1');}
static bool id_ok(const char *s)
{
    i32 n = 0;
    if (s[0] < 'a' || s[0] > 'z') return false;
    for (; s[n]; n++) {
        char c = s[n];
        if (n >= 32 || !((c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-')) return false;
    }
    return n >= 2;
}
static u32 len_from_record(const u8 *p)
{
    return (u32)p[4] | ((u32)p[5] << 8) |
           ((u32)p[6] << 16) | ((u32)p[7] << 24);
}
static bool valid_record(bool big)
{
    if (!slot_magic(big)) return false;
    u32 n = len_from_record(REC);
    if (n < 70 || n >= SHFS_FBYTES || n > (big?FAPP_MAX_BYTES:4095u))
        return false;
    if (REC[8] < 'a' || REC[8] > 'z') return false;
    /* Reserved byte at index 40 terminates the stored identifier. */
    if (REC[40] != 0) return false;
    for (u32 i = 0; i < n; i++) {
        u8 b = REC[PACKAGE_OFFSET + i];
        if (b == 0 || b == '\r' || b > 127) return false;
    }
    char id[33];
    for (i32 i = 0; i < 33; i++) id[i] = (char)REC[8 + i];
    id[32] = 0;
    if (!id_ok(id)) return false;
    u8 hash[32];
    sha256_hash(REC + PACKAGE_OFFSET, n, hash);
    u8 different = 0;
    for (i32 i = 0; i < 32; i++) different |= (hash[i] ^ REC[41 + i]);
    if (different) return false;

    /* Verify the package ID in the internal FAPP/1 header. */
    const char *src = (const char *)(REC + PACKAGE_OFFSET);
    if (k_strncmp(src, "FAPP/1\nid=", 10) != 0) return false;
    i32 idlen = k_strlen(id);
    if (k_strncmp(src + 10, id, idlen) != 0 ||
        src[10 + idlen] != '\n') return false;
    if (REC[PACKAGE_OFFSET + n - 1] != '\n') return false;
    /* Package should contain bounded, allowlisted script lines. */
    i32 body = -1;
    for (u32 i = 0; i + 1 < n; i++) {
        if (src[i] == '\n' && src[i+1] == '\n') {
            body = (i32)i + 2; break;
        }
    }
    if (body < 0 || n>FAPP_MAX_BYTES || !fapp_ui_validate(src+body,n-(u32)body)) return false;
    for (u32 start = body; start < n;) {
        u32 end = start;
        while (end < n && src[end] != '\n') end++;
        if (end == n) return false;
        if (end > start && src[start] != '#' &&
            !market_line_allowed(src + start, (i32)(end - start)))
            return false;
        start = end + 1;
    }
    return true;
}
static void path_for(char out[SHFS_PATH], const char *id)
{
    k_strcpy(out, "/home/falcon/apps/");
    k_strcat(out, id);
    k_strcat(out, ".pkg");
}
void market_disk_restore(void)
{
    if (SET.install_disk < 0) return;
    /* Preserve PFS1 files already replayed by main.c. */
    (void)shfs_mkdir_abs("/home/falcon/apps");
    bool ext=extended_store();
    for(u32 format=0;format<(ext?2u:1u);format++){
    bool big=format!=0;
    for (u32 slot = 0; slot < MARKET_SLOTS; slot++) {
        if (!rec_io(slot_base(slot,big),big,false)) continue;
        if (!valid_record(big)) continue;
        char id[33];
        k_memcpy(id, REC + 8, 33); id[32] = 0;
        char path[SHFS_PATH]; path_for(path, id);
        shfs_ent_t *file = shfs_open_w_abs(path, false);
        if (!file) continue;
        u32 n = len_from_record(REC);
        k_memcpy(file->data, REC + PACKAGE_OFFSET, n);
        file->data[n] = 0;
        file->len = n;
    }
    }
}
bool market_disk_save(const char *id, const char *pkg, u32 length)
{
    if (!id || !id_ok(id) || !pkg || length < 70 || length >= SHFS_FBYTES ||
        length > FAPP_MAX_BYTES || SET.install_disk < 0)
        return false;
    bool big=extended_store();if(!big&&length>4095u)return false;
    u32 free_slot = MARKET_SLOTS;
    for (u32 i = 0; i < MARKET_SLOTS; i++) {
        if (!rec_io(slot_base(i,big),big,false)) return false;
        if (slot_magic(big)) {
            char saved[33];
            k_memcpy(saved, REC + 8, 32);
            saved[32] = 0; /* bounded comparison even on corrupt disk */
            if (id_ok(saved) && k_strcmp(saved, id) == 0) {
                free_slot = i; break;
            }
        } else if (free_slot == MARKET_SLOTS) {
            free_slot = i;
        }
    }
    if (free_slot == MARKET_SLOTS) return false;
    k_memset(REC, 0, sizeof REC);
    REC[0] = 'F'; REC[1] = 'P'; REC[2] = 'K'; REC[3] = big?'2':'1';
    for (i32 i = 0; i < 4; i++) REC[4+i] = (u8)(length >> (i*8));
    k_memcpy(REC + 8, id, k_strlen(id));
    sha256_hash((const u8 *)pkg, length, REC + 41);
    k_memcpy(REC + PACKAGE_OFFSET, pkg, length);
    return rec_io(slot_base(free_slot,big),big,true);
}

/* Remove only the named record in the validated dedicated 0xFA partition. */
bool market_disk_delete(const char *id)
{
    if (!id || !id_ok(id) || SET.install_disk < 0) return false;
    bool ext=extended_store(),removed=false;
    for(u32 format=0;format<(ext?2u:1u);format++){
        bool big=format!=0;
        for(u32 slot=0;slot<MARKET_SLOTS;slot++){
            if(!rec_io(slot_base(slot,big),big,false))return false;
            if(!slot_magic(big))continue;
            char saved[33];k_memcpy(saved,REC+8,32);saved[32]=0;
            if(!id_ok(saved)||k_strcmp(saved,id))continue;
            /* Invalidate only the record header; no data from another slot. */
            k_memset(REC,0,512);
            if(!diskdb_store_io(slot_base(slot,big),REC,1,true))return false;
            removed=true;
        }
    }
    return removed;
}


/* CodeDium workspace: single durable 4 KiB source slot, relative LBA 512.
 * Never uses unpartitioned media; diskdb_store_io bounds-checks partition.
 * Write-then-read validation rejects corrupt projects on subsequent boots.
 */
#define WORKSPACE_BASE 512u
#define WORKSPACE_HEADER 48u
bool codedium_project_save(const char *source, u32 size)
{
    if (!source || !size || size > FAPP_MAX_BYTES || SET.install_disk < 0) return false;
    bool big=extended_store();if(!big&&size>4095u)return false;
    k_memset(REC, 0, sizeof REC);
    REC[0] = 'C'; REC[1] = 'D'; REC[2] = 'M'; REC[3] = big?'2':'1';
    for (u32 i = 0; i < 4; i++) REC[4+i] = (u8)(size >> (8 * i));
    sha256_hash((const u8 *)source, size, REC + 8);
    k_memcpy(REC + WORKSPACE_HEADER, source, size);
    return rec_io(big?WORKSPACE2_BASE:WORKSPACE_BASE,big,true);
}
static i32 project_load(char *dest,u32 capacity,bool big){
    if (!rec_io(big?WORKSPACE2_BASE:WORKSPACE_BASE,big,false)) return 0;
    if (REC[0] != 'C' || REC[1] != 'D' || REC[2] != 'M' ||
        REC[3] != (big?'2':'1')) return 0;
    u32 len = len_from_record(REC);
    if (!len || len >= capacity || len > (big?FAPP_MAX_BYTES:4095u) ||
        len + WORKSPACE_HEADER > RECORD_BYTES) return 0;
    u8 expected[32];
    sha256_hash(REC + WORKSPACE_HEADER, len, expected);
    u8 mismatch = 0;
    for (u32 i = 0; i < 32; i++) mismatch |= expected[i] ^ REC[i + 8];
    if (mismatch) return 0;
    for (u32 i = 0; i < len; i++) {
        u8 c = REC[WORKSPACE_HEADER + i];
        if (c != '\n' && (c < 32 || c > 126)) return 0;
    }
    k_memcpy(dest, REC + WORKSPACE_HEADER, len);
    dest[len] = 0;
    return (i32)len;
}

i32 codedium_project_load(char*dest,u32 capacity){
    if(!dest||capacity<2||SET.install_disk<0)return 0;
    i32 n=extended_store()?project_load(dest,capacity,true):0;
    return n?n:project_load(dest,capacity,false);
}
