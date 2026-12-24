// SPDX-License-Identifier: GPL-3.0-or-later
// ESP32-S3 native USB -> phone. UART0 -> separate serial adapter.
#include <Arduino.h>
#include <USB.h>
#include <USBHID.h>
#include <tusb.h>
#include "touch.h"

#if ARDUINO_USB_MODE || ARDUINO_USB_CDC_ON_BOOT
#error "Select USB-OTG (TinyUSB) and disable USB CDC On Boot. Commands use UART0."
#endif

USBHID hid;
class TouchDevice : public USBHIDDevice {
 public:
  uint16_t _onGetDescriptor(uint8_t *buffer) override {
    memcpy(buffer, touchMap, sizeof(touchMap));
    return sizeof(touchMap);
  }
} device;

static TouchEngine engine;
static bool configured;
static bool online;
static char line[128];
static size_t used;
static bool discard;

void setup() {
  Serial0.begin(115200);
  configured = USBHID::addDevice(&device, sizeof(touchMap));
  if (!configured) {
    Serial0.println("ERR descriptor");
    return;
  }
  hid.begin();
  USB.productName("iHIDCore USB Touch");
  configured = USB.begin();
  if (!configured) Serial0.println("ERR USB");
}

void loop() {
  const bool ready = configured && tud_mounted() && !tud_suspended();
  if (ready != online) {
    online = ready;
    engine.reset();
    used = 0;
    discard = false;
    for (int n = Serial0.available(); n > 0; --n) Serial0.read();
    Serial0.println(online ? "USB mounted" : "USB unavailable");
  }
  for (int i = 0; i < 128 && Serial0.available(); ++i) {
    int c = Serial0.read();
    if (c == '\r' || c == '\n') {
      if (discard) Serial0.println("ERR line");
      else if (used) {
        line[used] = 0;
        if (!strcmp(line, "s"))
          Serial0.printf("usb=%d busy=%d orient=%d sent=%lu fail=%lu\n", online,
            engine.busy(), engine.orientation, (unsigned long)engine.sent, (unsigned long)engine.failed);
        else Serial0.println(engine.command(line, online, millis()));
      }
      used = 0;
      discard = false;
    } else if (c < 32 || c > 126 || used >= sizeof(line)-1) discard = true;
    else if (!discard) line[used++] = char(c);
  }
  if (online && engine.expire(millis())) Serial0.println("ERR stale; releasing");
  if (online && engine.due(millis()) && hid.ready()) {
    const uint8_t *data = engine.frame();
    const bool ok = hid.SendReport(1, data, REPORT_LEN, 40);
    if (!ok && !engine.failedThisGesture) Serial0.println("ERR send; releasing");
    if (engine.finish(ok, millis())) Serial0.println("OK released");
  }
  delay(1);
}
