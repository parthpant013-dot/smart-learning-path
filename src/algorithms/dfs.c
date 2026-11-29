/* dfs.c - depth-first search: cycle detection and prerequisite levels. */
#include "algorithms.h"

enum { WHITE = 0, GRAY = 1, BLACK = 2 };

typedef struct {
    const Graph *g;
    int color[MAX_TOPICS];
    int path[MAX_TOPICS];   /* current DFS stack */
    int plen;
    int *cycle;
    int *clen;
} CycleState;

/* Follows "requires" edges. Meeting a GRAY node means we came back to a topic
 * that is still being explored, i.e. a cycle; the stack holds the cycle path. */
static int cycle_visit(CycleState *s, int u) {
    s->color[u] = GRAY;
    s->path[s->plen++] = u;
    const Topic *t = &s->g->topics[u];
    for (int k = 0; k < t->prereq_count; k++) {
        int v = t->prereqs[k];
        if (s->color[v] == GRAY) {
            int pos = 0, n = 0;
            while (s->path[pos] != v) pos++;
            for (int i = pos; i < s->plen; i++) s->cycle[n++] = s->path[i];
            s->cycle[n++] = v;
            *s->clen = n;
            return 1;
        }
        if (s->color[v] == WHITE && cycle_visit(s, v)) return 1;
    }
    s->color[u] = BLACK;
    s->plen--;
    return 0;
}

int dfs_detect_cycle(const Graph *g, int *cycle, int max, int *cycle_len) {
    if (cycle_len) *cycle_len = 0;
    if (!g || !g->topics || !cycle || !cycle_len || max < g->topic_count + 1) return 0;
    CycleState s = { .g = g, .cycle = cycle, .clen = cycle_len };
    for (int u = 0; u < g->topic_count; u++)
        if (s.color[u] == WHITE && cycle_visit(&s, u)) return 1;
    return 0;
}

static int level_visit(const Graph *g, int u, int *level) {
    if (level[u] >= 0) return level[u];
    int best = 0;
    const Topic *t = &g->topics[u];
    for (int k = 0; k < t->prereq_count; k++) {
        int l = level_visit(g, t->prereqs[k], level) + 1;
        if (l > best) best = l;
    }
    return level[u] = best;
}

int dfs_compute_levels(const Graph *g, int *level) {
    if (!g || !g->topics || !level) return -1;
    int cyc[MAX_TOPICS + 1], len;
    if (dfs_detect_cycle(g, cyc, MAX_TOPICS + 1, &len)) return -1;  /* recursion needs a DAG */
    for (int i = 0; i < g->topic_count; i++) level[i] = -1;
    for (int i = 0; i < g->topic_count; i++) level_visit(g, i, level);
    return 0;
}
