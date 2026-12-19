#!/usr/bin/env python3
"""Trasforma la traccia di GlassOS in un diagramma di Gantt e nelle metriche di OSTEP.

Uso:
    python3 tools/gantt.py out/demo.log                 # Gantt ASCII + metriche
    python3 tools/gantt.py out/demo.log --html out.html # anche una pagina HTML
    python3 tools/gantt.py out/demo.log --all           # mostra anche init e sh

La traccia è fatta di righe "@ t=<tick> cpu=<n> EVENTO chiave=valore ...".
Ogni comando della shell con dei job ("job 30 & job 20") produce un evento
BATCH: ogni batch diventa un diagramma separato.
"""
import argparse
import html
import re
import sys

EVENT = re.compile(r"@ t=(\d+) cpu=(\d+) (\w+)\s*(.*)")

RUN, READY, BLOCKED = "run", "ready", "blocked"
SHELL_NAMES = {"init", "sh"}


def parse_kv(text):
    return dict(kv.split("=", 1) for kv in text.split() if "=" in kv)


class Job:
    def __init__(self, pid, t):
        self.pid = pid
        self.name = "?"
        self.args = []
        self.arrive = t
        self.first = None
        self.end = None
        self.state = READY
        self.since = t
        self.level = 0
        self.tickets = 100
        self.intervals = []   # (inizio, fine, stato, livello)

    def change(self, t, state):
        if self.state is not None:
            self.intervals.append((self.since, t, self.state, self.level))
        self.state = state
        self.since = t

    def total(self, state):
        return sum(b - a for a, b, s, _ in self.intervals if s == state)

    @property
    def label(self):
        return f"{self.name} {' '.join(self.args)}".strip()


class Batch:
    def __init__(self, t, policy):
        self.t0 = t
        self.policy = dict(policy)
        self.jobs = {}
        self.lotteries = 0
        self.boosts = []

    def visible(self, show_all):
        return [j for j in self.jobs.values() if show_all or j.name not in SHELL_NAMES]

    @property
    def t_end(self):
        ends = [j.end for j in self.jobs.values() if j.end is not None]
        return max(ends) if ends else self.t0


def parse(lines):
    policy = {"name": "?"}
    batches = []
    cur = None
    for raw in lines:
        m = EVENT.search(raw.replace("\r", ""))
        if not m:
            continue
        t, ev, kv = int(m.group(1)), m.group(3), parse_kv(m.group(4))
        pid = int(kv["pid"]) if "pid" in kv else None
        job = cur.jobs.get(pid) if cur and pid is not None else None

        if ev == "POLICY":
            policy = kv
        elif ev == "BATCH":
            cur = Batch(t, policy)
            batches.append(cur)
        elif ev == "ARRIVE" and cur is not None and (job is None):
            # arrivano nel batch solo i processi creati dalla shell in quel comando
            if all(j.end is None or j.pid != pid for j in cur.jobs.values()):
                if t == cur.t0:
                    cur.jobs[pid] = Job(pid, t)
                    cur.jobs[pid].tickets = int(kv.get("tickets", 100))
        elif job is None:
            if ev == "BOOST" and cur is not None:
                cur.boosts.append(t)
            continue
        elif ev == "EXEC":
            job.name = kv.get("name", "?")
            job.args = [a for a in kv.get("args", "").split(",") if a]
        elif ev == "RUN":
            job.level = int(kv.get("level", 0))
            if job.first is None:
                job.first = t
            job.change(t, RUN)
        elif ev in ("PREEMPT", "YIELD", "WAKE"):
            job.change(t, READY)
        elif ev == "BLOCK":
            job.change(t, BLOCKED)
        elif ev == "PRIO":
            pass   # il nuovo livello si vede alla prossima RUN
        elif ev == "EXIT":
            job.change(t, None)
            job.end = t
        elif ev == "LOTTERY":
            cur.lotteries += 1
    return batches


