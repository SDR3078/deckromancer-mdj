/* Build-only stand-in for <libusb.h>, used ONLY to compile the legacy Rockbox sbtools
 * (vendor/rockbox-cb8a98e3) whose crypto.c also contains an optional "read the key over
 * USB from a live device" method. imgverify never uses that method (it always passes -z,
 * the all-zero key), and no libusb headers are installed here, so every function below
 * simply fails. Types/constants follow the libusb-1.0 API shape (LGPL-2.1 project; this
 * file contains no libusb code). */
#ifndef IMGVERIFY_LIBUSB_STUB_H
#define IMGVERIFY_LIBUSB_STUB_H
#include <stdint.h>
#include <stddef.h>
typedef struct libusb_context libusb_context;
typedef struct libusb_device libusb_device;
typedef struct libusb_device_handle libusb_device_handle;
struct libusb_endpoint_descriptor { uint8_t bEndpointAddress; uint8_t bmAttributes; };
struct libusb_interface_descriptor { uint8_t bNumEndpoints; const struct libusb_endpoint_descriptor *endpoint; };
struct libusb_interface { const struct libusb_interface_descriptor *altsetting; int num_altsetting; };
struct libusb_config_descriptor { uint8_t bNumInterfaces; const struct libusb_interface *interface; };
enum { LIBUSB_ENDPOINT_IN = 0x80, LIBUSB_ENDPOINT_DIR_MASK = 0x80,
       LIBUSB_TRANSFER_TYPE_MASK = 0x03, LIBUSB_TRANSFER_TYPE_INTERRUPT = 3,
       LIBUSB_REQUEST_TYPE_CLASS = (0x01 << 5), LIBUSB_RECIPIENT_DEVICE = 0x00 };
#define IMGV_STUB_ERR (-1)
static inline int libusb_init(libusb_context **c) { if (c) *c = NULL; return IMGV_STUB_ERR; }
static inline void libusb_set_debug(libusb_context *c, int l) { (void)c; (void)l; }
static inline libusb_device_handle *libusb_open_device_with_vid_pid(libusb_context *c, uint16_t v, uint16_t p) { (void)c; (void)v; (void)p; return NULL; }
static inline void libusb_close(libusb_device_handle *h) { (void)h; }
static inline libusb_device *libusb_get_device(libusb_device_handle *h) { (void)h; return NULL; }
static inline uint8_t libusb_get_bus_number(libusb_device *d) { (void)d; return 0; }
static inline uint8_t libusb_get_device_address(libusb_device *d) { (void)d; return 0; }
static inline int libusb_get_configuration(libusb_device_handle *h, int *cfg) { (void)h; if (cfg) *cfg = 0; return IMGV_STUB_ERR; }
static inline int libusb_get_active_config_descriptor(libusb_device *d, struct libusb_config_descriptor **c) { (void)d; if (c) *c = NULL; return IMGV_STUB_ERR; }
static inline int libusb_claim_interface(libusb_device_handle *h, int i) { (void)h; (void)i; return IMGV_STUB_ERR; }
static inline int libusb_release_interface(libusb_device_handle *h, int i) { (void)h; (void)i; return IMGV_STUB_ERR; }
static inline int libusb_control_transfer(libusb_device_handle *h, uint8_t rt, uint8_t rq, uint16_t v, uint16_t i, unsigned char *d, uint16_t l, unsigned int t)
{ (void)h; (void)rt; (void)rq; (void)v; (void)i; (void)d; (void)l; (void)t; return IMGV_STUB_ERR; }
static inline int libusb_interrupt_transfer(libusb_device_handle *h, unsigned char e, unsigned char *d, int l, int *x, unsigned int t)
{ (void)h; (void)e; (void)d; (void)l; if (x) *x = 0; (void)t; return IMGV_STUB_ERR; }
#endif
