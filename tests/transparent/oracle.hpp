#pragma once
#include <cstddef>
#include <cstdio>

// Ground truth is the fixture author's integer graph. No memory scanning or tracker edges.
template <std::size_t N>
int compare_graph(const char *name, const std::size_t (&ids)[N], const bool (&roots)[N],
                  const bool (&edges)[N][N]) {
    bool reached[N]{};
    std::size_t queue[N]{}, head = 0, tail = 0;
    for (std::size_t i = 0; i < N; ++i)
        if (roots[i]) {
            reached[i] = true;
            queue[tail++] = i;
        }
    while (head < tail) {
        auto v = queue[head++];
        for (std::size_t w = 0; w < N; ++w)
            if (edges[v][w] && !reached[w]) {
                reached[w] = true;
                queue[tail++] = w;
            }
    }
    bool match = true;
    std::printf("[oracle] %s", name);
    for (std::size_t i = 0; i < N; ++i) {
        auto status = gclab::last_status(ids[i]);
        bool same = ids[i] && status == (reached[i] ? gclab::Status::reachable : gclab::Status::unreachable);
        std::printf(" #%" PRIuPTR "=%c/%c", (std::uintptr_t)ids[i], reached[i] ? 'R' : 'U',
                    status == gclab::Status::reachable     ? 'R'
                    : status == gclab::Status::unreachable ? 'U'
                                                           : '?');
        match = match && same;
    }
    std::printf(" (expected/observed) %s\n", match ? "MATCH" : "MISMATCH");
    return match ? 0 : 1;
}
