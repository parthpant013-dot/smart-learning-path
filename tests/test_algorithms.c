/* test_algorithms.c - Stage 2 tests: BFS, DFS, topological sort. Run from project root. */
#include "algorithms.h"
#include <stdio.h>
#include <string.h>

static int passed = 0, failed = 0;
#define CHECK(cond, name) do { if (cond) { passed++; printf("  [PASS] %s\n", name); } \
    else { failed++; printf("  [FAIL] %s (line %d)\n", name, __LINE__); } } while (0)

static int contains(const int *a, int n, int x) { for (int i = 0; i < n; i++) if (a[i] == x) return 1; return 0; }
static int depth_of(const int *nodes, const int *depth, int n, int x) {
    for (int i = 0; i < n; i++) if (nodes[i] == x) return depth[i];
    return -1;
}

/* every topic in `order` must come after all of its prerequisites that are in the set */
static int valid_order(const Graph *g, const int *order, int n, const bool *in_set) {
    int pos[MAX_TOPICS];
    for (int i = 0; i < g->topic_count; i++) pos[i] = -1;
    for (int i = 0; i < n; i++) pos[order[i]] = i;
    for (int i = 0; i < n; i++) {
        const Topic *t = &g->topics[order[i]];
        for (int k = 0; k < t->prereq_count; k++) {
            int p = t->prereqs[k];
            if (in_set && !in_set[p]) continue;
            if (pos[p] < 0 || pos[p] > i) return 0;
        }
    }
    return 1;
}

/* A=0 -> B=1, A -> C=2, B -> D=3, C -> D   (diamond), plus isolated E=4 */
static void make_diamond(Graph *g) {
    graph_create(g, 5);
    graph_add_edge(g, 0, 1); graph_add_edge(g, 0, 2);
    graph_add_edge(g, 1, 3); graph_add_edge(g, 2, 3);
}

static void test_bfs(void) {
    printf("BFS\n");
    Graph g; make_diamond(&g);
    int nodes[MAX_TOPICS], depth[MAX_TOPICS], n;

    n = bfs_prereq_closure(&g, 3, NULL, nodes, depth, MAX_TOPICS);
    CHECK(n == 4, "closure of D with nothing known = {D,B,C,A}");
    CHECK(depth_of(nodes, depth, n, 3) == 0 && depth_of(nodes, depth, n, 1) == 1 &&
          depth_of(nodes, depth, n, 0) == 2, "BFS depths are 0,1,2 going back from the goal");
    CHECK(!contains(nodes, n, 4), "unrelated topic is not in the closure");

    bool known[MAX_TOPICS] = { false };
    known[0] = true;
    n = bfs_prereq_closure(&g, 3, known, nodes, depth, MAX_TOPICS);
    CHECK(n == 3 && !contains(nodes, n, 0), "knowing A removes only A");

    known[1] = true;
    n = bfs_prereq_closure(&g, 3, known, nodes, depth, MAX_TOPICS);
    CHECK(n == 2 && contains(nodes, n, 2) && contains(nodes, n, 3), "knowing A and B leaves C and D");

    known[0] = false;   /* B known, A not: A is still needed through C */
    n = bfs_prereq_closure(&g, 3, known, nodes, depth, MAX_TOPICS);
    CHECK(n == 3 && contains(nodes, n, 0) && contains(nodes, n, 2), "prerequisite reached through another path is kept");

    known[3] = true;
    CHECK(bfs_prereq_closure(&g, 3, known, nodes, depth, MAX_TOPICS) == 0, "goal already known -> nothing to learn");

    n = bfs_dependents(&g, 0, nodes, depth, MAX_TOPICS);
    CHECK(n == 3 && contains(nodes, n, 3) && !contains(nodes, n, 0), "A unlocks B, C, D (not itself)");
    CHECK(depth_of(nodes, depth, n, 3) == 2, "D is two steps after A");

    CHECK(bfs_prereq_closure(&g, -1, NULL, nodes, depth, MAX_TOPICS) == -1, "invalid start index is rejected");
    CHECK(bfs_prereq_closure(&g, 3, NULL, nodes, depth, 2) == -1, "too-small buffer is rejected");
    graph_free(&g);

    Graph real;
    char err[256];
    graph_load("data/topics.json", "data/goals.json", &real, err, sizeof err);
    int goal = real.goals[graph_find_goal(&real, "machine-learning")].target;
    n = bfs_prereq_closure(&real, goal, NULL, nodes, depth, MAX_TOPICS);
    int closed = 1;   /* closure property: every prerequisite of a member is a member */
    for (int i = 0; i < n; i++)
        for (int k = 0; k < real.topics[nodes[i]].prereq_count; k++)
            if (!contains(nodes, n, real.topics[nodes[i]].prereqs[k])) closed = 0;
    CHECK(n > 10 && closed, "real ML goal: closure is large and prerequisite-closed");
    CHECK(contains(nodes, n, graph_find_topic(&real, "calculus")), "ML closure includes calculus");
    CHECK(!contains(nodes, n, graph_find_topic(&real, "deep-learning")), "ML closure excludes optional deep-learning");
    bool kn[MAX_TOPICS] = { false };
    kn[graph_find_topic(&real, "calculus")] = kn[graph_find_topic(&real, "linear-algebra")] = true;
    kn[graph_find_topic(&real, "probability")] = true;
    int m = bfs_prereq_closure(&real, goal, kn, nodes, depth, MAX_TOPICS);
    CHECK(m < n && m > 0, "knowing the maths topics shrinks the ML closure");
    graph_free(&real);
}

