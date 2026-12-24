// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
static constexpr int MAX_CONTACTS = 5;
#define HID_TOUCH_FINGER_SLOT_DESC \
  0x05, 0x0D,       /* Usage Page (Digitizer) */ \
  0x09, 0x22,       /* Usage (Finger) */ \
  0xA1, 0x02,       /* Collection (Logical) */ \
  0x09, 0x42,       /*   Usage (Tip Switch) */ \
  0x15, 0x00,       /*   Logical Minimum (0) */ \
  0x25, 0x01,       /*   Logical Maximum (1) */ \
  0x75, 0x01,       /*   Report Size (1) */ \
  0x95, 0x01,       /*   Report Count (1) */ \
  0x81, 0x02,       /*   Input (Data, Var, Abs) */ \
  0x75, 0x07,       /*   Report Size (7) */ \
  0x95, 0x01,       /*   Report Count (1) */ \
  0x81, 0x03,       /*   Input (Const) - padding */ \
  0x09, 0x51,       /*   Usage (Contact Identifier) */ \
  0x75, 0x08,       /*   Report Size (8) */ \
  0x95, 0x01,       /*   Report Count (1) */ \
  0x15, 0x00,       /*   Logical Minimum (0) */ \
  0x26, 0xFF, 0x00, /*   Logical Maximum (255) */ \
  0x81, 0x02,       /*   Input (Data, Var, Abs) */ \
  0x05, 0x01,       /*   Usage Page (Generic Desktop) */ \
  0x09, 0x30,       /*   Usage (X) */ \
  0x15, 0x00,       /*   Logical Minimum (0) */ \
  0x26, 0x10, 0x27, /*   Logical Maximum (10000) */ \
  0x75, 0x10,       /*   Report Size (16) */ \
  0x95, 0x01,       /*   Report Count (1) */ \
  0x81, 0x02,       /*   Input (Data, Var, Abs) */ \
  0x09, 0x31,       /*   Usage (Y) */ \
  0x81, 0x02,       /*   Input (Data, Var, Abs) */ \
  0xC0              /* End Collection */

static const uint8_t touchMap[] = {
  // Report ID 1: 5-Contact Multi-Touch Digitizer
  0x05, 0x0D,               // Usage Page (Digitizer)
  0x09, 0x04,               // Usage (Touch Screen)
  0xA1, 0x01,               // Collection (Application)
  0x85, 0x01,               //   Report ID (1)
  HID_TOUCH_FINGER_SLOT_DESC,
  HID_TOUCH_FINGER_SLOT_DESC,
  HID_TOUCH_FINGER_SLOT_DESC,
  HID_TOUCH_FINGER_SLOT_DESC,
  HID_TOUCH_FINGER_SLOT_DESC,
  0x05, 0x0D,               //   Usage Page (Digitizer)
  0x09, 0x54,               //   Usage (Contact Count)
  0x15, 0x00,               //   Logical Minimum (0)
  0x25, MAX_CONTACTS,       //   Logical Maximum (5)
  0x75, 0x08,               //   Report Size (8)
  0x95, 0x01,               //   Report Count (1)
  0x81, 0x02,               //   Input (Data, Var, Abs)
  0xC0,                     // End Collection
};

// Report ID 1 is prepended by USBHID::SendReport.
static constexpr int REPORT_LEN = 6 * MAX_CONTACTS + 1;
static_assert(REPORT_LEN + 1 == 32, "unexpected USB packet size");

class TouchEngine {
  enum Phase { Idle, Press, Release, Empty } phase = Empty;
  enum Kind { Points, Swipe, Pinch, Rotate } kind = Points;
  uint8_t packet[REPORT_LEN] = {};
  int args[11] = {};
  int count = 0, step = 0, steps = 0;
  unsigned interval = 0;
  uint32_t next = 0;
  bool scheduled = false;

  void point(int i, int x, int y) {
    int hx = x, hy = y;
    if (orientation == 1) { hx = 10000-y; hy = x; }
    if (orientation == 2) { hx = y; hy = 10000-x; }
    if (orientation == 3) { hx = 10000-x; hy = 10000-y; }
    uint8_t *p = packet + 6*i;
    p[0] = 1; p[1] = i;
    p[2] = hx & 255; p[3] = hx >> 8;
    p[4] = hy & 255; p[5] = hy >> 8;
  }

