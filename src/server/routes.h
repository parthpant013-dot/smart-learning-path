/* routes.h - HTTP routing for the API and the static web UI. */
#ifndef ROUTES_H
#define ROUTES_H

#include "mongoose.h"
#include "graph.h"

typedef struct {
    Graph graph;          /* loaded once at startup, read-only afterwards */
    char  web_dir[300];   /* folder with index.html, css, js */
} AppCtx;

void routes_handle(struct mg_connection *c, struct mg_http_message *hm, const AppCtx *app);

#endif
