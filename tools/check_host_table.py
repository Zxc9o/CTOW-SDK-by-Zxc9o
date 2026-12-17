"""Every function pointer in CotwHost (include/cotwsdk.h) must be assigned in src/host/host.cpp (null = mod crash)."""
import re, sys
h = open('include/cotwsdk.h').read()
body = h[h.index('typedef struct CotwHost {'):h.index('} CotwHost;')]
members = re.findall(r'\(\*(\w+)\)', body)
assigned = set(re.findall(r'g_host\.(\w+)\s*=', open('src/host/host.cpp').read()))
missing = [m for m in members if m not in assigned]
if missing:
    print('FAIL: not assigned:', missing); sys.exit(1)
print('OK: %d host functions assigned' % len(members))
