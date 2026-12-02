/* Fixed, pointer-free IPC for the isolated native image decoder. */
#ifndef FALCO_IMAGE_ABI_H
#define FALCO_IMAGE_ABI_H
#define FI_BASE 0x22000000ull
#define FI_ARENA (16u*1024u*1024u)
#define FI_TEXT (1024u*1024u)
#define FI_DATA_END (5u*1024u*1024u)
#define FI_WORK  (5u*1024u*1024u)
#define FI_WORK_BYTES (6u*1024u*1024u)
#define FI_INPUT (11u*1024u*1024u)
#define FI_INPUT_MAX (128u*1024u)
#define FI_OUTPUT (12u*1024u*1024u)
#define FI_DIM 512u
#define FI_PIXELS (FI_DIM*FI_DIM)
#define FI_STACK (15u*1024u*1024u)
#define FI_OK 0x46494d47u
typedef struct {unsigned size;unsigned char bytes[FI_INPUT_MAX];} fi_input;
typedef struct {unsigned status,width,height;unsigned pixels[FI_PIXELS];} fi_output;
#endif
