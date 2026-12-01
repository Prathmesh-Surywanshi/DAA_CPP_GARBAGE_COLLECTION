# GCLab

A console-only C++17 garbage collector and memory-tracing toolkit for a Design and Analysis of Algorithms course. Include one header in a C++ program to manage its participating heap objects. GCLab can explain why an object survives, predict which objects the next collection will destroy, and find unreachable cycles before freeing them.

## Transparent mode for ordinary C++

Use [plain_code.cpp](playground/plain_code.cpp) when you want raw `Node*`, ordinary `new` and `delete`, and a diagnostic report. Include `"gclab/transparent.hpp"` in **exactly one .cpp file per executable**. This header defines the process-wide replacement allocation operators. Other translation units can allocate normally. Keep precise and transparent modes in **separate executables**. The precise API below handles typed tracing, collection, finalization and idle tracking.

```powershell
.\run.bat playground\plain_code.cpp
.\run.bat playground\false_retention.cpp
.\test-transparent.bat
.\test.bat
```

For your own single-file program, include the header, keep your ordinary classes, and insert `gclab::report();` at the point you want to inspect. Follow it with `gclab::why_alive(p);` to ask about an allocation, including an interior pointer. Continue to use normal ownership and `delete`. The transparent scanner never frees a suspected leak. A caller that needs the classification in code can save `gclab::allocation_id(p)` as an integer and query `gclab::last_status(id)` after the report. This avoids holding an extra pointer for the query.

### Predict the graph before running it

```text
global live_list -> Node(1) -> Node(2)
                    Node(3) -> Node(4)
                       ^          |
                       +----------+
```

Only the top row has a program root. After the editing function returns, the bottom pair still points to each other. Predict two reachable blocks, two unreachable blocks, and one strongly connected component. At the end of the program the top pair is explicitly deleted. The bottom pair remains outstanding.

The Windows run reported `blocks=4 reachable=2 UNREACHABLE=2`, `garbage cycle (SCC): #3 #4`, and `[why_alive] #2: global -> #1 -> #2`. Its exit report listed 16 bytes in two outstanding program allocations. The WSL run used 64-bit pointers and listed 32 bytes in those two allocations. Addresses and IDs depend on allocation history. [Windows demo output](results/transparent-windows-demo.txt) · [WSL output](results/transparent-linux.txt)

### How the diagnosis works

* **Record.** Global scalar/array allocation and deletion hooks maintain an ordered map of block bases, sizes, sequential IDs and allocation sites. The bookkeeping uses `malloc`-backed allocators, placement construction and a re-entry guard. Zero-length requests still get a distinct allocation address. The implementation covers throwing, nothrow and sized forms, plus aligned forms when the compiler provides C++17 aligned new.
* **Find roots.** At an explicit report, capture registers using `setjmp` and scan the active part of the current thread's downward-growing stack. Windows obtains the bounds from `NtCurrentTeb` and `NT_TIB`, and scans the main executable's PE `.data` and `.bss`. Linux uses pthread stack attributes and the main executable's `__data_start` to `_end` range. The snapshot builder's own worklists are outside the root scan. If stack bounds cannot be obtained, the report returns `complete=false`.
* **Find edges.** Snapshot the ordered map into an address-sorted array. For each aligned pointer-sized word, binary search for its predecessor block and check the bounds. An address inside a block identifies that block. Search includes all allocated payloads because the cycle analysis also needs the edges inside suspected garbage.
* **Explain.** Seed an explicit BFS queue from every observed root. Record each discovered block's parent for one shortest explanation. `why_alive` queries that saved snapshot, without rescanning the stack after its argument was supplied. Iterative Tarjan search groups unreachable blocks into strongly connected components. Singletons are printed only when they have a self-edge.
* **Cost.** With N blocks, W words scanned and E candidate edges, snapshot construction costs O(N), scanning costs O(W log(N + 1)), and BFS plus Tarjan costs O(N + E). Diagnostic space is O(N + E). Incremental allocation/deallocation bookkeeping costs O(log(N + 1)) per tracked operation. Precise mode follows fields declared by the programmer and costs O(R + N + E_L) under its documented cleanup assumptions.