def column_char(job, c0, c1, mlfq):
    """Che cosa ha fatto il job nei tick [c0, c1)? Esecuzione > pronto > bloccato."""
    best, level = None, 0
    rank = {RUN: 3, READY: 2, BLOCKED: 1}
    for a, b, s, lvl in job.intervals:
        overlaps = (a < c1 and b > c0) or (a == b and c0 <= a < c1)
        if overlaps and (best is None or rank[s] > rank[best]):
            best, level = s, lvl
    if best == RUN:
        return str(level) if mlfq else "#"
    return {READY: ".", BLOCKED: "w", None: " "}[best]


def policy_desc(p):
    name = p.get("name", "?")
    desc = name
    if name in ("rr", "lottery", "mlfq"):
        desc += f" q={p.get('q')}"
    if name == "mlfq":
        desc += f" levels={p.get('levels')} allot={p.get('allot')} boost={p.get('boost')} stay={p.get('stay')}"
    if name == "lottery":
        desc += f" seed={p.get('seed')}"
    return desc


def ostep_command(batch, jobs):
    """La riga di comando del simulatore OSTEP che modella lo stesso esperimento."""
    p = batch.policy
    name = p.get("name")
    simple = all(j.name == "job" and len(j.args) >= 1 for j in jobs)
    lens = ",".join(j.args[0] for j in jobs) if simple else None
    if name in ("fifo", "sjf", "rr", "stcf") and simple:
        pol = {"fifo": "FIFO", "sjf": "SJF", "stcf": "SJF", "rr": "RR"}[name]
        cmd = f"./scheduler.py -p {pol} -l {lens}"
        if name == "rr":
            cmd += f" -q {p.get('q')}"
        note = "  (scheduler.py non ha STCF: con arrivi tutti a t=0 coincide con SJF)" if name == "stcf" else ""
        return cmd + " -c" + note
    if name == "mlfq":
        specs, ios = [], set()
        for j in jobs:
            if j.name == "job":
                specs.append(f"0,{j.args[0]},0")
            elif j.name == "iojob" and len(j.args) >= 3:
                c, io, r = (int(x) for x in j.args[:3])
                specs.append(f"0,{c * r},{c}")
                ios.add(io)
            else:
                return None
        cmd = (f"./mlfq.py -n {p.get('levels')} -q {p.get('q')} -a {p.get('allot')} "
               f"-B {p.get('boost')} -l {':'.join(specs)}")
        if ios:
            cmd += f" -i {max(ios)}"
        if p.get("stay") == "1":
            cmd += " -S"
        return cmd + " -c"
    if name == "lottery" and simple:
        jl = ",".join(f"{j.args[0]}:{j.tickets}" for j in jobs)
        return (f"./lottery.py -l {jl} -q {p.get('q')} -s {p.get('seed')} -c"
                "  (il generatore casuale è diverso: confronta l'andamento, non i singoli tick)")
    return None


