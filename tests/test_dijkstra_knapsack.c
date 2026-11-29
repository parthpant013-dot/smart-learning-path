/* test_dijkstra_knapsack.c - Stage 3 tests. Run from project root. */
#include "algorithms.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int passed = 0, failed = 0;
#define CHECK(cond, name) do { if (cond) { passed++; printf("  [PASS] %s\n", name); } \
    else { failed++; printf("  [FAIL] %s (line %d)\n", name, __LINE__); } } while (0)
#define NEAR(a, b) (fabs((a) - (b)) < 1e-9)

static unsigned rng = 12345;
static int rnd(int mod) { rng = rng * 1103515245u + 12345u; return (int)((rng >> 16) % (unsigned)mod); }
static int contains(const int *a, int n, int x) { for (int i = 0; i < n; i++) if (a[i] == x) return 1; return 0; }

/* slow reference: Bellman-Ford style relaxation, same start rules as dijkstra_effort */
static void reference(const Graph *g, const bool *known, const double *cost, double *dist) {
    for (int i = 0; i < g->topic_count; i++) {
        dist[i] = INFINITY;
        if (known && known[i]) dist[i] = 0;
        else if (g->topics[i].prereq_count == 0) dist[i] = cost[i];
    }
    for (int round = 0; round < g->topic_count; round++)
        for (int u = 0; u < g->topic_count; u++)
            for (int k = 0; k < g->topics[u].dependent_count; k++) {
                int v = g->topics[u].dependents[k];
                if (known && known[v]) continue;
                if (dist[u] + cost[v] < dist[v]) dist[v] = dist[u] + cost[v];
            }
}

