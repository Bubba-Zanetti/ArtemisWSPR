/* ArtemisWSPR: no-op hidapi stub.
 *
 * aethercore's USB-HID encoder support (Stream Deck / RC-28 / PowerMate) links
 * hidapi.lib, which the Artemis build normally fetches+builds via
 * scripts/setup/setup-hidapi.ps1 (a GitHub download). The ArtemisWSPR headless
 * receiver never touches an HID controller, so rather than pull that down we
 * satisfy the linker with this stub: every referenced hidapi entry point
 * reports "no device". HID simply does nothing; nothing else is affected.
 *
 * Built into <Artemis>/third_party/hidapi/lib/hidapi.lib by build-engine.cmd
 * when that file is absent. Delete that .lib (and re-run setup-hidapi.ps1) to
 * restore real HID support in the Artemis tree.
 */
#include <hidapi/hidapi.h>
#include <stddef.h>

int  HID_API_EXPORT HID_API_CALL hid_init(void) { return 0; }
int  HID_API_EXPORT HID_API_CALL hid_exit(void) { return 0; }

struct hid_device_info HID_API_EXPORT * HID_API_CALL
hid_enumerate(unsigned short vendor_id, unsigned short product_id)
{ (void)vendor_id; (void)product_id; return NULL; }

void HID_API_EXPORT HID_API_CALL
hid_free_enumeration(struct hid_device_info *devs) { (void)devs; }

HID_API_EXPORT hid_device * HID_API_CALL
hid_open(unsigned short vendor_id, unsigned short product_id, const wchar_t *serial_number)
{ (void)vendor_id; (void)product_id; (void)serial_number; return NULL; }

int HID_API_EXPORT HID_API_CALL
hid_write(hid_device *dev, const unsigned char *data, size_t length)
{ (void)dev; (void)data; (void)length; return -1; }

int HID_API_EXPORT HID_API_CALL
hid_read(hid_device *dev, unsigned char *data, size_t length)
{ (void)dev; (void)data; (void)length; return -1; }

int HID_API_EXPORT HID_API_CALL
hid_set_nonblocking(hid_device *dev, int nonblock)
{ (void)dev; (void)nonblock; return -1; }

void HID_API_EXPORT HID_API_CALL hid_close(hid_device *dev) { (void)dev; }

struct hid_device_info HID_API_EXPORT * HID_API_CALL
hid_get_device_info(hid_device *dev) { (void)dev; return NULL; }

HID_API_EXPORT hid_device * HID_API_CALL
hid_open_path(const char *path) { (void)path; return NULL; }

int HID_API_EXPORT HID_API_CALL
hid_get_product_string(hid_device *dev, wchar_t *string, size_t maxlen)
{ (void)dev; if (string && maxlen) string[0] = 0; return -1; }

int HID_API_EXPORT HID_API_CALL
hid_get_serial_number_string(hid_device *dev, wchar_t *string, size_t maxlen)
{ (void)dev; if (string && maxlen) string[0] = 0; return -1; }

HID_API_EXPORT const wchar_t * HID_API_CALL
hid_error(hid_device *dev) { (void)dev; return NULL; }