### Sites, runtime allocations and shutdown

The platform-specific code uses the documented stack-attribute and executable-image interfaces and the compiler's level-zero return address. [Linux pthread attributes](https://man7.org/linux/man-pages/man3/pthread_getattr_np.3.html) · [Microsoft PE format](https://learn.microsoft.com/en-us/windows/win32/debug/pe-format) · [GCC return addresses](https://gcc.gnu.org/onlinedocs/gcc/Return-Address.html)

Ordinary `new` records a caller program counter. In a template or allocator this can identify library code. Use the optional `GCLAB_NEW Node{...}` or `GCLAB_NEW int[4]{}` to record the file and line of a particular expression. The Windows runner uses a debug build and statically links the MinGW C++ runtime. In initial testing, the dynamically linked runtime bypassed the executable's hook for a long string. After static linking, the allocation-forms fixture observed its 151-byte buffer alongside the array and shared control block. Small strings can be stored inline.

The supplied build wraps the CRT's call to `main` with the GNU linker's `--wrap,main`. This lets the tracker group pre-main allocations separately without editing your program. Allocations outside that active phase and calls originating outside the executable go into **startup/runtime**. If you know a library operation is runtime maintenance, surround it with a `gclab::RuntimeScope` to label its allocations explicitly. A return address alone cannot establish ownership inside a statically linked library. The *program* group is a source/phase attribution and an outstanding count is evidence to investigate. The groups have separate totals. Without the wrapper, call `gclab::begin_user_allocations()` at the beginning of main and `gclab::end_user_allocations()` before returning if you need this grouping.

The automatic `atexit` callback lists only blocks still registered at that instant. It does no root scan and releases only the tracker's private records. Static destruction ordering can affect what remains. Abnormal termination, including `_Exit`, can bypass the callback.

### False retention

Try `.\run.bat playground\false_retention.cpp`. The helper allocates an integer, saves its address bits in `old_values[2]`, overwrites the local pointer with `nullptr`, and returns. That global numeric buffer still contains a pointer-shaped word. The first report retains the allocation even though the program has no semantic owner.

To remove **that particular cause**, build with the supplied `-O0 -g -fno-omit-frame-pointer` settings, overwrite retired pointer variables, clear every word of the stale buffer, then take a second snapshot after the helper has returned. The Windows demo printed `Stale integer in global buffer: reachable` and `After clearing the buffer: UNREACHABLE`. These steps address known copies. Optimization level, register spills and leftover stack slots can still change the observed result. Preserve a surprising result when comparing with the oracle.

### Where the scan can miss a reference

This is a single-threaded x86/x86-64 diagnostic for MinGW Windows and GNU-compatible Linux. Encoded or unaligned pointers, other threads' stacks, TLS, roots in other modules, untracked malloc blocks and private allocators can hide paths. Compiler register saving is ABI-specific. A pointer-shaped integer can create a false path or a false cycle. Reading raw object representations, including padding, is platform-dependent. An allocator or DLL that bypasses the replaced global operators is outside coverage. Ordinary reads and writes supply no idle-access signal. Use a compiler with aligned-new support for over-aligned user types; the installed Windows GCC 6.3 lacks that language feature.

### Independent checks

The four fixtures in [tests/transparent](tests/transparent) specify their expected roots and edges using integers. A separate BFS computes the expected set. The comparison records `R/U` per ID as expected/observed and exits with a mismatch if the sets differ. Fixtures cover a lost cycle, a lost chain, a global interior pointer and a stack vector whose backing array points to two nodes. The extra allocation-forms test exercises startup grouping, arrays, a throwing constructor, `make_shared`, a non-inline string and, on a supporting compiler, aligned arrays. [Windows test output](results/transparent-windows-tests.txt)

For the independent leak check, compile the **same** playground with `GCLAB_BASELINE` on Linux. That removes the tracker and the two reporting calls, leaving the allocation graph and deletes intact. Valgrind can then inspect the program without the tracker's address registry acting as a root.

