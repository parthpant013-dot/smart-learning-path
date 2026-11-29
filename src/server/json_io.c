/* json_io.c - JSON serialisation for the API. */
#include "json_io.h"
#include "cJSON.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *finish(cJSON *root) {
    if (!root) return NULL;
    char *s = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return s;
}

static double hrs(int x2) { return x2 / 2.0; }

static cJSON *id_array(const Graph *g, const int *idx, int n) {
    cJSON *a = cJSON_CreateArray();
    for (int i = 0; i < n; i++) cJSON_AddItemToArray(a, cJSON_CreateString(g->topics[idx[i]].id));
    return a;
}

/* "A, B and 2 more" */
static void name_list(char *dst, size_t cap, const Graph *g, const int *idx, int n, int show) {
    dst[0] = '\0';
    for (int i = 0; i < n && i < show; i++) {
        size_t u = strlen(dst);
        const char *sep = i == 0 ? "" : (i == n - 1 && n <= show ? " and " : ", ");
        snprintf(dst + u, cap - u, "%s%s", sep, g->topics[idx[i]].name);
    }
    if (n > show) {
        size_t u = strlen(dst);
        snprintf(dst + u, cap - u, " and %d more", n - show);
    }
}

char *json_error(const char *code, const char *message) {
    cJSON *root = cJSON_CreateObject(), *e = cJSON_AddObjectToObject(root, "error");
    cJSON_AddStringToObject(e, "code", code);
    cJSON_AddStringToObject(e, "message", message);
    return finish(root);
}

char *json_health(const Graph *g) {
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "status", "ok");
    cJSON_AddNumberToObject(root, "topics", g->topic_count);
    cJSON_AddNumberToObject(root, "goals", g->goal_count);
    return finish(root);
}

char *json_goals(const Graph *g) {
    cJSON *root = cJSON_CreateObject(), *arr = cJSON_AddArrayToObject(root, "goals");
    for (int gi = 0; gi < g->goal_count; gi++) {
        const Goal *go = &g->goals[gi];
        int nodes[MAX_TOPICS], depth[MAX_TOPICS];
        int n = bfs_prereq_closure(g, go->target, NULL, nodes, depth, MAX_TOPICS), x2 = 0;
        for (int i = 0; i < n; i++) x2 += g->topics[nodes[i]].hours_x2;
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "id", go->id);
        cJSON_AddStringToObject(o, "name", go->name);
        cJSON_AddStringToObject(o, "description", go->description);
        cJSON_AddStringToObject(o, "target", g->topics[go->target].id);
        cJSON_AddStringToObject(o, "target_name", g->topics[go->target].name);
        cJSON_AddNumberToObject(o, "required_topics", n);
        cJSON_AddNumberToObject(o, "required_hours", hrs(x2));
        cJSON_AddItemToObject(o, "required", id_array(g, nodes, n));
        cJSON_AddItemToObject(o, "optional", id_array(g, go->optional, go->optional_count));
        cJSON_AddItemToArray(arr, o);
    }
    return finish(root);
}

static cJSON *topic_object(const Graph *g, int t, const int *level) {
    const Topic *tp = &g->topics[t];
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "id", tp->id);
    cJSON_AddStringToObject(o, "name", tp->name);
    cJSON_AddStringToObject(o, "category", tp->category);
    cJSON_AddStringToObject(o, "description", tp->description);
    cJSON_AddNumberToObject(o, "hours", hrs(tp->hours_x2));
    cJSON_AddNumberToObject(o, "value", tp->value);
    cJSON_AddNumberToObject(o, "difficulty", tp->difficulty);
    cJSON_AddNumberToObject(o, "level", level[t]);
    cJSON_AddItemToObject(o, "prereqs", id_array(g, tp->prereqs, tp->prereq_count));
    cJSON_AddItemToObject(o, "unlocks", id_array(g, tp->dependents, tp->dependent_count));
    return o;
}

