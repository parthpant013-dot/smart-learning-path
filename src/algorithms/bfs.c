/* bfs.c - breadth-first search over the prerequisite graph. */
#include "algorithms.h"

/* The output array doubles as the BFS queue, so no extra allocation is needed. */
static int bfs_walk(const Graph *g, int start, bool forward, const bool *blocked,
                    int *nodes, int *depth, int max) {
    if (!g || !g->topics || !nodes || !depth) return -1;
    if (start < 0 || start >= g->topic_count || max < g->topic_count) return -1;
    if (blocked && blocked[start]) return 0;

    bool seen[MAX_TOPICS] = { false };
    int head = 0, tail = 0;
    nodes[tail] = start; depth[tail] = 0; tail++;
    seen[start] = true;

    while (head < tail) {
        int u = nodes[head], d = depth[head];
        head++;
        const Topic *t = &g->topics[u];
        int cnt        = forward ? t->dependent_count : t->prereq_count;
        const int *adj = forward ? t->dependents : t->prereqs;
        for (int k = 0; k < cnt; k++) {
            int v = adj[k];
            if (seen[v] || (blocked && blocked[v])) continue;
            seen[v] = true;
            nodes[tail] = v; depth[tail] = d + 1; tail++;
        }
    }
    return tail;
}

int bfs_prereq_closure(const Graph *g, int start, const bool *known,
                       int *nodes, int *depth, int max) {
    return bfs_walk(g, start, false, known, nodes, depth, max);
}

int bfs_dependents(const Graph *g, int start, int *nodes, int *depth, int max) {
    int n = bfs_walk(g, start, true, NULL, nodes, depth, max);
    if (n <= 0) return n;
    /* drop `start` (always first) so only unlocked topics are returned */
    for (int i = 1; i < n; i++) { nodes[i - 1] = nodes[i]; depth[i - 1] = depth[i]; }
    return n - 1;
}
