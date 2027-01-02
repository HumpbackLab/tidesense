# SPDX-License-Identifier: GPL-3.0-or-later
"""Fixed-shape US3Net experiment for rectified TideSense pairs."""
import argparse
import importlib.util
import hashlib
import pickle
import types
from pathlib import Path

import numpy as np
import torch
from torch import nn
from torch.nn import functional as F


def load_checkpoint(upstream):
    source = upstream / 'models/US3Net.py'
    for path, digest in (
        (source, '41f0a26ea9c9d0619046300ec9141d6468e5621c839d3e734ec59590044a4a6f'),
        (upstream / 'US3Net_kitti_training.cpt',
         'f924b66ac4aad26429580a5472f36243b6b0257e44d08c51363e12bfc20a5ad1'),
    ):
        if hashlib.sha256(path.read_bytes()).hexdigest() != digest:
            raise ValueError(f'Unexpected US3Net source or checkpoint: {path}')
    spec = importlib.util.spec_from_file_location('us3net_upstream', source)
    # The published inference code forces tensors onto CUDA. Change only
    # those device assumptions for the independent CPU reference.
    reference = importlib.util.module_from_spec(spec)
    cpu_source = source.read_text().replace('.cuda()', '').replace(
        '#vgrid = grid', 'else:\n            vgrid = grid')
    exec(compile(cpu_source, str(source), 'exec'), vars(reference))
    class CheckpointUnpickler(pickle.Unpickler):
        def find_class(self, module, name):
            if (module, name) not in {
                ('collections', 'OrderedDict'),
                ('torch', 'FloatStorage'),
                ('torch', 'LongStorage'),
                ('torch._utils', '_rebuild_tensor_v2'),
            }:
                raise pickle.UnpicklingError(f'Unexpected checkpoint global {module}.{name}')
            return super().find_class(module, name)

    restricted = types.SimpleNamespace(__name__='us3net_checkpoint', Unpickler=CheckpointUnpickler)
    checkpoint = torch.load(upstream / 'US3Net_kitti_training.cpt',
                            map_location='cpu', pickle_module=restricted)
    state = {key.removeprefix('module.'): val
             for key, val in checkpoint['state_dict'].items()}
    model = reference.US3Net(192)
    model.load_state_dict(state)
    return model.eval()


class ExportModel(nn.Module):
    def __init__(self, original):
        super().__init__()
        self.features = original.feature_extraction
        self.aggregate = original.volume_postprocess

    def forward(self, left, right):
        height, width = left.shape[2:]
        prediction = None
        for scale, (ref, src) in enumerate(zip(self.features(left), self.features(right))):
            _, _, h, w = ref.shape
            if scale == 0:
                costs = [torch.abs(ref - src).sum(1, keepdim=True)]
                for d in range(1, 12):
                    cost = torch.abs(ref[..., d:] - src[..., :-d]).sum(1, keepdim=True)
                    costs.append(F.pad(cost, (d, 0)))
                volume = torch.stack(costs, dim=2)
                values = torch.arange(12).reshape(1, 12, 1, 1)
            else:
                prior = F.interpolate(prediction, (h, w), mode='bilinear',
                                      align_corners=True) * h / height
                x = torch.arange(w).reshape(1, 1, w).expand(5, h, w)
                y = torch.arange(h).reshape(1, h, 1).expand_as(x)
                offsets = torch.arange(-2, 3).reshape(5, 1, 1)
                # Normalize the constant coordinates before the subtraction
                # so subpixel variation is not rounded against large columns.
                normalized_x = (2 * (x + offsets) / (w - 1) - 1
                                - prior.squeeze(1) * (2 / (w - 1)))
                grid = torch.stack((normalized_x,
                                    2 * y / (h - 1) - 1), dim=-1).float()
                warped = F.grid_sample(src.expand(5, -1, -1, -1), grid,
                                       align_corners=True)
                costs = torch.abs(ref - warped).sum(1)
                volume = costs.unsqueeze(0).unsqueeze(0)
                values = torch.arange(-2, 3).reshape(1, 5, 1, 1)
            scores = self.aggregate[scale](volume).squeeze(1)
            disparity = (torch.softmax(scores, 1) * values).sum(1, keepdim=True)
            disparity = F.interpolate(disparity * height / h, (height, width),
                                      mode='bilinear', align_corners=True)
            prediction = disparity if scale == 0 else prediction + disparity
        return prediction


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('upstream', type=Path, help='Trusted US3Net checkout, see README')
    args = parser.parse_args()
    torch.set_num_threads(1)
    original = load_checkpoint(args.upstream)
    model = ExportModel(original).eval()
    # Deterministic, textured plane. No camera capture required to compile.
    rng = np.random.default_rng(21)
    gray = torch.from_numpy(rng.random((1, 1, 200, 320), dtype=np.float32))
    mean = torch.tensor([.485, .456, .406]).view(1, 3, 1, 1)
    std = torch.tensor([.229, .224, .225]).view(1, 3, 1, 1)
    left = F.pad((gray - mean) / std, (0, 0, 8, 0))
    right = F.pad(left[..., 8:], (0, 8))
    with torch.no_grad():
        torch.testing.assert_close(model(left, right), original(left, right)[0],
                                   atol=3e-4, rtol=1e-5)
        np.savez('inputs.npz', left=left.numpy(), right=right.numpy())
        torch.onnx.export(model, (left, right), 'us3net.onnx', opset_version=17,
                          input_names=['left', 'right'], output_names=['disparity'],
                          do_constant_folding=True)


if __name__ == '__main__':
    main()
