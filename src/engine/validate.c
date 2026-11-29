/* validate.c - checks that a plan really respects every prerequisite. */
#include "recommend.h"
#include <stdarg.h>
#include <stdio.h>

static void set_err(char *err, size_t n, const char *fmt, ...) {
    if (!err || n == 0) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, n, fmt, ap);
    va_end(ap);
}

int validate_plan(const Graph *g, const bool *known, const Plan *p, char *err, size_t en) {
    if (!g || !g->topics || !p) { set_err(err, en, "invalid arguments"); return -1; }
    if (p->goal < 0 || p->goal >= g->goal_count) { set_err(err, en, "plan refers to an unknown goal"); return -1; }
    if (p->item_count < 0 || p->item_count > g->topic_count) { set_err(err, en, "plan has an impossible number of topics"); return -1; }

    int pos[MAX_TOPICS], used = 0;
    for (int i = 0; i < g->topic_count; i++) pos[i] = -1;

    for (int i = 0; i < p->item_count; i++) {
        int t = p->items[i].topic;
        if (t < 0 || t >= g->topic_count) { set_err(err, en, "plan contains an invalid topic index %d", t); return -1; }
        if (known && known[t]) { set_err(err, en, "'%s' is already known but was scheduled", g->topics[t].id); return -1; }
        if (pos[t] >= 0) { set_err(err, en, "'%s' appears twice in the plan", g->topics[t].id); return -1; }
        pos[t] = i;
        used += g->topics[t].hours_x2;
    }
    for (int i = 0; i < p->item_count; i++) {
        const Topic *t = &g->topics[p->items[i].topic];
        for (int k = 0; k < t->prereq_count; k++) {
            int q = t->prereqs[k];
            if (known && known[q]) continue;
            if (pos[q] < 0) { set_err(err, en, "'%s' is scheduled but its prerequisite '%s' is neither known nor in the plan", t->id, g->topics[q].id); return -1; }
            if (pos[q] > i) { set_err(err, en, "'%s' is scheduled before its prerequisite '%s'", t->id, g->topics[q].id); return -1; }
        }
    }
    if (used != p->used_x2) { set_err(err, en, "plan hours do not add up (%d vs %d)", used, p->used_x2); return -1; }
    if (used > p->budget_x2) { set_err(err, en, "plan needs %.1f h but the budget is %.1f h", used / 2.0, p->budget_x2 / 2.0); return -1; }

    int target = g->goals[p->goal].target;
    bool target_known = known && known[target];
    if (target_known && p->status != PLAN_ALREADY_KNOWN) { set_err(err, en, "target is known but the plan is not marked 'already known'"); return -1; }
    if (p->status == PLAN_ALREADY_KNOWN && (!target_known || p->item_count != 0)) { set_err(err, en, "'already known' plan is inconsistent"); return -1; }
    if (p->status == PLAN_COMPLETE && pos[target] < 0) { set_err(err, en, "complete plan does not contain the goal topic"); return -1; }
    if (p->status == PLAN_PARTIAL && pos[target] >= 0) { set_err(err, en, "partial plan unexpectedly contains the goal topic"); return -1; }
    return 0;
}
