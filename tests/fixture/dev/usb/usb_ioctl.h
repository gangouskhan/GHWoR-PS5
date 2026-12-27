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
  uint8_t ugd_config_index, ugd_iface_index;
};
#define UDESC_DEVICE 1
#define USB_UNCONFIG_INDEX 0xff
#define USB_GET_DEVICE_DESC 999
#define USB_GET_FULL_DESC 1000
#define USB_SET_RX_SHORT_XFER 1001
#define USB_GET_CONFIG 1002
#define USB_GET_IFACE_DRIVER 1003
#define UGETW(field) ((field)[0] | ((field)[1] << 8))

// Subset of the PS5 SDK structures used by the interrupt reader.
struct usb_fs_endpoint {
  void** ppBuffer;
  uint32_t* pLength;
  uint32_t nFrames, aFrames;
  uint16_t flags, timeout, isoc_time_complete;
  int status;
};
struct usb_fs_init { usb_fs_endpoint* pEndpoints; uint8_t ep_index_max; };
struct usb_fs_open {
  uint32_t max_bufsize, max_frames;
  uint16_t max_packet_length;
  uint8_t dev_index, ep_index, ep_no;
};
struct usb_fs_start { uint8_t ep_index; };
struct usb_fs_stop { uint8_t ep_index; };
struct usb_fs_close { uint8_t ep_index; };
struct usb_fs_complete { uint8_t ep_index; };
struct usb_fs_uninit { uint8_t dummy; };
#define USB_FS_FLAG_SINGLE_SHORT_OK 1
#define USB_FS_FLAG_MULTI_SHORT_OK 2
enum { USB_FS_INIT = 1100, USB_FS_OPEN, USB_FS_START, USB_FS_COMPLETE,
       USB_FS_STOP, USB_FS_CLOSE, USB_FS_UNINIT };
