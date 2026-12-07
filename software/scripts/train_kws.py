#!/usr/bin/env python3
"""
Offline Audio Guardian - keyword model training, int8 quantisation and export.

Trains a small DS-CNN on MFCC features (49 frames x 10 coefficients per 1 s clip),
converts it to a fully int8 TFLite model and writes everything the firmware needs.

Local training from the extracted Google Speech Commands v0.02 archive:
    python train_kws.py --sc_dir ~/ESD/speech_commands --epochs 30
Alternative (Colab / fast internet, downloads via TensorFlow Datasets):
    pip install tensorflow-datasets
    python train_kws.py --epochs 30
Add your own recordings (e.g. the emergency word, or clips from the kit mic):
    python train_kws.py --sc_dir ~/ESD/speech_commands --own_dir own_data --epochs 30
    own_data/<class>/<speaker>_<anything>.wav     (16 kHz, mono, 16-bit WAV)
Check the whole pipeline in about a minute without any download:
    python train_kws.py --smoke --epochs 2

Outputs (in --out, default ./out):
    kws_float.keras, kws_int8.tflite, kws_model_data.cc/.h (C array for TFLM),
    labels.txt, norm.json, mel_filterbank_513x40.npy, FEATURE_SPEC.md,
    golden/ (test clips with expected MFCC and model outputs for firmware checks)
"""
import argparse
import glob
import json
import os
import wave
import numpy as np
import tensorflow as tf

SR = 16000
N = 16000            # 1 s clip
FRAME = 640          # 40 ms
STEP = 320           # 20 ms
FFT = 1024
N_MELS = 40
N_MFCC = 10
FMIN, FMAX = 20.0, 4000.0
FRAMES = 1 + (N - FRAME) // STEP   # 49
SMOKE_LABELS = ["down", "go", "left", "no", "off", "on", "right", "stop", "up", "yes",
                "_silence_", "_unknown_"]
