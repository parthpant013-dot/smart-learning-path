/* test_recommend.c - Stage 4 tests: recommendation engine + validator. Run from project root. */
#include "recommend.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int passed = 0, failed = 0;
#define CHECK(cond, name) do { if (cond) { passed++; printf("  [PASS] %s\n", name); } \
    else { failed++; printf("  [FAIL] %s (line %d)\n", name, __LINE__); } } while (0)

static unsigned rng = 2024;
static int rnd(int mod) { rng = rng * 1103515245u + 12345u; return (int)((rng >> 16) % (unsigned)mod); }

static int pos_of(const Plan *p, int topic) {
    for (int i = 0; i < p->item_count; i++) if (p->items[i].topic == topic) return i;
    return -1;
}

/* Independent re-check written separately from validate_plan(). */
static int plan_ok(const Graph *g, const bool *kn, const Plan *p) {
    int used = 0;
    for (int i = 0; i < p->item_count; i++) {
        int t = p->items[i].topic;
        if (kn && kn[t]) return 0;
        for (int j = 0; j < i; j++) if (p->items[j].topic == t) return 0;
        for (int k = 0; k < g->topics[t].prereq_count; k++) {
            int q = g->topics[t].prereqs[k];
            if (!(kn && kn[q]) && !(pos_of(p, q) >= 0 && pos_of(p, q) < i)) return 0;
        }
        used += g->topics[t].hours_x2;
    }
    return used <= p->budget_x2;
}

/* hand-built graph with one goal */
static void hand(Graph *g, int n, int target, const int *opt, int oc) {
    graph_create(g, n);
    g->goal_count = 1;
    strcpy(g->goals[0].id, "g"); strcpy(g->goals[0].name, "G");
    g->goals[0].target = target;
    g->goals[0].optional_count = oc;
    for (int i = 0; i < oc; i++) g->goals[0].optional[i] = opt[i];
}

static int extras_value(const Graph *g, const Plan *p) {
    int v = 0;
    for (int i = 0; i < p->item_count; i++) if (p->items[i].role == ROLE_EXTRA) v += g->topics[p->items[i].topic].value;
    return v;
}

/* exhaustive optimum for the extras: every subset of optional topics that is prerequisite-closed */
static int brute_extras(const Graph *g, const Goal *go, const bool *kn, const bool *core, int leftover) {
    int best = 0, oc = go->optional_count;
    for (int mask = 0; mask < (1 << oc); mask++) {
        bool in[MAX_TOPICS] = { false };
        int w = 0, v = 0, ok = 1;
        for (int i = 0; i < oc && ok; i++) {
            if (!(mask >> i & 1)) continue;
            int t = go->optional[i];
            if (kn[t] || core[t]) ok = 0;
            in[t] = true; w += g->topics[t].hours_x2; v += g->topics[t].value;
        }
        if (!ok || w > leftover) continue;
        for (int t = 0; t < g->topic_count && ok; t++)
            if (in[t]) for (int k = 0; k < g->topics[t].prereq_count; k++) {
                int q = g->topics[t].prereqs[k];
                if (!kn[q] && !core[q] && !in[q]) ok = 0;
            }
        if (ok && v > best) best = v;
    }
    return best;
}

