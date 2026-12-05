#!/usr/bin/env python3
"""Generate kws/kws_weights.c/.h and kws/kws_tables.c from the ML hand-off.

Usage:  python3 gen_model.py <ml_handoff dir> <kws output dir>

Re-run this whenever the ML side delivers a new kws_int8.tflite / norm.json /
mel_filterbank_513x40.csv.  It asserts that the graph still has the DS-CNN shape
kws_net.c implements (CONV -> 4x[DW+PW] -> MEAN -> FC -> SOFTMAX).
"""
import sys, json, math, os
import numpy as np
from ai_edge_litert.interpreter import Interpreter
import tflite

src, dst = sys.argv[1], sys.argv[2]
model_path = os.path.join(src, "kws_int8.tflite")

# ----------------------------------------------------------------- graph walk
buf = open(model_path, "rb").read()
m = tflite.Model.GetRootAsModel(buf, 0)
g = m.Subgraphs(0)
it = Interpreter(model_path=model_path)
it.allocate_tensors()
tdet = {d["index"]: d for d in it.get_tensor_details()}

def tensor(i):
    return it.get_tensor(i)

def qp(i):
    q = tdet[i]["quantization_parameters"]
    return np.array(q["scales"], dtype=np.float64), np.array(q["zero_points"])

ops = []
for i in range(g.OperatorsLength()):
    op = g.Operators(i)
    name = tflite.opcode2name(m.OperatorCodes(op.OpcodeIndex()).BuiltinCode())
    ins = [op.Inputs(j) for j in range(op.InputsLength())]
    outs = [op.Outputs(j) for j in range(op.OutputsLength())]
    o = op.BuiltinOptions()
    opt = {}
    if name == "CONV_2D":
        x = tflite.Conv2DOptions(); x.Init(o.Bytes, o.Pos)
        opt = dict(pad=x.Padding(), sh=x.StrideH(), sw=x.StrideW(), act=x.FusedActivationFunction())
    elif name == "DEPTHWISE_CONV_2D":
        x = tflite.DepthwiseConv2DOptions(); x.Init(o.Bytes, o.Pos)
        opt = dict(pad=x.Padding(), sh=x.StrideH(), sw=x.StrideW(), act=x.FusedActivationFunction(),
                   mult=x.DepthMultiplier())
    elif name == "FULLY_CONNECTED":
        x = tflite.FullyConnectedOptions(); x.Init(o.Bytes, o.Pos)
        opt = dict(act=x.FusedActivationFunction())
    ops.append((name, ins, outs, opt))

expect = ["CONV_2D"] + ["DEPTHWISE_CONV_2D", "CONV_2D"] * 4 + ["MEAN", "FULLY_CONNECTED", "SOFTMAX"]
assert [o[0] for o in ops] == expect, [o[0] for o in ops]

def quantize_multiplier(real):
    """TFLite QuantizeMultiplier (double -> Q31 multiplier + shift)."""
    if real == 0.0:
        return 0, 0
    q, shift = math.frexp(real)
    q_fixed = int(round(q * (1 << 31)))
    if q_fixed == (1 << 31):
        q_fixed //= 2
        shift += 1
    if shift < -31:
        shift, q_fixed = 0, 0
    return q_fixed, shift

def act_range(act, out_scale, out_zp):
    assert act in (0, 1), "only NONE / RELU supported"
    lo = -128
    if act == 1:
        lo = max(lo, out_zp + int(round(0.0 / out_scale)))
    return lo, 127

out_c, out_h, host_ext = [], [], []
def arr(ctype, name, data, per_line=16):
    data = np.asarray(data).ravel()
    s = [f"const {ctype} {name}[{data.size}] = {{"]
    for k in range(0, data.size, per_line):
        s.append("  " + ", ".join(str(int(v)) for v in data[k:k + per_line]) + ",")
    s.append("};")
    out_c.append("\n".join(s))
    out_h.append(f"extern const {ctype} {name}[{data.size}];")
    host_ext.append(f"extern const {ctype} {name}[{data.size}];")

def define(name, val):
    out_h.append(f"#define {name:<28} ({val})")

