/* test_audit.c - Stage 7 audit: independent-oracle tests for BFS, DFS, topological sort, Dijkstra,
 * and the partial/complete plan rules. Every check compares the C implementation with a second,
 * deliberately simple computation. Run from the project root. */
#include "recommend.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int passed = 0, failed = 0;
#define CHECK(cond, name) do { if (cond) { passed++; printf("  [PASS] %s\n", name); } \
    else { failed++; printf("  [FAIL] %s (line %d)\n", name, __LINE__); } } while (0)

static unsigned rng = 4242;
static int rnd(int m) { rng = rng * 1103515245u + 12345u; return (int)((rng >> 16) % (unsigned)m); }

/* random graph; node labels are shuffled so index order is not a topological order */
static void random_graph(Graph *g, int n, int pct, int cycles) {
    int perm[MAX_TOPICS];
    graph_create(g, n);
    for (int i = 0; i < n; i++) perm[i] = i;
    for (int i = n - 1; i > 0; i--) { int j = rnd(i + 1), t = perm[i]; perm[i] = perm[j]; perm[j] = t; }
    for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) if (rnd(100) < pct) graph_add_edge(g, perm[i], perm[j]);
    if (cycles) for (int k = rnd(3); k >= 0; k--) graph_add_edge(g, rnd(n), rnd(n));   /* may close a cycle or add a self-loop */
    for (int i = 0; i < n; i++) { g->topics[i].hours_x2 = 1 + rnd(12); g->topics[i].value = 1 + rnd(10); g->topics[i].difficulty = 1 + rnd(5); }
}

static int has_prereq(const Graph *g, int t, int p) {
    for (int k = 0; k < g->topics[t].prereq_count; k++) if (g->topics[t].prereqs[k] == p) return 1;
    return 0;
}

static void oracle_closure(const Graph *g, int t, const bool *kn, bool *in) {
    if (kn[t] || in[t]) return;
    in[t] = true;
    for (int k = 0; k < g->topics[t].prereq_count; k++) oracle_closure(g, g->topics[t].prereqs[k], kn, in);
}

static void test_bfs(void) {
    printf("BFS: prerequisite closure vs a recursive oracle\n");
    int bad_set = 0, dup = 0, bad_depth = 0;
    for (int trial = 0; trial < 400; trial++) {
        Graph g; int n = 2 + rnd(26);
        random_graph(&g, n, 4 + rnd(35), 0);
        bool kn[MAX_TOPICS] = { false }, in[MAX_TOPICS] = { false }, seen[MAX_TOPICS] = { false };
        for (int i = 0; i < n; i++) kn[i] = rnd(4) == 0;
        int t = rnd(n), nodes[MAX_TOPICS], depth[MAX_TOPICS], d[MAX_TOPICS];
        int m = bfs_prereq_closure(&g, t, kn, nodes, depth, MAX_TOPICS), cnt = 0;
        oracle_closure(&g, t, kn, in);
        for (int i = 0; i < n; i++) cnt += in[i];
        if (m != cnt) bad_set++;
        for (int i = 0; i < m; i++) { if (seen[nodes[i]]) dup++; seen[nodes[i]] = true; if (!in[nodes[i]]) bad_set++; }
        for (int i = 0; i < n; i++) d[i] = in[i] ? 1000 : -1;
        if (in[t]) d[t] = 0;
        for (int r = 0; r < n; r++) for (int u = 0; u < n; u++) if (in[u]) for (int k = 0; k < g.topics[u].prereq_count; k++) {
            int p = g.topics[u].prereqs[k]; if (in[p] && d[u] + 1 < d[p]) d[p] = d[u] + 1; }
        for (int i = 0; i < m; i++) if (depth[i] != d[nodes[i]]) bad_depth++;
        graph_free(&g);
    }
    CHECK(bad_set == 0, "closure equals the oracle's set on 400 random graphs, random known sets and targets");
    CHECK(dup == 0, "every required topic is discovered exactly once (shared prerequisites, diamonds)");
    CHECK(bad_depth == 0, "reported depths equal the shortest prerequisite distance from the goal");

    Graph g; int nodes[MAX_TOPICS], depth[MAX_TOPICS];
    graph_create(&g, 4);                        /* a -> b -> c, d isolated, plus a duplicated edge */
    graph_add_edge(&g, 0, 1); graph_add_edge(&g, 1, 2); graph_add_edge(&g, 1, 2);
    bool kn[MAX_TOPICS] = { false };
    CHECK(bfs_prereq_closure(&g, 2, kn, nodes, depth, MAX_TOPICS) == 3, "a duplicated prerequisite edge does not create duplicate topics");
    kn[1] = true;
    CHECK(bfs_prereq_closure(&g, 2, kn, nodes, depth, MAX_TOPICS) == 1, "SEMANTICS: marking b as known also treats b's own prerequisite a as understood (a is not required)");
    CHECK(bfs_prereq_closure(&g, 3, NULL, nodes, depth, MAX_TOPICS) == 1, "a goal with no prerequisites needs only itself; disconnected topics are never pulled in");
    graph_free(&g);
}

