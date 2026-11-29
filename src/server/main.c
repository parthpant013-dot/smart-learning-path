/* main.c - the web server. One C program: HTTP (Mongoose) + the DAA algorithms.
 * Usage: ./build/server [--port N] [--host H] [--data DIR] [--web DIR]       */
#include "routes.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static volatile sig_atomic_t stop_requested = 0;
static void on_signal(int sig) { (void)sig; stop_requested = 1; }

static void ev_handler(struct mg_connection *c, int ev, void *ev_data) {
    if (ev == MG_EV_HTTP_MSG)
        routes_handle(c, (struct mg_http_message *)ev_data, (const AppCtx *)c->fn_data);
}

static void usage(const char *prog) {
    fprintf(stderr, "usage: %s [--port N] [--host ADDR] [--data DIR] [--web DIR]\n"
                    "  defaults: --port 8080 --host 127.0.0.1 --data data --web web\n"
                    "  Run it from the project root (the folder that contains data/ and web/).\n", prog);
}

static int readable(const char *path) {
    FILE *f = fopen(path, "rb");
    if (f) fclose(f);
    return f != NULL;
}

/* "<parent of the executable's folder>/<name>" (build/server -> project root), used when the default
 * folder is not found in the current directory. No ".." segment is produced: Mongoose rejects those. */
static int exe_relative(const char *argv0, const char *name, const char *probe, char *out, size_t cap) {
    const char *slash = strrchr(argv0, '/');
    char dir[256], file[700];
    if (!slash || (size_t)(slash - argv0) >= sizeof dir) return 0;
    snprintf(dir, sizeof dir, "%.*s", (int)(slash - argv0), argv0);
    char *up = strrchr(dir, '/');
    if (up) *up = '\0'; else snprintf(dir, sizeof dir, ".");
    snprintf(out, cap, "%s/%s", dir, name);
    snprintf(file, sizeof file, "%s/%s", out, probe);
    return readable(file);
}

int main(int argc, char **argv) {
    static AppCtx app;
    int port = 8080, data_given = 0, web_given = 0;
    const char *host = "127.0.0.1";
    char data_dir[300] = "data", alt[300];
    snprintf(app.web_dir, sizeof app.web_dir, "web");

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        int has_val = i + 1 < argc;
        if (!strcmp(a, "--help") || !strcmp(a, "-h")) { usage(argv[0]); return 0; }
        else if (!strcmp(a, "--port") && has_val) {
            char *end;
            long p = strtol(argv[++i], &end, 10);
            if (*end || p < 1 || p > 65535) { fprintf(stderr, "Invalid port '%s': use a number from 1 to 65535.\n", argv[i]); return 1; }
            port = (int)p;
        }
        else if (!strcmp(a, "--host") && has_val) host = argv[++i];
        else if (!strcmp(a, "--data") && has_val) { snprintf(data_dir, sizeof data_dir, "%s", argv[++i]); data_given = 1; }
        else if (!strcmp(a, "--web")  && has_val) { snprintf(app.web_dir, sizeof app.web_dir, "%s", argv[++i]); web_given = 1; }
        else { usage(argv[0]); return 1; }
    }

    char tpath[700], gpath[700], idx[700], err[300];
    snprintf(tpath, sizeof tpath, "%s/topics.json", data_dir);
    if (!data_given && !readable(tpath) && exe_relative(argv[0], "data", "topics.json", alt, sizeof alt))
        snprintf(data_dir, sizeof data_dir, "%s", alt);
    snprintf(idx, sizeof idx, "%s/index.html", app.web_dir);
    if (!web_given && !readable(idx) && exe_relative(argv[0], "web", "index.html", alt, sizeof alt))
        snprintf(app.web_dir, sizeof app.web_dir, "%s", alt);

    snprintf(tpath, sizeof tpath, "%s/topics.json", data_dir);
    snprintf(gpath, sizeof gpath, "%s/goals.json", data_dir);
    if (graph_load(tpath, gpath, &app.graph, err, sizeof err)) {
        fprintf(stderr, "Cannot start: %s\nHint: run the server from the project root (the folder containing data/ and web/), "
                        "or pass --data DIR and --web DIR.\n", err);
        return 1;
    }
    snprintf(idx, sizeof idx, "%s/index.html", app.web_dir);
    if (!readable(idx))
        fprintf(stderr, "Warning: %s not found. The API will work, but the web interface will not be served (use --web DIR).\n", idx);

    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    struct mg_mgr mgr;
    mg_mgr_init(&mgr);
    mg_log_set(MG_LL_NONE);                       /* we print our own, clearer messages */
    char url[128];
    snprintf(url, sizeof url, "http://%s:%d", host, port);
    if (!mg_http_listen(&mgr, url, ev_handler, &app)) {
        fprintf(stderr, "Cannot listen on %s.\n"
                        "Port %d is probably used by another program (nothing was stopped or changed).\n"
                        "Start the server on a different port, for example:  %s --port %d\n",
                url, port, argv[0], port == 65535 ? 8081 : port + 1);
        mg_mgr_free(&mgr);
        graph_free(&app.graph);
        return 1;
    }
    printf("Smart Learning Path: %d topics, %d goals loaded.\nServer running at %s  (Ctrl+C to stop)\n",
           app.graph.topic_count, app.graph.goal_count, url);
    fflush(stdout);
    while (!stop_requested) mg_mgr_poll(&mgr, 200);
    printf("\nShutting down.\n");
    mg_mgr_free(&mgr);
    graph_free(&app.graph);
    return 0;
}