static void test_dijkstra(void) {
    printf("Dijkstra\n");
    double dist[MAX_TOPICS], cost[MAX_TOPICS];
    int parent[MAX_TOPICS], path[MAX_TOPICS];

    /* 0 -> 1 -> 3 -> 4 and 0 -> 2 -> 3 */
    Graph g; graph_create(&g, 5);
    graph_add_edge(&g, 0, 1); graph_add_edge(&g, 0, 2);
    graph_add_edge(&g, 1, 3); graph_add_edge(&g, 2, 3); graph_add_edge(&g, 3, 4);
    cost[0] = 3; cost[1] = 5; cost[2] = 2; cost[3] = 1; cost[4] = 1;
    CHECK(dijkstra_effort(&g, NULL, cost, dist, parent) == 0, "runs on a small weighted graph");
    CHECK(NEAR(dist[0], 3) && NEAR(dist[1], 8) && NEAR(dist[2], 5) && NEAR(dist[3], 6) && NEAR(dist[4], 7),
          "distances 3, 8, 5, 6, 7 (cheaper branch via topic 2 wins)");
    int len = dijkstra_path(dist, parent, g.topic_count, 4, path, MAX_TOPICS);
    CHECK(len == 4 && path[0] == 0 && path[1] == 2 && path[2] == 3 && path[3] == 4, "path to topic 4 is 0 -> 2 -> 3 -> 4");

    bool known[MAX_TOPICS] = { false };
    known[0] = true;
    dijkstra_effort(&g, known, cost, dist, parent);
    CHECK(NEAR(dist[0], 0) && NEAR(dist[3], 3) && NEAR(dist[4], 4), "a known start topic costs nothing");
    known[2] = true;
    dijkstra_effort(&g, known, cost, dist, parent);
    CHECK(NEAR(dist[3], 1) && NEAR(dist[4], 2), "knowing topic 2 shortens the chain further");

    cost[2] = 0;   /* zero-cost edges are legal */
    CHECK(dijkstra_effort(&g, NULL, cost, dist, parent) == 0 && NEAR(dist[2], 3), "zero costs are accepted");
    cost[1] = -1;
    CHECK(dijkstra_effort(&g, NULL, cost, dist, parent) == -1, "negative edge weight is rejected");
    cost[1] = NAN;
    CHECK(dijkstra_effort(&g, NULL, cost, dist, parent) == -1, "NaN edge weight is rejected");
    CHECK(dijkstra_effort(&g, NULL, NULL, dist, parent) == -1, "missing cost array is rejected");
    graph_free(&g);

    /* a cycle can never be started: its topics stay unreachable, no crash */
    graph_create(&g, 3);
    graph_add_edge(&g, 0, 1); graph_add_edge(&g, 1, 2); graph_add_edge(&g, 2, 1);
    for (int i = 0; i < 3; i++) cost[i] = 1;
    dijkstra_effort(&g, NULL, cost, dist, parent);
    CHECK(NEAR(dist[0], 1) && NEAR(dist[1], 2) && NEAR(dist[2], 3), "cyclic edges do not loop forever");
    graph_free(&g);

    /* THE CAVEAT: D needs both B and C, but the shortest chain only passes through one */
    graph_create(&g, 4);
    graph_add_edge(&g, 0, 1); graph_add_edge(&g, 0, 2);
    graph_add_edge(&g, 1, 3); graph_add_edge(&g, 2, 3);
    cost[0] = 1; cost[1] = 10; cost[2] = 1; cost[3] = 1;
    dijkstra_effort(&g, NULL, cost, dist, parent);
    len = dijkstra_path(dist, parent, 4, 3, path, MAX_TOPICS);
    int nodes[MAX_TOPICS], depth[MAX_TOPICS];
    int n = bfs_prereq_closure(&g, 3, NULL, nodes, depth, MAX_TOPICS);
    CHECK(!contains(path, len, 1), "shortest chain to D skips prerequisite B");
    CHECK(contains(nodes, n, 1), "BFS closure still requires B - so shortest path must not decide the plan");
    graph_free(&g);

    /* real data: compare with the reference implementation on random weights and known sets */
    Graph real; char err[256];
    graph_load("data/topics.json", "data/goals.json", &real, err, sizeof err);
    int agree = 1;
    for (int trial = 0; trial < 50; trial++) {
        bool kn[MAX_TOPICS] = { false };
        double rc[MAX_TOPICS], d1[MAX_TOPICS], d2[MAX_TOPICS];
        for (int i = 0; i < real.topic_count; i++) { rc[i] = rnd(40) / 4.0; kn[i] = rnd(5) == 0; }
        dijkstra_effort(&real, kn, rc, d1, parent);
        reference(&real, kn, rc, d2);
        for (int i = 0; i < real.topic_count; i++)
            if (!(NEAR(d1[i], d2[i]) || (isinf(d1[i]) && isinf(d2[i])))) agree = 0;
    }
    CHECK(agree, "matches Bellman-Ford reference on 50 random weightings of the real graph");

    /* lower bound: the full required plan always costs at least the cheapest chain */
    int bound_ok = 1;
    graph_effort_costs(&real, cost);
    for (int gi = 0; gi < real.goal_count; gi++)
        for (int trial = 0; trial < 20; trial++) {
            bool kn[MAX_TOPICS] = { false };
            if (trial > 0) for (int i = 0; i < real.topic_count; i++) kn[i] = rnd(6) == 0;
            int target = real.goals[gi].target;
            dijkstra_effort(&real, kn, cost, dist, parent);
            int m = bfs_prereq_closure(&real, target, kn, nodes, depth, MAX_TOPICS);
            double sum = 0;
            for (int i = 0; i < m; i++) sum += cost[nodes[i]];
            if (dist[target] > sum + 1e-9) bound_ok = 0;
        }
    CHECK(bound_ok, "dist[goal] never exceeds the effort of the full required set (lower bound)");
    graph_free(&real);
}

static void brute(int n, const int *w, const int *v, int cap, int *best) {
    *best = 0;
    for (int mask = 0; mask < (1 << n); mask++) {
        int tw = 0, tv = 0;
        for (int i = 0; i < n; i++) if (mask >> i & 1) { tw += w[i]; tv += v[i]; }
        if (tw <= cap && tv > *best) *best = tv;
    }
}

