#ifndef FALCO_CODEC_PGMSPACE_H
#define FALCO_CODEC_PGMSPACE_H
#include <stdint.h>
#include <string.h>
#define PROGMEM
#define PGM_P const char*
#define pgm_read_byte(x) (*(const uint8_t*)(x))
#define pgm_read_word(x) (*(const uint16_t*)(x))
#define pgm_read_dword(x) (*(const uint32_t*)(x))
#define pgm_read_ptr(x) (*(void*const*)(x))
#define pgm_read_byte_near(x) pgm_read_byte(x)
#define pgm_read_word_near(x) pgm_read_word(x)
#define pgm_read_dword_near(x) pgm_read_dword(x)
#define memcpy_P memcpy
#endif
