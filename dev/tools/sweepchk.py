"""sweep.py SCENES_FILE LOG [FRAMES] [START]: jump through scenes (from a loaded save), play each FRAMES
frames (text answered), log 'frame scene' lines.  On a dead game, relaunch (agentd + save 18) and go on
with the next scene.  Run from port/tools/agent with sweepchk.ini's game up and a save loaded."""
import os, struct, subprocess, sys, time
sys.path.insert(0, '.')
import autoplay

A = '/srv/projects/xsg-i-decomp/.work/agent'
scenes = [l.strip() for l in open(sys.argv[1]) if l.strip()]
log = open(sys.argv[2], 'a', buffering=1)
N = int(sys.argv[3]) if len(sys.argv) > 3 else 400
start = int(sys.argv[4]) if len(sys.argv) > 4 else 0


def relaunch():
    for attempt in range(4):
        try:
            return relaunch1()
        except Exception as e:
            log.write('relaunch failed %r\n' % (e,))
    raise SystemExit('cannot relaunch')


def relaunch1():
    subprocess.run(['sh', '-c', 'grep "\\[vu1ref\\]" %s/sweepchk.ini.log >> %s/sweepchk_ref.log 2>/dev/null' % (A, A)])
    subprocess.run(['pkill', '-f', '^python3 agentd.py'])
    time.sleep(3)
    open(A + '/agentd.log', 'w').close()
    subprocess.Popen(['nohup', 'python3', 'agentd.py', A + '/sweepchk.ini'], stdout=open(A + '/agentd.log', 'w'),
                     stderr=subprocess.STDOUT)
    for _ in range(60):
        time.sleep(1)
        if 'ready' in open(A + '/agentd.log').read(): break
    time.sleep(2)
    subprocess.run(['timeout', '400', 'python3', '-u', '/srv/projects/xsg-i-decomp/.work/tools/load_save.py', '18', '--go'],
                   stdout=subprocess.DEVNULL, check=True)
    c = autoplay.Ctl()
    if c(op='state')['scene'] == '-': raise RuntimeError('save not loaded')
    return c


def dest(s):
    n = int(s[2:])
    return n | 0x10000000 if s.startswith('ev') else n


try:
    c = autoplay.Ctl()
except Exception:
    c = relaunch()
fn = c(op='sym', name='scriptReset_jump')['addr']
for k in range(start, len(scenes)):
    s = scenes[k]
    try:
        c(op='poke', addr='args_jump', hex=struct.pack('<Ii', dest(s), -1).hex())
        c(op='poke', addr='jthreadResetFunc', hex=struct.pack('<I', fn).hex())
        st = c(op='state'); t0 = st['frame']; last = None; arrived = False
        while st['frame'] - t0 < N + (0 if arrived else 600):
            if st['scene'] != last:
                log.write('%d %d %s %s %s\n' % (k, st['frame'], s, st['scene'], st['map'])); last = st['scene']
                if st['scene'] == s and not arrived: arrived = True; t0 = st['frame']
            if any(x[2] in (8, 0x11) or x[3] == 1 for x in autoplay.windows(c)): st = c(op='press', buttons='CIRCLE', hold=1, gap=2)
            else: st = c(op='idle', n=10)
        log.write('%d %d %s done %s\n' % (k, st['frame'], s, 'ok' if arrived else 'never-arrived'))
        if not arrived or not st['scene'].startswith(('ev', 'cf')) or st['scene'].startswith('cf9'):
            c = relaunch()   # stuck where jumps do not take (cf9xxx): start over from the save
            fn = c(op='sym', name='scriptReset_jump')['addr']
    except Exception as e:
        log.write('%d - %s dead %r\n' % (k, s, e))
        c = relaunch()
        fn = c(op='sym', name='scriptReset_jump')['addr']