```sh
g++ -std=c++17 -O0 -g -DGCLAB_BASELINE playground/plain_code.cpp -o plain-baseline
valgrind --leak-check=full --show-leak-kinds=all ./plain-baseline
```

Valgrind found 16 bytes definitely lost and 16 indirectly lost, each in one block, at the two allocations in `finish_edit()`. Its leak error is expected for this intentionally leaking program. Valgrind reports at exit; GCLab's reachable/unreachable result comes from the earlier explicit checkpoint. [Full Valgrind output](results/transparent-valgrind.txt)

For the traced Linux build, run `g++ -std=c++17 -O0 -g -fno-omit-frame-pointer -DGCLAB_WRAP_MAIN -Wl,--wrap,main -Iinclude playground/plain_code.cpp -pthread -o plain-traced` and then `./plain-traced`. CMake users can opt in with `-DGCLAB_BUILD_TRANSPARENT=ON` and run the tests with `ctest --test-dir build/cmake -R '^transparent_' --output-on-failure` after building. On Windows, `run.bat` detects the transparent header in the source file passed on the command line.


## Five-minute quick start for precise mode

To adapt your own class, start with [Convert my own class to GCLab](playground/convert-my-own-class.md) and its [runnable list template](playground/template_blank.cpp). The [eight self-checking examples and Windows output](results/windows-template-and-examples.txt) cover self-references, deep chains, automatic collection, global roots, weak observers, verification, overlapping cycles and shared children.

Open a terminal in this folder. The Windows scripts use `g++` on PATH. Each script recompiles the specified source so edits take effect immediately.

```bat
test.bat
run.bat playground\my_code.cpp
bench.bat
check.bat tools\unused_sample.cpp
```

