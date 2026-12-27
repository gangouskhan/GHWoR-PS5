#pragma once
#include <stddef.h>
#include <stdint.h>
struct usb_device_descriptor {
  uint8_t bLength, bDescriptorType, fields[6], idVendor[2], idProduct[2],
      fields2[6];
};
struct usb_gen_descriptor {
  void* ugd_data;
  uint16_t ugd_maxlen;
  uint16_t ugd_actlen;
  uint8_t ugd_config_index;
};
#define UDESC_DEVICE 1
#define USB_UNCONFIG_INDEX 0xff
#define USB_GET_DEVICE_DESC 999
#define USB_GET_FULL_DESC 1000
#define USB_SET_RX_SHORT_XFER 1001
#define USB_GET_CONFIG 1002
#define UGETW(field) ((field)[0] | ((field)[1] << 8))
