#ifndef FALCON_ADTS_H
#define FALCON_ADTS_H
/* Strict MPEG-4 AAC-LC ADTS, one raw block, no CRC, mono/stereo.
 * Frame payload is not interpreted in kernel mode. */
static inline int falco_adts_header(const unsigned char*p,unsigned n,unsigned*len,unsigned*rate,unsigned*channels){
 if(!p||n<7||p[0]!=255||(p[1]&0xf7u)!=0xf1u||((p[2]>>6)&3u)!=1u||(p[6]&3u))return 0;
 unsigned idx=(p[2]>>2)&15u,ch=((p[2]&1u)<<2)|(p[3]>>6);
 if((idx!=3u&&idx!=4u)||(ch!=1u&&ch!=2u))return 0;
 unsigned l=((unsigned)(p[3]&3u)<<11)|((unsigned)p[4]<<3)|(p[5]>>5);
 if(l<8u||l>8191u)return 0;
 *len=l;*rate=idx==3u?48000u:44100u;*channels=ch;return 1;
}
#endif