static void test_knapsack(void) {
    printf("0/1 knapsack\n");
    bool ch[32]; int tv, tw;

    int w1[] = { 1, 3, 4, 5 }, v1[] = { 1, 4, 5, 7 };
    CHECK(knapsack_01(4, w1, v1, 7, ch, &tv, &tw) == 0 && tv == 9 && tw == 7 && !ch[0] && ch[1] && ch[2] && !ch[3],
          "textbook instance: value 9 from items 2 and 3");

    int w2[] = { 10, 20, 30 }, v2[] = { 60, 100, 120 };
    knapsack_01(3, w2, v2, 50, ch, &tv, &tw);
    CHECK(tv == 220 && !ch[0] && ch[1] && ch[2], "beats greedy-by-ratio (220 vs 160)");

    knapsack_01(3, w2, v2, 0, ch, &tv, &tw);
    CHECK(tv == 0 && tw == 0 && !ch[0] && !ch[1] && !ch[2], "zero capacity selects nothing");
    knapsack_01(3, w2, v2, 9, ch, &tv, &tw);
    CHECK(tv == 0 && tw == 0, "every item too heavy selects nothing");
    knapsack_01(3, w2, v2, 60, ch, &tv, &tw);
    CHECK(tv == 280 && ch[0] && ch[1] && ch[2], "everything fits (exact fit) selects everything");
    CHECK(knapsack_01(0, NULL, NULL, 10, ch, &tv, &tw) == 0 && tv == 0, "empty item list is fine");

    int bad_w[] = { 0, 2 }, ok_v[] = { 1, 1 };
    CHECK(knapsack_01(2, bad_w, ok_v, 5, ch, &tv, &tw) == -1, "zero weight is rejected");
    int neg_v[] = { -1, 1 }, ok_w[] = { 1, 1 };
    CHECK(knapsack_01(2, ok_w, neg_v, 5, ch, &tv, &tw) == -1, "negative value is rejected");
    CHECK(knapsack_01(2, ok_w, ok_v, -1, ch, &tv, &tw) == -1, "negative capacity is rejected");
    CHECK(knapsack_01(2, ok_w, ok_v, KNAPSACK_MAX_CAPACITY + 1, ch, &tv, &tw) == -1, "oversized capacity is rejected");
    CHECK(knapsack_01(2, NULL, ok_v, 5, ch, &tv, &tw) == -1, "NULL arrays are rejected");

    int all_ok = 1;
    for (int trial = 0; trial < 300; trial++) {
        int n = 1 + rnd(12), w[12], v[12];
        for (int i = 0; i < n; i++) { w[i] = 1 + rnd(12); v[i] = rnd(11); }
        int cap = rnd(40), best;
        brute(n, w, v, cap, &best);
        knapsack_01(n, w, v, cap, ch, &tv, &tw);
        int sv = 0, sw = 0;
        for (int i = 0; i < n; i++) if (ch[i]) { sv += v[i]; sw += w[i]; }
        if (tv != best || sv != best || sw != tw || sw > cap) all_ok = 0;
    }
    CHECK(all_ok, "matches brute force on 300 random instances; chosen set is consistent and within capacity");

    /* real data: optional topics of every goal under a few budgets */
    Graph real; char err[256];
    graph_load("data/topics.json", "data/goals.json", &real, err, sizeof err);
    int fits = 1;
    for (int gi = 0; gi < real.goal_count; gi++) {
        const Goal *go = &real.goals[gi];
        int w[MAX_OPTIONAL], v[MAX_OPTIONAL];
        for (int i = 0; i < go->optional_count; i++) { w[i] = real.topics[go->optional[i]].hours_x2; v[i] = real.topics[go->optional[i]].value; }
        for (int cap = 0; cap <= 80; cap += 8) {
            knapsack_01(go->optional_count, w, v, cap, ch, &tv, &tw);
            int best; brute(go->optional_count, w, v, cap, &best);
            if (tw > cap || tv != best) fits = 0;
        }
    }
    CHECK(fits, "real optional topics: within budget and optimal for every goal and budget");
    graph_free(&real);
}

int main(void) {
    test_dijkstra();
    test_knapsack();
    printf("\n%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
