# Third-party components (vendored, unmodified)

| Component | Version | Location | Licence |
|---|---|---|---|
| Mongoose (Cesanta) | 7.18 | `vendor/mongoose.c`, `vendor/mongoose.h` | GPL-2.0-only or a commercial licence from Cesanta (see the header of the files). Fine for coursework; check the licence before distributing a product. |
| cJSON (Dave Gamble) | 1.7.18 | `vendor/cJSON.c`, `vendor/cJSON.h` | MIT (notice in the file headers) |
| Cytoscape.js | 3.30.2 | `web/lib/cytoscape.min.js` | MIT (notice in the file header) |

Optional, development only (not shipped): jsdom, installed by `make ui-test` into `tests/ui/node_modules`.
