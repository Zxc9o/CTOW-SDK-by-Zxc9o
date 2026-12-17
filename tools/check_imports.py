"""Load-safety checks for the proxy DLL. Usage: python3 check_imports.py <dll>
1. Static imports only from DLLs every Windows has and that never fail to load (no d3d11/dxgi/d3dcompiler/dwmapi):
   if a static import fails, winmm.dll fails and the GAME WON'T START.
2. The export jump table is statically initialised (no null slot before DllMain runs)."""
import struct, sys
import pefile

ALLOWED = {"kernel32.dll", "user32.dll", "gdi32.dll", "msvcrt.dll", "shell32.dll", "advapi32.dll", "ole32.dll"}
pe = pefile.PE(sys.argv[1])
fail = False
for e in pe.DIRECTORY_ENTRY_IMPORT:
    n = e.dll.decode().lower()
    if n not in ALLOWED:
        print(f"FAIL: static import {n} (load it at runtime instead)"); fail = True

# jump table: first export stub is ff 25 <rel32> -> slot address; check every slot's file bytes are non-zero
OWN = {b"cotwsdk_loader_version"}  # the loader's own exports (real functions, not winmm stubs)
exports = sorted((e.address for e in pe.DIRECTORY_ENTRY_EXPORT.symbols if e.name not in OWN), key=int)
nul = 0
for rva in exports:
    b = pe.get_data(rva, 6)
    if b[:2] != b"\xff\x25":
        print(f"FAIL: export at {rva:#x} is not a jmp [rip+x]"); fail = True; continue
    slot = rva + 6 + struct.unpack("<i", b[2:6])[0]
    data = pe.get_data(slot, 8)
    if len(data) < 8 or struct.unpack("<Q", data)[0] == 0:  # short read = uninitialised (bss)
        nul += 1
if nul:
    print(f"FAIL: {nul} export slots are null until DllMain runs"); fail = True
if fail: sys.exit(1)
print(f"OK: imports {sorted(e.dll.decode() for e in pe.DIRECTORY_ENTRY_IMPORT)}, {len(exports)} slots pre-filled")
