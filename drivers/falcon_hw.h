/* FalconOS native ATA device register definitions.
 * Hardware constants from the ATA/ATAPI specification.
 * This is a FalconOS header, not an imported operating-system UAPI.
 */
#ifndef FALCON_NATIVE_HW_H
#define FALCON_NATIVE_HW_H
#include "falcon.h"
#define FALCON_ATA_REG_DATA        0x00
#define FALCON_ATA_REG_ERROR       0x01
#define FALCON_ATA_REG_FEATURES    0x01
#define FALCON_ATA_REG_SECCOUNT    0x02
#define FALCON_ATA_REG_LBA0        0x03
#define FALCON_ATA_REG_LBA1        0x04
#define FALCON_ATA_REG_LBA2        0x05
#define FALCON_ATA_REG_HDDEVSEL    0x06
#define FALCON_ATA_REG_COMMAND     0x07
#define FALCON_ATA_REG_STATUS      0x07
#define FALCON_ATA_REG_ALT_STATUS  0x0C
#define FALCON_ATA_REG_DEV_CTL     0x0C
#define FALCON_ATA_SR_BSY          0x80
#define FALCON_ATA_SR_DRDY         0x40
#define FALCON_ATA_SR_DRQ          0x08
#define FALCON_ATA_SR_ERR          0x01
#define FALCON_ATA_CMD_IDENTIFY    0xEC
#define FALCON_ATA_CMD_READ_PIO    0x20
#define FALCON_ATA_CMD_WRITE_PIO   0x30
#define FALCON_ATA_CMD_CACHE_FLUSH 0xE7
#endif