In PowerShell, prefix each script name with `.\`. The playground writes `heap.dot` before collection and `collections.csv` after its final sweep. The benchmark prints a table and an ASCII plot, and writes `benchmarks.csv`. Generated files go in the current working directory. The playground and tools need only the C++ standard library.

1. Open [the editable playground](playground/my_code.cpp). Its `Item` class reports each strong outgoing reference in `trace()`.
2. Follow **Session → Doc → Cache**. Doc and Cache have already lost their external handles. A weak observer lets you ask about Cache without keeping it alive.
3. Follow **Draft ↔ Undo**. The first dry run finds a path into the cycle through Draft's root. The program then calls `draft.reset()`. The second dry run lists precisely the two IDs saved immediately before the edit. The playground returns an error if its prediction disagrees with the collector.
4. Try keeping Draft's root. Change the second prediction to an empty vector and rerun. Try removing a single edge, dropping Session, or adding a self-loop. Update your prediction for each change.
5. Run the experiments and explain why the complete binary tree creates a much larger worklist for BFS. The full original console output is in the [playground transcript](results/windows-playground.txt) and [benchmark transcript](results/windows-bench.txt).

To use another file, keep this project's `include` directory on the compiler's include path. Include `<gclab/gclab.hpp>`, derive managed types publicly and nonvirtually from `gc::GCObject`, and override `void trace(gc::Visitor&) const`. A type with no outgoing fields can leave the trace body empty. See the [one-field example type](examples/item.hpp).

### Build alternatives

```bat
g++ -std=c++17 -O2 -Iinclude playground\my_code.cpp -o my_code.exe
my_code.exe
```

On Linux or WSL, run `make test`, `make run`, `make bench` or `make examples`. To check memory safety with GCC, run `sh tools/sanitize.sh`. This builds and executes the tests, playground, all examples and benchmark with AddressSanitizer and UndefinedBehaviorSanitizer. Leak detection is enabled. Each instrumented program's stdout is saved in `build/sanitizers/`.

```sh
cmake -S . -B build/cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build/cmake --config Release
ctest --test-dir build/cmake -C Release --output-on-failure
```

For MSVC, use a Visual Studio Developer Command Prompt with the C++ workload and a modern C++17 toolset. The CMake target enables the conforming preprocessor for the allocation macros. A direct build command is `cl /std:c++17 /Zc:preprocessor /EHsc /O2 /Iinclude playground\my_code.cpp`. See the validation record below for the toolchains actually exercised.

## API

| Operation | Meaning |
| --- | --- |
| `GC_NEW(T, args...)`, `GC_NEW_NAMED("tag", T, args...)` | Construct T and return a registered external root. Both macros capture the source file and line. Constructor arguments are optional. |
| `gc::gc_new<T>(args...)` | Function form. Uses the compiler's RTTI type name and a generic allocation site. |
| `gc::gc_ptr<T>` | Strong external handle. Copying adds a root. Moving transfers its position. Destruction or `reset()` removes it in O(1). |
| `gc::member_ptr<T>` | Strong on-heap reference. Assign from a root and pass the field to `visitor.visit(field)`. A container of fields must visit each element. |
| `gc::weak_gc_ptr<T>` | Observer constructed from a root. Becomes null before its target's destructor runs. |
| `gc::configure(minimum, k, automatic)` | Set the collection threshold policy. The minimum must be positive and k at least two. Set automatic to false for manual experiments. |
| `gc::set_strategy(gc::Strategy::DFS)` or `BFS` | Choose the worklist discipline for subsequent collections. |
| `gc::collect()` | Mark and sweep. Returns live/freed counts and bytes, peak pending objects, strategy, pause in microseconds and next threshold. |
| `gc::report_heap()` | Print the object's ID, type, tag, payload bytes, source site, collection age and reachability. |
| `gc::analyze()` | Dry run. List and return unreachable IDs in allocation order and print garbage cycles. Ages, ownership and collection count stay intact. |
| `gc::why_alive(handle)` | Explain a shortest strong path from any registered root. Accepts a root, a member, a weak observer or a valid managed pointer. |
| `gc::report_retention(top)` | Rank root handles by exclusively reachable bytes and show their exclusive object counts. Duplicate handles count as distinct roots. |
| `gc::report_idle(epochs)` | Print reachable objects with no observed wrapper arrow access for at least this many completed collections. |
| `gc::report_sites(top)` | Rank allocation sites by total requested bytes and count. Print outstanding-to-freed and survival-event-to-free-event ratios. An object contributes one survival event on each collection it survives. |
| `gc::totals()` | Current objects and bytes, lifetime peak bytes, cumulative allocated/freed bytes and completed collections. |
| `gc::export_dot(path)`, `gc::export_csv(path)` | Write the current directed heap graph, coloured by reachability, or the accumulated collection log. File errors raise exceptions. |
| `gc::verify()`, `gc::set_verify(true)` | Scan inline object storage for possible unreported pointer fields. Return a warning count for an explicit scan, or scan before each collection. |
| `gc::set_log_level(...)`, `gc::set_color(true)` | Choose `gc::LogLevel::quiet`, `summary`, `verbose` or `trace`. ANSI colour is opt-in. The environment variable `GC_LOG` also sets the initial level. |

Most text reports accept an optional `std::ostream&` as their last argument. Tests use this to check both computed sets and printed explanations. To follow every allocation, mark, scanned field and free in Command Prompt, run `set GC_LOG=trace` before `run.bat playground\my_code.cpp`. In PowerShell, use `$env:GC_LOG = 'trace'`. The automatic exit summary lists outstanding allocations and totals before releasing the remaining heap. Quiet mode suppresses automatic logs and the exit summary. Explicitly requested reports still print.

## Viva explanations

**How does the collector decide what is garbage?** Treat each object as a vertex and each declared member reference as a directed edge. Roots are the application's starting points. Mark each object the first time it enters a worklist. Take one object out, inspect its fields and add any newly discovered targets. When the worklist empties, inspect the allocation list. Every unmarked allocation can be reclaimed. Marking on entry makes a cycle terminate.

**How does `why_alive` find a shortest explanation?** Start a breadth-first search from all roots at once. For each newly reached object, remember which object first led to it. BFS explores paths one edge long before paths two edges long, so a first discovery uses the fewest edges. Follow those remembered parents backwards from Cache and reverse the result to print **Session → Doc → Cache**. Asking through a weak observer matters. Holding Cache in its own root would give the honest, shorter answer **root Cache**. Ties depend on root and field enumeration order.

**Why are Draft and Undo reported together?** First remove reachable objects from consideration. On the remaining graph, iterative Tarjan search assigns a discovery number, keeps unfinished vertices on a stack, and tracks the earliest active discovery each branch can reach. When a vertex closes a strongly connected component, pop that component. Every member can reach every other member. A component of two or more objects contains a cycle. A singleton counts only if it points to itself. A dead object downstream of a cycle can be reclaimed without belonging to the cycle. For groups larger than two, the output lists members rather than inventing a direct arrow between every pair.

**What does retention mean?** For each object, propagate the identity of the first root that reaches it. When a different root reaches the same object, mark its ownership as shared and propagate that change to its descendants. A vertex changes at most twice. Sum only uniquely owned objects and their payload bytes. This answers which objects would lose all root paths if a particular root handle disappeared while the graph otherwise stayed fixed.

## Correctness and complexity

The heap links allocation records intrusively. Roots use a separate intrusive doubly linked list. Both DFS and BFS use an explicit deque. DFS removes the newest pending object, while BFS removes the oldest. The sweep detaches dead records using their existing list links. It clears weak observers, invokes **all** dead-object destructors, then releases their storage in a second pass. Surviving objects keep stable addresses. A mark-phase exception clears partial marks so the application can retry.

**Soundness.** A root provides a path of length zero. Marking a reported target extends an already established path by one edge. Therefore every marked object is reachable.

**Completeness.** If a reachable vertex were unmarked, a shortest path to it would have a first unmarked vertex. Its predecessor is marked, eventually processed, and reports the connecting field. That visit must discover the vertex. Thus the unmarked set is exactly the unreachable set under the reference contract below.

Let R be the number of registered external handles, N all allocated objects, L the number of reachable objects, and E_L the number of field slots inspected on those reachable objects. Repeated and null fields still require inspection.

| Operation | Time | Auxiliary space |
| --- | --- | --- |
| Seed and mark | O(R + L + E_L) | O(L) pending pointers |
| Sweep | O(N) plus weak clearing, destructor and debug-poison work | O(1) extra list storage |
| Whole ordinary collection | O(R + N + E_L) under bounded cleanup costs | O(L) worklist plus constant summary |
| Reports using a complete graph snapshot | Expected O(R + N + E), where E includes garbage edges | O(R + N + E) |
| Tarjan search within the snapshot | O(U + E_U) on U unreachable objects and their scanned edges, plus the outer scan of N objects | O(N) for indices, flags and iterative stacks |
| Exclusive retention with ranking | Expected O(R + N + E + R log R) | O(R + N + E) |

For unrestricted weak observers, add O(W_dead) to collection time for clearing observers of dead targets. Debug poisoning also costs O(B_dead) for the bytes overwritten. Arbitrarily expensive destructors, verification, formatted tracing and I/O are additional costs. The worklist bound excludes persistent heap metadata, one record per allocation site and the saved log entry per completed collection. Payload statistics use `sizeof(T)`. They exclude wrapper registration records, allocator overhead and secondary buffers owned by objects such as vectors.

**Amortized argument.** Suppose a completed collection leaves L objects. The next automatic threshold is T = max(T_min, kL), k ≥ 2. Collection occurs before the next allocation when the heap already contains T objects. At least T − L ≥ T(1 − 1/k) ≥ T/2 allocations separate these collections. If each object reports at most d slots, R = O(T), and cleanup work is bounded per object, a collection costs at most c(1 + d)T for a suitable constant c. Charging it to those allocations gives O((1 + d)k/(k − 1)) collector work per allocation, or O(1 + d), conventionally O(d) for d ≥ 1. A single allocation can still pause for the full collection. This argument covers automatically triggered collection overhead. Constructors, allocation-site map lookups and repeated manual collections have their own costs.

Larger k gives more room for new allocations and can reduce the number of collections. It can also increase peak managed bytes. The elapsed-time winner depends on the workload and machine. Compare the measured counts, bytes and times in the benchmark output.

## Interpreting the experiments

* **Reference counting.** Each workload allocates independent pairs. The cyclic version adds a strong back-edge. External owners leave scope. Weak observers count survivors in both implementations. The timer covers construction and ownership release, plus one final sweep for GCLab. Counting survivors and breaking the retained shared-pointer cycles happen afterwards.
* **Scaling.** Build a rooted chain outside the timed interval. Repeat ordinary collections on the unchanged graph and divide the elapsed wall time by the number of collections. These rows report mean microseconds per collection.
* **Worklist space.** Use both strategies on the same complete binary tree and compare the maximum number of pending pointers. Space counts are independent of timing resolution.
* **Thresholds.** Keep a set of objects rooted while allocating temporaries. Sample peak managed payload, include the final manual sweep in the collection count, and time the entire workload. The terminal plot places measured peak bytes on the horizontal axis and workload time on the vertical axis.
* **Clock resolution.** All timing uses the standard monotonic clock. An individual short Windows pause can print `0 us` when it finishes within a timer tick. The batched timing experiment helps measure shorter operations.

## Scope and limitations

GCLab traces a single thread and a single managed heap. Every strong external reference must have a registered root. Every strong member field must appear in its owner's trace method. Trace methods may enumerate fields only. A raw pointer obtained through `get()` needs a rooted path across every possible collection, including one triggered by a later allocation. When its target is reclaimed, the raw pointer dangles. A weak observer safely becomes null. A root placed inside a managed object registers as an external owner and can unintentionally retain a cycle.

Build a managed object before linking it to other newly allocated objects. Managed constructors, trace methods and finalizers may not re-enter the heap to allocate or collect. Destructors release their own resources and must never dereference another managed object. Automatic collection can run between ordinary application allocations. The toolkit gives no collection deadline or hard real-time guarantee.

The optional byte verifier compares aligned pointer-sized words in each managed object's inline representation with current managed addresses and visited field locations. Ordinary integer data can coincide with an address. An omitted field in a vector's external buffer can escape this scan. Treat warnings as leads for inspection. In debug builds, the heap poisons destroyed payloads immediately before releasing storage and guards repeated finalization. A stale raw pointer remains unsafe. Use `-DGCLAB_DEBUG=0` to disable poisoning and `-DGCLAB_TRACK_IDLE=0` to compile out access-epoch tracking. Use identical definitions in every translation unit.

An *idle* report means no observed wrapper `operator->` access for the selected number of collections. Access through a borrowed raw pointer is invisible. An *outstanding* object is still allocated at automatic shutdown reporting time. It may have been deliberately retained, or the last root may simply have left scope after the previous collection. Only the programmer can determine whether that retention is a logical leak.

`check.bat` is a separate **heuristic pre-run check**. It compiles a translation unit with unused-variable, unused-function and unused-parameter diagnostics, prints the diagnostics, counts warning lines and preserves the compiler's exit status. It cannot establish whole-program usage across external entry points, callbacks and other translation units. A parser-based call graph using libclang would be a separate extension. GCLab's runtime only sees registered heap objects and reported fields.

## Existing approaches

* **std::shared_ptr** ties lifetime to a strong owner count. Two mutually owning objects can keep each other's counts positive after external owners leave. The benchmark measures this using weak observers and explicitly breaks the experimental cycles after counting them. A weak back-edge is appropriate when it matches the application's ownership model.
* **Boehm–Demers–Weiser** provides conservative garbage collection for C and C++. GCLab's explicit roots and fields make the tracing decision explainable for a classroom exercise. [BDWGC repository](https://github.com/bdwgc/bdwgc)
* **Oilpan / cppgc** knows the heap layout precisely, handles the native stack conservatively, and offers persistent handles for roots outside the stack. Its production implementation supports incremental and concurrent work. GCLab borrows the separation of roots and heap members and uses explicit registration for every external root. [V8's Oilpan article](https://v8.dev/blog/oilpan-library) · [cppgc reference implementation](https://github.com/oilpan-gc/cppgc)

## Project contents

| Location | Contents |
| --- | --- |
| [Single header](include/gclab/gclab.hpp) | Collector, pointer types, reporters, verifier and exports |
| [Playground](playground/my_code.cpp) | Editable program with an exact garbage-set prediction |
| [Examples](examples) | Detached cycle, shortest path, weak observer, exclusive retention, idle tracking, missing-field verification and shutdown reporting |
| [Tests](tests/tests.cpp) | Independent integer adjacency-list oracle, lifetime and reporting assertions, deep-chain stress case |
| [Benchmarks](bench/benchmarks.cpp) | Paired ownership, scaling, worklist and threshold experiments |
| [Tools](tools) | Intentional compiler-warning sample and sanitizer runner |
| [Results](results) | Actual transcripts and sample exports from this machine |

## Validation record

I ran the Windows batch scripts on this machine with MinGW GCC 6.3.0. I also built and ran the source in Ubuntu on WSL with GCC 15.2 and Clang 21.1.8. Testing the optimized Clang build exposed stale registration links when vectors relocated pointer handles. The corrected move operation transfers the old handle's exact list position and updates both neighbours. The verification files below come from the corrected build. MSVC compilation remains unverified because this machine has no Visual C++ compiler installation.

Selected lines from the actual Windows runs follow.

```text
[GC] analyze: 5 objects, 5 reachable, 0 unreachable
[GC] why_alive Cache#3: root Session#1 -> Doc#2 -> Cache#3
[GC] analyze: 5 objects, 3 reachable, 2 unreachable
  UNREACHABLE  Draft#4  20 B  alloc playground\my_code.cpp:24
  UNREACHABLE  Undo#5  20 B  alloc playground\my_code.cpp:25
  garbage cycle: Draft#4 <-> Undo#5
