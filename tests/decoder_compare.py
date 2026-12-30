"""Compare WSPR decoders on identical synthetic bands.

    python tests/decoder_compare.py [slots] [snr_lo] [snr_hi]

Every slot holds eight stations in white noise. Each decoder has its own
data directory, primed with one strong slot carrying the same stations, because
the weak-signal (OSD) stage only accepts callsigns the hash table already holds.
Counts true decodes and false ones (messages nobody sent).
"""
import concurrent.futures as cf, os, shutil, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
B = os.path.join(ROOT, "build")
OUT = os.path.join(B, "compare")
OURS = os.path.join(B, "wsprd.exe")
REF = r"C:\WSJT\wsjtx\bin\wsprd.exe"
MSGS = ["VK2ABC QF56 23", "VK5XYZ PF95 37", "ZL1AAA RF73 30", "VK7JJJ QE37 20",
        "JA1QQQ PM95 27", "W6ZZZ CM87 37", "VK4CCC QG62 10", "G4DDD IO91 33"]
DEC = {
    "ours fast":    (OURS, ["-qB"]),
    "wsjtx fast":   (REF, ["-qB"]),
    "ours normal":  (OURS, ["-C", "500", "-o", "4"]),
    "ours deep":    (OURS, ["-C", "500", "-o", "4", "-d"]),
    "wsjtx normal": (REF, ["-C", "500", "-o", "4"]),
    "wsjtx deep":   (REF, ["-C", "500", "-o", "4", "-d"]),
}

def gen(path, seed, lo, hi):
    subprocess.run([os.path.join(B, "wsprband.exe"), path, str(seed), str(lo), str(hi)] + MSGS,
                   check=True, stdout=subprocess.DEVNULL)

def decode(exe, opts, wav, d):
    r = subprocess.run([exe, "-a", d, "-f", "7.0386"] + opts + [wav], cwd=d,
                       capture_output=True, text=True)
    if r.returncode or "<DecodeFinished>" not in r.stdout:
        raise RuntimeError(f"{exe} failed: {r.returncode} {r.stdout[-300:]} {r.stderr[-300:]}")
    return {" ".join(l.split()[5:]) for l in r.stdout.splitlines() if l[:1].isdigit()}

def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 24
    lo, hi = (float(sys.argv[2]), float(sys.argv[3])) if len(sys.argv) > 3 else (-33, -24)
    work = os.path.join(OUT, "run")
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    prime = os.path.join(work, "260101_0000.wav")
    gen(prime, 1, -5, 0)
    wavs = [os.path.join(work, f"260101_{i // 30:02d}{i % 30 * 2:02d}.wav") for i in range(1, n + 1)]
    with cf.ThreadPoolExecutor(12) as ex:
        list(ex.map(lambda t: gen(t[1], 100 + t[0], lo, hi), enumerate(wavs)))

        def one(job):
            name, i = job
            exe, opts = DEC[name]
            d = os.path.join(work, name.replace(" ", "_") + f"_{i}")
            os.makedirs(d)
            decode(exe, opts, prime, d)
            t = time.time()
            return name, i, decode(exe, opts, wavs[i], d), time.time() - t
        res = list(ex.map(one, [(k, i) for k in DEC for i in range(n)]))
    sent = set(MSGS)
    got = {k: {} for k in DEC}
    print(f"{n} slots, {8 * n} signals, {lo:g}..{hi:g} dB")
    print(f"{'decoder':14}{'true':>6}{'false':>7}{'mean s':>8}{'max s':>7}")
    for k in DEC:
        rs = [r for r in res if r[0] == k]
        for r in rs: got[k][r[1]] = r[2]
        print(f"{k:14}{sum(len(r[2] & sent) for r in rs):6}{sum(len(r[2] - sent) for r in rs):7}"
              f"{sum(r[3] for r in rs) / n:8.1f}{max(r[3] for r in rs):7.1f}")
    for m in ("fast", "normal", "deep"):
        same = sum(got[f"ours {m}"][i] == got[f"wsjtx {m}"][i] for i in range(n))
        print(f"{m}: identical decode lists in {same}/{n} slots")

main()
