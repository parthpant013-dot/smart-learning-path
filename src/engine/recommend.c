/* recommend.c - combines BFS, DFS, Dijkstra, knapsack and topological sort.
 *
\                */
#include "recommend.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static void set_err(char *err, size_t n, const char *fmt, ...) {
    if (!err || n == 0) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, n, fmt, ap);
    va_end(ap);
}

static int prereqs_met(const Graph *g, int t, const bool *kn, const bool *sel) {
    for (int k = 0; k < g->topics[t].prereq_count; k++) {
        int p = g->topics[t].prereqs[k];
        if (!kn[p] && !sel[p]) return 0;
    }
    return 1;
}

int recommend(const Graph *g, int goal, const bool *known, int budget_x2,
              Plan *plan, char *err, size_t en) {
    if (err && en) err[0] = '\0';
    if (!g || !g->topics || !plan) { set_err(err, en, "invalid arguments"); return -1; }
    memset(plan, 0, sizeof *plan);
    if (goal < 0 || goal >= g->goal_count) { set_err(err, en, "unknown goal"); return -1; }
    if (budget_x2 < 0 || budget_x2 > REC_MAX_BUDGET_X2) {
        set_err(err, en, "study time must be between 0 and %d hours", REC_MAX_BUDGET_X2 / 2);
        return -1;
    }

    const Goal *go = &g->goals[goal];
    const int n = g->topic_count, target = go->target;
    plan->goal = goal;
    plan->budget_x2 = budget_x2;

    int cyc[MAX_TOPICS + 1], clen;
    if (dfs_detect_cycle(g, cyc, MAX_TOPICS + 1, &clen)) {
        char path[200] = "";
        for (int i = 0; i < clen; i++) {
            size_t u = strlen(path);
            snprintf(path + u, sizeof path - u, "%s%s", i ? " requires " : "", g->topics[cyc[i]].id);
        }
        set_err(err, en, "the topic data contains a circular dependency: %s", path);
        return -2;
    }

    bool kn[MAX_TOPICS] = { false };
    if (known) for (int i = 0; i < n; i++) kn[i] = known[i];

    int level[MAX_TOPICS];
    double cost[MAX_TOPICS], dist[MAX_TOPICS], dens[MAX_TOPICS];
    int parent[MAX_TOPICS];
    if (dfs_compute_levels(g, level)) { set_err(err, en, "could not compute topic levels"); return -2; }
    graph_effort_costs(g, cost);
    for (int i = 0; i < n; i++) dens[i] = g->topics[i].value / (g->topics[i].hours_x2 / 2.0);

    /* Dijkstra: explanation only (cheapest chain, lower bound) */
    if (dijkstra_effort(g, kn, cost, dist, parent)) { set_err(err, en, "effort computation failed"); return -2; }
    plan->chain_len = dijkstra_path(dist, parent, n, target, plan->chain, MAX_TOPICS);
    if (plan->chain_len < 0) plan->chain_len = 0;
    plan->chain_effort = plan->chain_len ? dist[target] : 0.0;

    /* BFS: what is required */
    int nodes[MAX_TOPICS], depth[MAX_TOPICS], bfs_depth[MAX_TOPICS];
    bool is_core[MAX_TOPICS] = { false }, sel[MAX_TOPICS] = { false };
    int extra_round[MAX_TOPICS] = { 0 };
    int core_n = bfs_prereq_closure(g, target, kn, nodes, depth, MAX_TOPICS);
    if (core_n < 0) { set_err(err, en, "prerequisite search failed"); return -2; }
    for (int i = 0; i < core_n; i++) {
        is_core[nodes[i]] = true;
        bfs_depth[nodes[i]] = depth[i];
        plan->required_x2 += g->topics[nodes[i]].hours_x2;
    }

    if (core_n == 0) {
        plan->status = PLAN_ALREADY_KNOWN;
        snprintf(plan->note, sizeof plan->note, "You already know the target topic of this goal, so there is nothing left to learn.");
    } else if (budget_x2 >= plan->required_x2) {
        /* ---- COMPLETE: required topics + knapsack extras ---- */
        plan->status = PLAN_COMPLETE;
        for (int i = 0; i < core_n; i++) sel[nodes[i]] = true;
        int remaining = budget_x2 - plan->required_x2;

        bool in_opt[MAX_TOPICS] = { false }, blocked_start = false;
        for (int i = 0; i < go->optional_count; i++) in_opt[go->optional[i]] = true;
        for (int i = 0; i < go->optional_count; i++) {
            int t = go->optional[i];
            if (kn[t] || is_core[t]) continue;
            for (int k = 0; k < g->topics[t].prereq_count; k++) {
                int p = g->topics[t].prereqs[k];
                if (!kn[p] && !is_core[p] && in_opt[p]) blocked_start = true;   /* depends on another extra */
            }
        }

        for (;;) {
            int cand[MAX_OPTIONAL], w[MAX_OPTIONAL], v[MAX_OPTIONAL], cn = 0, sumw = 0;
            for (int i = 0; i < go->optional_count; i++) {
                int t = go->optional[i];
                if (kn[t] || sel[t] || !prereqs_met(g, t, kn, sel) || g->topics[t].hours_x2 > remaining) continue;
                cand[cn] = t; w[cn] = g->topics[t].hours_x2; v[cn] = g->topics[t].value;
                sumw += w[cn]; cn++;
            }
            if (cn == 0) break;
            bool pick[MAX_OPTIONAL];
            int tv, tw, took = 0;
            if (knapsack_01(cn, w, v, remaining < sumw ? remaining : sumw, pick, &tv, &tw)) {
                set_err(err, en, "knapsack failed");
                return -2;
            }
            for (int i = 0; i < cn; i++)
                if (pick[i]) { sel[cand[i]] = true; extra_round[cand[i]] = plan->extras_rounds + 1; took++; }
            if (!took) break;
            remaining -= tw;
            plan->extras_rounds++;
        }
        for (int i = 0; i < go->optional_count; i++) {
            int t = go->optional[i];
            if (!kn[t] && !sel[t] && !prereqs_met(g, t, kn, sel)) plan->extras_blocked++;
        }
        plan->extras_optimal = !blocked_start;

        int extras = 0;
        for (int i = 0; i < n; i++) if (sel[i] && !is_core[i]) extras++;
        int off = snprintf(plan->note, sizeof plan->note,
                           "Complete plan: all %d required topics fit in your time.", core_n);
        if (extras == 0 && remaining == 0)
            snprintf(plan->note + off, sizeof plan->note - off, " No time was left over for extra topics.");
        else if (extras == 0)
            snprintf(plan->note + off, sizeof plan->note - off,
                     " %.1f h are left over, but no optional topic is available that fits and has its prerequisites covered.", remaining / 2.0);
        else if (plan->extras_optimal)
            snprintf(plan->note + off, sizeof plan->note - off,
                     " The %d extra topic(s) are the highest-value choice for your remaining time (exact knapsack).", extras);
        else
            snprintf(plan->note + off, sizeof plan->note - off,
                     " Extras were chosen in %d round(s) because some depend on other extras - a good plan, not guaranteed optimal.", plan->extras_rounds);
    } else {
        /* ---- PARTIAL: foundations first, always prerequisite-closed ---- */
        plan->status = PLAN_PARTIAL;
        int remaining = budget_x2;
        for (;;) {
            int best = -1;
            for (int t = 0; t < n; t++) {
                if (!is_core[t] || sel[t] || g->topics[t].hours_x2 > remaining || !prereqs_met(g, t, kn, sel)) continue;
                if (best < 0 || level[t] < level[best] || (level[t] == level[best] && dens[t] > dens[best])) best = t;
            }
            if (best < 0) break;
            sel[best] = true;
            remaining -= g->topics[best].hours_x2;
        }
        plan->shortfall_x2 = plan->required_x2 - budget_x2;
        int off = snprintf(plan->note, sizeof plan->note,
                           "Partial plan: reaching this goal needs %.1f h and you have %.1f h (%.1f h short). "
                           "Foundations come first and every topic's prerequisites are included. "
                           "This is a best-effort selection, not guaranteed optimal.",
                           plan->required_x2 / 2.0, budget_x2 / 2.0, plan->shortfall_x2 / 2.0);
        int any = 0, min_h = 0;
        for (int t = 0; t < n; t++) {
            if (sel[t]) any = 1;
            if (is_core[t] && !sel[t] && prereqs_met(g, t, kn, sel) && (min_h == 0 || g->topics[t].hours_x2 < min_h))
                min_h = g->topics[t].hours_x2;
        }
        if (!any && min_h)
            snprintf(plan->note + off, sizeof plan->note - off,
                     " Your time is too small for even the first topic, which needs %.1f h.", min_h / 2.0);
    }

    /* study order: Kahn's algorithm, highest value-per-hour first among ready topics */
    int order[MAX_TOPICS];
    int m = toposort_subset(g, sel, dens, order, MAX_TOPICS);
    if (m < 0) { set_err(err, en, "could not order the plan"); return -2; }
    for (int i = 0; i < m; i++) {
        int t = order[i];
        PlanItem *it = &plan->items[i];
        it->topic = t;
        it->role = is_core[t] ? ROLE_REQUIRED : ROLE_EXTRA;
        it->depth = is_core[t] ? bfs_depth[t] : -1;
        it->level = level[t];
        it->round = extra_round[t];
        it->priority = dens[t];
        it->effort = cost[t];
        plan->used_x2 += g->topics[t].hours_x2;
        plan->total_value += g->topics[t].value;
        if (is_core[t]) plan->covered_x2 += g->topics[t].hours_x2;
    }
    plan->item_count = m;
    for (int t = 0; t < n; t++)
        if (is_core[t] && !sel[t]) plan->missing[plan->missing_count++] = t;

    char verr[200];
    if (validate_plan(g, known ? kn : NULL, plan, verr, sizeof verr)) {
        set_err(err, en, "internal error, plan rejected by validator: %s", verr);
        return -2;
    }
    return 0;
}
