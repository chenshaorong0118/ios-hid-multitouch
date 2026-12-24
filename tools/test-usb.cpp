// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include <stdio.h>
#include "../firmware/ios_usb_hid_multitouch/touch.h"

static TouchEngine e;
static const char *run(const char *s, uint32_t now = 0) {
  char cmd[128];
  strcpy(cmd,s);
  return e.command(cmd,true,now);
}
static int coord(const uint8_t *p) { return p[0] + 256*p[1]; }
static void empty() {
  const uint8_t *p = e.frame();
  for (int i=0; i<REPORT_LEN; ++i) assert(p[i] == 0);
  e.finish(true,0);
  assert(!e.busy());
}
int main() {
  assert(touchMap[7]==1 && touchMap[sizeof(touchMap)-1]==0xc0);
  empty();
  char offline[]="tap 2 3";
  assert(!strcmp(e.command(offline,false,0),"ERR offline"));
  const char *bad[]={"tap 0 0 -1","tap 1","swipe -1 1 2 3","multi 0 1 2",
    "multi 1 2 3 4 5 6 7 8 9 10 11 12","orient 4","pinch 100 500 200 300",
    "rotate 5000 20 50 0 90","tap 10001 0","tap 1 2x","tap 1 2 3001"};
  for (auto s:bad) assert(!strncmp(run(s),"ERR",3) && !e.busy());
  const int xy[][2]={{1200,3400},{6600,1200},{3400,8800},{8800,6600}};
  for (int i=0;i<4;++i) {
    char s[]="orient 0"; s[7]+=i; run(s);
    assert(!strcmp(run("tap 1200 3400",0xfffffff0u),"OK queued"));
    assert(!strcmp(run("orient 0"),"ERR busy"));
    const uint8_t *p=e.frame();
    assert(p[0]==1 && p[30]==1 && coord(p+2)==xy[i][0] && coord(p+4)==xy[i][1]);
    e.finish(true,0xfffffff0u);
    assert(!e.due(28) && e.due(29));
    p=e.frame();
    assert(p[0]==0 && p[30]==1 && coord(p+2)==xy[i][0] && coord(p+4)==xy[i][1]);
    e.finish(true,29);
    empty();
  }
  run("orient 0");
  run("multi 0 0 1 2 3 4 5 6 9999 10000");
  const uint8_t *p=e.frame();
  assert(p[30]==5 && p[25]==4 && coord(p+28)==10000);
  e.finish(true,0);
  run("lift");
  assert(e.due(1));
  p=e.frame();
  for(int i=0;i<5;i++) assert(!p[6*i] && p[6*i+1]==i);
  e.finish(false,1);
  assert(!e.due(40) && e.due(41) && !e.frame()[0]);
  e.finish(true,41); empty();
  const char *moves[]={"swipe 5000 5000 8000 5000 24","pinch 5000 5000 1000 2000 24","rotate 5000 5000 2000 0 90 24"};
  for(int i=0;i<3;i++) {
    run(moves[i]);
    for(int k=0;k<3;k++) {
      p=e.frame(); assert(p[0] && p[30]==(i?2:1));
      if (i) assert(p[6] && p[7]==1);
      e.finish(true,k*12);
    }
    assert(coord(p+2)==(i==0?8000:i==1?3000:5000));
    assert(coord(p+4)==(i==2?3000:5000));
    if (i) assert(coord(p+8)==(i==1?7000:5000) && coord(p+10)==(i==1?5000:7000));
    p=e.frame(); assert(!p[0] && !p[6]); e.finish(true,36); empty();
  }
  run("swipe 0 0 200 200");
  e.frame(); e.finish(false,10);
  assert(e.failedThisGesture && !e.frame()[0]);
  e.reset(); empty();
  run("tap 10 10", 100);
  assert(!e.expire(250) && e.expire(251));
  empty();
  run("swipe 200 200 300 300");
  e.frame(); e.finish(true,0);
  assert(e.expire(200) && !e.frame()[0] && e.frame()[30]==1);
  e.finish(true,200); empty();
  puts("USB touch engine OK");
}
