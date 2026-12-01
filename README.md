# Heaplab

A Design and Analysis of Algorithms course project that turns C++ heap management into a graph-reachability experiment. You can edit a heap in the browser, predict which objects survive, and step through the exact events produced by the compiled C++ collector.

## Run the demonstration

On Windows, extract the whole project ZIP and double-click **start.bat**. Keep its console open during the demo. The browser opens a local address on an available port. Press Ctrl+C in the console when finished.

The Windows bundle includes the C++ executable. The launcher uses Python 3.8 or newer and only its standard library. Building from source or editing the library requires a C++14 compiler such as g++. On Linux or macOS, run `python3 lab.py` with g++ or clang++ on PATH. The project runs offline, including the benchmarks. The two research links in the field guide open external websites.

| Start from | What you get |
| --- | --- |
| `start.bat` or `python lab.py` | Local interactive lab |
| `python lab.py --build-only` | Compile the native executable if needed |
| `build\heaplab.exe bench` | Fresh benchmark JSON on Windows |
| `build\heaplab.exe deep` | Stress test on one million linked objects |
| `python tests/verify.py` | Compile library API tests and verify both traversal modes against an independent oracle |

For a standalone build, use `g++ -std=c++14 -O2 -Iinclude src/main.cpp -o heaplab`. Supply a graph on standard input to `heaplab trace dfs` or `heaplab trace bfs`. The header is N R E, followed by R root IDs and E pairs of directed endpoints, all whitespace separated. IDs start at 1. For example, `3 1 2 1 1 2 3 3` describes a root at object 1, a link from 1 to 2, and a detached self-cycle on 3.

## A five-minute presentation

1. **Pose the problem.** Open **Heap explorer** with **Detached cycle** selected. “Session is the only object the application holds directly. Starting there, which of these seven objects can the application still reach?” Give the audience time to predict the answer.
2. **Show the decision.** Click **Step** until Session adds Document and Toolbar to the worklist. Run the remaining steps. The collector keeps Session, Document, Toolbar and Buffer. It reclaims Draft, Undo and Scratch. The two arrows inside the detached cycle could keep reference counts positive, but neither gives the application a path into that cycle.
3. **Change just one input.** Select Draft, enable **External root**, and run again. The new graph has six survivors. Scratch is the only object reclaimed. Editing creates a fresh native heap from the displayed configuration. During a replay, reclaimed nodes remain visible as dashed outlines so you can explain the result.
4. **Demonstrate space complexity.** Open **Experiments**, then **Run experiments**. On the 4,095-object binary tree, DFS and BFS retain the same objects. DFS needs 12 pending slots and BFS needs 2,048. Ask the class to explain the BFS result using the size of the last level.
5. **Demonstrate a trade-off.** Compare threshold factors 2, 4 and 8. Increasing the factor lets the heap accumulate more temporary objects between collections. Point to the measured collection counts and peak object counts before discussing the noisier timings.

### More questions to try live

| Try this | Prediction |
| --- | --- |
| Select **Shared child**, then step through the second edge to Texture | The edge is inspected and Texture enters the worklist only once. |
| Select **No roots** | The worklist stays empty. The sweep still inspects and reclaims all three allocations. |
| Select **Rooted cycle**, then disable Window's root | All four objects are reclaimed, including the disconnected self-cycle. |
| Select **Two roots**, then disable Editor's root | Player still keeps Preview and Image reachable. Editor and Temp are reclaimed. |
| Select **Detached cycle**, choose Session, select Scratch as the target and click **Link** | Scratch survives. Remove that reference to make Scratch collectible again. |
| Click **Add object** | The new object has no root or incoming reference. Predict the effect of adding a self-link, then an external root. |

The editor allows up to 16 objects so its labels stay readable. Scaling experiments and the deep-chain test use the same library directly on much larger heaps.

## Implementation

| File | Role |
| --- | --- |
| `include/heaplab.hpp` | Reusable C++14 library. Owns allocations, registers roots, traces fields, destroys unreachable objects and reports statistics. |
| `src/main.cpp` | Native graph runner, reference-count comparison, threshold experiments and stress test. |
| `lab.py` | Builds the executable and connects the browser to the local C++ process. |
| `web/` | Graph editor, native event replay, worklist display, experiment dashboard and field guide. |
| `tests/` | Root lifetime, virtual destruction, repeated collection, exception recovery and graph-correctness checks. |
| `results/` | Machine-readable observations from an actual run. |

Each graph request runs one native collection. The interface replays its recorded events at a human-readable speed. The experiments time collection inside C++ with event recording disabled. Screen animation, process startup, graph construction and HTTP latency are outside the reported collection pauses.

### Use the library in another C++ program

```cpp
#include "heaplab.hpp"
#include <cassert>

struct Item : heaplab::Object {
    heaplab::Member<Item> next;
    void trace(heaplab::Visitor& visitor) const override {
        visitor.visit(next);
    }
};

int main() {
    heaplab::Heap heap;
    auto a = heap.make<Item>();
    auto b = heap.make<Item>();
    a->next = heaplab::Member<Item>(b);
    b->next = heaplab::Member<Item>(a);
    b.reset();
    assert(heap.collect().live == 2);
    a.reset();
    assert(heap.collect().freed == 2);
}
```

An intrusive doubly linked list registers and unregisters each external Root in O(1), including copies, moves and out-of-order destruction. Managed objects retain stable addresses when the internal allocation registry grows or compacts. The virtual destructor supports heterogeneous types. Each collection pauses this single-threaded heap while it traces and sweeps.

### Algorithm and correctness

