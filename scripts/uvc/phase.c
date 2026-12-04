#include "tidesense.h"

#include <inttypes.h>
#include <stdio.h>

int ts_phase_load(const char *path, struct ts_phase_plan *plan, uint64_t max_age_ns, uint64_t now_ns) {
 FILE *stream = fopen(path, "r");
 if (!stream) return -1;
 char extra;
 int fields = fscanf(stream, " TIDE_PHASE_V1 %" SCNu64 " %" SCNu64 " %" SCNu64 " %c",
                     &plan->anchor_ns, &plan->light_period_ns, &plan->observed_until_ns, &extra);
 fclose(stream);
 if (fields != 3 || plan->light_period_ns < 9750000 || plan->light_period_ns > 10250000 ||
     !plan->anchor_ns || plan->anchor_ns > plan->observed_until_ns ||
     plan->observed_until_ns - plan->anchor_ns > 10000000000ULL ||
     plan->observed_until_ns > now_ns || now_ns - plan->observed_until_ns > max_age_ns)
  return -1;
 return 0;
}

int64_t ts_phase_error(const struct ts_phase_plan *plan, uint64_t edge_ns) {
 int64_t period = (int64_t)plan->light_period_ns;
 int64_t error = (int64_t)(edge_ns % plan->light_period_ns) -
                 (int64_t)(plan->anchor_ns % plan->light_period_ns);
 if (error > period / 2) error -= period;
 if (error < -period / 2) error += period;
 return error;
}

unsigned ts_phase_frame_lines(unsigned center_lines, unsigned row_ns, int64_t error_ns) {
 /* Change the next four frame intervals to remove about half the phase error.
  * Limit the trim to 0.4 ms and a single VTS high-byte interval. */
 int64_t adjustment = -error_ns / (8 * row_ns);
 unsigned margin = 400000U / row_ns;
 int64_t lower = center_lines > margin ? center_lines - margin : 1;
 int64_t upper = center_lines + margin;
 unsigned page = center_lines & ~255U;
 if (lower < page) lower = page;
 if (upper > page + 255) upper = page + 255;
 int64_t next = (int64_t)center_lines + adjustment;
 if (next < lower) return (unsigned)lower;
 if (next > upper) return (unsigned)upper;
 return (unsigned)next;
}
