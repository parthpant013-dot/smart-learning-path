/* test_loader.c - Stage 1 tests: loader and input validation. Run from project root. */
#include "graph.h"
#include <stdio.h>
#include <string.h>

static int passed = 0, failed = 0;
#define CHECK(cond, name) do { if (cond) { passed++; printf("  [PASS] %s\n", name); } \
    else { failed++; printf("  [FAIL] %s (line %d)\n", name, __LINE__); } } while (0)

static void expect_fail(const char *topics, const char *goals, const char *needle, const char *name) {
    Graph g; char err[256] = "";
    int rc = graph_load(topics, goals, &g, err, sizeof err);
    int ok = rc == -1 && strstr(err, needle) != NULL && g.topics == NULL;
    if (!ok) printf("      got: rc=%d err=\"%s\"\n", rc, err);
    CHECK(ok, name);
}

int main(void) {
    Graph g; char err[256];
    printf("Loading the real dataset\n");
    int rc = graph_load("data/topics.json", "data/goals.json", &g, err, sizeof err);
    CHECK(rc == 0, "sample data loads");
    if (rc) { printf("      %s\n", err); return 1; }
    CHECK(g.topic_count >= 40, "at least 40 topics");
    CHECK(g.goal_count == 4, "four goals");

    int trees = graph_find_topic(&g, "trees"), rec = graph_find_topic(&g, "recursion");
    CHECK(trees >= 0 && rec >= 0, "lookup by id works");
    int found = 0;
    for (int k = 0; k < g.topics[trees].prereq_count; k++) found |= g.topics[trees].prereqs[k] == rec;
    CHECK(found, "'recursion' is a prerequisite of 'trees'");
    int back = 0;
    for (int k = 0; k < g.topics[rec].dependent_count; k++) back |= g.topics[rec].dependents[k] == trees;
    CHECK(back, "reverse edge: 'trees' is listed as dependent of 'recursion'");
    CHECK(graph_find_topic(&g, "no-such-topic") == -1, "unknown id returns -1");
    CHECK(graph_find_goal(&g, "machine-learning") >= 0, "goal lookup works");

    /* symmetry of the two adjacency lists, and value ranges, over the whole graph */
    int sym = 1, ranges = 1;
    for (int i = 0; i < g.topic_count; i++) {
        const Topic *t = &g.topics[i];
        if (t->hours_x2 <= 0 || t->value < 1 || t->value > 10) ranges = 0;
        for (int k = 0; k < t->prereq_count; k++) {
            const Topic *p = &g.topics[t->prereqs[k]];
            int ok = 0;
            for (int d = 0; d < p->dependent_count; d++) ok |= p->dependents[d] == i;
            if (!ok) sym = 0;
        }
    }
    CHECK(sym, "prereq and dependent lists are consistent for every topic");
    CHECK(ranges, "all hours/values are in range");
    graph_free(&g);

    printf("Invalid input\n");
    const char *G = "data/goals.json", *D = "tests/data/";
    char p[128];
#define BAD(file, needle, name) do { snprintf(p, sizeof p, "%s%s", D, file); expect_fail(p, G, needle, name); } while (0)
    BAD("bad_syntax.json",         "invalid JSON",          "malformed JSON is rejected");
    BAD("bad_missing_prereq.json", "unknown prerequisite",  "missing prerequisite topic is rejected");
    BAD("bad_duplicate_id.json",   "duplicate topic id",    "duplicate topic id is rejected");
    BAD("bad_value.json",          "'value' must be",       "out-of-range value score is rejected");
    BAD("bad_hours.json",          "multiple of 0.5",       "invalid hours are rejected");
    BAD("bad_self_prereq.json",    "itself",                "self-prerequisite is rejected");
    BAD("bad_cycle.json",          "circular dependency",   "circular dependency in data file is rejected");
    snprintf(p, sizeof p, "%sbad_goal_dup_optional.json", D);
    expect_fail("tests/data/tiny_topics.json", p, "listed twice", "duplicate optional topic is rejected");
    expect_fail("data/does_not_exist.json", G, "cannot open", "missing file is reported");
    snprintf(p, sizeof p, "%sbad_goal_target.json", D);
    expect_fail("tests/data/tiny_topics.json", p, "does not exist", "goal with unknown target is rejected");

    printf("\n%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
