"""Check that a built proxy DLL exports every name in a reference list.
Usage: python3 check_exports.py <dll> <reference list (one name per line)>"""
import sys, os
import pefile

dll, ref = sys.argv[1], sys.argv[2]
if not os.path.exists(dll):
    print(f"FAIL: {dll} missing"); sys.exit(1)
want = [l.strip() for l in open(ref) if l.strip()]
pe = pefile.PE(dll)
have = {e.name.decode() for e in pe.DIRECTORY_ENTRY_EXPORT.symbols if e.name}
missing = [n for n in want if n not in have]
if missing:
    print(f"FAIL: {len(missing)} missing: {missing[:10]}"); sys.exit(1)
print(f"OK: {len(want)}/{len(want)} exports"); sys.exit(0)
