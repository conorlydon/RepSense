#include "timing.h"
#include <assert.h>
#include <stdio.h>
// Use a simulated clock to test deadline and reset boundaries without hardware.
int64_t now = 100000;
int main(void) {
  snapshot(true);
  record_read(99999,20,true);
  record_result(99999,40,10000,false,true,true);
  record_read(110000,12,true);
  record_result(110000,30,9999,false,true,true);
  record_read(120000,18,true);
  record_result(120000,31,10000,true,true,false);
  record_read(150000,15,false);
  record_fault(true,true);
  now = 151000;
  Timing r = snapshot(true);
  assert(r.captured==3 && r.processed==2 && r.late==1 && r.rejected==1);
  assert(r.shortest==10000 && r.longest==30000 && r.missed==2 && r.overruns==1);
  assert(r.elapsed==51000 && r.errors==1 && r.outages==1 && r.wake==18);
  assert(r.completion==10000 && r.led==9999 && r.rises==1 && r.falls==1 && r.off==10000);
  record_read(170000,12,true);
  r=snapshot(false);
  assert(r.shortest==0 && r.missed==0 && r.captured==1 && !r.late && !r.errors);
  puts("PASS timing windows, deadline boundary, drops, faults and GPIO transitions");
}
