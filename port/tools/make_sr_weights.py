#!/usr/bin/env python3
"""The weights of the art upscaler (port/gpu/pcui/sr.cpp) out of Real-ESRGAN's release file.

    python3 port/tools/make_sr_weights.py realesr-animevideov3.pth
writes port/assets/sr/animevideov3-x4.f16 (half floats, 1.2 MB).
Source: https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesr-animevideov3.pth
(sha256 b8a8376811077954d82ca3fcf476f1ac3da3e8a68a4f4d71363008000a18b75d; BSD 3-Clause, Xintao Wang).
Needs numpy only: the .pth is a zip with a pickle that names plain float arrays.

File: "XSR1", the number of convolutions, then for each: inputs, outputs, 1 if a PReLU follows (int32 each);
then for each: weights as [ky][kx][input][output], bias[output], PReLU slope[output] (half floats).
"""
import collections
import hashlib
import io
import os
import pickle
import struct
import sys
import zipfile

import numpy as np

SHA = "b8a8376811077954d82ca3fcf476f1ac3da3e8a68a4f4d71363008000a18b75d"


def load(path):
    if hashlib.sha256(open(path, "rb").read()).hexdigest() != SHA:
        sys.exit("not the release file (sha256 differs)")
    z = zipfile.ZipFile(path)

    class Unpickler(pickle.Unpickler):   # only what a state dict of tensors needs: nothing in the file can run code
        def find_class(self, module, name):
            if name == "OrderedDict":
                return collections.OrderedDict
            if name == "_rebuild_tensor_v2":
                return lambda st, off, size, stride, *a: np.frombuffer(st, np.float32, int(np.prod(size)), off * 4).reshape(size)
            if name == "FloatStorage":
                return "f"
            raise pickle.UnpicklingError(f"{module}.{name}")

        def persistent_load(self, pid):
            return z.read("archive/data/" + pid[2])

    d = Unpickler(io.BytesIO(z.read("archive/data.pkl"))).load()
    return d.get("params", d)


p = load(sys.argv[1])
ids = sorted({int(k.split(".")[1]) for k in p})
convs = [i for i in ids if p[f"body.{i}.weight"].ndim == 4]
head, data = [], []
for i in convs:
    w, b = p[f"body.{i}.weight"], p[f"body.{i}.bias"]
    act = p.get(f"body.{i + 1}.weight") if i + 1 in ids and p[f"body.{i + 1}.weight"].ndim == 1 else None
    head.append((w.shape[1], w.shape[0], int(act is not None)))
    data += [w.transpose(2, 3, 1, 0).ravel(), b] + ([act] if act is not None else [])
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "sr", "animevideov3-x4.f16")
os.makedirs(os.path.dirname(out), exist_ok=True)
with open(out, "wb") as f:
    f.write(b"XSR1" + struct.pack("<i", len(convs)) + b"".join(struct.pack("<3i", *h) for h in head))
    f.write(np.concatenate(data).astype(np.float16).tobytes())
print(len(convs), "convolutions,", os.path.getsize(out), "bytes")
