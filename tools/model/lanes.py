#!/usr/bin/env python3
"""How many decisions a second: lanes.py SERVER MODEL [LANES ...]     one line for each number of lanes, without and with one reading of the shared situation

Two actors ask 16 questions each about their own situation, at the same time, as a game does on its tick."""
import http.client, json, os, random, socket, subprocess, sys, threading, time

server, model, lanes = sys.argv[1], sys.argv[2], [int(x) for x in sys.argv[3:]] or [1, 4, 8, 16, 32]
SOCK = f"/tmp/lanes-{os.getpid()}.sock"
class Wire(http.client.HTTPConnection):
    def __init__(self): super().__init__("localhost", timeout=60)
    def connect(self): self.sock = socket.socket(socket.AF_UNIX); self.sock.settimeout(60); self.sock.connect(SOCK)
def call(path, body=None):
    w = Wire(); w.request("POST" if body else "GET", path, json.dumps(body) if body else None, {"Content-Type": "application/json"}); r = w.getresponse(); t = r.read(); w.close()
    return r.status, json.loads(t)

towns = ["Aston", "Brook", "Carden", "Dunmore", "Elm", "Farley", "Goran", "Hale", "Iver", "Jarrow", "Kells", "Linton"]
def request(actor, turn, questions=16):
    r = random.Random(actor * 1000 + turn)
    state = {"you are": f"the supreme command of country {actor}", "character": "Patient and careful with its men. It trades more than it fights."}
    for t in towns: state[t] = f"{r.randint(1, 20)} divisions of ours at {r.randint(40, 100)} per cent of their strength, supply {r.choice(['good', 'fair', 'poor'])}; the enemy has about {r.randint(0, 25)} divisions opposite and {r.choice(['digs in', 'moves up', 'has gone back'])}"
    q = {}
    for k in range(questions):
        a, *to = r.sample(towns, 6)
        q[f"q{k}"] = {"type": "choice", "instructions": f"What does the army at {a} do now?", "criteria": {"o0": "Hold the line and dig in", **{f"o{i + 1}": f"Attack towards {t}. {r.randint(10, 200)} km away, {r.randint(3, 25) / 10} times the enemy's strength" for i, t in enumerate(to)}}}
    return {"state": state, "questions": q}

first = None
print("lanes shared   questions/s   ms for 32   MiB   largest change of a probability, other choices")
for share in "01":
    for n in lanes:
        p = subprocess.Popen([server, "-m", model, "--host", SOCK, "--parallel", str(n), "-c", str(2560 * max(n, 4)), "--kv-unified", "-b", "8192", "-ub", "4096", "-ngl", "99"], env=dict(os.environ, DECISION_SHARE=share), stdout=subprocess.DEVNULL, stderr=open(f"/tmp/lanes-{share}-{n}.log", "w"))
        try:
            until = time.time() + 40
            while True:
                try:
                    if call("/health")[0] == 200: break
                except OSError: pass
                if p.poll() is not None or time.time() > until: raise RuntimeError("it does not start: " + p.stderr.name if p.stderr else "it does not start")
                time.sleep(0.1)
            got, best = {}, 1e9
            def ask(actor, turn): got[actor, turn] = call("/v1/systemone", request(actor, turn))
            for turn in range(-1, 2):               # the first is for warming up
                t = time.time()
                both = [threading.Thread(target=ask, args=(a, turn)) for a in (1, 2)]
                [x.start() for x in both]; [x.join() for x in both]
                if turn >= 0: best = min(best, time.time() - t)
            bad = [r for s, r in got.values() if s != 200]
            if bad: print(f"{n:5} {share:>6}   {str(bad[0])[:140]}"); continue
            odds = {(k, q, o): v for k, (s, r) in got.items() for q, a in r["answers"].items() for o, v in a["probabilities"].items()}
            pick = {(k, q): a["choice"] for k, (s, r) in got.items() for q, a in r["answers"].items()}
            first = first or (odds, pick)
            rss = subprocess.run(["nvidia-smi", "--query-compute-apps=pid,used_memory", "--format=csv,noheader,nounits"], capture_output=True, text=True).stdout
            mib = next((l.split(",")[1].strip() for l in rss.splitlines() if l.startswith(str(p.pid))), "?")
            print(f"{n:5} {'yes' if share == '1' else 'no':>6} {32 / best:13.0f} {best * 1000:11.0f} {mib:>5}   {max(abs(v - first[0][k]) for k, v in odds.items()):.4f}, {sum(v != first[1][k] for k, v in pick.items())} of {len(pick)}", flush=True)
        except Exception as e: print(f"{n:5} {share:>6}   {e}", flush=True)
        finally:
            p.terminate(); p.wait()
            if os.path.exists(SOCK): os.unlink(SOCK)
