"""Compare native events with an independent graph-reachability oracle."""
import random
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import lab


def verify_graph(n, roots, edges):
    # Fixed-point closure deliberately uses a different algorithm from the collector.
    live = set(roots)
    while True:
        expanded = live | {b for a, b in edges if a in live}
        if expanded == live:
            break
        live = expanded
    for order in ("dfs", "bfs"):
        r = lab.trace(dict(nodes=n, roots=roots, edges=edges, order=order))
        s, events = r["stats"], r["events"]
        kept = {b for kind, _, b, _ in events if kind == "keep"}
        freed = {b for kind, _, b, _ in events if kind == "free"}
        assert kept == live and freed == set(range(1, n + 1)) - live
        assert (s["live"], s["freed"], s["roots"]) == (len(live), n - len(live), len(roots))
        assert s["edges"] == sum(a in live for a, _ in edges)
        pending, seen = [], set()
        peak = 0
        for kind, _, b, fresh in events:
            if fresh:
                assert b not in seen
                seen.add(b)
                pending.append(b)
                peak = max(peak, len(pending))
            if kind == "visit":
                assert pending.pop(-1 if order == "dfs" else 0) == b
        assert not pending and s["frontier"] == peak


def main():
    lab.build()
    compiler = shutil.which(lab.os.getenv("CXX", "g++")) or shutil.which("clang++")
    if not compiler:
        sys.exit("The library API tests need a C++14 compiler on PATH.")
    api_test = lab.ENGINE.with_name("library-test" + lab.ENGINE.suffix)
    subprocess.run([compiler, "-std=c++14", "-O2", "-I", str(lab.ROOT / "include"),
                    str(lab.ROOT / "tests/library.cpp"), "-o", str(api_test)], check=True)
    subprocess.run([str(api_test)], check=True)
    cases = [(0, [], []), (1, [], [[1, 1]]), (1, [1], [[1, 1]]),
             (4, [1], [[1, 2], [1, 2], [3, 4], [4, 3]])]
    rng = random.Random(2026)
    for _ in range(100):
        n = rng.randrange(1, 25)
        ids = list(range(1, n + 1))
        cases.append((n, rng.sample(ids, rng.randrange(n + 1)),
                      [[rng.choice(ids), rng.choice(ids)] for _ in range(rng.randrange(4*n))]))
    for case in cases:
        verify_graph(*case)
    print(f"{len(cases)} graphs passed in both DFS and BFS ({2 * len(cases)} native traces).")
    deep = lab.native("deep")
    assert (deep["live"], deep["edges"], deep["frontier"]) == (1000000, 999999, 1)
    print("Million-object chain passed.")


if __name__ == "__main__":
    main()