char *json_topics(const Graph *g) {
    int level[MAX_TOPICS];
    if (dfs_compute_levels(g, level)) return NULL;
    cJSON *root = cJSON_CreateObject(), *arr = cJSON_AddArrayToObject(root, "topics");
    for (int t = 0; t < g->topic_count; t++) cJSON_AddItemToArray(arr, topic_object(g, t, level));
    return finish(root);
}

char *json_graph(const Graph *g) {
    int level[MAX_TOPICS];
    if (dfs_compute_levels(g, level)) return NULL;
    cJSON *root = cJSON_CreateObject();
    cJSON *nodes = cJSON_AddArrayToObject(root, "nodes"), *edges = cJSON_AddArrayToObject(root, "edges");
    int max_level = 0;
    for (int t = 0; t < g->topic_count; t++) {
        const Topic *tp = &g->topics[t];
        cJSON *n = cJSON_CreateObject();
        cJSON_AddStringToObject(n, "id", tp->id);
        cJSON_AddStringToObject(n, "name", tp->name);
        cJSON_AddStringToObject(n, "category", tp->category);
        cJSON_AddNumberToObject(n, "hours", hrs(tp->hours_x2));
        cJSON_AddNumberToObject(n, "value", tp->value);
        cJSON_AddNumberToObject(n, "level", level[t]);
        cJSON_AddItemToArray(nodes, n);
        if (level[t] > max_level) max_level = level[t];
        for (int k = 0; k < tp->prereq_count; k++) {
            cJSON *e = cJSON_CreateObject();
            cJSON_AddStringToObject(e, "source", g->topics[tp->prereqs[k]].id);   /* prerequisite */
            cJSON_AddStringToObject(e, "target", tp->id);                         /* dependent */
            cJSON_AddItemToArray(edges, e);
        }
    }
    cJSON_AddNumberToObject(root, "max_level", max_level);
    cJSON *goals = cJSON_AddObjectToObject(root, "goal_topics");   /* goal id -> required topic ids */
    for (int gi = 0; gi < g->goal_count; gi++) {
        int ns[MAX_TOPICS], dp[MAX_TOPICS];
        int n = bfs_prereq_closure(g, g->goals[gi].target, NULL, ns, dp, MAX_TOPICS);
        cJSON_AddItemToObject(goals, g->goals[gi].id, id_array(g, ns, n));
    }
    return finish(root);
}

char *json_topic_detail(const Graph *g, int t) {
    int level[MAX_TOPICS];
    if (t < 0 || t >= g->topic_count || dfs_compute_levels(g, level)) return NULL;
    cJSON *o = topic_object(g, t, level);
    int ns[MAX_TOPICS], dp[MAX_TOPICS];

    int n = bfs_prereq_closure(g, t, NULL, ns, dp, MAX_TOPICS), x2 = 0;
    cJSON *all_pre = cJSON_AddArrayToObject(o, "all_prerequisites");   /* transitive, BFS order, excludes itself */
    for (int i = 1; i < n; i++) {
        cJSON *e = cJSON_CreateObject();
        cJSON_AddStringToObject(e, "id", g->topics[ns[i]].id);
        cJSON_AddStringToObject(e, "name", g->topics[ns[i]].name);
        cJSON_AddNumberToObject(e, "steps_before", dp[i]);
        cJSON_AddItemToArray(all_pre, e);
        x2 += g->topics[ns[i]].hours_x2;
    }
    cJSON_AddNumberToObject(o, "prerequisite_hours", hrs(x2));

    n = bfs_dependents(g, t, ns, dp, MAX_TOPICS);
    cJSON *all_un = cJSON_AddArrayToObject(o, "all_unlocks");
    for (int i = 0; i < n; i++) {
        cJSON *e = cJSON_CreateObject();
        cJSON_AddStringToObject(e, "id", g->topics[ns[i]].id);
        cJSON_AddStringToObject(e, "name", g->topics[ns[i]].name);
        cJSON_AddNumberToObject(e, "steps_after", dp[i]);
        cJSON_AddItemToArray(all_un, e);
    }

    cJSON *goals = cJSON_AddArrayToObject(o, "goals");   /* how this topic relates to each goal */
    for (int gi = 0; gi < g->goal_count; gi++) {
        const Goal *go = &g->goals[gi];
        const char *role = NULL;
        int m = bfs_prereq_closure(g, go->target, NULL, ns, dp, MAX_TOPICS);
        for (int i = 0; i < m; i++) if (ns[i] == t) role = ns[i] == go->target ? "goal" : "required";
        for (int i = 0; !role && i < go->optional_count; i++) if (go->optional[i] == t) role = "optional";
        if (!role) continue;
        cJSON *e = cJSON_CreateObject();
        cJSON_AddStringToObject(e, "id", go->id);
        cJSON_AddStringToObject(e, "name", go->name);
        cJSON_AddStringToObject(e, "role", role);
        cJSON_AddItemToArray(goals, e);
    }
    return finish(o);
}

