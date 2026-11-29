/* graph.h - topic graph data model and JSON loader.
 * Edge direction: prerequisite -> dependent (A -> B means "learn A before B"). */
#ifndef GRAPH_H
#define GRAPH_H

#include <stddef.h>

#define MAX_TOPICS      128
#define MAX_GOALS       16
#define MAX_PREREQS     12   /* prerequisites per topic  */
#define MAX_DEPENDENTS  32   /* topics unlocked by one topic */
#define MAX_OPTIONAL    24   /* optional enrichment topics per goal */
#define ID_LEN          48
#define NAME_LEN        96
#define CAT_LEN         32
#define DESC_LEN        256

typedef struct {
    char id[ID_LEN];
    char name[NAME_LEN];
    char category[CAT_LEN];
    char description[DESC_LEN];
    int  hours_x2;        /* study time in half-hour units (knapsack-friendly integer) */
    int  value;           /* learning-value score, 1..10 */
    int  difficulty;      /* 1..5 */
    int  prereq_count;
    int  prereqs[MAX_PREREQS];          /* indices into Graph.topics */
    int  dependent_count;
    int  dependents[MAX_DEPENDENTS];    /* indices of topics that need this one */
} Topic;

typedef struct {
    char id[ID_LEN];
    char name[NAME_LEN];
    char description[DESC_LEN];
    int  target;                        /* topic index of the goal */
    int  optional_count;
    int  optional[MAX_OPTIONAL];        /* enrichment topics (knapsack candidates) */
} Goal;

typedef struct {
    Topic *topics;
    int    topic_count;
    Goal   goals[MAX_GOALS];
    int    goal_count;
} Graph;

/* Load and validate both files. Returns 0 on success, -1 on failure with a
 * human-readable message in err. On failure the graph is left empty. */
int  graph_load(const char *topics_path, const char *goals_path,
                Graph *g, char *err, size_t err_len);
void graph_free(Graph *g);

int  graph_find_topic(const Graph *g, const char *id);  /* index or -1 */
int  graph_find_goal(const Graph *g, const char *id);   /* index or -1 */

/* Effort of learning each topic: hours * (1 + 0.15 * (difficulty - 1)),
 * so a difficulty-5 topic costs 1.6x its nominal hours. cost[] needs
 * topic_count entries. These are the (non-negative) Dijkstra weights. */
void graph_effort_costs(const Graph *g, double *cost);

/* Build a graph by hand (used by tests): n topics named t0..t(n-1), 1 hour,
 * value 5, no edges. graph_add_edge(prereq, dependent) adds "prereq -> dependent". */
int  graph_create(Graph *g, int n);
int  graph_add_edge(Graph *g, int prereq, int dependent);

#endif