int main(void) {
    char err[256];
    Plan p;

    printf("Simple prerequisite graph\n");
    Graph g; hand(&g, 3, 2, NULL, 0);
    for (int i = 0; i < 3; i++) g.topics[i].hours_x2 = 4;
    graph_add_edge(&g, 0, 1); graph_add_edge(&g, 1, 2);
    int rc = recommend(&g, 0, NULL, 20, &p, err, sizeof err);
    CHECK(rc == 0 && p.status == PLAN_COMPLETE, "chain a -> b -> c: complete plan");
    CHECK(p.item_count == 3 && p.items[0].topic == 0 && p.items[1].topic == 1 && p.items[2].topic == 2, "order is a, b, c");
    CHECK(p.used_x2 == 12 && p.required_x2 == 12 && p.shortfall_x2 == 0, "hours: 6 h required and used");
    CHECK(p.items[2].depth == 0 && p.items[0].depth == 2, "depth counts steps from the goal");
    CHECK(plan_ok(&g, NULL, &p), "independent check agrees the plan is valid");
    graph_free(&g);

    printf("Multiple valid orders\n");
    hand(&g, 4, 3, NULL, 0);
    graph_add_edge(&g, 0, 1); graph_add_edge(&g, 0, 2); graph_add_edge(&g, 1, 3); graph_add_edge(&g, 2, 3);
    g.topics[1].value = 9; g.topics[2].value = 2;
    recommend(&g, 0, NULL, 100, &p, err, sizeof err);
    int b1 = pos_of(&p, 1), c1 = pos_of(&p, 2);
    CHECK(plan_ok(&g, NULL, &p) && b1 < c1, "high-value B before C");
    g.topics[1].value = 2; g.topics[2].value = 9;
    recommend(&g, 0, NULL, 100, &p, err, sizeof err);
    CHECK(plan_ok(&g, NULL, &p) && pos_of(&p, 2) < pos_of(&p, 1), "swapping values flips the order, still valid");
    graph_free(&g);

    printf("Circular dependency\n");
    hand(&g, 3, 2, NULL, 0);
    graph_add_edge(&g, 0, 1); graph_add_edge(&g, 1, 2); graph_add_edge(&g, 2, 0);
    rc = recommend(&g, 0, NULL, 100, &p, err, sizeof err);
    CHECK(rc == -2 && strstr(err, "circular dependency") != NULL, "engine refuses cyclic data with a clear message");
    graph_free(&g);

    Graph real;
    graph_load("data/topics.json", "data/goals.json", &real, err, sizeof err);
    int ml = graph_find_goal(&real, "machine-learning");
    int mlt = real.goals[ml].target;

    printf("Student already knows some topics\n");
    bool kn[MAX_TOPICS] = { false };
    kn[graph_find_topic(&real, "prog-basics")] = kn[graph_find_topic(&real, "calculus")] = true;
    rc = recommend(&real, ml, kn, 240, &p, err, sizeof err);
    CHECK(rc == 0 && p.status == PLAN_COMPLETE && p.required_x2 == 176, "ML with programming + calculus known: 88 h required");
    CHECK(pos_of(&p, graph_find_topic(&real, "prog-basics")) < 0 && pos_of(&p, graph_find_topic(&real, "calculus")) < 0, "known topics are not scheduled");
    CHECK(plan_ok(&real, kn, &p) && p.items[p.item_count - 1].topic >= 0, "plan respects prerequisites");
    CHECK(p.chain_len >= 2 && p.chain[p.chain_len - 1] == mlt && p.chain_effort > 0, "Dijkstra chain ends at the goal");
    CHECK(p.chain_effort <= 0 + p.required_x2 / 2.0 * 1.6, "chain effort is below the plan's maximum possible effort");

    bool all[MAX_TOPICS];
    int nodes[MAX_TOPICS], depth[MAX_TOPICS];
    int cn = bfs_prereq_closure(&real, mlt, NULL, nodes, depth, MAX_TOPICS);
    memset(all, 0, sizeof all);
    for (int i = 0; i < cn; i++) all[nodes[i]] = true;
    all[mlt] = false;
    rc = recommend(&real, ml, all, 100, &p, err, sizeof err);
    CHECK(rc == 0 && p.item_count >= 1 && p.items[p.item_count - 1].topic == mlt && p.required_x2 == 24, "everything but the goal known: only the goal is required");
    all[mlt] = true;
    rc = recommend(&real, ml, all, 100, &p, err, sizeof err);
    CHECK(rc == 0 && p.status == PLAN_ALREADY_KNOWN && p.item_count == 0, "goal already known: nothing to study");

    printf("Very limited budget\n");
    rc = recommend(&real, ml, NULL, 20, &p, err, sizeof err);   /* 10 h */
    CHECK(rc == 0 && p.status == PLAN_PARTIAL && p.item_count == 1 && p.items[0].topic == graph_find_topic(&real, "prog-basics"),
          "10 h, nothing known: partial plan = programming basics only");
    CHECK(p.shortfall_x2 == p.required_x2 - 20 && p.missing_count == cn - 1 && pos_of(&p, mlt) < 0, "shortfall and missing topics reported; goal not included");
    CHECK(plan_ok(&real, NULL, &p), "partial plan is prerequisite-valid");
    rc = recommend(&real, ml, NULL, 18, &p, err, sizeof err);   /* 9 h: first topic needs 10 */
    CHECK(rc == 0 && p.status == PLAN_PARTIAL && p.item_count == 0 && strstr(p.note, "too small"), "9 h: empty plan with an explanation");
    rc = recommend(&real, ml, NULL, 0, &p, err, sizeof err);
    CHECK(rc == 0 && p.status == PLAN_PARTIAL && p.item_count == 0, "zero hours: empty partial plan, not an error");

    printf("Budget large enough to cover the goal\n");
    int req = 0;
    for (int i = 0; i < cn; i++) req += real.topics[nodes[i]].hours_x2;
    rc = recommend(&real, ml, NULL, req, &p, err, sizeof err);
    CHECK(rc == 0 && p.status == PLAN_COMPLETE && p.used_x2 == req && pos_of(&p, mlt) == p.item_count - 1, "budget exactly equal to requirement: complete, goal last");
    rc = recommend(&real, ml, NULL, req - 1, &p, err, sizeof err);
    CHECK(rc == 0 && p.status == PLAN_PARTIAL && pos_of(&p, mlt) < 0, "half an hour less: partial, goal not claimed");
    rc = recommend(&real, ml, NULL, 600, &p, err, sizeof err);
    CHECK(rc == 0 && p.status == PLAN_COMPLETE && p.item_count > cn && extras_value(&real, &p) > 0 && p.extras_optimal, "plenty of time: required + extras, extras provably optimal");
    int web = graph_find_goal(&real, "web-dev");
    rc = recommend(&real, web, NULL, 2000, &p, err, sizeof err);
    CHECK(rc == 0 && p.status == PLAN_COMPLETE && !p.extras_optimal && p.extras_rounds >= 2 &&
          pos_of(&p, graph_find_topic(&real, "git")) < pos_of(&p, graph_find_topic(&real, "deployment")),
          "web-dev: deployment needs the extra 'git' -> chosen in rounds, honestly flagged as not guaranteed optimal");

    printf("Prerequisites make a topic infeasible\n");
    hand(&g, 2, 1, NULL, 0);
    graph_add_edge(&g, 0, 1);
    g.topics[0].hours_x2 = 20; g.topics[1].hours_x2 = 2; g.topics[1].value = 10;
    rc = recommend(&g, 0, NULL, 10, &p, err, sizeof err);   /* 5 h: advanced topic fits alone, its prerequisite does not */
    CHECK(rc == 0 && p.status == PLAN_PARTIAL && p.item_count == 0 && p.missing_count == 2, "advanced topic is NOT recommended without its prerequisite");
    graph_free(&g);

    int opt1[] = { 4, 5, 6 };
    hand(&g, 8, 3, opt1, 3);   /* 0..3 diamond; extras 4 (needs 0), 5 (needs unrelated 7), 6 (needs extra 4) */
    graph_add_edge(&g, 0, 1); graph_add_edge(&g, 0, 2); graph_add_edge(&g, 1, 3); graph_add_edge(&g, 2, 3);
    graph_add_edge(&g, 0, 4); graph_add_edge(&g, 7, 5); graph_add_edge(&g, 4, 6);
    g.topics[4].value = 9; g.topics[5].value = 10; g.topics[6].value = 8;
    rc = recommend(&g, 0, NULL, 400, &p, err, sizeof err);
    CHECK(rc == 0 && pos_of(&p, 5) < 0, "extra whose prerequisite is outside the plan is never selected");
    CHECK(pos_of(&p, 4) >= 0 && pos_of(&p, 6) >= 0 && pos_of(&p, 4) < pos_of(&p, 6) && p.extras_rounds == 2, "extra chain 4 -> 6 selected in two rounds, in order");
    CHECK(p.extras_blocked == 1 && !p.extras_optimal && plan_ok(&g, NULL, &p), "blocked extra counted; plan flagged not guaranteed optimal");
    int opt2[] = { 4, 5 };
    g.goals[0].optional_count = 2; g.goals[0].optional[0] = opt2[0]; g.goals[0].optional[1] = opt2[1];
    rc = recommend(&g, 0, NULL, 400, &p, err, sizeof err);
    CHECK(rc == 0 && p.extras_optimal && pos_of(&p, 4) >= 0 && pos_of(&p, 5) < 0, "no extra depends on another extra: optimal flag is true");
    graph_free(&g);

    printf("Invalid or missing input\n");
    CHECK(recommend(NULL, 0, NULL, 10, &p, err, sizeof err) == -1, "NULL graph");
    CHECK(recommend(&real, 0, NULL, 10, NULL, err, sizeof err) == -1, "NULL plan");
    CHECK(recommend(&real, -1, NULL, 10, &p, err, sizeof err) == -1, "negative goal index");
    CHECK(recommend(&real, real.goal_count, NULL, 10, &p, err, sizeof err) == -1, "goal index out of range");
    CHECK(recommend(&real, ml, NULL, -2, &p, err, sizeof err) == -1 && err[0], "negative budget with a message");
    CHECK(recommend(&real, ml, NULL, REC_MAX_BUDGET_X2 + 1, &p, err, sizeof err) == -1, "absurdly large budget");
    CHECK(recommend(&real, ml, NULL, 100, &p, NULL, 0) == 0, "NULL error buffer is tolerated");

    printf("Validator catches broken plans\n");
    kn[graph_find_topic(&real, "prog-basics")] = kn[graph_find_topic(&real, "calculus")] = true;
    recommend(&real, ml, kn, 240, &p, err, sizeof err);
    CHECK(validate_plan(&real, kn, &p, err, sizeof err) == 0, "untouched plan validates");
    Plan q = p;
    PlanItem tmp = q.items[0]; q.items[0] = q.items[q.item_count - 1]; q.items[q.item_count - 1] = tmp;
    CHECK(validate_plan(&real, kn, &q, err, sizeof err) == -1 && strstr(err, "prerequisite"), "reordered plan is rejected");
    q = p;
    memmove(&q.items[1], &q.items[2], sizeof(PlanItem) * (q.item_count - 2)); q.item_count--;
    CHECK(validate_plan(&real, kn, &q, err, sizeof err) == -1, "plan with a missing prerequisite is rejected");
    q = p; q.items[1] = q.items[0];
    CHECK(validate_plan(&real, kn, &q, err, sizeof err) == -1 && strstr(err, "twice"), "duplicate topic is rejected");
    q = p; q.items[0].topic = graph_find_topic(&real, "calculus");
    CHECK(validate_plan(&real, kn, &q, err, sizeof err) == -1 && strstr(err, "already known"), "scheduling a known topic is rejected");
    q = p; q.budget_x2 = q.used_x2 - 1;
    CHECK(validate_plan(&real, kn, &q, err, sizeof err) == -1 && strstr(err, "budget"), "plan over budget is rejected");
    q = p; q.items[0].topic = 9999;
    CHECK(validate_plan(&real, kn, &q, err, sizeof err) == -1, "invalid topic index is rejected");
    q = p; q.status = PLAN_PARTIAL;
    CHECK(validate_plan(&real, kn, &q, err, sizeof err) == -1, "status that contradicts contents is rejected");

    printf("Randomised property test on the real dataset (4 goals x 300 trials)\n");
    int viol = 0, bad_status = 0, not_max = 0, brute_bad = 0, n_complete = 0, n_partial = 0, n_known = 0, n_opt = 0;
    for (int gi = 0; gi < real.goal_count; gi++) {
        const Goal *go = &real.goals[gi];
        for (int trial = 0; trial < 300; trial++) {
            bool k2[MAX_TOPICS] = { false }, core[MAX_TOPICS] = { false };
            for (int i = 0; i < real.topic_count; i++) k2[i] = rnd(5) == 0;
            int budget = rnd(300) * 2 + rnd(2);
            if (recommend(&real, gi, k2, budget, &p, err, sizeof err) != 0) { viol++; continue; }
            if (!plan_ok(&real, k2, &p)) viol++;
            int m = bfs_prereq_closure(&real, go->target, k2, nodes, depth, MAX_TOPICS), r = 0;
            for (int i = 0; i < m; i++) { core[nodes[i]] = true; r += real.topics[nodes[i]].hours_x2; }
            if (m == 0) { n_known++; if (p.status != PLAN_ALREADY_KNOWN || p.item_count) bad_status++; continue; }
            if (budget >= r) {
                n_complete++;
                if (p.status != PLAN_COMPLETE) bad_status++;
                for (int i = 0; i < m; i++) if (pos_of(&p, nodes[i]) < 0) bad_status++;
                int best = brute_extras(&real, go, k2, core, budget - r), got = extras_value(&real, &p);
                if (got > best) brute_bad++;
                if (p.extras_optimal) { n_opt++; if (got != best) brute_bad++; }
            } else {
                n_partial++;
                if (p.status != PLAN_PARTIAL || pos_of(&p, go->target) >= 0 || p.shortfall_x2 != r - budget) bad_status++;
                for (int i = 0; i < p.item_count; i++) if (p.items[i].role != ROLE_REQUIRED) bad_status++;
                for (int i = 0; i < p.missing_count; i++) {       /* nothing that is ready and affordable was left out */
                    int t = p.missing[i], ready = 1;
                    for (int k = 0; k < real.topics[t].prereq_count; k++) {
                        int q2 = real.topics[t].prereqs[k];
                        if (!k2[q2] && pos_of(&p, q2) < 0) ready = 0;
                    }
                    if (ready && real.topics[t].hours_x2 <= budget - p.used_x2) not_max++;
                }
            }
        }
    }
    CHECK(viol == 0, "1200 random plans: every plan passes the independent prerequisite/budget check");
    CHECK(bad_status == 0, "status, coverage and shortfall are correct in every trial");
    CHECK(not_max == 0, "partial plans never leave an affordable, ready required topic unused");
    CHECK(brute_bad == 0, "extras never beat brute force, and match it whenever flagged optimal");
    CHECK(n_complete > 100 && n_partial > 100 && n_known > 0 && n_opt > 20, "trials covered complete, partial, already-known and provably-optimal cases");
    printf("      (complete %d, partial %d, already known %d, flagged optimal %d)\n", n_complete, n_partial, n_known, n_opt);

    graph_free(&real);
    printf("\n%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
