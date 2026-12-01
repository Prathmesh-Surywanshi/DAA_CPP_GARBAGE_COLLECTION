(function app() {
  "use strict";
  const $ = (id) => document.getElementById(id);
  const presets = [
    {
      name: "Detached cycle",
      names: [
        "Session",
        "Document",
        "Toolbar",
        "Buffer",
        "Draft",
        "Undo",
        "Scratch",
      ],
      roots: [1],
      edges: [
        [1, 2],
        [1, 3],
        [2, 4],
        [5, 6],
        [6, 5],
      ],
      pos: [
        [102, 132],
        [299, 64],
        [300, 196],
        [524, 64],
        [506, 236],
        [692, 236],
        [105, 278],
      ],
    },
    {
      name: "Shared child",
      names: ["Scene", "Left view", "Right view", "Texture"],
      roots: [1],
      edges: [
        [1, 2],
        [1, 3],
        [2, 4],
        [3, 4],
      ],
      pos: [
        [107, 170],
        [370, 78],
        [370, 260],
        [648, 170],
      ],
    },
    {
      name: "Rooted cycle",
      names: ["Window", "Panel", "Button", "Cache"],
      roots: [1],
      edges: [
        [1, 2],
        [2, 3],
        [3, 1],
        [4, 4],
      ],
      pos: [
        [106, 178],
        [310, 75],
        [457, 248],
        [665, 105],
      ],
    },
    {
      name: "Two roots",
      names: ["Editor", "Player", "Preview", "Image", "Sound", "Temp"],
      roots: [1, 2],
      edges: [
        [1, 3],
        [2, 3],
        [3, 4],
        [2, 5],
      ],
      pos: [
        [98, 66],
        [98, 246],
        [337, 95],
        [596, 95],
        [337, 253],
        [597, 253],
      ],
    },
    {
      name: "Deep chain",
      names: ["Head", "Link B", "Link C", "Link D", "Tail"],
      roots: [1],
      edges: [
        [1, 2],
        [2, 3],
        [3, 4],
        [4, 5],
      ],
      pos: [
        [90, 92],
        [286, 92],
        [486, 92],
        [486, 238],
        [685, 238],
      ],
    },
    {
      name: "No roots",
      names: ["Orphan", "Child", "Loop"],
      roots: [],
      edges: [
        [1, 2],
        [2, 3],
        [3, 3],
      ],
      pos: [
        [128, 170],
        [392, 170],
        [647, 170],
      ],
    },
  ];
  const limit = 16;
  let graph,
    selected = 1,
    replay = null,
    cursor = 0,
    timer = null,
    version = 0,
    loading = false,
    fault = "";
  function option(value, label) {
    return new Option(label, value);
  }
  presets.forEach((p, i) => $("preset").add(option(i, p.name)));
  function halt() {
    clearInterval(timer);
    timer = null;
  }
  async function post(path, payload) {
    const response = await fetch("/api/" + path, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(payload),
    });
    if (!response.ok)
      throw new Error("The native engine could not finish this request.");
    return response.json();
  }
  function restore() {
    const p = presets[+$("preset").value];
    graph = JSON.parse(JSON.stringify(p));
    selected = 1;
    refresh();
  }
  async function refresh() {
    halt();
    const token = ++version;
    replay = null;
    cursor = 0;
    loading = true;
    fault = "";
    draw();
    try {
      const result = await post("trace", {
        nodes: graph.names.length,
        edges: graph.edges,
        roots: graph.roots,
        order: $("order").value,
      });
      if (token === version) replay = result;
    } catch (error) {
      if (token === version) fault = error.message;
    } finally {
      if (token === version) {
        loading = false;
        draw();
      }
    }
  }
  function describe([kind, from, to, fresh]) {
    const name = graph.names[to - 1],
      source = graph.names[from - 1];
    switch (kind) {
      case "root":
        return `Seed ${name} from an external root.`;
      case "visit":
        return `Visit ${name} and inspect its references.`;
      case "edge":
        return `${source} → ${name}. ${fresh ? "Mark and add to the worklist." : "Already marked. Skip."}`;
      case "keep":
        return `Keep ${name}. It is reachable.`;
      case "free":
        return `Reclaim ${name}. No root reaches it.`;
    }
  }
  function state() {
    const marked = new Set(),
      freed = new Set(),
      pending = [];
    let peak = 0;
    for (let i = 0; i < cursor; i++) {
      const [kind, , to, fresh] = replay.events[i];
      if (fresh) {
        marked.add(to);
        pending.push(to);
        peak = Math.max(peak, pending.length);
      }
      if (kind === "visit") {
        if ($("order").value === "dfs") pending.pop();
        else pending.shift();
      }
      if (kind === "free") freed.add(to);
    }
    if ($("order").value === "dfs") pending.reverse();
    return { marked, freed, pending, peak };
  }
  function svg(tag, attrs, content) {
    const el = document.createElementNS("http://www.w3.org/2000/svg", tag);
    Object.entries(attrs).forEach(([k, v]) => el.setAttribute(k, v));
    if (content !== undefined) el.textContent = content;
    return el;
  }
  function boundary(p, t) {
    const dx = t[0] - p[0],
      dy = t[1] - p[1];
    const ratio = Math.min(
      64 / Math.max(0.001, Math.abs(dx)),
      25 / Math.max(0.001, Math.abs(dy)),
    );
    return [p[0] + dx * ratio, p[1] + dy * ratio];
  }
  function path(a, b, reverse) {
    if (a === b)
      return `M ${a[0] - 24},${a[1] - 25} C ${a[0] - 58},${a[1] - 79} ${a[0] + 58},${a[1] - 79} ${a[0] + 24},${a[1] - 26}`;
    const dx = b[0] - a[0],
      dy = b[1] - a[1],
      len = Math.hypot(dx, dy);
    const bend = reverse ? 42 : 0;
    const ctrl = [
      (a[0] + b[0]) / 2 - (dy * bend) / len,
      (a[1] + b[1]) / 2 + (dx * bend) / len,
    ];
    return `M ${boundary(a, ctrl)} Q ${ctrl} ${boundary(b, ctrl)}`;
  }
  function drawGraph(s, event) {
    const board = $("graph");
    board.replaceChildren();
    board.setAttribute(
      "viewBox",
      `0 0 780 ${Math.max(340, ...graph.pos.map((p) => p[1] + 58))}`,
    );
    const defs = svg("defs", {});
    for (const [id, color] of [
      ["arrow", "#8aa39e"],
      ["activeArrow", "#00675c"],
    ]) {
      const marker = svg("marker", {
        id,
        viewBox: "0 0 10 10",
        refX: 10,
        refY: 5,
        markerWidth: 7,
        markerHeight: 7,
        orient: "auto",
      });
      marker.append(svg("path", { d: "M0,0 L10,5 L0,10 z", fill: color }));
      defs.append(marker);
    }
    board.append(defs);
    for (const [a, b] of graph.edges) {
      const hot =
        event && event[0] === "edge" && event[1] === a && event[2] === b;
      const reverse = graph.edges.some((e) => e[0] === b && e[1] === a);
      board.append(
        svg("path", {
          d: path(graph.pos[a - 1], graph.pos[b - 1], reverse),
          class:
            "wire" +
            (hot ? " hot" : "") +
            (s.freed.has(a) || s.freed.has(b) ? " gone" : ""),
          "marker-end": `url(#${hot ? "activeArrow" : "arrow"})`,
        }),
      );
    }
    graph.names.forEach((name, i) => {
      const id = i + 1,
        [x, y] = graph.pos[i],
        root = graph.roots.includes(id);
      const status = s.freed.has(id)
        ? "freed"
        : s.marked.has(id)
          ? "marked"
          : "";
      const node = svg("g", {
        class: `node ${status} ${selected === id ? "selected" : ""} ${event && event[2] === id ? "active" : ""}`,
        transform: `translate(${x},${y})`,
        tabindex: 0,
        role: "button",
        "aria-label": `${name}, object ${id}${root ? ", external root" : ""}, ${status || "allocated"}`,
        "aria-pressed": selected === id,
      });
      node.append(
        svg("rect", { x: -64, y: -25, width: 128, height: 50, rx: 8 }),
        svg(
          "text",
          { x: -51, y: -5, class: "id" },
          `OBJ ${String(id).padStart(2, "0")}`,
        ),
        svg("text", { x: -51, y: 14 }, name),
      );
      if (root) node.append(svg("text", { x: 39, y: 4, class: "flag" }, "⚑"));
      const pick = () => {
        selected = id;
        draw();
      };
      node.onclick = pick;
      node.onkeydown = (e) => {
        if (e.key === "Enter" || e.key === " ") {
          e.preventDefault();
          pick();
          $("graph").querySelectorAll("g.node")[i].focus();
        }
      };
      board.append(node);
    });
  }
  function inspect() {
    $("objname").textContent = graph.names[selected - 1];
    $("objid").textContent = `Object #${String(selected).padStart(2, "0")}`;
    $("root").checked = graph.roots.includes(selected);
    const refs = graph.edges.filter((e) => e[0] === selected);
    $("outgoing").replaceChildren();
    if (!refs.length) {
      const msg = document.createElement("span");
      msg.className = "empty";
      msg.textContent = "No outgoing references";
      $("outgoing").append(msg);
    }
    for (const edge of refs) {
      const row = document.createElement("div"),
        remove = document.createElement("button");
      row.className = "ref";
      row.textContent = graph.names[edge[1] - 1];
      remove.textContent = "×";
      remove.setAttribute(
        "aria-label",
        "Remove reference to " + row.textContent,
      );
      remove.onclick = () => {
        graph.edges = graph.edges.filter((e) => e !== edge);
        refresh();
      };
      row.append(remove);
      $("outgoing").append(row);
    }
    const target = $("target"),
      previous = target.value;
    target.replaceChildren();
    graph.names.forEach((name, i) => {
      if (!refs.some((e) => e[1] === i + 1))
        target.add(option(i + 1, name + (selected === i + 1 ? " (self)" : "")));
    });
    if (Array.from(target.options).some((o) => o.value === previous))
      target.value = previous;
    target.disabled = $("link").disabled = !target.options.length;
    $("add").disabled = graph.names.length >= limit;
  }
  function draw() {
    const event = cursor ? replay.events[cursor - 1] : null,
      s = state(),
      total = replay?.events.length || 0;
    const complete = !!replay && cursor === total;
    drawGraph(s, event);
    inspect();
    $("worklabel").textContent =
      $("order").value === "dfs" ? "DFS stack" : "BFS queue";
    $("pending").textContent = s.pending.length
      ? "Next: " + s.pending.map((id) => graph.names[id - 1]).join(" → ")
      : "Empty";
    $("phase").textContent = fault
      ? "Offline"
      : complete
        ? "Complete"
        : cursor
          ? ["keep", "free"].includes(event[0])
            ? "Sweeping"
            : "Marking"
          : "Ready";
    $("run").textContent = timer
      ? "Ⅱ  Pause"
      : complete
        ? "↻  Replay"
        : "▶  Run collection";
    $("run").disabled = loading || !total;
    $("step").disabled = loading || !total || complete;
    $("reset").disabled = !cursor && !timer;
    $("narration").textContent =
      fault ||
      (loading
        ? "Preparing native trace…"
        : event
          ? describe(event)
          : "Ready. Predict which objects will survive.");
    $("position").textContent = `${cursor} / ${total}`;
    $("progress").max = total || 1;
    $("progress").value = cursor;
    const metrics = [
      ["Objects on heap", graph.names.length - s.freed.size],
      ["Marked reachable", s.marked.size],
      ["Reclaimed", s.freed.size],
      ["Peak worklist", s.peak],
    ];
    $("metrics").innerHTML = metrics
      .map(
        ([label, value]) =>
          `<div class="metric"><span class="caption">${label}</span><strong>${value}</strong></div>`,
      )
      .join("");
    $("logcount").textContent = `· ${cursor} events`;
    $("eventlog").replaceChildren();
    for (const item of (replay?.events || []).slice(0, cursor)) {
      const li = document.createElement("li");
      li.textContent = describe(item);
      $("eventlog").append(li);
    }
  }
  function advance() {
    if (!replay) return;
    if (cursor < replay.events.length) cursor++;
    if (cursor === replay.events.length) halt();
    draw();
  }
  $("step").onclick = () => {
    halt();
    advance();
  };
  $("run").onclick = () => {
    if (timer) {
      halt();
      draw();
      return;
    }
    if (cursor >= replay.events.length) cursor = 0;
    timer = setInterval(advance, 420);
    advance();
  };
  $("reset").onclick = () => {
    halt();
    cursor = 0;
    draw();
  };
  $("preset").onchange = restore;
  $("restore").onclick = restore;
  $("order").onchange = refresh;
  $("root").onchange = () => {
    graph.roots = graph.roots.includes(selected)
      ? graph.roots.filter((id) => id !== selected)
      : [...graph.roots, selected];
    refresh();
  };
  $("link").onclick = () => {
    graph.edges.push([selected, +$("target").value]);
    refresh();
  };
  $("add").onclick = () => {
    selected = graph.names.push("Object " + (graph.names.length + 1));
    graph.pos = graph.names.map((_, i) => [
      100 + (i % 4) * 190,
      77 + Math.floor(i / 4) * 98,
    ]);
    refresh();
  };
  for (const tab of document.querySelectorAll("[data-tab]"))
    tab.onclick = () => {
      halt();
      draw();
      document
        .querySelectorAll(".page")
        .forEach((p) => (p.hidden = p.id !== tab.dataset.tab));
      document.querySelectorAll("[data-tab]").forEach((t) => {
        t.classList.toggle("active", t === tab);
        if (t === tab) t.setAttribute("aria-current", "page");
        else t.removeAttribute("aria-current");
      });
    };
  const fmt = (n) =>
    Number(n).toLocaleString("en-US", { maximumFractionDigits: 2 });
  function card(title, desc, head, rows) {
    return `<article class="panel note"><h2>${title}</h2><p>${desc}</p><table><thead><tr>${head.map((v) => `<th>${v}</th>`).join("")}</tr></thead><tbody>${rows.map((row) => `<tr>${row.map((v) => `<td>${v}</td>`).join("")}</tr>`).join("")}</tbody></table></article>`;
  }
  $("bench").onclick = async () => {
    $("bench").disabled = true;
    $("benchstatus").textContent = "Measuring C++ workloads…";
    try {
      const r = await post("bench", {}),
        c = r.cycle;
      $("benchresults").innerHTML = [
        card(
          "Chain scaling",
          "Median collection pause across five freshly built chains. Allocation and graph setup are outside the timer.",
          ["Objects", "Fields scanned", "Pause (ms)"],
          r.chains.map((s) => [
            fmt(s.before),
            fmt(s.edges),
            fmt(s.micros / 1000),
          ]),
        ),
        card(
          "Stack or queue?",
          "Both traversals visit the same 4,095-node complete binary tree. Peak worklist counts pending objects.",
          ["Traversal", "Survivors", "Peak worklist"],
          Object.entries(r.tree).map(([k, s]) => [
            k.toUpperCase(),
            fmt(s.live),
            fmt(s.frontier),
          ]),
        ),
        card(
          "Threshold trade-off",
          "256 persistent objects and 25,000 temporary allocations. Collection count includes the final manual sweep.",
          ["Growth k", "Collections", "Peak objects", "Total GC (ms)"],
          r.thresholds.map((s) => [
            s.factor,
            s.cycles,
            fmt(s.peak),
            fmt(s.micros / 1000),
          ]),
        ),
        card(
          "Cycle retention",
          "Two objects reference each other. Drop both external owners and count the survivors. The test breaks the shared cycle after measurement.",
          ["Strategy", "Survivors"],
          [
            ["std::shared_ptr", c.sharedRetained],
            ["Heaplab mark-sweep", c.gcRetained],
          ],
        ),
      ].join("");
      $("benchstatus").textContent =
        "Measured on this computer · C++ engine · Event recording disabled";
    } catch (e) {
      $("benchstatus").textContent = e.message;
    } finally {
      $("bench").disabled = false;
    }
  };
  restore();
})();
