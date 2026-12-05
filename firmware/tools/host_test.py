#!/usr/bin/env python3
"""Host-side check of the firmware C code against the ML hand-off golden vectors.

Builds kws/*.c into a shared library with the host gcc and, for every golden
clip, compares:
  1. raw MFCC            (C float pipeline  vs  golden mfcc_raw)
  2. int8 model input    (C                 vs  golden model_input_int8)
  3. int8 logits         (C net on golden input  vs  TFLite REFERENCE kernels)
  4. int8 softmax output (C                 vs  golden model_output_int8)
Also runs the C net on random inputs vs TFLite reference to prove bit-exactness.

Usage: python3 host_test.py <project dir> [blob]
  default: data from kws_weights.c / kws_tables.c       (-DKWS_HOST_ARRAYS)
  blob   : data read through app/blob_map.h from data/blob*.c, i.e. exactly the
           byte images the Data* targets flash (-DBLOB_HOST)
"""
import sys, os, json, ctypes, subprocess, tempfile, wave
import numpy as np
from ai_edge_litert.interpreter import Interpreter, OpResolverType

proj = sys.argv[1]
kws = os.path.join(proj, "kws")
so = os.path.join(tempfile.mkdtemp(), "libkws.so")
BLOB = len(sys.argv) > 2 and sys.argv[2] == "blob"
if BLOB:
    srcs = [os.path.join(kws, f) for f in ("kws_net.c", "kws_features.c")] + \
           [os.path.join(proj, "data", f) for f in ("blob1_weights.c", "blob2_tables.c", "blob3_clip.c")] + \
           [os.path.join(proj, "app", "blobs.c")]
    flags = ["-DBLOB_HOST"]
else:
    srcs = [os.path.join(kws, f) for f in ("kws_net.c", "kws_features.c", "kws_weights.c", "kws_tables.c")]
    flags = ["-DKWS_HOST_ARRAYS"]
subprocess.check_call(["gcc", "-O2", "-shared", "-fPIC", "-std=c99", "-Wall", "-Wextra",
                       "-ffp-contract=off", *flags, "-I", kws, "-I", os.path.join(proj, "app"),
                       "-o", so] + srcs + ["-lm"])
print("mode:", "blob images (data/blob*.c)" if BLOB else "plain arrays")
lib = ctypes.CDLL(so)
P = ctypes.POINTER
lib.kws_features_clip.argtypes = [P(ctypes.c_int16), P(ctypes.c_float), P(ctypes.c_int8)]
lib.kws_net_run.argtypes = [P(ctypes.c_int8), P(ctypes.c_int8)]
lib.kws_softmax.argtypes = [P(ctypes.c_int8), P(ctypes.c_float), P(ctypes.c_int8)]

def ptr(a, t): return a.ctypes.data_as(P(t))

def c_features(x):
    raw = np.zeros(490, np.float32); q = np.zeros(490, np.int8)
    lib.kws_features_clip(ptr(x, ctypes.c_int16), ptr(raw, ctypes.c_float), ptr(q, ctypes.c_int8))
    return raw.reshape(49, 10), q.reshape(49, 10)

def c_net(q):
    q = np.ascontiguousarray(q, np.int8).ravel()
    lg = np.zeros(12, np.int8); pr = np.zeros(12, np.float32); qo = np.zeros(12, np.int8)
    lib.kws_net_run(ptr(q, ctypes.c_int8), ptr(lg, ctypes.c_int8))
    lib.kws_softmax(ptr(lg, ctypes.c_int8), ptr(pr, ctypes.c_float), ptr(qo, ctypes.c_int8))
    return lg, pr, qo

model = os.path.join(proj, "ml_handoff", "kws_int8.tflite")
ref = Interpreter(model_path=model, experimental_op_resolver_type=OpResolverType.BUILTIN_REF,
                  experimental_preserve_all_tensors=True)
ref.allocate_tensors()
LOGITS_T = 32   # FC output tensor index (see tools/gen_model.py dump)

def ref_net(q):
    ref.set_tensor(ref.get_input_details()[0]["index"], q.reshape(1, 49, 10, 1).astype(np.int8))
    ref.invoke()
    return ref.get_tensor(LOGITS_T).ravel(), ref.get_tensor(ref.get_output_details()[0]["index"]).ravel()

if BLOB:
    lib.blob_ok.argtypes = [ctypes.c_int]
    for i in (1, 2, 3):
        assert lib.blob_ok(i) == 1, f"blob {i} CRC/header check failed"
    print("blob_ok(1..3) = 1")
labels = [l.strip() for l in open(os.path.join(proj, "ml_handoff", "labels.txt")) if l.strip()]

# --- bit-exactness of the network on random inputs
rng = np.random.default_rng(0)
worst = 0
for _ in range(200):
    q = rng.integers(-128, 128, size=(49, 10)).astype(np.int8)
    lg, _, _ = c_net(q); rl, _ = ref_net(q)
    worst = max(worst, int(np.max(np.abs(lg.astype(int) - rl.astype(int)))))
print(f"random inputs x200: max |C logits - TFLite REF logits| = {worst}")
ok = worst == 0

gdir = os.path.join(proj, "ml_handoff", "golden")
for js in sorted(f for f in os.listdir(gdir) if f.endswith(".json")):
    g = json.load(open(os.path.join(gdir, js)))
    with wave.open(os.path.join(gdir, js.replace(".json", ".wav"))) as w:
        assert w.getframerate() == 16000 and w.getnchannels() == 1 and w.getsampwidth() == 2
        x = np.frombuffer(w.readframes(w.getnframes()), np.int16).copy()
    x = np.pad(x, (0, max(0, 16000 - x.size)))[:16000]
    raw, q = c_features(x)
    graw = np.array(g["mfcc_raw"], np.float32)
    gin = np.array(g["model_input_int8"], np.int8).reshape(49, 10)
    gout = np.array(g["model_output_int8"], np.int8).ravel()
    lg_g, _, _ = c_net(gin); rl_g, _ = ref_net(gin)
    lg, pr, qo = c_net(q)
    d_mfcc = np.max(np.abs(raw - graw))
    d_in = np.abs(q.astype(int) - gin.astype(int))
    d_out = np.max(np.abs(qo.astype(int) - gout.astype(int)))
    exact_net = np.array_equal(lg_g, rl_g)
    pred = labels[int(np.argmax(pr))]
    print(f"{js:16s} label={g['label']:5s} pred={pred:5s} p={pr.max():.3f} | "
          f"mfcc max|d|={d_mfcc:.2e}  input: {np.count_nonzero(d_in)}/490 differ (max {d_in.max()})  "
          f"net==REF on golden input: {exact_net}  out max|d|={d_out}")
    ok &= exact_net and pred == g["label"] and d_in.max() <= 1 and d_out <= 1
print("PASS" if ok else "FAIL")
sys.exit(0 if ok else 1)