/* ---------- plan ---------- */

static const char *status_name(PlanStatus s) {
    return s == PLAN_COMPLETE ? "complete" : s == PLAN_PARTIAL ? "partial" : "already_known";
}

char *json_plan(const Graph *g, const Plan *p, const bool *known) {
    const Goal *go = &g->goals[p->goal];
    const Topic *target = &g->topics[go->target];
    bool in_plan[MAX_TOPICS] = { false }, in_goal[MAX_TOPICS] = { false };
    for (int i = 0; i < p->item_count; i++) {
        in_plan[p->items[i].topic] = true;
        if (p->items[i].role == ROLE_REQUIRED) in_goal[p->items[i].topic] = true;
    }
    for (int i = 0; i < p->missing_count; i++) in_goal[p->missing[i]] = true;

    cJSON *root = cJSON_CreateObject();
    cJSON *goal = cJSON_AddObjectToObject(root, "goal");
    cJSON_AddStringToObject(goal, "id", go->id);
    cJSON_AddStringToObject(goal, "name", go->name);
    cJSON_AddStringToObject(goal, "target", target->id);
    cJSON_AddStringToObject(root, "status", status_name(p->status));
    cJSON_AddStringToObject(root, "summary", p->note);
    cJSON_AddNumberToObject(root, "budget_hours", hrs(p->budget_x2));
    cJSON_AddNumberToObject(root, "required_hours", hrs(p->required_x2));
    cJSON_AddNumberToObject(root, "used_hours", hrs(p->used_x2));
    cJSON_AddNumberToObject(root, "covered_required_hours", hrs(p->covered_x2));
    cJSON_AddNumberToObject(root, "shortfall_hours", hrs(p->shortfall_x2));
    cJSON_AddNumberToObject(root, "total_value", p->total_value);
    double pct = p->status == PLAN_PARTIAL ? 100.0 * p->covered_x2 / p->required_x2 : 100.0;
    cJSON_AddNumberToObject(root, "goal_progress_percent", floor(pct * 10 + 0.5) / 10);

    const char *guarantee =
        p->status == PLAN_ALREADY_KNOWN ? "Nothing to plan." :
        p->status == PLAN_PARTIAL ? "Valid best-effort plan. Every prerequisite is respected, but it is not guaranteed to be the best possible selection." :
        p->item_count && p->extras_optimal ? "Required topics are exact. Extra topics are optimal for your leftover time (exact knapsack)." :
        "Required topics are exact. Extra topics are best-effort because some depend on other extras.";
    cJSON_AddStringToObject(root, "guarantee", guarantee);

    cJSON *ex = cJSON_AddObjectToObject(root, "extras");
    cJSON_AddBoolToObject(ex, "optimal", p->status == PLAN_COMPLETE && p->extras_optimal);
    cJSON_AddNumberToObject(ex, "rounds", p->extras_rounds);
    cJSON_AddNumberToObject(ex, "blocked", p->extras_blocked);

    cJSON *chain = cJSON_AddObjectToObject(root, "cheapest_chain");
    cJSON_AddItemToObject(chain, "topics", id_array(g, p->chain, p->chain_len));
    cJSON_AddNumberToObject(chain, "effort", floor(p->chain_effort * 10 + 0.5) / 10);
    cJSON_AddStringToObject(chain, "note", "The least-effort chain of topics leading to the goal. It is a lower bound on the effort of any plan; other prerequisites are still required.");

    cJSON *items = cJSON_AddArrayToObject(root, "items");
    int cum_x2 = 0;
    for (int i = 0; i < p->item_count; i++) {
        const PlanItem *it = &p->items[i];
        const Topic *tp = &g->topics[it->topic];
        cum_x2 += tp->hours_x2;
        cJSON *o = cJSON_CreateObject();
        cJSON_AddNumberToObject(o, "order", i + 1);
        cJSON_AddStringToObject(o, "id", tp->id);
        cJSON_AddStringToObject(o, "name", tp->name);
        cJSON_AddStringToObject(o, "category", tp->category);
        cJSON_AddStringToObject(o, "role", it->role == ROLE_REQUIRED ? "required" : "extra");
        cJSON_AddNumberToObject(o, "hours", hrs(tp->hours_x2));
        cJSON_AddNumberToObject(o, "cumulative_hours", hrs(cum_x2));
        cJSON_AddNumberToObject(o, "value", tp->value);
        cJSON_AddNumberToObject(o, "difficulty", tp->difficulty);
        cJSON_AddNumberToObject(o, "priority", floor(it->priority * 100 + 0.5) / 100);   /* value per hour */
        cJSON_AddNumberToObject(o, "level", it->level);
        cJSON_AddNumberToObject(o, "steps_from_goal", it->depth);

        cJSON *pre = cJSON_AddArrayToObject(o, "prereqs");
        for (int k = 0; k < tp->prereq_count; k++) {
            int q = tp->prereqs[k];
            cJSON *e = cJSON_CreateObject();
            cJSON_AddStringToObject(e, "id", g->topics[q].id);
            cJSON_AddStringToObject(e, "name", g->topics[q].name);
            cJSON_AddStringToObject(e, "status", known && known[q] ? "known" : in_plan[q] ? "in_plan" : "missing");
            cJSON_AddItemToArray(pre, e);
        }
        int un[MAX_DEPENDENTS], un_n = 0;
        for (int k = 0; k < tp->dependent_count; k++)
            if (in_goal[tp->dependents[k]] || in_plan[tp->dependents[k]]) un[un_n++] = tp->dependents[k];
        cJSON_AddItemToObject(o, "unlocks", id_array(g, un, un_n));

        char list[200], why[480];
        name_list(list, sizeof list, g, un, un_n, 3);
        if (it->role == ROLE_REQUIRED) {
            int off;
            if (it->depth == 0)
                off = snprintf(why, sizeof why, "This is your goal topic; everything else in the plan prepares you for it.");
            else if (it->depth == 1)
                off = snprintf(why, sizeof why, "A direct prerequisite of %s, so it cannot be skipped.", target->name);
            else
                off = snprintf(why, sizeof why, "Required for %s: it sits %d steps before the goal in the prerequisite chain.", target->name, it->depth);
            if (un_n && it->depth > 0)
                off += snprintf(why + off, sizeof why - off, " It unlocks %s.", list);
            else if (!tp->prereq_count && it->depth > 0)
                off += snprintf(why + off, sizeof why - off, " It is a foundation with no prerequisites.");
            if (p->status == PLAN_PARTIAL)
                snprintf(why + off, sizeof why - off, " Chosen within your limited time because all of its prerequisites are covered.");
        } else {
            int off = snprintf(why, sizeof why,
                               "Optional boost for %s: value %d/10 for %.1f h (%.2f value per hour), picked to use your spare time.",
                               go->name, tp->value, hrs(tp->hours_x2), it->priority);
            if (it->round > 1)
                snprintf(why + off, sizeof why - off, " It became available only after another extra topic was added.");
        }
        cJSON_AddStringToObject(o, "why", why);
        cJSON_AddItemToArray(items, o);
    }

    cJSON *miss = cJSON_AddArrayToObject(root, "missing");
    for (int i = 0; i < p->missing_count; i++) {
        const Topic *tp = &g->topics[p->missing[i]];
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "id", tp->id);
        cJSON_AddStringToObject(o, "name", tp->name);
        cJSON_AddNumberToObject(o, "hours", hrs(tp->hours_x2));
        cJSON_AddItemToArray(miss, o);
    }
    cJSON *kn = cJSON_AddArrayToObject(root, "known");
    for (int t = 0; known && t < g->topic_count; t++)
        if (known[t]) cJSON_AddItemToArray(kn, cJSON_CreateString(g->topics[t].id));
    return finish(root);
}