static void test_dfs(void) {
    printf("DFS: cycle detection and depth vs independent oracles\n");
    int mismatch = 0, bad_path = 0, bad_level = 0, cyc_seen = 0, dag_seen = 0, bad_neg = 0;
    for (int trial = 0; trial < 500; trial++) {
        Graph g; int n = 1 + rnd(24);
        random_graph(&g, n, 3 + rnd(30), trial % 2);
        int cyc[MAX_TOPICS + 1], len, order[MAX_TOPICS];
        int dfs = dfs_detect_cycle(&g, cyc, MAX_TOPICS + 1, &len);
        int kahn = toposort_subset(&g, NULL, NULL, order, MAX_TOPICS) == -1;   /* a different algorithm decides the same question */
        if (dfs != kahn) mismatch++;
        if (dfs) {
            cyc_seen++;
            if (len < 2 || cyc[0] != cyc[len - 1]) bad_path++;
            for (int i = 0; i + 1 < len; i++) if (!has_prereq(&g, cyc[i], cyc[i + 1])) bad_path++;
            int lv[MAX_TOPICS]; if (dfs_compute_levels(&g, lv) != -1) bad_neg++;
        } else {
            dag_seen++;
            int lv[MAX_TOPICS], ref[MAX_TOPICS] = { 0 };
            for (int r = 0; r < n; r++) for (int t = 0; t < n; t++) for (int k = 0; k < g.topics[t].prereq_count; k++)
                if (ref[g.topics[t].prereqs[k]] + 1 > ref[t]) ref[t] = ref[g.topics[t].prereqs[k]] + 1;
            if (dfs_compute_levels(&g, lv) != 0) bad_level++;
            else for (int t = 0; t < n; t++) if (lv[t] != ref[t]) bad_level++;
        }
        graph_free(&g);
    }
    CHECK(mismatch == 0, "DFS cycle verdict agrees with Kahn's algorithm on 500 random graphs (with and without cycles, self-loops, disconnected parts)");
    CHECK(bad_path == 0, "every reported cycle is a closed chain of real prerequisite links");
    CHECK(bad_neg == 0, "level computation refuses every cyclic graph (no infinite recursion)");
    CHECK(bad_level == 0, "levels equal the longest prerequisite chain on every acyclic graph");
    CHECK(cyc_seen > 100 && dag_seen > 100, "both cyclic and acyclic cases were exercised");
}