```text
For each nonempty external root, discover its target.
To discover a new target, mark it and add it to the worklist.
While the worklist has entries:
    Remove the newest entry for DFS or the oldest for BFS.
    Discover each target reported by that object's trace method.
For every allocation:
    Keep marked objects and clear their marks for the next collection.
    Destroy unmarked objects and remove them from the allocation registry.
```

**Soundness.** Every mark represents a path from a root. Seeding establishes the claim for paths of length zero. Discovering a child extends an existing path by one declared edge.

**Completeness.** Suppose a reachable object remained unmarked. On a shortest root-to-object path, its first unmarked vertex must have a marked predecessor. Every marked predecessor eventually leaves the worklist and reports that edge, which would mark the vertex. Thus the sweep retains exactly the reachable objects.

**Termination.** Marking on discovery inserts each object at most once, including on self-loops and cycles. The finite root list, worklist and allocation registry are each exhausted.

These arguments assume every external owner uses a Root and every strong on-heap field is reported by trace. All edges must stay within a single heap. A raw pointer from get() is a temporary borrow whose target needs a rooted path across any potential collection, including automatic collection before an allocation. Store Member fields inside managed objects. A Root field would register as an external owner. Trace methods must only report fields. Destructors release their own resources and must not dereference other managed objects, allocate in the collecting heap, or resurrect objects. Destruction order among unreachable objects is unspecified.

### Time and space analysis

Let N be the number of allocated objects before a collection, R the number of nonempty external handles, L the number of reachable objects, and E_L the number of strong field slots reported while visiting them. Null fields and repeated edges each cost a field inspection.

| Operation | Complexity | Reason |
| --- | --- | --- |
| Register or remove one root | O(1) | Relink adjacent handles |
| Mark | Θ(R + L + E_L), plus fixed setup | Enumerate roots, visit each reachable object once, inspect its fields |
| Sweep | Θ(N), plus destructor work | Scan and compact the allocation registry once |
| Whole collection | O(1 + R + N + E_L) | Includes the allocation scan even on a rootless heap |
| Auxiliary traversal storage | O(L) | One pending pointer per discovered object in the worst case |
| Replay storage when enabled | O(R + L + E_L + N) | The visualizer records roots, visits, field inspections and sweep decisions |

Bounds assume constant work per reported field and constant-time destruction, or add the actual finalization cost. The heap also stores a mark bit and bookkeeping per object, a registry whose capacity can reflect earlier peaks, and the program's reference fields. A worklist count measures pending pointers. Peak object count measures allocated objects. Neither measures process memory in bytes.

**Automatic threshold.** After a collection that leaves L objects, set T = max(minimum, k × L), with integer k ≥ 2. The next automatic collection runs before an allocation when the registry has T objects. The interval therefore includes T − L ≥ T(1 − 1/k) allocations. If each object reports at most d fields, R = O(T), and destructors have bounded cost, the next collection costs O((1 + d)T). Charging that to the intervening allocations gives O((1 + d)k/(k − 1)) amortized collector work per allocation. An individual allocation can still trigger a whole collection. Frequent manual collections, unbounded duplicate roots or expensive destructors fall outside this amortized claim.

### Observed results

The saved run used Windows, MinGW GCC 6.3.0 and an optimized C++14 build. Timing varies with the machine, allocator and workload. Each chain entry below is the median of five separately built heaps. The million-node stress case is a single run.

| Chain objects | Field inspections | Peak worklist | Collection pause |
| ---: | ---: | ---: | ---: |
| 1,000 | 999 | 1 | 7.9 µs |
| 10,000 | 9,999 | 1 | 97.8 µs |
| 100,000 | 99,999 | 1 | 1,468.9 µs |
| 1,000,000 | 999,999 | 1 | 17,093.2 µs |

Each additional chain object adds one field inspection and one sweep check. Exact operation counts expose the linear workload more directly than elapsed-time ratios.

| Growth factor k | Collections | Peak allocated objects | Total time in collection |
| ---: | ---: | ---: | ---: |
| 2 | 101 | 512 | 914.7 µs |
| 4 | 35 | 1,024 | 791.6 µs |
| 8 | 16 | 2,048 | 810.4 µs |

This workload retains 256 roots while allocating 25,000 temporaries. All counts include one final manual collection. Factor 8 made the fewest collections, while factor 4 recorded the lowest total pause time in this particular run.

The reference-count experiment uses real std::shared_ptr objects and observes them through std::weak_ptr after both external owners leave. Two objects in a strong cycle survive. The same topology in Heaplab leaves zero survivors. The experiment explicitly breaks the shared cycle after measuring it. In application code, a weak edge is appropriate when one direction is genuinely non-owning.

## Research and project scope

**Boehm–Demers–Weiser** implements a conservative collector for C and C++. Its modified mark-sweep algorithm is relevant background for this project. Heaplab chooses explicit root handles, making each initial mark visible in the trace. [Official repository](https://github.com/bdwgc/bdwgc) · [Collector algorithm](https://github.com/bdwgc/bdwgc/blob/master/docs/gcdescr.md)

**Oilpan / cppgc** is a production C++ tracing collector with explicit handles such as Persistent and Member. Its precise heap layout and distinction between root handles and traced fields informed this design. Oilpan also supports conservative stack handling. Heaplab enumerates only its own registered roots. [Official repository](https://github.com/oilpan-gc/cppgc) · [V8 C++ GC documentation](https://chromium.googlesource.com/v8/v8/+/main/include/cppgc/README.md)

Heaplab manages participating objects allocated through Heap::make. Ordinary C++ allocations, unused local variables and unreachable functions are outside its runtime model. Source-level dead-code analysis would need a separate front end and a definition of program entry points. Even a reachable heap object can be idle forever. Reachability answers whether an object can still be accessed through the declared references.
