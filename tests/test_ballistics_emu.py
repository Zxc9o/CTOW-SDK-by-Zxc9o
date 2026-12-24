"""Runs the game's own HUD shot predictor (0xc2b480, build 3413561) in an emulator with made-up weapons and compares
the result with src/game/ballistics.h. Needs COTW_EXE, pefile and unicorn; skipped without them.
Usage: test_ballistics_emu.py <bl_cli binary>"""
import math, os, random, struct, subprocess, sys
try:
    import pefile
    from unicorn import *
    from unicorn.x86_const import *
except ImportError:
    print('ballistics emu: skipped (pefile / unicorn missing)'); sys.exit(0)
exe = os.environ.get('COTW_EXE')
if not exe: print('ballistics emu: skipped (COTW_EXE not set)'); sys.exit(0)

pe = pefile.PE(exe, fast_load=True)
img = bytes(pe.get_memory_mapped_image())
B = 0x140000000
uc = Uc(UC_ARCH_X86, UC_MODE_64)
uc.mem_map(B, (len(img) + 0xffff) & ~0xffff); uc.mem_write(B, img)
STK, HEAP, STOP = 0x20000000, 0x30000000, 0x40000000
uc.mem_map(STK, 0x100000); uc.mem_map(HEAP, 0x100000); uc.mem_map(STOP, 0x1000)
q = lambda a, v: uc.mem_write(a, struct.pack('<Q', v))
f32 = lambda a, *v: uc.mem_write(a, struct.pack('<%df' % len(v), *v))
u32 = lambda a, v: uc.mem_write(a, struct.pack('<I', v))
rd = lambda a, n: struct.unpack('<%df' % n, uc.mem_read(a, 4 * n))

WEAPON, WVT, TUN, BWT, ZERO, ITEM, AMMO, SCOPE, IVT, ENV, ENV2, ATMO, HUD, OUT, OVR, MOD = [HEAP + i * 0x2000 for i in range(16)]
AMMO_HASH, SCOPE_HASH = 0x11112222, 0x33334444
H_ISA, H_ORIGIN = STOP + 0x100, STOP + 0x110
cur = {}

def ret(uc, rax=None):
    sp = uc.reg_read(UC_X86_REG_RSP)
    uc.reg_write(UC_X86_REG_RIP, struct.unpack('<Q', uc.mem_read(sp, 8))[0]); uc.reg_write(UC_X86_REG_RSP, sp + 8)
    if rax is not None: uc.reg_write(UC_X86_REG_RAX, rax)

def hook(uc, addr, size, _):
    r = addr - B
    if r in (0x67df20, 0x799450, 0x62d7e0):            # equipped weapon, loaded ammo, scope -> {object, no refcount}
        out = uc.reg_read(UC_X86_REG_RDX)
        q(out, {0x67df20: WEAPON, 0x799450: ITEM, 0x62d7e0: SCOPE}[r]); q(out + 8, 0); ret(uc, out)
    elif r == 0x600db0: ret(uc, 0)
    elif r == 0xadb7d0: ret(uc, cur['idx'] & 0xffffffff)
    elif r == 0x79ec00:                                # launch matrix without random spread: the look-at just built
        rbp = uc.reg_read(UC_X86_REG_RBP)
        uc.mem_write(uc.reg_read(UC_X86_REG_R8), bytes(uc.mem_read(rbp + 0x50, 64))); ret(uc)
    elif addr == H_ISA: ret(uc, 1)
    elif addr == H_ORIGIN: f32(uc.reg_read(UC_X86_REG_RDX), *cur['o']); ret(uc, uc.reg_read(UC_X86_REG_RDX))
for a in (0x67df20, 0x799450, 0x62d7e0, 0x600db0, 0xadb7d0, 0x79ec00): uc.hook_add(UC_HOOK_CODE, hook, None, B + a, B + a)
uc.hook_add(UC_HOOK_CODE, hook, None, H_ISA, H_ORIGIN)

