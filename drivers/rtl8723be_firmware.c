#include "rtl8723be_transport.h"
/* Generated unchanged vendor bytes; third-party license shipped with ISO. */
#include "rtl8723be_firmware.inc"
const falcon_u8 *falcon_rtl_firmware_image(falcon_size *length){
 if(length)*length=sizeof rtl8723be_vendor_image;
 return rtl8723be_vendor_image;
}
