/* json_io.h - turns graph data and plans into JSON, and validates request bodies.
 * All json_* functions return a malloc'd string the caller must free(), or NULL
 * on allocation failure. */
#ifndef JSON_IO_H
#define JSON_IO_H

#include <stddef.h>
#include "recommend.h"

char *json_error(const char *code, const char *message);
char *json_health(const Graph *g);
char *json_goals(const Graph *g);
char *json_topics(const Graph *g);
char *json_graph(const Graph *g);
char *json_topic_detail(const Graph *g, int topic);
char *json_plan(const Graph *g, const Plan *plan, const bool *known);

/* Parses and validates the body of POST /api/recommend:
 *   { "goal": "<goal-id>", "hours": <number>, "known": ["<topic-id>", ...] }
 * Returns 0 and fills the outputs, or -1 with a user-facing message in err. */
int parse_recommend_request(const Graph *g, const char *body, size_t len,
                            int *goal, int *budget_x2, bool *known,
                            char *err, size_t err_len);

#endif
