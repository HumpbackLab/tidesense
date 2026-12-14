#include "tidesense.h"
#include <assert.h>
#include <stdlib.h>

int main(void) {
 /* Measured startup interval with a spurious 1032-line I2C read. */
 unsigned measured = ts_phase_row_ns(19259ULL * 1032 * 24, 24, 50, 910 * 60 / 50);
 assert(measured >= 18195 && measured <= 18205);
 assert((19990000 + measured / 2) / measured == 1098);
 assert(!ts_phase_row_ns(453000000, 24, 50, 1092));
 assert(!ts_phase_row_ns(0, 0, 50, 1092));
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
 unsigned stable = 0;
 assert(!ts_phase_converged(&stable, 350000));
 assert(!ts_phase_converged(&stable, 0));
 assert(!ts_phase_converged(&stable, 350001) && stable == 0);
 for (unsigned i = 0; i < 3; ++i)
  assert(!ts_phase_converged(&stable, -350000));
 assert(ts_phase_converged(&stable, 0));
 return 0;
}
