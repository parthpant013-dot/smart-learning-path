/* toposort.c - Kahn's algorithm on a subset of topics, priority-aware. */
#include "algorithms.h"

int toposort_subset(const Graph *g, const bool *in_set, const double *priority,
                    int *order, int max) {
    if (!g || !g->topics || !order || max < g->topic_count) return -1;
    int n = g->topic_count;
    int indeg[MAX_TOPICS] = { 0 };
    bool done[MAX_TOPICS] = { false };
    int total = 0;

    for (int u = 0; u < n; u++) {
        if (in_set && !in_set[u]) continue;
        total++;
        for (int k = 0; k < g->topics[u].prereq_count; k++) {
            int p = g->topics[u].prereqs[k];
            if (!in_set || in_set[p]) indeg[u]++;
        }
    }

    int out = 0;
    while (out < total) {
        int best = -1;
        for (int u = 0; u < n; u++) {
            if ((in_set && !in_set[u]) || done[u] || indeg[u] != 0) continue;
            if (best < 0 || (priority && priority[u] > priority[best])) best = u;
        }
        if (best < 0) return -1;   /* nothing is ready but topics remain: cycle */
        done[best] = true;
        order[out++] = best;
        for (int k = 0; k < g->topics[best].dependent_count; k++) {
            int d = g->topics[best].dependents[k];
            if (!in_set || in_set[d]) indeg[d]--;
        }
    }
    return out;
}