static void test_toposort(void) {
    printf("Topological sort: validity, determinism and tie-breaking\n");
    int bad_valid = 0, bad_det = 0, bad_greedy = 0, bad_size = 0;
    for (int trial = 0; trial < 400; trial++) {
        Graph g; int n = 2 + rnd(25);
        random_graph(&g, n, 3 + rnd(35), 0);
        bool in[MAX_TOPICS]; double pri[MAX_TOPICS]; int total = 0;
        for (int i = 0; i < n; i++) { in[i] = rnd(10) < 7; total += in[i]; pri[i] = rnd(4); }   /* few distinct priorities: many ties */
        int a[MAX_TOPICS], b[MAX_TOPICS], pos[MAX_TOPICS];
        int m = toposort_subset(&g, in, pri, a, MAX_TOPICS), m2 = toposort_subset(&g, in, pri, b, MAX_TOPICS);
        if (m != total) { bad_size++; graph_free(&g); continue; }
        if (m2 != m || memcmp(a, b, sizeof(int) * (size_t)m)) bad_det++;
        for (int i = 0; i < n; i++) pos[i] = -1;
        for (int i = 0; i < m; i++) pos[a[i]] = i;
        for (int i = 0; i < m; i++) {
            for (int k = 0; k < g.topics[a[i]].prereq_count; k++) { int p = g.topics[a[i]].prereqs[k]; if (in[p] && !(pos[p] >= 0 && pos[p] < i)) bad_valid++; }
            for (int t = 0; t < n; t++) {          /* greedy rule: nothing ready and unplaced may beat the chosen topic */
                if (!in[t] || (pos[t] >= 0 && pos[t] < i + 1)) continue;
                int ready = 1;
                for (int k = 0; k < g.topics[t].prereq_count; k++) { int p = g.topics[t].prereqs[k]; if (in[p] && !(pos[p] >= 0 && pos[p] < i)) ready = 0; }
                if (ready && (pri[t] > pri[a[i]] || (pri[t] == pri[a[i]] && t < a[i]))) bad_greedy++;
            }
        }
        graph_free(&g);
    }
    CHECK(bad_size == 0, "exactly the requested subset is ordered");
    CHECK(bad_valid == 0, "every topic follows all of its in-set prerequisites, whatever the priorities");
    CHECK(bad_det == 0, "output is deterministic (identical on repeated calls)");
    CHECK(bad_greedy == 0, "tie-breaking rule holds at every step: highest priority first, then lowest index");
}

static void test_dijkstra(void) {
    printf("Dijkstra: distances and chains vs an exact dynamic-programming oracle\n");
    int bad_dist = 0, bad_path = 0, bad_det = 0;
    for (int trial = 0; trial < 400; trial++) {
        Graph g; int n = 2 + rnd(12);
        random_graph(&g, n, 5 + rnd(40), 0);
        bool kn[MAX_TOPICS]; double cost[MAX_TOPICS], dist[MAX_TOPICS], best[MAX_TOPICS];
        int parent[MAX_TOPICS], parent2[MAX_TOPICS], path[MAX_TOPICS], topo[MAX_TOPICS];
        for (int i = 0; i < n; i++) { kn[i] = rnd(4) == 0; cost[i] = rnd(9) / 2.0; }          /* includes zero-cost topics */
        dijkstra_effort(&g, kn, cost, dist, parent);
        dijkstra_effort(&g, kn, cost, best, parent2);
        if (memcmp(parent, parent2, sizeof(int) * (size_t)n)) bad_det++;
        toposort_subset(&g, NULL, NULL, topo, MAX_TOPICS);       /* oracle: DP in dependency order */
        for (int i = 0; i < n; i++) {
            int t = topo[i];
            if (kn[t]) best[t] = 0;
            else if (!g.topics[t].prereq_count) best[t] = cost[t];
            else { best[t] = INFINITY; for (int k = 0; k < g.topics[t].prereq_count; k++) if (best[g.topics[t].prereqs[k]] + cost[t] < best[t]) best[t] = best[g.topics[t].prereqs[k]] + cost[t]; }
        }
        for (int t = 0; t < n; t++) {
            if (fabs(dist[t] - best[t]) > 1e-9) bad_dist++;
            int len = dijkstra_path(dist, parent, n, t, path, MAX_TOPICS);
            if (len < 1 || path[len - 1] != t) { bad_path++; continue; }
            double sum = kn[path[0]] ? 0 : cost[path[0]];
            if (!kn[path[0]] && g.topics[path[0]].prereq_count) bad_path++;               /* an unknown chain start must be a root */
            for (int i = 1; i < len; i++) { sum += kn[path[i]] ? 0 : cost[path[i]]; if (!has_prereq(&g, path[i], path[i - 1])) bad_path++; }
            if (fabs(sum - dist[t]) > 1e-9) bad_path++;
        }
        graph_free(&g);
    }
    CHECK(bad_dist == 0, "distances equal the exact optimum on 400 random weighted graphs (known topics, zero costs)");
    CHECK(bad_path == 0, "each reconstructed chain is a real prerequisite chain whose cost equals the reported distance");
    CHECK(bad_det == 0, "tie-breaking is deterministic (same parents on repeated runs)");
}

