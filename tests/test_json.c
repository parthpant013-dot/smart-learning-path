/* test_json.c - Stage 5 tests: request validation and the JSON the API sends. Run from project root. */
#include "json_io.h"
#include "cJSON.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int passed = 0, failed = 0;
#define CHECK(cond, name) do { if (cond) { passed++; printf("  [PASS] %s\n", name); } \
    else { failed++; printf("  [FAIL] %s (line %d)\n", name, __LINE__); } } while (0)

static unsigned rng = 77;
static int rnd(int mod) { rng = rng * 1103515245u + 12345u; return (int)((rng >> 16) % (unsigned)mod); }

static int parse_req(const Graph *g, const char *body, int *goal, int *b, bool *kn, char *err) {
    return parse_recommend_request(g, body, strlen(body), goal, b, kn, err, 300);
}
static cJSON *parse_free(char *s) { cJSON *j = s ? cJSON_Parse(s) : NULL; free(s); return j; }
static const char *str(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : ""; }
static double num(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? v->valuedouble : -1e9; }
static int has_id(const cJSON *arr, const char *id) {
    const cJSON *e;
    cJSON_ArrayForEach(e, arr) if (cJSON_IsString(e) ? !strcmp(e->valuestring, id) : !strcmp(str(e, "id"), id)) return 1;
    return 0;
}