layers_info = []
for li, (name, ins, outs, opt) in enumerate(ops):
    if name in ("CONV_2D", "DEPTHWISE_CONV_2D", "FULLY_CONNECTED"):
        x_i, w_i, b_i = ins
        y_i = outs[0]
        xs, xz = qp(x_i); ws, wz = qp(w_i); ys, yz = qp(y_i)
        assert np.all(wz == 0)
        w = tensor(w_i); b = tensor(b_i)
        nch = b.shape[0]
        if ws.size == 1:
            ws = np.repeat(ws, nch)
        mult, shift = zip(*[quantize_multiplier(xs[0] * ws[c] / ys[0]) for c in range(nch)])
        lo, hi = act_range(opt["act"], ys[0], int(yz[0]))
        tag = {"CONV_2D": "conv", "DEPTHWISE_CONV_2D": "dw", "FULLY_CONNECTED": "fc"}[name] + str(li)
        arr("int8_t", f"k_{tag}_w", w.astype(np.int8))
        arr("int32_t", f"k_{tag}_b", b.astype(np.int32), 8)
        arr("int32_t", f"k_{tag}_mult", np.array(mult, dtype=np.int64), 8)
        arr("int8_t", f"k_{tag}_shift", np.array(shift))
        define(f"K_{tag.upper()}_IN_ZP", int(xz[0]))
        define(f"K_{tag.upper()}_OUT_ZP", int(yz[0]))
        define(f"K_{tag.upper()}_ACT_MIN", lo)
        define(f"K_{tag.upper()}_ACT_MAX", hi)
        layers_info.append((tag, name, w.shape, opt))
    elif name == "MEAN":
        x_i, y_i = ins[0], outs[0]
        xs, xz = qp(x_i); ys, yz = qp(y_i)
        mult, shift = quantize_multiplier(xs[0] / ys[0])
        define("K_MEAN_IN_ZP", int(xz[0])); define("K_MEAN_OUT_ZP", int(yz[0]))
        define("K_MEAN_MULT", f"{mult}L"); define("K_MEAN_SHIFT", shift)
    elif name == "SOFTMAX":
        xs, xz = qp(ins[0]); ys, yz = qp(outs[0])
        define("K_LOGIT_SCALE", f"{xs[0]:.9e}f"); define("K_LOGIT_ZP", int(xz[0]))
        define("K_PROB_SCALE", f"{ys[0]:.9e}f"); define("K_PROB_ZP", int(yz[0]))

# sanity on the layer geometry kws_net.c hard-codes
assert layers_info[0][2] == (64, 10, 4, 1) and layers_info[0][3]["pad"] == 0 and layers_info[0][3]["sh"] == 2
for k in range(4):
    dw = layers_info[1 + 2 * k]; pw = layers_info[2 + 2 * k]
    assert dw[2] == (1, 3, 3, 64) and dw[3]["pad"] == 0 and dw[3]["sh"] == 1 and dw[3]["mult"] == 1
    assert pw[2] == (64, 1, 1, 64) and pw[3]["sh"] == 1
assert layers_info[-1][2] == (12, 64)

hdr = ["/* kws_weights.h - GENERATED by tools/gen_model.py from kws_int8.tflite. Do not edit. */",
       "#ifndef KWS_WEIGHTS_H", "#define KWS_WEIGHTS_H", "#include <stdint.h>", ""]
hdr += [f"/* layer order: " + ", ".join(t for t, *_ in layers_info) + " */"]
defs = [l for l in out_h if l.startswith("#define")]
hdr += defs + ["", "/* Firmware: the arrays live in the 'Data1_Weights' flash image (see app/blob_map.h).",
               "   Host tests build with -DKWS_HOST_ARRAYS and link kws_weights.c instead. */",
               "#ifdef KWS_HOST_ARRAYS"] + host_ext + ["#else", '#include "blob_map.h"', "#endif", "", "#endif"]
open(os.path.join(dst, "kws_weights.h"), "w").write("\n".join(hdr) + "\n")
open(os.path.join(dst, "kws_weights.c"), "w").write(
    "/* kws_weights.c - GENERATED by tools/gen_model.py from kws_int8.tflite. Do not edit. */\n"
    '#include "kws_weights.h"\n\n' + "\n\n".join(out_c) + "\n")

