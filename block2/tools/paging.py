#!/usr/bin/env python3
"""Page replacement from a GlassOS trace (OSTEP ch. 22).

Reads the REF events printed with "trace on" while swap is on
("vm frames=N replace=..."), prints each reference the way paging-policy.py
does, and the paging-policy.py command that models the same experiment.

    python3 tools/paging.py out/swap.log
"""
import re
import sys

EV = re.compile(r'^@ t=(\d+) cpu=\d+ (\w+)(.*)$')
LEFT = {'fifo': ('FirstIn', 'Lastin '), 'lru': ('LRU', 'MRU'), 'mru': ('LRU', 'MRU')}
SIM = {'fifo': 'FIFO', 'lru': 'LRU', 'opt': 'OPT', 'clock': 'CLOCK', 'random': 'RAND'}


def fields(rest):
    out = {}
    for tok in rest.split():
        if '=' in tok:
            k, v = tok.split('=', 1)
            out[k] = v
        else:
            out[tok] = True
    return out


def report(exp, policy, frames, refs):
    left, right = LEFT.get(policy, ('Left ', 'Right'))
    pids = sorted({r['pid'] for r in refs})
    print('== Experiment %d: replace=%s frames=%d, %s ==' %
          (exp, policy, frames, ', '.join('pid ' + p for p in pids)))
    hits = misses = 0
    for r in refs:
        hit = 'hit' in r
        hits += hit
        misses += not hit
        mem = '[' + r['mem'].replace(',', ', ') + ']'
        print('Access: %s  %s %s -> %12s <- %s Replaced:%s [Hits:%d Misses:%d]' %
              (r['page'] if len(pids) == 1 else r['pid'] + ':' + r['page'],
               'HIT ' if hit else 'MISS', left, mem, right, r['victim'], hits, misses))
    total = hits + misses
    print('\nFINALSTATS hits %d   misses %d   hitrate %.2f\n' %
          (hits, misses, 100.0 * hits / total if total else 0))
    if len(pids) == 1:
        pages = ','.join(r['page'] for r in refs)
        print('Same experiment in OSTEP (vm-beyondphys-policy):')
        print('  ./paging-policy.py -a %s -p %s -C %d -c' % (pages, SIM.get(policy, policy.upper()), frames))
        if policy == 'clock':
            print('  (paging-policy.py CLOCK chooses the pages to inspect at random:')
            print('   compare the trend, not every reference)')
        if policy == 'random':
            print('  (a different random generator: compare the trend, not every reference)')
    else:
        print('Several processes share the frames: paging-policy.py models one at a time.')
    print()


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        sys.exit(1)
    policy, frames = 'fifo', 0
    refs, exp = [], 0
    for line in open(sys.argv[1], errors='replace'):
        m = EV.match(line.strip())
        if not m:
            continue
        ev, f = m.group(2), fields(m.group(3))
        if ev == 'VMPOLICY':
            if refs:
                exp += 1
                report(exp, policy, frames, refs)
                refs = []
            policy, frames = f['replace'], int(f['frames'])
        elif ev == 'EXIT' and refs and all(r['pid'] == f['pid'] for r in refs):
            exp += 1
            report(exp, policy, frames, refs)
            refs = []
        elif ev == 'REF':
            refs.append(f)
    if refs:
        exp += 1
        report(exp, policy, frames, refs)
    if exp == 0:
        print('no REF events: use "vm frames=N" and "trace on"')


if __name__ == '__main__':
    main()
