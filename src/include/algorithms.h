/* algorithms.h - graph algorithms used by the recommendation engine.
 * Convention: "known" / "in_set" arrays are indexed by topic index and have
 * at least g->topic_count entries (NULL means "none"/"all" as documented). */
#ifndef ALGORITHMS_H
#define ALGORITHMS_H

#include <stdbool.h>
#include "graph.h"

/* ---- BFS (src/algorithms/bfs.c) ---------------------------------------
 * Backward BFS from `start` along prerequisite edges. Returns the topics the
 * student still has to learn to reach `start`: `start` itself plus every
 * transitive prerequisite that is NOT known. Known topics are treated as
 * mastered, so the search does not go through them (their own prerequisites
 * are assumed understood). nodes[]/depth[] are filled in BFS order, depth =
 * number of prerequisite steps away from `start`. Buffers need >= topic_count
 * entries. Returns the count (0 if `start` is already known), or -1 on bad input. */
int bfs_prereq_closure(const Graph *g, int start, const bool *known,
                       int *nodes, int *depth, int max);

/* Forward BFS: everything that `start` (transitively) unlocks, excluding
 * `start` itself. Same output conventions. Returns count or -1. */
int bfs_dependents(const Graph *g, int start, int *nodes, int *depth, int max);

/* ---- DFS (src/algorithms/dfs.c) ---------------------------------------
 * 3-colour DFS cycle detection along prerequisite edges.
 * Returns 1 if a circular dependency exists, 0 if the graph is a DAG.
 * On a cycle, cycle[] receives the path "a requires b requires ... requires a"
 * (first node repeated at the end) and *cycle_len the number of entries.
 * cycle[] needs >= topic_count + 1 entries. */
int dfs_detect_cycle(const Graph *g, int *cycle, int max, int *cycle_len);

/* DFS with memoisation: level[t] = length of the longest prerequisite chain
 * below t (0 = no prerequisites). Used to lay the dependency graph out in
 * layers. Returns 0 on success, -1 if the graph has a cycle. */
int dfs_compute_levels(const Graph *g, int *level);

/* ---- Topological sort (src/algorithms/toposort.c) ----------------------
 * Kahn's algorithm restricted to the topics where in_set[t] is true (NULL =
 * all topics). Prerequisites outside the set are ignored (they are assumed
 * known). Among topics that are ready at the same time, the one with the
 * highest priority[] is emitted first (NULL = lowest index first); remaining
 * ties go to the lowest index, so the result is deterministic.
 * Returns the number of topics written to order[], or -1 if a cycle blocks
 * the ordering or the input is invalid. */
int toposort_subset(const Graph *g, const bool *in_set, const double *priority,
                    int *order, int max);

/* ---- Dijkstra (src/algorithms/dijkstra.c) -----------------------------
 * Minimum-effort *chains* through the prerequisite graph. Edge p -> d costs
 * cost[d] (the effort of learning d), so all weights are non-negative; a
 * negative or NaN cost makes the call fail with -1.
 * A chain may start at a known topic (distance 0) or at a topic with no
 * prerequisites (distance = its own cost). dist[t] = cheapest chain effort to
 * reach t (INFINITY if unreachable); parent[t] = previous topic on that chain
 * (-1 at the start). NOTE: a shortest chain is NOT the set of required
 * prerequisites - a topic with two prerequisites needs both, but the chain
 * only passes through one. Use bfs_prereq_closure for what is required;
 * dist[goal] is only a lower bound on the effort of any valid plan.
 * Returns 0 on success, -1 on invalid input. */
int dijkstra_effort(const Graph *g, const bool *known, const double *cost,
                    double *dist, int *parent);

/* Rebuild the chain ending at `target` (start first). Returns its length,
 * 0 if target is unreachable, -1 on invalid input or a too-small buffer. */
int dijkstra_path(const double *dist, const int *parent, int n, int target,
                  int *path, int max);

/* ---- 0/1 knapsack DP (src/algorithms/knapsack.c) -----------------------
 * Exact maximum-value subset of items whose weights sum to <= capacity.
 * weight[i] > 0 (integers, e.g. half-hours), value[i] >= 0. chosen[] receives
 * the optimal subset; total_value/total_weight may be NULL. The subset is
 * optimal for the items given - it knows nothing about prerequisites, so the
 * caller must only pass items whose prerequisites are already satisfied.
 * Returns 0, or -1 on invalid input (capacity above KNAPSACK_MAX_CAPACITY
 * or out of memory). Time and space O(n * capacity). */
#define KNAPSACK_MAX_CAPACITY 20000
int knapsack_01(int n, const int *weight, const int *value, int capacity,
                bool *chosen, int *total_value, int *total_weight);

#endif
