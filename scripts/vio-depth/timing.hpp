// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
struct PipelineTiming {
  double downsample=0,rectify=0,prefilter=0,match=0,filter=0,cpu=0;
  // Wall intervals include waits. The separate CPU intervals exclude waits
  // and add up to the calling thread's compute time (excluding publication).
  double downsample_cpu=0,rectify_cpu=0,encode_cpu=0,forward_cpu=0,convert_cpu=0;
};