PASS independent BFS oracle: 1000 seeds x DFS/BFS = 2000 exact sets
PASS 1000000-node chain: DFS/BFS peak 1, 1000000 reclaimed
```

Selected benchmark rows from `bench.bat` are reproduced below. Shorter times in another run are entirely possible. The survivors and worklist counts follow from the graph and traversal order.

```text
workload        mode        objects   worklist   peak_bytes   collects   survivors       time_us
cyclic pairs    shared_ptr    20000          -            -          0       20000       5458.00
cyclic pairs    GCLab         20000          -            -          1           0      42779.00
binary tree     DFS            4095         12            -        100        4095        257.10
binary tree     BFS            4095       2048            -        100        4095        293.10
threshold       k=2          100256          -         8192        394         256     145025.00
threshold       k=4          100256          -        16384        133         256     118884.00
threshold       k=8          100256          -        32768         58         256     147285.00
```

For this run, raising k from 2 to 8 reduced collections from 394 to 58 and raised peak payload from 8,192 B to 32,768 B. Factor 4 had the lowest measured elapsed time among these three choices. The paired-object rows also show the cost of runtime tracing and instrumentation. Compare timings within the documented workload.

The Windows oracle checked the exact dry-run IDs, survivor identities through weak observers, and freed counts. The Clang CMake run passed all nine registered tests. GCC's ASan/UBSan run completed the test suite, playground, seven examples and benchmarks. Valgrind Memcheck reported zero errors and zero bytes still allocated at exit for each of those ten programs. The intentional unused-declaration example produced three compiler warnings. Complete output and exported data follow.

* [Windows tests](results/windows-tests.txt), [Windows playground](results/windows-playground.txt), [compiler diagnostics](results/compiler-check.txt)
* [Windows benchmark output and plot](results/windows-bench.txt), [benchmark CSV](results/benchmarks.csv), [collection log](results/collections.csv), [heap graph](results/heap.dot)
* [Clang CTest](results/clang-ctest.txt), [GCC Make tests](results/gcc-make.txt), [tests with idle tracking and poisoning disabled](results/idle-off.txt)
* [AddressSanitizer and UndefinedBehaviorSanitizer](results/sanitizers.txt), [Valgrind Memcheck](results/valgrind.txt)
