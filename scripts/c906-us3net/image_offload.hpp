// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "shared.h"

namespace cvi { namespace runtime {
// The two packed rectification maps follow physical sensor order. Masks follow
// positive-disparity order (reference first). Constant for a model instance.
struct ImageTables {
  uint64_t id;
  const uint32_t* packed[2];
  const uint8_t* valid[2];
  const us3_entry* lut;
  double scale;
};
// All views are borrowed from the current inference thread's session.
// Write reduced before rectifyImages. Consume rectified before forwarding
// the model: its intermediate tensors reuse the same storage.
us3_buffer* beginImages(const ImageTables& tables);
bool rectifyImages();
bool convertDepth(const float* disparity, uint16_t* depth);
} }