/* ---------- request parsing ---------- */

static void set_err(char *err, size_t n, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, n, fmt, ap);
    va_end(ap);
}

int parse_recommend_request(const Graph *g, const char *body, size_t len,
                            int *goal, int *budget_x2, bool *known,
                            char *err, size_t en) {
    for (int i = 0; i < MAX_TOPICS; i++) known[i] = false;
    if (!body || len == 0) { set_err(err, en, "The request body is empty. Send JSON with 'goal', 'hours' and 'known'."); return -1; }
    cJSON *root = cJSON_ParseWithLength(body, len);
    if (!root || !cJSON_IsObject(root)) {
        cJSON_Delete(root);
        set_err(err, en, "The request body is not a valid JSON object.");
        return -1;
    }
    int rc = -1;
    const cJSON *gj = cJSON_GetObjectItemCaseSensitive(root, "goal");
    const cJSON *hj = cJSON_GetObjectItemCaseSensitive(root, "hours");
    const cJSON *kj = cJSON_GetObjectItemCaseSensitive(root, "known");

    if (!cJSON_IsString(gj) || !gj->valuestring[0]) { set_err(err, en, "'goal' is required and must be a goal id such as \"machine-learning\"."); goto done; }
    *goal = graph_find_goal(g, gj->valuestring);
    if (*goal < 0) {
        char ids[200] = "";
        for (int i = 0; i < g->goal_count; i++) {
            size_t u = strlen(ids);
            snprintf(ids + u, sizeof ids - u, "%s%s", i ? ", " : "", g->goals[i].id);
        }
        set_err(err, en, "Unknown goal '%.60s'. Available goals: %s.", gj->valuestring, ids);
        goto done;
    }
    if (!cJSON_IsNumber(hj) || !isfinite(hj->valuedouble)) { set_err(err, en, "'hours' is required and must be a number."); goto done; }
    if (hj->valuedouble < 0) { set_err(err, en, "'hours' cannot be negative."); goto done; }
    if (hj->valuedouble > REC_MAX_BUDGET_X2 / 2) { set_err(err, en, "'hours' is too large (maximum %d).", REC_MAX_BUDGET_X2 / 2); goto done; }
    *budget_x2 = (int)floor(hj->valuedouble * 2 + 1e-9);   /* study time is planned in half-hours */

    if (kj) {
        if (!cJSON_IsArray(kj)) { set_err(err, en, "'known' must be an array of topic ids."); goto done; }
        const cJSON *k;
        cJSON_ArrayForEach(k, kj) {
            if (!cJSON_IsString(k)) { set_err(err, en, "'known' must contain only topic id strings."); goto done; }
            int t = graph_find_topic(g, k->valuestring);
            if (t < 0) { set_err(err, en, "Unknown topic '%.60s' in 'known'.", k->valuestring); goto done; }
            known[t] = true;
        }
    }
    rc = 0;
done:
    cJSON_Delete(root);
    return rc;
}