def render_ascii(batch, show_all, width):
    jobs = sorted(batch.visible(show_all), key=lambda j: j.pid)
    if not jobs:
        return ""
    t0, t1 = batch.t0, max(batch.t_end, batch.t0 + 1)
    span = t1 - t0
    scale = max(1, -(-span // width))
    ncols = -(-span // scale)
    mlfq = batch.policy.get("name") == "mlfq"
    labelw = max(len(f"pid {j.pid} {j.label}") for j in jobs)

    out = [f"Politica: {policy_desc(batch.policy)}   (t=0 è il tick {t0}; "
           f"1 colonna = {scale} tick = {scale * 10} ms)"]
    ruler = "".join(str((c * scale) // 10 % 10) if (c * scale) % 10 == 0 else " " for c in range(ncols))
    out.append(" " * (labelw + 2) + ruler + "   (decine di tick)")
    for j in jobs:
        row = "".join(column_char(j, t0 + c * scale, t0 + (c + 1) * scale, mlfq) for c in range(ncols))
        out.append(f"{f'pid {j.pid} {j.label}':<{labelw}} |{row}|")
    run_sym = "0/1/2 = in esecuzione al livello indicato" if mlfq else "# in esecuzione"
    out.append(f"legenda: {run_sym}, . pronto, w bloccato (I/O), spazio = non presente")
    if batch.boosts:
        out.append(f"boost ai tick: {', '.join(str(b - t0) for b in batch.boosts if t0 <= b <= t1)}")
    if batch.lotteries:
        out.append(f"estrazioni della lotteria: {batch.lotteries}; biglietti: "
                   + ", ".join(f"pid {j.pid} = {j.tickets}" for j in jobs))
        ends = sorted(j.end for j in jobs if j.end is not None)
        if len(ends) == 2 and ends[1] > t0:
            out.append(f"unfairness U = fine del primo / fine del secondo = "
                       f"{ends[0] - t0}/{ends[1] - t0} = {(ends[0] - t0) / (ends[1] - t0):.2f}"
                       "  (OSTEP cap. 9.4: 1 = perfettamente equo)")

    out.append("")
    out.append(f"{'':<{labelw}}  arrivo  1a esec.  fine  CPU  risposta  turnaround  attesa")
    resp, turn, wait = [], [], []
    for j in jobs:
        if j.end is None:
            out.append(f"{f'pid {j.pid} {j.label}':<{labelw}}  (non terminato)")
            continue
        r = (j.first if j.first is not None else j.end) - j.arrive
        ta = j.end - j.arrive
        w = j.total(READY)
        resp.append(r); turn.append(ta); wait.append(w)
        out.append(f"{f'pid {j.pid} {j.label}':<{labelw}}  {j.arrive - t0:>6}  {(j.first or j.end) - t0:>8}"
                   f"  {j.end - t0:>4}  {j.total(RUN):>3}  {r:>8}  {ta:>10}  {w:>6}")
    if resp:
        n = len(resp)
        out.append(f"{'media':<{labelw}}  {'':>6}  {'':>8}  {'':>4}  {'':>3}  {sum(resp) / n:>8.2f}"
                   f"  {sum(turn) / n:>10.2f}  {sum(wait) / n:>6.2f}")
    cmd = ostep_command(batch, jobs)
    if cmd:
        out.append("")
        out.append("Stesso esperimento nel simulatore di OSTEP (ostep-homework, cpu-sched*):")
        out.append("  " + cmd)
    return "\n".join(out)


COLORS = {RUN: "#2b6cb0", READY: "#cbd5e0", BLOCKED: "#ed8936"}
LEVEL_COLORS = ["#2b6cb0", "#38a169", "#d69e2e", "#c53030", "#805ad5", "#319795", "#b83280", "#4a5568"]


def render_html(batches, show_all):
    parts = ["<!DOCTYPE html><html lang='it'><head><meta charset='utf-8'>",
             "<title>GlassOS: traccia dello scheduler</title>",
             "<style>body{font-family:system-ui,sans-serif;margin:2rem;color:#1a202c}"
             "h2{font-size:1.1rem;margin-top:2rem}table{border-collapse:collapse;font-size:.9rem}"
             "td,th{padding:.2rem .6rem;text-align:right;border-bottom:1px solid #e2e8f0}"
             "th:first-child,td:first-child{text-align:left}code{background:#edf2f7;padding:.1rem .3rem}"
             ".leg span{display:inline-block;width:.9rem;height:.9rem;margin:0 .3rem 0 1rem;vertical-align:middle}"
             "</style></head><body><h1>GlassOS: traccia dello scheduler</h1>"]
    for i, b in enumerate(batches, 1):
        jobs = sorted(b.visible(show_all), key=lambda j: j.pid)
        if not jobs:
            continue
        mlfq = b.policy.get("name") == "mlfq"
        t0, t1 = b.t0, max(b.t_end, b.t0 + 1)
        px = max(2, min(24, 900 // (t1 - t0)))
        rowh, labelw = 26, 170
        w = labelw + (t1 - t0) * px + 20
        h = rowh * len(jobs) + 30
        parts.append(f"<h2>Esperimento {i}: {html.escape(policy_desc(b.policy))}</h2>")
        svg = [f"<svg width='{w}' height='{h}' font-size='12'>"]
        for k, j in enumerate(jobs):
            y = k * rowh + 4
            svg.append(f"<text x='0' y='{y + 15}'>pid {j.pid} {html.escape(j.label)}</text>")
            for a, bb, s, lvl in j.intervals:
                width = max(1, (bb - a) * px)
                color = LEVEL_COLORS[lvl % len(LEVEL_COLORS)] if (mlfq and s == RUN) else COLORS[s]
                tip = f"{s} da {a - t0} a {bb - t0}" + (f", livello {lvl}" if mlfq and s == RUN else "")
                svg.append(f"<rect x='{labelw + (a - t0) * px}' y='{y}' width='{width}' height='{rowh - 8}' "
                           f"fill='{color}'><title>{tip}</title></rect>")
        step = 10 if (t1 - t0) <= 200 else 50
        for t in range(0, t1 - t0 + 1, step):
            x = labelw + t * px
            svg.append(f"<line x1='{x}' y1='0' x2='{x}' y2='{h - 20}' stroke='#a0aec0' stroke-dasharray='2,3'/>"
                       f"<text x='{x - 4}' y='{h - 5}' fill='#4a5568'>{t}</text>")
        svg.append("</svg>")
        parts.append("".join(svg))
        leg = "<p class='leg'>"
        if mlfq:
            leg += "".join(f"<span style='background:{LEVEL_COLORS[l]}'></span>livello {l}"
                           for l in range(int(b.policy.get("levels", 3))))
        else:
            leg += f"<span style='background:{COLORS[RUN]}'></span>in esecuzione"
        leg += (f"<span style='background:{COLORS[READY]}'></span>pronto"
                f"<span style='background:{COLORS[BLOCKED]}'></span>bloccato (I/O)</p>")
        parts.append(leg)
        parts.append("<table><tr><th>job</th><th>arrivo</th><th>1a esec.</th><th>fine</th>"
                     "<th>CPU</th><th>risposta</th><th>turnaround</th><th>attesa</th></tr>")
        for j in jobs:
            if j.end is None:
                continue
            first = j.first if j.first is not None else j.end
            parts.append(f"<tr><td>pid {j.pid} {html.escape(j.label)}</td><td>{j.arrive - t0}</td>"
                         f"<td>{first - t0}</td><td>{j.end - t0}</td><td>{j.total(RUN)}</td>"
                         f"<td>{first - j.arrive}</td><td>{j.end - j.arrive}</td><td>{j.total(READY)}</td></tr>")
        parts.append("</table>")
        cmd = ostep_command(b, jobs)
        if cmd:
            parts.append(f"<p>Nel simulatore di OSTEP: <code>{html.escape(cmd)}</code></p>")
    parts.append("<p>Tempi in tick (1 tick = 10 ms).</p></body></html>")
    return "\n".join(parts)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("log", nargs="?", help="file con l'output di GlassOS (default: stdin)")
    ap.add_argument("--all", action="store_true", help="mostra anche init e la shell")
    ap.add_argument("--width", type=int, default=100, help="colonne massime del Gantt")
    ap.add_argument("--html", help="scrivi anche una pagina HTML")
    args = ap.parse_args()

    with (open(args.log, encoding="utf-8", errors="replace") if args.log else sys.stdin) as f:
        batches = parse(f)
    if not batches:
        print("Nessun esperimento nella traccia: hai dato 'trace on' prima di lanciare i job?")
        return 1
    blocks = [render_ascii(b, args.all, args.width) for b in batches]
    sep = "\n\n" + "-" * 72 + "\n\n"
    print(sep.join(f"== Esperimento {i} ==\n{blk}" for i, blk in enumerate(blocks, 1) if blk))
    if args.html:
        with open(args.html, "w", encoding="utf-8") as f:
            f.write(render_html(batches, args.all))
        print(f"\nHTML scritto in {args.html}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