static void test_dfs(void) {
    printf("DFS\n");
    Graph g; make_diamond(&g);
    int cyc[MAX_TOPICS + 1], len, level[MAX_TOPICS];
    CHECK(dfs_detect_cycle(&g, cyc, MAX_TOPICS + 1, &len) == 0, "diamond has no cycle");
    CHECK(dfs_compute_levels(&g, level) == 0 && level[0] == 0 && level[1] == 1 &&
          level[2] == 1 && level[3] == 2 && level[4] == 0, "levels: A0 B1 C1 D2, isolated E0");
    graph_free(&g);

    /* t0 requires t1 requires t2 requires t0, plus a harmless t3 */
    graph_create(&g, 4);
    graph_add_edge(&g, 1, 0); graph_add_edge(&g, 2, 1); graph_add_edge(&g, 0, 2);
    graph_add_edge(&g, 3, 0);
    CHECK(dfs_detect_cycle(&g, cyc, MAX_TOPICS + 1, &len) == 1, "3-topic cycle is detected");
    CHECK(len == 4 && cyc[0] == cyc[len - 1], "reported cycle path is closed (first == last)");
    int ok = 1;   /* each step must really be a prerequisite relationship */
    for (int i = 0; i + 1 < len; i++) {
        int found = 0;
        for (int k = 0; k < g.topics[cyc[i]].prereq_count; k++) found |= g.topics[cyc[i]].prereqs[k] == cyc[i + 1];
        ok &= found;
    }
    CHECK(ok, "every step of the reported cycle is a real dependency");
    CHECK(dfs_compute_levels(&g, level) == -1, "levels refuse to run on a cyclic graph");
    graph_free(&g);

    graph_create(&g, 2);
    graph_add_edge(&g, 1, 1);
    CHECK(dfs_detect_cycle(&g, cyc, MAX_TOPICS + 1, &len) == 1 && len == 2, "self-loop is a cycle");
    graph_free(&g);

    Graph real; char err[256];
    graph_load("data/topics.json", "data/goals.json", &real, err, sizeof err);
    CHECK(dfs_detect_cycle(&real, cyc, MAX_TOPICS + 1, &len) == 0, "real dataset is acyclic");
    CHECK(dfs_compute_levels(&real, level) == 0 &&
          level[graph_find_topic(&real, "prog-basics")] == 0 &&
          level[graph_find_topic(&real, "trees")] > level[graph_find_topic(&real, "recursion")],
          "levels on real data: trees sits above recursion");
    graph_free(&real);
}

static void test_toposort(void) {
    printf("Topological sort\n");
    Graph g; make_diamond(&g);
    int order[MAX_TOPICS];
    double pri[MAX_TOPICS] = { 0 };

    int n = toposort_subset(&g, NULL, NULL, order, MAX_TOPICS);
    CHECK(n == 5 && valid_order(&g, order, n, NULL), "whole diamond: valid order of all topics");

    /* multiple valid orders: B and C are interchangeable, priority decides */
    pri[1] = 1.0; pri[2] = 9.0;
    n = toposort_subset(&g, NULL, pri, order, MAX_TOPICS);
    int c_first = n == 5 && valid_order(&g, order, n, NULL) && order[0] == 0;
    int posB = -1, posC = -1;
    for (int i = 0; i < n; i++) { if (order[i] == 1) posB = i; if (order[i] == 2) posC = i; }
    CHECK(c_first && posC < posB, "higher priority C goes before B");
    pri[1] = 9.0; pri[2] = 1.0;
    n = toposort_subset(&g, NULL, pri, order, MAX_TOPICS);
    for (int i = 0; i < n; i++) { if (order[i] == 1) posB = i; if (order[i] == 2) posC = i; }
    CHECK(n == 5 && valid_order(&g, order, n, NULL) && posB < posC, "swapping priorities gives the other valid order");

    bool in[MAX_TOPICS] = { false };
    in[1] = in[2] = in[3] = true;   /* A is "known" and left out */
    n = toposort_subset(&g, in, NULL, order, MAX_TOPICS);
    CHECK(n == 3 && valid_order(&g, order, n, in) && order[2] == 3, "subset ordering ignores prerequisites outside the set");

    bool none[MAX_TOPICS] = { false };
    CHECK(toposort_subset(&g, none, NULL, order, MAX_TOPICS) == 0, "empty subset gives an empty order");
    CHECK(toposort_subset(&g, NULL, NULL, order, 2) == -1, "too-small buffer is rejected");
    graph_free(&g);

    graph_create(&g, 3);
    graph_add_edge(&g, 0, 1); graph_add_edge(&g, 1, 2); graph_add_edge(&g, 2, 0);
    CHECK(toposort_subset(&g, NULL, NULL, order, MAX_TOPICS) == -1, "cyclic graph: topological sort fails cleanly");
    graph_free(&g);

    Graph real; char err[256];
    graph_load("data/topics.json", "data/goals.json", &real, err, sizeof err);
    n = toposort_subset(&real, NULL, NULL, order, MAX_TOPICS);
    CHECK(n == real.topic_count && valid_order(&real, order, n, NULL), "real dataset: all 58 topics ordered validly");
    graph_free(&real);
}

int main(void) {
    test_bfs();
    test_dfs();
    test_toposort();
    printf("\n%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