 public:
  int orientation = 0;
  uint32_t sent = 0, failed = 0;
  bool failedThisGesture = false;
  bool busy() const { return phase != Idle; }
  bool due(uint32_t now) const {
    return busy() && (!scheduled || int32_t(now-next) >= 0);
  }
  bool expire(uint32_t now) {
    if (phase != Press || int32_t(now-next) <= 150) return false;
    ++failed;
    failedThisGesture = true;
    phase = packet[REPORT_LEN-1] ? Release : Empty;
    scheduled = false;
    return true;
  }
  void reset() {
    phase = Empty;
    scheduled = false;
    failedThisGesture = false;
    memset(packet, 0, sizeof(packet));
  }

  const char *command(char *line, bool online, uint32_t now) {
    if (!online) return "ERR offline";
    if (!strcmp(line,"lift")) {
      phase = packet[REPORT_LEN-1] ? Release : Empty;
      scheduled = false;
      return "OK lifting";
    }
    if (busy()) return "ERR busy";
    char *save = nullptr;
    char *op = strtok_r(line, " ", &save);
    if (!op) return "ERR command";
    int n = 0;
    for (char *s = strtok_r(nullptr, " ", &save); s; s = strtok_r(nullptr, " ", &save)) {
      char *end;
      long val = strtol(s, &end, 10);
      if (n >= 11 || *end || val < -10000 || val > 10000) return "ERR args";
      args[n++] = int(val);
    }
    if (!strcmp(op,"orient") && n == 1 && args[0] >= 0 && args[0] <= 3) {
      orientation = args[0];
      return "OK orient";
    }
    kind = Points;
    int ms = 45;
    count = 1;
    if (!strcmp(op,"tap") && (n == 2 || n == 3)) {
      if (n == 3) ms = args[2];
    } else if (!strcmp(op,"multi") && n >= 2 && n % 2 == 0) {
      count = n/2;
    } else if (!strcmp(op,"swipe") && (n == 4 || n == 5)) {
      kind = Swipe;
      ms = n == 5 ? args[4] : 260;
    } else if (!strcmp(op,"pinch") && (n == 4 || n == 5)) {
      kind = Pinch; count = 2;
      ms = n == 5 ? args[4] : 360;
    } else if (!strcmp(op,"rotate") && (n == 5 || n == 6)) {
      kind = Rotate; count = 2;
      ms = n == 6 ? args[5] : 420;
    } else return "ERR command";
    if (ms < 16 || ms > 3000) return "ERR duration";
    for (int i=0; i<(kind == Rotate ? 3 : n); ++i)
      if (args[i] < 0) return "ERR range";
    if (kind == Pinch || kind == Rotate) {
      int r = kind == Pinch && args[3] > args[2] ? args[3] : args[2];
      if (!args[2] || (kind == Pinch && !args[3]) ||
          args[0] < r || args[0]+r > 10000 ||
          (kind == Rotate && (args[1] < r || args[1]+r > 10000))) return "ERR radius";
    }
    step = 0;
    steps = kind == Points ? 0 : ms/12;
    interval = steps ? ms/steps : ms;
    next = now;
    scheduled = true;
    failedThisGesture = false;
    phase = Press;
    return "OK queued";
  }

  const uint8_t *frame() {
    if (phase == Release) {
      for (int i=0; i<MAX_CONTACTS; ++i) packet[6*i] = 0;
    } else if (phase == Press) {
      float t = steps ? float(step)/steps : 0;
      packet[REPORT_LEN-1] = count;
      int x = args[0], y = args[1];
      if (kind == Points) {
        for (int i=0; i<count; ++i) point(i, args[2*i], args[2*i+1]);
      } else if (kind == Swipe) {
        point(0, x+lroundf((args[2]-x)*t), y+lroundf((args[3]-y)*t));
      } else {
        int dx = args[2], dy = 0;
        if (kind == Pinch) dx += lroundf((args[3]-dx)*t);
        else {
          float rad = (args[3]+(args[4]-args[3])*t)*0.01745329252f;
          dx = lroundf(args[2]*cosf(rad));
          dy = lroundf(args[2]*sinf(rad));
        }
        point(0,x-dx,y-dy);
        point(1,x+dx,y+dy);
      }
    } else memset(packet,0,sizeof(packet));
    return packet;
  }

  // Abort on transfer failure. Retry only releases, never a failed press.
  bool finish(bool ok, uint32_t now) {
    scheduled = true;
    next = now + 12;
    if (!ok) {
      ++failed;
      failedThisGesture = true;
      if (phase == Press) phase = Release;
      next = now + 40;
    } else {
      ++sent;
      if (phase == Press) {
        if (step++ >= steps) phase = Release;
        next = now + interval;
      } else if (phase == Release) phase = Empty;
      else phase = Idle;
    }
    return !busy() && !failedThisGesture;
  }
};
