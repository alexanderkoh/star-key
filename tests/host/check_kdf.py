"""Runs test_kdf and recomputes every line with Python's hashlib (the
oracle): HMAC-SHA-512, PBKDF2-HMAC-SHA-512, keyed BLAKE2s-256, scrypt."""
import hashlib
import hmac
import subprocess
import sys

lines = subprocess.run([sys.argv[1]], capture_output=True, text=True, check=True).stdout.splitlines()
counts, bad = {}, []
for line in lines:
    f = line.split(" ")
    kind, args = f[0], f[1:]
    if kind == "hmac":
        want = hmac.new(bytes.fromhex(args[0]), bytes.fromhex(args[1]), hashlib.sha512).hexdigest()
        got = args[2]
    elif kind == "blake2s":
        want = hashlib.blake2s(bytes.fromhex(args[1]), key=bytes.fromhex(args[0]), digest_size=32).hexdigest()
        got = args[2]
    elif kind == "pbkdf2":
        want = hashlib.pbkdf2_hmac("sha512", bytes.fromhex(args[0]), bytes.fromhex(args[1]), int(args[2]), 64).hex()
        got = args[3]
    elif kind == "scrypt":
        want = hashlib.scrypt(bytes.fromhex(args[0]), salt=bytes.fromhex(args[1]), n=int(args[2]), r=1, p=1, dklen=32).hex()
        got = args[3]
    else:
        continue
    counts[kind] = counts.get(kind, 0) + 1
    if got != want:
        bad.append(line[:80])
if bad or not counts:
    print("KDF CANDIDATES WRONG:", *bad, sep="\n  ")
    sys.exit(1)
print("KDF candidates against hashlib: " + ", ".join(f"{k} {n}" for k, n in counts.items()) + ", all equal")
