#ifndef FALCON_RTL8723BE_ANTENNA_H
#define FALCON_RTL8723BE_ANTENNA_H
/* RTL8723B PCIe single-antenna board configuration. The selector is
 * the board's S0/S1 switch, not a second RF chain. */
enum rtl_antenna {RTL_ANT_UNKNOWN=0,RTL_ANT_S1=1,RTL_ANT_S0=2};
static inline unsigned rtl_antenna_from_efuse(unsigned v){
 if(v>254u||!(v&1u))return RTL_ANT_UNKNOWN;
 return v&0x40u?RTL_ANT_S0:RTL_ANT_S1;
}
static inline unsigned rtl_antenna_route(unsigned a){
 return a==RTL_ANT_S0?0u:a==RTL_ANT_S1?0x280u:0xffffffffu;
}
static inline unsigned rtl_antenna_inverse(unsigned a){
 return a==RTL_ANT_S0?1u:0u;
}
#endif
