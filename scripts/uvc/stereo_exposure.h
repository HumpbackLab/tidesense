#ifndef TS_STEREO_EXPOSURE_H
#define TS_STEREO_EXPOSURE_H

#include <stdbool.h>

void ts_stereo_exposure_setup(unsigned master, bool automatic);
int ts_stereo_exposure_start(void);

#endif