def game(c):
    cur.update(c)
    uc.mem_write(HEAP, bytes(0x100000))
    q(WEAPON, WVT); q(WVT + 0x178, H_ORIGIN); q(WEAPON + 8, IVT); q(IVT + 0x10, H_ISA)
    q(WEAPON + 0x280, TUN); f32(WEAPON + 0x250, *c['t']); uc.mem_write(WEAPON + 0x26d, bytes([1 if c['scoped'] else 0]))
    q(TUN, BWT); f32(TUN + 0x10, c['ew']); q(TUN + 0x28, ZERO); u32(TUN + 0x30, len(c['zeros'])); f32(BWT + 0x88, c['g'])
    for i, z in enumerate(c['zeros']):
        e = ZERO + i * 0x30; f32(e, *z)
        q(e + 0x10, OVR + i * 0x40); q(e + 0x20, MOD + i * 0x40)
        if c['ovr']: u32(e + 0x18, 2); u32(OVR + i * 0x40, 5); u32(OVR + i * 0x40 + 12, AMMO_HASH); f32(OVR + i * 0x40 + 16, *c['ovr'])
        if c['mod']: u32(e + 0x28, 1); u32(MOD + i * 0x40, SCOPE_HASH); f32(MOD + i * 0x40 + 4, *c['mod'])
    q(ITEM + 0x208, AMMO); u32(ITEM + 0x194, AMMO_HASH); u32(SCOPE + 0x194, SCOPE_HASH)
    f32(AMMO + 0x10, c['range'], c['D'], 0.03, c['Cd'], c['ea'], c['m'])
    glob = 0xc2b60c + 7 + 0x1b9fed5
    q(B + glob, ENV); q(ENV + 0x128, ENV2); q(ENV2 + 0x5d8, ATMO); f32(ATMO + 0x1b4, c['rho'])
    sp = STK + 0xf0008; q(sp, STOP)
    for r, v in ((UC_X86_REG_RSP, sp), (UC_X86_REG_RCX, HUD), (UC_X86_REG_RDX, OUT), (UC_X86_REG_R8, HEAP + 0x40000)): uc.reg_write(r, v)
    uc.emu_start(B + 0xc2b480, STOP)
    return rd(OUT, 3)

random.seed(7); cases = []
while len(cases) < 400:
    o = [random.uniform(-9000, 9000), random.uniform(0, 900), random.uniform(-9000, 9000)]
    d = random.uniform(20, 600); yaw = random.uniform(0, 6.283); pit = random.uniform(-0.6, 0.6)
    t = [o[0] + d * math.sin(yaw) * math.cos(pit), o[1] + d * math.sin(pit), o[2] + d * math.cos(yaw) * math.cos(pit)]
    zeros = [(50. * (i + 1), random.uniform(0, 0.8), random.uniform(-0.05, 0.05)) for i in range(random.choice([1, 3, 5]))]
    bow = random.random() < 0.25
    cases.append(dict(o=o, t=t, zeros=zeros, idx=random.choice([-1, 0, len(zeros) - 1]), g=random.choice([9.81, 9.81, 12.0]),
        ew=random.uniform(60, 130) if bow else 0., ea=0. if bow else random.uniform(150, 5500), m=random.uniform(.02, .04) if bow else random.uniform(.003, .03),
        D=random.uniform(.004, .019), Cd=random.uniform(.05, .6), range=2000., rho=1.2, scoped=random.random() < .6,
        ovr=(random.uniform(0, 1), .02) if random.random() < .5 else None, mod=(random.uniform(-.1, .1), .01) if random.random() < .5 else None))
    c = cases[-1]; v = math.sqrt(2 * (c['ew'] + c['ea']) / c['m'])
    if v > 1100 or 0.5 * 1.2 * c['Cd'] * 0.785 * c['D'] ** 2 * v / c['m'] > 4: cases.pop()   # no such ammo
res, lines = [], []
for c in cases:
    res.append(game(c))
    z = c['zeros'][c['idx'] if c['idx'] >= 0 else len(c['zeros']) >> 1]; p, y = z[1], z[2]
    if c['ovr']: p, y = c['ovr']
    if c['scoped'] and c['mod']: p += c['mod'][0]; y += c['mod'][1]
    lines.append(' '.join('%.9g' % v for v in [c['m'], c['D'], c['Cd'], c['ew'] + c['ea'], c['g'], c['rho'], c['range'], p, y] + c['o'] + c['t'] + [math.hypot(res[-1][0] - c['o'][0], res[-1][2] - c['o'][2])]))
out = subprocess.run([sys.argv[1]], input='\n'.join(lines), capture_output=True, text=True, check=True).stdout.splitlines()
worst, used = 0, 0
for c, r, l in zip(cases, res, out):
    v = [float(x) for x in l.split()]
    used += 1; e = math.dist(r, v[:3])
    if e > worst: worst, wc = e, (c, r, v)
if used < 400 or worst > 0.02: print(f'FAIL: {used} shots compared, worst {worst:.4f} m', wc); sys.exit(1)
print(f'ballistics OK: {used} shots, worst difference to the game {worst * 1000:.1f} mm')