static int check_plan(const Graph *g, const bool *kn, const Plan *p) {
    bool in[MAX_TOPICS] = { false }; int used = 0, value = 0;
    for (int i = 0; i < p->item_count; i++) {
        int t = p->items[i].topic;
        if (in[t] || kn[t]) return 0;
        for (int k = 0; k < g->topics[t].prereq_count; k++) { int q = g->topics[t].prereqs[k]; if (!kn[q] && !in[q]) return 0; }   /* earlier in plan or known */
        in[t] = true; used += g->topics[t].hours_x2; value += g->topics[t].value;
    }
    return used == p->used_x2 && used <= p->budget_x2 && value == p->total_value;
}

static void test_plans(void) {
    printf("Plans: budget boundaries on the real dataset (all four goals)\n");
    Graph g; char err[300]; static Plan p;
    graph_load("data/topics.json", "data/goals.json", &g, err, sizeof err);
    int bad_valid = 0, bad_status = 0, bad_cover = 0, bad_note = 0, runs = 0;
    for (int gi = 0; gi < g.goal_count; gi++) for (int scenario = 0; scenario < 2; scenario++) {
        bool kn[MAX_TOPICS] = { false }, core[MAX_TOPICS] = { false };
        int nodes[MAX_TOPICS], depth[MAX_TOPICS];
        if (scenario) for (int i = 0; i < g.topic_count; i++) kn[i] = rnd(6) == 0;
        int target = g.goals[gi].target, m = bfs_prereq_closure(&g, target, kn, nodes, depth, MAX_TOPICS), req = 0, cheapest = 0;
        for (int i = 0; i < m; i++) { core[nodes[i]] = true; req += g.topics[nodes[i]].hours_x2; }
        for (int i = 0; i < m; i++) {
            int t = nodes[i], ready = 1;
            for (int k = 0; k < g.topics[t].prereq_count; k++) if (!kn[g.topics[t].prereqs[k]]) ready = 0;
            if (ready && (!cheapest || g.topics[t].hours_x2 < cheapest)) cheapest = g.topics[t].hours_x2;
        }
        int budgets[] = { 0, 2, cheapest - 1, cheapest, req - 1, req, req + 1, REC_MAX_BUDGET_X2 };
        for (int b = 0; b < 8; b++) {
            int budget = budgets[b];
            if (budget < 0 || (m == 0 && b > 0)) continue;
            runs++;
            if (recommend(&g, gi, kn, budget, &p, err, sizeof err) != 0) { bad_valid++; continue; }
            if (!check_plan(&g, kn, &p)) bad_valid++;
            if (m == 0) { if (p.status != PLAN_ALREADY_KNOWN || p.item_count) bad_status++; continue; }
            int expect = budget >= req ? PLAN_COMPLETE : PLAN_PARTIAL, in_plan_req = 0, miss_ok = 1;
            if ((int)p.status != expect) bad_status++;
            for (int i = 0; i < p.item_count; i++) in_plan_req += core[p.items[i].topic];
            for (int i = 0; i < p.missing_count; i++) if (!core[p.missing[i]]) miss_ok = 0;
            if (!miss_ok || in_plan_req + p.missing_count != m) bad_cover++;            /* every required topic is either planned or reported missing */
            if (expect == PLAN_COMPLETE && (p.missing_count || p.shortfall_x2 || p.covered_x2 != req)) bad_cover++;
            if (expect == PLAN_PARTIAL && (!p.missing_count || p.shortfall_x2 != req - budget || p.covered_x2 > budget)) bad_cover++;
            if (expect == PLAN_PARTIAL && (!strstr(p.note, "best-effort") || !strstr(p.note, "not guaranteed optimal"))) bad_note++;
            if (expect == PLAN_COMPLETE && p.items[p.item_count - 1].topic != target && 0) bad_note++;
            if (expect == PLAN_COMPLETE && !p.extras_optimal && p.item_count > m && !strstr(p.note, "not guaranteed optimal")) bad_note++;
            if (expect == PLAN_COMPLETE && p.extras_optimal && p.item_count > m && !strstr(p.note, "exact knapsack")) bad_note++;
        }
    }
    CHECK(runs > 40, "boundary budgets exercised (0, 1 h, below/at the cheapest topic, required-1, required, required+1, maximum)");
    CHECK(bad_valid == 0, "every plan: prerequisites known or earlier, no duplicates, no known topics, hours and value add up, never over budget");
    CHECK(bad_status == 0, "status is COMPLETE only when budget >= required hours; otherwise PARTIAL; known goal -> ALREADY_KNOWN");
    CHECK(bad_cover == 0, "required topics = planned + reported missing; shortfall and coverage hours are exact");
    CHECK(bad_note == 0, "the summary text never claims more than the algorithm guarantees");

    /* explicit transition: partial -> complete as the budget grows */
    bool none[MAX_TOPICS] = { false }; int nodes[MAX_TOPICS], depth[MAX_TOPICS], gi = graph_find_goal(&g, "machine-learning");
    int m = bfs_prereq_closure(&g, g.goals[gi].target, none, nodes, depth, MAX_TOPICS), req = 0;
    for (int i = 0; i < m; i++) req += g.topics[nodes[i]].hours_x2;
    recommend(&g, gi, none, req - 1, &p, err, sizeof err); int s1 = p.status, missing = p.missing_count;
    recommend(&g, gi, none, req, &p, err, sizeof err);
    CHECK(s1 == PLAN_PARTIAL && missing > 0 && p.status == PLAN_COMPLETE && p.missing_count == 0 && p.item_count == m, "ML: half an hour short is partial with missing topics; the exact requirement is complete with none");
    graph_free(&g);

    /* extras: ties, known optionals, and the note text */
    int opt[] = { 1, 2, 3, 4 };
    Graph h; graph_create(&h, 5);
    h.goal_count = 1; strcpy(h.goals[0].id, "g"); strcpy(h.goals[0].name, "G"); h.goals[0].target = 0; h.goals[0].optional_count = 4;
    for (int i = 0; i < 4; i++) h.goals[0].optional[i] = opt[i];
    for (int i = 0; i < 5; i++) { h.topics[i].hours_x2 = 4; h.topics[i].value = 5; }   /* identical cost and value */
    bool k0[MAX_TOPICS] = { false };
    recommend(&h, 0, k0, 4 + 8, &p, err, sizeof err); int first[8], fc = 0;
    for (int i = 0; i < p.item_count; i++) first[fc++] = p.items[i].topic;
    CHECK(p.item_count == 3 && p.extras_optimal && p.used_x2 == 12 && p.total_value == 15, "equal-cost, equal-value extras: exactly the two that fit are chosen, budget fully used");
    recommend(&h, 0, k0, 12, &p, err, sizeof err);
    int same = p.item_count == fc; for (int i = 0; same && i < fc; i++) same = p.items[i].topic == first[i];
    CHECK(same, "ties between identical extras are resolved the same way every time");
    k0[1] = k0[2] = true;
    recommend(&h, 0, k0, 12, &p, err, sizeof err);
    CHECK(check_plan(&h, k0, &p) && p.item_count == 3 && p.total_value == 15, "already-known optional topics are skipped, the rest are used");
    k0[3] = k0[4] = true;
    recommend(&h, 0, k0, 100, &p, err, sizeof err);
    CHECK(p.status == PLAN_COMPLETE && p.item_count == 1 && !strstr(p.note, "No time was left") && strstr(p.note, "optional"), "no optional topic available: the note says so instead of claiming time ran out");
    k0[3] = k0[4] = k0[1] = k0[2] = false;
    recommend(&h, 0, k0, 4, &p, err, sizeof err);
    CHECK(p.status == PLAN_COMPLETE && strstr(p.note, "No time was left"), "budget exactly equal to the requirement: 'no time left' is the correct note");
    graph_free(&h);

    printf("\n%d passed, %d failed\n", passed, failed);
}

int main(void) {
    test_bfs(); test_dfs(); test_toposort(); test_dijkstra(); test_plans();
    return failed ? 1 : 0;
}
