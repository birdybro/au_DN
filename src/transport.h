/* transport.h — USB-HID transport for Maxwell dongle.
 *
 * Outer HID framing wraps each Race packet with a 2-byte LE length:
 *   TX (output report): [0x06] [race_len LE16] [race_bytes...]   total = 62 bytes
 *   RX (input  report): [0x07] [race_len LE16] [race_bytes...]
 *
 * RX may pack multiple Race packets back-to-back inside the same input report.
 */

#ifndef AU_DN_TRANSPORT_H
#define AU_DN_TRANSPORT_H

#include <stddef.h>
#include <stdint.h>

#define MAXWELL_VID  0x3329
#define MAXWELL_PID  0x4b19

/* HID report IDs (vendor page 0xFF13). */
#define HID_OUT_REPORT_ID  0x06
#define HID_IN_REPORT_ID   0x07
#define HID_REPORT_LEN     62      /* report ID + 61 byte payload */

struct hid_dev {
    int fd;
};

/* Open the Maxwell hidraw node by VID/PID. Returns 0 on success, -errno on failure. */
int hid_open_maxwell(struct hid_dev *dev);
void hid_close(struct hid_dev *dev);

/* Send `race_bytes[..len]` wrapped in an OUT report. Returns 0 on success. */
int hid_send_race(struct hid_dev *dev, const uint8_t *race_bytes, size_t len);

/* Drain stale input reports (best-effort, swallows up to N polls). */
void hid_flush_input(struct hid_dev *dev);

/* Poll input report 0x07 via GET_REPORT (HIDIOCGINPUT).
 * On success: writes the inner race bytes (no outer wrapper) into `out`,
 * returns the byte count. Returns 0 if no fresh data, -errno on hard error.
 * `timeout_ms` retries the poll every ~50ms until that wallclock budget is
 * reached or a non-empty payload arrives. */
int hid_recv_race(struct hid_dev *dev, uint8_t *out, size_t out_cap, int timeout_ms);

#endif /* AU_DN_TRANSPORT_H */