int main(void) {
    Graph g; char err[300];
    if (graph_load("data/topics.json", "data/goals.json", &g, err, sizeof err)) { printf("load failed: %s\n", err); return 1; }
    int goal, b; bool kn[MAX_TOPICS];

    printf("Request validation\n");
    CHECK(parse_req(&g, "{\"goal\":\"dsa\",\"hours\":40,\"known\":[\"prog-basics\",\"recursion\"]}", &goal, &b, kn, err) == 0
          && goal == graph_find_goal(&g, "dsa") && b == 80 && kn[graph_find_topic(&g, "recursion")] && !kn[graph_find_topic(&g, "trees")],
          "valid request is parsed (40 h = 80 half-hours, known topics marked)");
    CHECK(parse_req(&g, "{\"goal\":\"dsa\",\"hours\":2.74}", &goal, &b, kn, err) == 0 && b == 5, "2.74 h rounds down to 2.5 h (planned in half-hours)");
    CHECK(parse_req(&g, "{\"goal\":\"dsa\",\"hours\":0}", &goal, &b, kn, err) == 0 && b == 0, "0 hours is accepted");
    CHECK(parse_req(&g, "{\"goal\":\"dsa\",\"hours\":5}", &goal, &b, kn, err) == 0, "'known' may be omitted");
    CHECK(parse_recommend_request(&g, "", 0, &goal, &b, kn, err, sizeof err) == -1 && err[0], "empty body is rejected");
    CHECK(parse_req(&g, "{not json", &goal, &b, kn, err) == -1 && strstr(err, "valid JSON"), "malformed JSON is rejected");
    CHECK(parse_req(&g, "[1,2,3]", &goal, &b, kn, err) == -1, "JSON that is not an object is rejected");
    CHECK(parse_req(&g, "{\"hours\":5}", &goal, &b, kn, err) == -1 && strstr(err, "'goal'"), "missing goal is rejected");
    CHECK(parse_req(&g, "{\"goal\":7,\"hours\":5}", &goal, &b, kn, err) == -1, "non-string goal is rejected");
    CHECK(parse_req(&g, "{\"goal\":\"astrology\",\"hours\":5}", &goal, &b, kn, err) == -1 && strstr(err, "Available goals") && strstr(err, "machine-learning"), "unknown goal lists the valid ones");
    CHECK(parse_req(&g, "{\"goal\":\"dsa\"}", &goal, &b, kn, err) == -1 && strstr(err, "'hours'"), "missing hours is rejected");
    CHECK(parse_req(&g, "{\"goal\":\"dsa\",\"hours\":\"ten\"}", &goal, &b, kn, err) == -1, "hours as text is rejected");
    CHECK(parse_req(&g, "{\"goal\":\"dsa\",\"hours\":-3}", &goal, &b, kn, err) == -1 && strstr(err, "negative"), "negative hours are rejected");
    CHECK(parse_req(&g, "{\"goal\":\"dsa\",\"hours\":1e9}", &goal, &b, kn, err) == -1 && strstr(err, "too large"), "absurd hours are rejected");
    CHECK(parse_req(&g, "{\"goal\":\"dsa\",\"hours\":5,\"known\":\"trees\"}", &goal, &b, kn, err) == -1, "'known' that is not an array is rejected");
    CHECK(parse_req(&g, "{\"goal\":\"dsa\",\"hours\":5,\"known\":[1]}", &goal, &b, kn, err) == -1, "non-string known entry is rejected");
    CHECK(parse_req(&g, "{\"goal\":\"dsa\",\"hours\":5,\"known\":[\"warp-drive\"]}", &goal, &b, kn, err) == -1 && strstr(err, "warp-drive"), "unknown known topic is named in the error");

    printf("Data endpoints\n");
    cJSON *j = parse_free(json_goals(&g));
    cJSON *arr = cJSON_GetObjectItemCaseSensitive(j, "goals");
    CHECK(cJSON_GetArraySize(arr) == g.goal_count && num(cJSON_GetArrayItem(arr, 0), "required_hours") > 0, "goals: one entry per goal with required hours");
    cJSON_Delete(j);
    j = parse_free(json_topics(&g));
    arr = cJSON_GetObjectItemCaseSensitive(j, "topics");
    CHECK(cJSON_GetArraySize(arr) == g.topic_count, "topics: all topics returned");
    int ok = 1;
    for (int t = 0; t < g.topic_count; t++) {
        const cJSON *e = cJSON_GetArrayItem(arr, t);
        if (strcmp(str(e, "id"), g.topics[t].id) || cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(e, "prereqs")) != g.topics[t].prereq_count) ok = 0;
    }
    CHECK(ok, "topics: ids and prerequisite lists match the graph");
    cJSON_Delete(j);
    j = parse_free(json_graph(&g));
    int edges = 0;
    for (int t = 0; t < g.topic_count; t++) edges += g.topics[t].prereq_count;
    CHECK(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(j, "nodes")) == g.topic_count &&
          cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(j, "edges")) == edges, "graph: node and edge counts match");
    CHECK(has_id(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(j, "goal_topics"), "machine-learning"), "calculus"), "graph: goal_topics lists calculus for machine learning");
    cJSON_Delete(j);
    j = parse_free(json_topic_detail(&g, graph_find_topic(&g, "trees")));
    CHECK(has_id(cJSON_GetObjectItemCaseSensitive(j, "all_prerequisites"), "prog-basics") && has_id(cJSON_GetObjectItemCaseSensitive(j, "all_unlocks"), "shortest-paths"),
          "topic detail: transitive prerequisites and unlocks (BFS)");
    CHECK(has_id(cJSON_GetObjectItemCaseSensitive(j, "goals"), "dsa"), "topic detail: relation to goals");
    cJSON_Delete(j);
    CHECK(json_topic_detail(&g, 9999) == NULL, "topic detail: invalid index returns NULL, no crash");
    j = parse_free(json_error("bad_request", "Nope"));
    CHECK(!strcmp(str(cJSON_GetObjectItemCaseSensitive(j, "error"), "code"), "bad_request"), "error JSON has code and message");
    cJSON_Delete(j);

    printf("Plan JSON respects prerequisites (checked on the JSON itself, 400 random plans)\n");
    int bad = 0, empty_why = 0, plans = 0, partial = 0, complete = 0;
    static Plan p;
    for (int trial = 0; trial < 400; trial++) {
        bool k2[MAX_TOPICS] = { false };
        for (int i = 0; i < g.topic_count; i++) k2[i] = rnd(6) == 0;
        int gi = rnd(g.goal_count), budget = rnd(250) * 2;
        if (recommend(&g, gi, k2, budget, &p, err, sizeof err)) { bad++; continue; }
        j = parse_free(json_plan(&g, &p, k2));
        if (!j) { bad++; continue; }
        plans++;
        const char *status = str(j, "status");
        if (!strcmp(status, "partial")) partial++; else if (!strcmp(status, "complete")) complete++;
        const cJSON *items = cJSON_GetObjectItemCaseSensitive(j, "items"), *it;
        if (num(j, "used_hours") > num(j, "budget_hours") + 1e-9) bad++;
        int idx = 0; double cum = 0;
        cJSON_ArrayForEach(it, items) {
            cum += num(it, "hours");
            if (num(it, "order") != idx + 1 || fabs(cum - num(it, "cumulative_hours")) > 1e-9) bad++;
            if (!str(it, "why")[0]) empty_why++;
            const cJSON *pr;
            cJSON_ArrayForEach(pr, cJSON_GetObjectItemCaseSensitive(it, "prereqs")) {
                const char *st = str(pr, "status");
                if (!strcmp(st, "missing")) bad++;
                else if (!strcmp(st, "in_plan")) {              /* must appear EARLIER in the same JSON */
                    int found = -1, k = 0;
                    const cJSON *e;
                    cJSON_ArrayForEach(e, items) { if (!strcmp(str(e, "id"), str(pr, "id"))) found = k; k++; }
                    if (found < 0 || found >= idx) bad++;
                } else if (!strcmp(st, "known")) {
                    if (!k2[graph_find_topic(&g, str(pr, "id"))]) bad++;
                } else bad++;
            }
            idx++;
        }
        if (idx != p.item_count) bad++;
        if (!strcmp(status, "complete")) { const cJSON *last = cJSON_GetArrayItem(items, idx - 1); (void)last; if (!has_id(items, g.topics[g.goals[gi].target].id)) bad++; }
        if (!strcmp(status, "partial") && has_id(items, g.topics[g.goals[gi].target].id)) bad++;
        cJSON_Delete(j);
    }
    CHECK(bad == 0, "every prerequisite is known or listed earlier; hours add up; goal presence matches status");
    CHECK(empty_why == 0, "every planned topic has an explanation");
    CHECK(plans == 400 && partial > 20 && complete > 20, "random trials covered complete and partial plans");

    graph_free(&g);
    printf("\n%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
