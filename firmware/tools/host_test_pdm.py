#!/usr/bin/env python3
# golden wavs -> fake PDM mic -> pdm_filter.c -> mfcc + net, checks the labels survive
# usage: python3 host_test_pdm.py <project dir>
import sys, os, ctypes, subprocess, tempfile, wave, glob
import numpy as np
from scipy.signal import resample_poly

proj = sys.argv[1]
tmp = tempfile.mkdtemp()
so = os.path.join(tmp, "libpdm.so")
srcs = [os.path.join(proj, "audio", f) for f in ("pdm_filter.c", "pdm_tables.c")] + \
       [os.path.join(proj, "kws", f) for f in ("kws_net.c", "kws_features.c", "kws_weights.c", "kws_tables.c")]
subprocess.check_call(["gcc", "-O2", "-shared", "-fPIC", "-std=c99", "-Wall", "-DKWS_HOST_ARRAYS",
                       "-I", os.path.join(proj, "audio"), "-I", os.path.join(proj, "kws"), "-o", so] + srcs + ["-lm"])
L = ctypes.CDLL(so)
P = ctypes.POINTER
L.pdm_filter_init.argtypes = [ctypes.c_float]
labels = [l.strip() for l in open(os.path.join(proj, "ml_handoff", "labels.txt")) if l.strip()]

def sdm2(x):
    i1 = i2 = 0.0; y = 0.0
    out = np.empty(x.size, np.uint8)
    for n in range(x.size):
        i1 += x[n] - y
        i2 += i1 - y
        b = 1 if i2 >= 0 else 0
        y = 1.0 if b else -1.0
        out[n] = b
    return out

def classify(pcm):
    q = np.zeros(490, np.int8); lg = np.zeros(12, np.int8); pr = np.zeros(12, np.float32)
    L.kws_features_clip(pcm.ctypes.data_as(P(ctypes.c_int16)), None, q.ctypes.data_as(P(ctypes.c_int8)))
    L.kws_net_run(q.ctypes.data_as(P(ctypes.c_int8)), lg.ctypes.data_as(P(ctypes.c_int8)))
    L.kws_softmax(lg.ctypes.data_as(P(ctypes.c_int8)), pr.ctypes.data_as(P(ctypes.c_float)), None)
    return labels[int(np.argmax(pr))], float(pr.max())

ok = True
pre = 2000
for f in sorted(glob.glob(os.path.join(proj, "ml_handoff", "golden", "*.wav"))):
    with wave.open(f) as w:
        x = np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(np.float64) / 32768
    xp = np.concatenate([np.zeros(pre), x])
    up = resample_poly(xp, 64, 1)
    bits = sdm2(np.clip(up, -0.9, 0.9))
    words = np.packbits(bits).view(">u2").astype(np.uint16)
    words = words[: (words.size // 4) * 4]
    pcm = np.zeros(words.size // 4, np.int16)
    L.pdm_filter_init(1.0)
    L.pdm_filter_process(words.ctypes.data_as(P(ctypes.c_uint16)), ctypes.c_uint32(words.size),
                         pcm.ctypes.data_as(P(ctypes.c_int16)))
    ref = (x * 32767).astype(np.float64)
    best = max(range(0, 200), key=lambda d: np.dot(pcm[pre + d: pre + d + 16000 - 200].astype(float), ref[:16000 - 200]))
    y = pcm[pre + best: pre + best + 16000]
    y = np.pad(y, (0, 16000 - y.size))
    from scipy.signal import firwin, lfilter
    lp = firwin(255, 4000, fs=16000)
    yb, rb = lfilter(lp, 1, y.astype(float)), lfilter(lp, 1, ref)
    yu, ru = resample_poly(yb, 16, 1), resample_poly(rb, 16, 1)
    seg = slice(300 * 16, 15800 * 16)
    fd = max(range(-16, 17), key=lambda d: np.dot(np.roll(yu, -d)[seg], ru[seg]))
    err = np.roll(yu, -fd)[seg] - ru[seg]
    snr = 10 * np.log10(np.sum(ru[seg] ** 2) / np.sum(err ** 2))
    lab, p = classify(np.ascontiguousarray(y, np.int16))
    want = os.path.basename(f).split("_")[1].split(".")[0]
    print(f"{os.path.basename(f):16s} delay={best:3d} SNR(<4k)={snr:5.1f} dB  pred={lab:6s} p={p:.3f}  want={want}")
    ok &= lab == want and snr > 20
print("PASS" if ok else "FAIL")
sys.exit(0 if ok else 1)
