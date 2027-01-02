// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace cvi {
namespace runtime {
class Neuron;
// Worker-thread status. A ping alone does not prove offload.
bool offloadActive() noexcept;
bool imageOffloadActive() noexcept;
bool tensorDmaActive() noexcept;
// Call on the inference thread when the module stops, before restarting it.
void releaseOffload() noexcept;
// A null grid denotes an align_corners resize. False asks the original
// cviruntime implementation to compute this tensor on the host.
bool offload_bilinear(Neuron& input, Neuron& output, Neuron* grid);
}
}
