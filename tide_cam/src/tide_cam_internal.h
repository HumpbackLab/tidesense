#ifndef TIDE_CAM_INTERNAL_H
#define TIDE_CAM_INTERNAL_H

#include "tide_cam.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Keep the SDK system and camera reservation alive after capture stops, even
 * on capture failure. The recorder must release its encoder before close. */
int tide_cam_open_retaining_media(const tide_cam_config *config, tide_cam **camera,
                                  char *error, uint32_t error_size);

#ifdef __cplusplus
}
#endif

#endif
