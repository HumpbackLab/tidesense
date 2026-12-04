#include "tidesense.h"
#include <assert.h>
#include <stdlib.h>

int main(void) {
 struct ts_phase_plan plan = {1250000000, 10000000, 1500000000};
 assert(ts_phase_error(&plan, plan.anchor_ns) == 0);
 assert(ts_phase_error(&plan, plan.anchor_ns + 6000000) == -4000000);
 assert(ts_phase_error(&plan, plan.anchor_ns - 3000000) == -3000000);
 unsigned line = 18200, nominal = 1099;
 uint64_t t = plan.anchor_ns + 3000000;
 unsigned candidate = nominal;
 for (unsigned i = 0; i < 160; ++i) {
  if (i % 4 == 0) candidate = ts_phase_frame_lines(nominal, line, ts_phase_error(&plan, t));
  assert(candidate >> 8 == nominal >> 8);
  t += candidate * line;
 }
 assert(llabs(ts_phase_error(&plan, t)) < 180000);
 return 0;
}