# ------------------------------------------------------------ feature tables
norm = json.load(open(os.path.join(src, "norm.json")))
fb = np.loadtxt(os.path.join(src, "mel_filterbank_513x40.csv"), delimiter=None if b"," not in open(
    os.path.join(src, "mel_filterbank_513x40.csv"), "rb").read(200) else ",")
assert fb.shape == (513, 40), fb.shape

starts, lens, weights = [], [], []
for b in range(40):
    nz = np.nonzero(fb[:, b])[0]
    s, e = int(nz[0]), int(nz[-1])
    starts.append(s); lens.append(e - s + 1)
    weights.extend(fb[s:e + 1, b].tolist())
offs = np.concatenate([[0], np.cumsum(lens)[:-1]])
max_bin = max(s + l for s, l in zip(starts, lens))

N = 640
hann = 0.5 - 0.5 * np.cos(2 * np.pi * np.arange(N) / N)
dct = np.array([[(2.0 / math.sqrt(2 * 40)) * math.cos(math.pi * k * (2 * n + 1) / (2 * 40))
                 for n in range(40)] for k in range(10)])
tw = np.exp(-2j * np.pi * np.arange(512) / 1024)

def farr(name, data, per_line=8):
    data = np.asarray(data, dtype=np.float64).ravel()
    s = [f"const float {name}[{data.size}] = {{"]
    for k in range(0, data.size, per_line):
        s.append("  " + ", ".join(f"{v:.9e}f" for v in data[k:k + per_line]) + ",")
    s.append("};")
    return "\n".join(s)

def iarr(ctype, name, data, per_line=16):
    data = np.asarray(data).ravel()
    s = [f"const {ctype} {name}[{data.size}] = {{"]
    for k in range(0, data.size, per_line):
        s.append("  " + ", ".join(str(int(v)) for v in data[k:k + per_line]) + ",")
    s.append("};")
    return "\n".join(s)

tc = ["/* kws_tables.c - GENERATED by tools/gen_model.py (norm.json, mel_filterbank_513x40.csv). */",
      '#include "kws_tables.h"', "",
      farr("kws_hann", hann), farr("kws_twiddle_re", tw.real), farr("kws_twiddle_im", tw.imag),
      iarr("uint16_t", "kws_mel_start", starts), iarr("uint16_t", "kws_mel_len", lens),
      iarr("uint16_t", "kws_mel_off", offs), farr("kws_mel_w", weights),
      farr("kws_dct", dct), farr("kws_mean", norm["mean"]),
      farr("kws_inv_std", 1.0 / np.array(norm["std"], dtype=np.float64))]
open(os.path.join(dst, "kws_tables.c"), "w").write("\n\n".join(tc) + "\n")

th = f"""/* kws_tables.h - GENERATED by tools/gen_model.py. Do not edit. */
#ifndef KWS_TABLES_H
#define KWS_TABLES_H
#include <stdint.h>

#define KWS_MEL_WEIGHTS   {len(weights)}
#define KWS_MEL_MAX_BIN   {max_bin}     /* highest FFT bin any mel band uses (+1) */
#define KWS_IN_SCALE      ({norm['input_scale']:.9e}f)
#define KWS_IN_ZP         ({norm['input_zero_point']})

/* Firmware: tables live in the 'Data2_Tables' flash image (app/blob_map.h). */
#ifdef KWS_HOST_ARRAYS
extern const float    kws_hann[640];
extern const float    kws_twiddle_re[512], kws_twiddle_im[512];
extern const uint16_t kws_mel_start[40], kws_mel_len[40], kws_mel_off[40];
extern const float    kws_mel_w[KWS_MEL_WEIGHTS];
extern const float    kws_dct[10 * 40];
extern const float    kws_mean[10], kws_inv_std[10];
#else
#include "blob_map.h"
#endif

#endif
"""
open(os.path.join(dst, "kws_tables.h"), "w").write(th)

labels = [l.strip() for l in open(os.path.join(src, "labels.txt")) if l.strip()]
assert labels == norm["labels"], "labels.txt and norm.json disagree"
print("ok: layers", [t for t, *_ in layers_info], "mel weights", len(weights), "max bin", max_bin)
