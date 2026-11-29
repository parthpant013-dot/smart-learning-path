/* recommend.h - the recommendation engine and the prerequisite validator. */
#ifndef RECOMMEND_H
#define RECOMMEND_H

#include <stddef.h>
#include "algorithms.h"

#define REC_MAX_BUDGET_X2 200000   /* 100000 hours, expressed in half-hours */

typedef enum {
    PLAN_COMPLETE = 0,       /* every required topic fits in the budget */
    PLAN_PARTIAL = 1,        /* budget too small: valid best-effort plan, goal NOT reached */
    PLAN_ALREADY_KNOWN = 2   /* the student already knows the target topic */
} PlanStatus;

typedef enum { ROLE_REQUIRED = 0, ROLE_EXTRA = 1 } PlanRole;

typedef struct {
    int      topic;      /* index into Graph.topics */
    PlanRole role;
    int      depth;      /* steps from the goal in the prerequisite graph (BFS); -1 for extras */
    int      level;      /* length of the longest prerequisite chain below it (DFS) */
    int      round;      /* extras: knapsack round that picked it (1 = first); 0 otherwise */
    double   priority;   /* value per hour, used to break ordering ties */
    double   effort;     /* difficulty-weighted hours (Dijkstra weight) */
} PlanItem;

typedef struct {
    int        goal;                 /* goal index */
    PlanStatus status;
    int        budget_x2;            /* study budget, half-hours */
    int        required_x2;          /* total hours still needed to reach the goal */
    int        used_x2;              /* hours of all topics in the plan */
    int        covered_x2;           /* hours of required topics included in the plan */
    int        shortfall_x2;         /* hours missing to reach the goal (0 if complete) */
    int        total_value;          /* sum of value scores of planned topics */
    int        item_count;
    PlanItem   items[MAX_TOPICS];    /* in study order: each topic comes after its prerequisites */
    int        extras_rounds;        /* number of knapsack rounds used for extra topics */
    int        extras_blocked;       /* extra topics left out because a prerequisite is not in the plan */
    bool       extras_optimal;       /* true only if the extras are provably value-optimal */
    int        chain_len;            /* Dijkstra: cheapest chain of topics to the goal */
    int        chain[MAX_TOPICS];
    double     chain_effort;         /* its effort; a lower bound for any valid plan */
    int        missing_count;        /* required topics NOT covered (partial plans) */
    int        missing[MAX_TOPICS];
    char       note[320];            /* plain-language summary of what kind of plan this is */
} Plan;

/* Builds a plan for `goal` (index into g->goals). `known` (may be NULL) marks
 * topics the student already understands. Returns 0 on success;
 * -1 for invalid input (bad goal, budget out of range, NULL arguments);
 * -2 if the topic data is unusable (cycle) or an internal check fails.
 * A message is written to err. Every plan returned has passed validate_plan. */
int recommend(const Graph *g, int goal, const bool *known, int budget_x2,
              Plan *plan, char *err, size_t err_len);

/* Independent check of a plan against the graph: no duplicates, no known
 * topics, every prerequisite is known or scheduled EARLIER, hours add up and
 * respect the budget, and the status matches the contents.
 * Returns 0 if valid, otherwise -1 with the reason in err. */
int validate_plan(const Graph *g, const bool *known, const Plan *plan,
                  char *err, size_t err_len);

#endif
