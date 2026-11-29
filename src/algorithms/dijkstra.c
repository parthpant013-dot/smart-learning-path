/* dijkstra.c - Dijkstra's algorithm with a binary min-heap (lazy deletion). */
#include "algorithms.h"
#include <math.h>

#define HEAP_CAP (MAX_TOPICS * (MAX_PREREQS + 1) + 16)   /* >= pushes: one per edge relaxation + one per start */

typedef struct { double d; int v; } HeapItem;
typedef struct { HeapItem a[HEAP_CAP]; int n; } Heap;

static int less(HeapItem x, HeapItem y) { return x.d < y.d || (x.d == y.d && x.v < y.v); }

static void heap_push(Heap *h, double d, int v) {
    int i = h->n++;
    h->a[i] = (HeapItem){ d, v };
    while (i > 0) {
        int p = (i - 1) / 2;
        if (!less(h->a[i], h->a[p])) break;
        HeapItem t = h->a[i]; h->a[i] = h->a[p]; h->a[p] = t;
        i = p;
    }
}

static HeapItem heap_pop(Heap *h) {
    HeapItem top = h->a[0];
    h->a[0] = h->a[--h->n];
    int i = 0;
    for (;;) {
        int l = 2 * i + 1, r = l + 1, m = i;
        if (l < h->n && less(h->a[l], h->a[m])) m = l;
        if (r < h->n && less(h->a[r], h->a[m])) m = r;
        if (m == i) break;
        HeapItem t = h->a[i]; h->a[i] = h->a[m]; h->a[m] = t;
        i = m;
    }
    return top;
}

int dijkstra_effort(const Graph *g, const bool *known, const double *cost,
                    double *dist, int *parent) {
    if (!g || !g->topics || !cost || !dist || !parent) return -1;
    int n = g->topic_count;
    for (int i = 0; i < n; i++)
        if (!(cost[i] >= 0.0) || isinf(cost[i])) return -1;   /* rejects negative, NaN, infinite */

    Heap h;
    h.n = 0;
    for (int i = 0; i < n; i++) {
        dist[i] = INFINITY;
        parent[i] = -1;
        if (known && known[i])                     { dist[i] = 0.0;     heap_push(&h, 0.0, i); }
        else if (g->topics[i].prereq_count == 0)   { dist[i] = cost[i]; heap_push(&h, cost[i], i); }
    }

    while (h.n > 0) {
        HeapItem it = heap_pop(&h);
        int u = it.v;
        if (it.d > dist[u]) continue;              /* stale heap entry */
        const Topic *t = &g->topics[u];
        for (int k = 0; k < t->dependent_count; k++) {
            int v = t->dependents[k];
            if (known && known[v]) continue;       /* already mastered: stays at 0 */
            double nd = it.d + cost[v];
            if (nd < dist[v]) { dist[v] = nd; parent[v] = u; heap_push(&h, nd, v); }
        }
    }
    return 0;
}

int dijkstra_path(const double *dist, const int *parent, int n, int target,
                  int *path, int max) {
    if (!dist || !parent || !path || target < 0 || target >= n) return -1;
    if (isinf(dist[target])) return 0;
    int len = 0;
    for (int v = target; v != -1; v = parent[v]) {
        if (len >= n) return -1;                   /* corrupt parent array */
        len++;
    }
    if (len > max) return -1;
    int i = len;
    for (int v = target; v != -1; v = parent[v]) path[--i] = v;
    return len;
}