MEL_W = tf.signal.linear_to_mel_weight_matrix(N_MELS, FFT // 2 + 1, SR, FMIN, FMAX)


# ------------------------------------------------------------------ features
def to_float(a):
    return tf.cast(a, tf.float32) / 32768.0


def mfcc(w):
    """w: [B, N] float in [-1, 1]  ->  [B, 49, 10] MFCC (before normalisation)."""
    s = tf.signal.stft(w, FRAME, STEP, FFT, window_fn=tf.signal.hann_window, pad_end=False)
    power = tf.math.square(tf.abs(s))
    logmel = tf.math.log(tf.matmul(power, MEL_W) + 1e-6)
    return tf.signal.mfccs_from_log_mel_spectrograms(logmel)[..., :N_MFCC]


def features_np(audio, mean, std, bs=512):
    out = []
    for i in range(0, len(audio), bs):
        f = mfcc(to_float(tf.constant(audio[i:i + bs])))
        out.append(((f - mean) / std).numpy())
    return np.concatenate(out) if out else np.zeros((0, FRAMES, N_MFCC), np.float32)


# ---------------------------------------------------------------------- data
def pad_trim(a):
    a = a[:N]
    a = tf.pad(a, [[0, N - tf.shape(a)[0]]])
    a.set_shape([N])
    return a


def read_wav_full(path):
    with wave.open(path, "rb") as w:
        if w.getframerate() != SR or w.getnchannels() != 1 or w.getsampwidth() != 2:
            raise SystemExit(f"{path}: must be 16 kHz mono 16-bit. Convert with:\n"
                             f"  ffmpeg -i in.wav -ar 16000 -ac 1 -sample_fmt s16 out.wav")
        return np.frombuffer(w.readframes(w.getnframes()), dtype="<i2")


def read_wav(path):
    x = read_wav_full(path)[:N]
    return np.pad(x, (0, N - len(x)))


def load_own(own_dir, names):
    """own_dir/<class>/<speaker>_*.wav -> splits by speaker (hash). Adds new classes."""
    sets = {"train": ([], []), "val": ([], []), "test": ([], [])}
    for cls in sorted(os.listdir(own_dir)):
        d = os.path.join(own_dir, cls)
        if not os.path.isdir(d):
            continue
        if cls not in names:
            names.append(cls)
        for f in sorted(os.listdir(d)):
            if not f.lower().endswith(".wav"):
                continue
            spk = f.split("_")[0]
            h = sum(ord(c) for c in spk) % 10
            split = "test" if h == 0 else "val" if h == 1 else "train"
            sets[split][0].append(read_wav(os.path.join(d, f)))
            sets[split][1].append(names.index(cls))
    return {k: (np.array(a, np.int16).reshape(-1, N), np.array(b, np.int32))
            for k, (a, b) in sets.items()}


def tfds_split(split, data_dir):
    import tensorflow_datasets as tfds
    ds = tfds.load("speech_commands", split=split, data_dir=data_dir,
                   shuffle_files=(split == "train"))
    return ds.map(lambda ex: (pad_trim(tf.cast(ex["audio"], tf.int16)),
                              tf.cast(ex["label"], tf.int32)),
                  num_parallel_calls=tf.data.AUTOTUNE)


TARGETS = ["yes", "no", "up", "down", "left", "right", "on", "off", "stop", "go"]


def load_sc_dir(root, unknown_ratio, seed=0):
    """Read the extracted Speech Commands v0.02 archive (word folders + validation_list.txt,
    testing_list.txt + _background_noise_). Classes: _silence_, _unknown_ and the 10 command
    words. Splits follow the official lists (the split is by speaker)."""
    rng = np.random.default_rng(seed)

    def lst(name):
        p = os.path.join(root, name)
        return set(open(p).read().split()) if os.path.exists(p) else set()
    val_set, test_set = lst("validation_list.txt"), lst("testing_list.txt")
    if not val_set or not test_set:
        raise SystemExit(f"validation_list.txt / testing_list.txt not found in {root}")
    names = ["_silence_", "_unknown_"] + TARGETS
    items = {"train": [], "val": [], "test": []}
    for wd in sorted(os.listdir(root)):
        d = os.path.join(root, wd)
        if not os.path.isdir(d) or wd.startswith("_"):
            continue
        for f in sorted(os.listdir(d)):
            if f.endswith(".wav"):
                rel = f"{wd}/{f}"
                sp = "test" if rel in test_set else "val" if rel in val_set else "train"
                items[sp].append((os.path.join(d, f), names.index(wd) if wd in TARGETS else 1))

    segs = {"train": [], "val": [], "test": []}      # background noise: 80/10/10 by time
    for p in sorted(glob.glob(os.path.join(root, "_background_noise_", "*.wav"))):
        x = read_wav_full(p)
        a, b = int(0.8 * len(x)), int(0.9 * len(x))
        segs["train"].append(x[:a])
        segs["val"].append(x[a:b])
        segs["test"].append(x[b:])

    def crop(sp):
        if not segs[sp]:
            return (rng.standard_normal(N) * 200).astype(np.int16)
        s = segs[sp][rng.integers(len(segs[sp]))]
        if len(s) <= N:
            return np.pad(s, (0, N - len(s)))
        i = rng.integers(0, len(s) - N)
        return s[i:i + N]

    out = {}
    for sp in ("train", "val", "test"):
        tgt = [it for it in items[sp] if it[1] >= 2]
        unk = [it for it in items[sp] if it[1] == 1]
        per = max(1, len(tgt) // len(TARGETS))        # average clips per command word
        n_unk = min(len(unk), int(unknown_ratio * per))
        chosen = tgt + [unk[i] for i in rng.choice(len(unk), n_unk, replace=False)]
        print(f"Reading {sp}: {len(chosen)} word clips + {per} silence clips ...", flush=True)
        X = [read_wav(p) for p, _ in chosen]
        Y = [l for _, l in chosen]
        for _ in range(per):
            g = rng.uniform(0, 1) * (rng.random() > 0.05)   # some clips are quiet or silent
            X.append((crop(sp).astype(np.float32) * g).astype(np.int16))
            Y.append(0)
        out[sp] = (np.array(X, np.int16), np.array(Y, np.int32))
    noise_bank = np.array([crop("train") for _ in range(300)], np.float32) / 32768.0
    return names, (out["train"], out["val"], out["test"]), noise_bank


def smoke_split(n_per, seed):
    rng = np.random.default_rng(seed)
    t = np.arange(N) / SR
    X, Y = [], []
    for k in range(len(SMOKE_LABELS)):
        for _ in range(n_per):
            a = 0.3 * np.sin(2 * np.pi * (300 + 250 * k) * t) + 0.05 * rng.standard_normal(N)
            X.append((a * 32767).astype(np.int16))
            Y.append(k)
    return tf.data.Dataset.from_tensor_slices((np.array(X), np.array(Y, np.int32)))


def collect(ds):
    a, l = [], []
    for x, y in ds.batch(512):
        a.append(x.numpy())
        l.append(y.numpy())
    return np.concatenate(a), np.concatenate(l)


# -------------------------------------------------------------- augmentation
def make_augment(noise_bank):
    K = noise_bank.shape[0]
    nb = tf.constant(noise_bank)

    def aug(a, l):
        w = to_float(a)
        s = tf.random.uniform([], -1600, 1601, tf.int32)          # +/- 100 ms shift
        w = tf.pad(w, [[1600, 1600]])[1600 + s:1600 + s + N]
        w.set_shape([N])
        n = nb[tf.random.uniform([], 0, K, tf.int32)]
        gain = tf.random.uniform([], 0.0, 1.0) * tf.cast(tf.random.uniform([]) < 0.8, tf.float32)
        w = tf.clip_by_value(w + gain * n, -1.0, 1.0)
        return w, l
    return aug


# --------------------------------------------------------------------- model
def build_model(k):
    L = tf.keras.layers
    inp = tf.keras.Input((FRAMES, N_MFCC, 1))
    x = L.Conv2D(64, (10, 4), strides=(2, 2), padding="same", use_bias=False)(inp)
    x = L.ReLU()(L.BatchNormalization()(x))
    for _ in range(4):
        x = L.DepthwiseConv2D((3, 3), padding="same", use_bias=False)(x)
        x = L.ReLU()(L.BatchNormalization()(x))
        x = L.Conv2D(64, (1, 1), use_bias=False)(x)
        x = L.ReLU()(L.BatchNormalization()(x))
    x = L.Dropout(0.2)(L.GlobalAveragePooling2D()(x))
    return tf.keras.Model(inp, L.Softmax()(L.Dense(k)(x)))


# ------------------------------------------------------------------ evaluate
def report(y, p, names, title):
    k = len(names)
    cm = np.zeros((k, k), int)
    for t, q in zip(y, p):
        cm[t, q] += 1
    print(f"\n== {title}: accuracy {np.mean(y == p) * 100:.2f}% on {len(y)} clips")
    for i, nme in enumerate(names):
        tot = cm[i].sum()
        if tot == 0:
            continue
        cm_row = cm[i].copy()
        cm_row[i] = 0
        worst = names[int(cm_row.argmax())] if cm_row.sum() else "-"
        print(f"  {nme:>12}: recall {cm[i, i] / tot * 100:5.1f}%  "
              f"(false-reject {100 - cm[i, i] / tot * 100:5.1f}%, most confused with {worst})")


def run_tflite(path, X):
    it = tf.lite.Interpreter(model_path=path)
    it.allocate_tensors()
    i, o = it.get_input_details()[0], it.get_output_details()[0]
    s, zp = i["quantization"]
    outs, ins = [], []
    for x in X:
        q = np.clip(np.round(x / s + zp), -128, 127).astype(np.int8)
        it.set_tensor(i["index"], q[None, ..., None])
        it.invoke()
        outs.append(it.get_tensor(o["index"])[0].copy())
        ins.append(q)
    return np.array(ins), np.array(outs), (s, zp), o["quantization"], it


def write_c(prefix, data):
    with open(prefix + ".h", "w") as f:
        f.write("#pragma once\nalignas(16) extern const unsigned char g_kws_model_data[];\n"
                "extern const unsigned int g_kws_model_data_len;\n")
    with open(prefix + ".cc", "w") as f:
        f.write('#include "kws_model_data.h"\nalignas(16) const unsigned char g_kws_model_data[] = {\n')
        for i in range(0, len(data), 12):
            f.write("  " + ", ".join(f"0x{b:02x}" for b in data[i:i + 12]) + ",\n")
        f.write(f"}};\nconst unsigned int g_kws_model_data_len = {len(data)};\n")


def write_wav(path, x):
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(x.astype("<i2").tobytes())


# ---------------------------------------------------------------------- main
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default="out")
    ap.add_argument("--epochs", type=int, default=30)
    ap.add_argument("--batch", type=int, default=128)
    ap.add_argument("--unknown_keep", type=float, default=0.25,
                    help="fraction of the huge '_unknown_' class kept in training")
    ap.add_argument("--own_dir", default=None)
    ap.add_argument("--own_repeat", type=int, default=20,
                    help="how many times your own training clips are repeated per epoch")
    ap.add_argument("--sc_dir", default=None,
                    help="folder with the extracted Speech Commands v0.02 archive (local training)")
    ap.add_argument("--unknown_ratio", type=float, default=1.5,
                    help="(--sc_dir) '_unknown_' clips per split = this x average clips per word")
    ap.add_argument("--data_dir", default=None, help="TFDS data directory")
    ap.add_argument("--smoke", action="store_true", help="tiny synthetic run, no download")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    tf.random.set_seed(0)
    np.random.seed(0)

    # ---- labels and data
    noise_bank, tfds_mode = None, False
    if a.smoke:
        names = list(SMOKE_LABELS)
        tr, va, te = smoke_split(30, 1), smoke_split(6, 2), smoke_split(6, 3)
    elif a.sc_dir:
        names, (tr_np, va_np, te_np), noise_bank = load_sc_dir(
            os.path.expanduser(a.sc_dir), a.unknown_ratio)
        tr, va, te = (tf.data.Dataset.from_tensor_slices(s) for s in (tr_np, va_np, te_np))
    else:
        tfds_mode = True
        import tensorflow_datasets as tfds
        names = list(tfds.builder("speech_commands").info.features["label"].names)
        tr, va, te = (tfds_split(s, a.data_dir) for s in ("train", "validation", "test"))
    sil, unk = names.index("_silence_"), names.index("_unknown_")

    own = load_own(a.own_dir, names) if a.own_dir else None
    K = len(names)
    print("Classes:", names)

    # noise bank from the dataset's own background-noise ("silence") clips
    if noise_bank is None:
        nb = [x.numpy() for x, y in tr.filter(lambda x, y: y == sil).take(300)]
        noise_bank = (np.array(nb, np.float32) / 32768.0) if nb else np.zeros((1, N), np.float32)
    if tfds_mode:
        tr = tr.filter(lambda x, y: tf.logical_or(y != unk,
                                                  tf.random.uniform([]) < a.unknown_keep))
    if own is not None and len(own["train"][1]):
        tr = tr.concatenate(tf.data.Dataset.from_tensor_slices(own["train"]).repeat(a.own_repeat))
    A_va, y_va = collect(va)
    A_te, y_te = collect(te)
    if own is not None:
        A_va = np.concatenate([A_va, own["val"][0]])
        y_va = np.concatenate([y_va, own["val"][1]])
        A_te = np.concatenate([A_te, own["test"][0]])
        y_te = np.concatenate([y_te, own["test"][1]])

    # ---- normalisation statistics (per MFCC coefficient)
    samp = np.concatenate([mfcc(to_float(x)).numpy() for x, _ in tr.take(3000).batch(256)])
    mean = samp.mean(axis=(0, 1)).astype(np.float32)
    std = (samp.std(axis=(0, 1)) + 1e-6).astype(np.float32)

    aug = make_augment(noise_bank)
    train_ds = (tr.shuffle(20000).map(aug, num_parallel_calls=tf.data.AUTOTUNE).batch(a.batch)
                .map(lambda w, l: (((mfcc(w) - mean) / std)[..., None], l),
                     num_parallel_calls=tf.data.AUTOTUNE).prefetch(2))
    X_va = features_np(A_va, mean, std)
    X_te = features_np(A_te, mean, std)

    # ---- train
    model = build_model(K)
    model.compile("adam", "sparse_categorical_crossentropy", metrics=["accuracy"])
    print(f"Parameters: {model.count_params()}")
    cb = [tf.keras.callbacks.ReduceLROnPlateau(factor=0.5, patience=3),
          tf.keras.callbacks.EarlyStopping(patience=8, restore_best_weights=True)]
    model.fit(train_ds, epochs=a.epochs, validation_data=(X_va[..., None], y_va), callbacks=cb)
    model.save(os.path.join(a.out, "kws_float.keras"))
    p_float = model.predict(X_te[..., None], verbose=0).argmax(1)
    report(y_te, p_float, names, "float32 model, test set")

    # ---- int8 quantisation
    def rep():
        for x in X_va[:500]:
            yield [x[None, ..., None].astype(np.float32)]
    conv = tf.lite.TFLiteConverter.from_keras_model(model)
    conv.optimizations = [tf.lite.Optimize.DEFAULT]
    conv.representative_dataset = rep
    conv.target_spec.supported_ops = [tf.lite.OpsSet.TFLITE_BUILTINS_INT8]
    conv.inference_input_type = tf.int8
    conv.inference_output_type = tf.int8
    tfl = conv.convert()
    tpath = os.path.join(a.out, "kws_int8.tflite")
    open(tpath, "wb").write(tfl)
    write_c(os.path.join(a.out, "kws_model_data"), tfl)

    q_in, q_out, in_q, out_q, it = run_tflite(tpath, X_te)
    p_int8 = q_out.argmax(1)
    report(y_te, p_int8, names, "int8 TFLite model, test set")
    print(f"\nModel file size: {len(tfl) / 1024:.1f} KB (this lives in flash)")
    sizes = sorted((int(np.prod(t["shape"])) * np.dtype(t["dtype"]).itemsize
                    for t in it.get_tensor_details() if len(t["shape"]) > 0), reverse=True)
    print(f"Largest activation tensors: {sizes[0] / 1024:.1f} KB, {sizes[1] / 1024:.1f} KB "
          f"(rough arena lower bound ~{(sizes[0] + sizes[1]) / 1024:.0f} KB; "
          f"the firmware measures the real TFLM arena)")

    # ---- files for the firmware teammate
    open(os.path.join(a.out, "labels.txt"), "w").write("\n".join(names) + "\n")
    json.dump({"mean": mean.tolist(), "std": std.tolist(),
               "input_scale": float(in_q[0]), "input_zero_point": int(in_q[1]),
               "output_scale": float(out_q[0]), "output_zero_point": int(out_q[1]),
               "labels": names}, open(os.path.join(a.out, "norm.json"), "w"), indent=1)
    np.save(os.path.join(a.out, "mel_filterbank_513x40.npy"), MEL_W.numpy())
    np.savetxt(os.path.join(a.out, "mel_filterbank_513x40.csv"), MEL_W.numpy(), fmt="%.8g")

    gd = os.path.join(a.out, "golden")
    os.makedirs(gd, exist_ok=True)
    seen, picked = set(), []
    for i, y in enumerate(y_te):
        if y not in seen and len(picked) < 8:
            seen.add(y)
            picked.append(i)
    for j, i in enumerate(picked):
        write_wav(os.path.join(gd, f"clip{j}_{names[y_te[i]]}.wav"), A_te[i])
        raw = mfcc(to_float(tf.constant(A_te[i][None])))[0].numpy()
        json.dump({"label": names[y_te[i]], "mfcc_raw": raw.round(6).tolist(),
                   "model_input_int8": q_in[i].tolist(),
                   "model_output_int8": q_out[i].tolist()},
                  open(os.path.join(gd, f"clip{j}_{names[y_te[i]]}.json"), "w"))

    spec = f"""# Feature and model specification (must match the firmware exactly)

Audio: 16 kHz, mono, 16-bit. Analysis window: 1 s = {N} samples, one inference every ~0.25 s.

Per frame ({FRAMES} frames per second):
1. Frame: {FRAME} samples (40 ms), hop {STEP} samples (20 ms), no padding at the end.
2. Window: Hann (periodic): w[n] = 0.5 - 0.5*cos(2*pi*n/{FRAME}), n = 0..{FRAME - 1}.
3. FFT size {FFT} (zero-padded), power spectrum |X[k]|^2, k = 0..{FFT // 2} ({FFT // 2 + 1} bins).
4. Mel filterbank: {N_MELS} bands, {FMIN:.0f}-{FMAX:.0f} Hz. Use mel_filterbank_513x40.npy / .csv (exact weights).
5. Log: logmel = ln(mel_energy + 1e-6).
6. DCT: mfcc[k] = (2 / sqrt(2*{N_MELS})) * sum_n logmel[n] * cos(pi*k*(2n+1)/(2*{N_MELS})), keep k = 0..{N_MFCC - 1}.
7. Normalise per coefficient: x = (mfcc - mean[k]) / std[k]   (mean/std in norm.json).
8. Quantise: q = clamp(round(x / input_scale) + input_zero_point, -128, 127)  (int8, norm.json).

Model input tensor: int8 [1, {FRAMES}, {N_MFCC}, 1] (time-major: frame 0 first).
Model output: int8 softmax probabilities, p = (q - output_zero_point) * output_scale.
Labels (output order): {", ".join(names)}

Check each stage against the files in golden/ (clip*.json has mfcc_raw, model_input_int8, model_output_int8).
"""
    open(os.path.join(a.out, "FEATURE_SPEC.md"), "w").write(spec)
    print(f"\nDone. Files are in {a.out}/. Send the firmware teammate: kws_model_data.cc/.h, "
          f"norm.json, labels.txt, mel_filterbank_513x40.csv, FEATURE_SPEC.md, golden/")


if __name__ == "__main__":
    main()