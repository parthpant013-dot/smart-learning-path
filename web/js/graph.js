/* graph.js - goal-focused hierarchical dependency graph (Cytoscape.js) and topic inspector.
 * Layout and viewport maths are pure functions (Graph.util) so they can be unit-tested. */
const Graph = (() => {
  const COL = 235, ROW = 74, NW = 170, NH = 54, PAD = 48, MAXZ = 1.15, EDGE_MARGIN = 10;
  let cy = null, data = null, scope = null, scopeAuto = true, pending = null, selected = null;
  let levelById = {}, bb = null, userMoved = false, busy = false, raf = 0, lastW = 0;
  const $id = (i) => document.getElementById(i);
  const css = (n) => getComputedStyle(document.documentElement).getPropertyValue(n).trim();

  /* ---------- pure helpers ---------- */
  /* Layered left-to-right layout: column = longest prerequisite chain inside the shown set;
     rows ordered by barycentre sweeps to reduce edge crossings. Returns {id: {x, y}}. */
  function layoutPositions(ids, edges, nameOf, levelOf) {
    const preds = {}, succs = {};
    ids.forEach((i) => { preds[i] = []; succs[i] = []; });
    edges.forEach((e) => { if (ids.has(e.source) && ids.has(e.target)) { preds[e.target].push(e.source); succs[e.source].push(e.target); } });
    /* column = the topic's DFS depth (levelOf, computed by the C server); without it, the longest chain inside the set.
       Levels are compressed to consecutive columns; their order, and so the left-to-right direction of every edge, is kept. */
    const raw = {};
    const L = (id) => raw[id] ?? (raw[id] = preds[id].length ? 1 + Math.max(...preds[id].map(L)) : 0);
    ids.forEach((id) => { raw[id] = levelOf ? levelOf(id) : L(id); });
    const distinct = [...new Set(ids.size ? [...ids].map((id) => raw[id]) : [])].sort((a, b) => a - b), layer = {};
    ids.forEach((id) => { layer[id] = distinct.indexOf(raw[id]); });
    const cols = [], idx = {};
    ids.forEach((id) => (cols[layer[id]] ??= []).push(id));
    cols.forEach((c) => c.sort((a, b) => nameOf(a).localeCompare(nameOf(b))));
    const reindex = () => cols.forEach((c) => c.forEach((id, i) => (idx[id] = i - (c.length - 1) / 2)));
    const sweep = (l, nb) => {
      const bc = (id) => (nb[id].length ? nb[id].reduce((s, x) => s + idx[x], 0) / nb[id].length : idx[id]);
      cols[l].sort((a, b) => bc(a) - bc(b) || nameOf(a).localeCompare(nameOf(b)));
      reindex();
    };
    reindex();
    for (let s = 0; s < 6; s++) {
      for (let l = 1; l < cols.length; l++) sweep(l, preds);
      for (let l = cols.length - 2; l >= 0; l--) sweep(l, succs);
    }
    const pos = {};
    cols.forEach((c, l) => c.forEach((id) => (pos[id] = { x: l * COL, y: idx[id] * ROW })));
    return pos;
  }

  /* Bounding box of all nodes including their size and an arrowhead margin. */
  function bboxOf(pos) {
    const v = Object.values(pos);
    if (!v.length) return { x1: 0, y1: 0, x2: 1, y2: 1, w: 1, h: 1 };
    const x1 = Math.min(...v.map((p) => p.x)) - NW / 2 - EDGE_MARGIN, x2 = Math.max(...v.map((p) => p.x)) + NW / 2 + EDGE_MARGIN;
    const y1 = Math.min(...v.map((p) => p.y)) - NH / 2 - EDGE_MARGIN, y2 = Math.max(...v.map((p) => p.y)) + NH / 2 + EDGE_MARGIN;
    return { x1, y1, x2, y2, w: x2 - x1, h: y2 - y1 };
  }

  /* Zoom and pan that centre `box` inside a W x H viewport with padding, optionally leaving
     `reserveRight` pixels free (inspector overlay). Never zooms in beyond maxZoom. */
  function fitTransform(box, W, H, pad, maxZoom, minZoom, reserveRight) {
    const w = Math.max(W - reserveRight, 1);
    const z = Math.max(Math.min((w - 2 * pad) / box.w, (H - 2 * pad) / box.h, maxZoom), minZoom);
    return { zoom: z, pan: { x: (w - box.w * z) / 2 - box.x1 * z, y: (H - box.h * z) / 2 - box.y1 * z } };
  }

  /* ---------- state and styling ---------- */
  const styles = () => [
    { selector: 'node', style: { label: 'data(name)', 'font-size': 14, 'font-family': css('--font'), 'font-weight': 500, color: css('--text'), 'text-valign': 'center', 'text-halign': 'center', 'text-wrap': 'wrap', 'text-max-width': NW - 20, 'line-height': 1.15, shape: 'round-rectangle', width: NW, height: NH, 'background-color': css('--surface'), 'border-width': 1.5, 'border-color': css('--accent') } },
    { selector: 'node.known', style: { 'background-color': css('--ok-soft'), 'border-color': css('--ok') } },
    { selector: 'node.planned', style: { 'background-color': css('--accent-soft'), 'border-color': css('--accent'), 'border-width': 2 } },
    { selector: 'node.locked', style: { 'background-color': css('--sub'), 'border-color': css('--border2'), 'border-style': 'dashed' } },
    { selector: 'node:selected', style: { 'border-width': 4, 'border-color': css('--accent'), 'underlay-color': css('--accent'), 'underlay-opacity': 0.18, 'underlay-padding': 6 } },
    { selector: 'edge', style: { width: 1.8, 'line-color': css('--edge'), 'target-arrow-color': css('--edge'), 'target-arrow-shape': 'triangle', 'arrow-scale': 1.3, 'curve-style': 'taxi', 'taxi-direction': 'rightward', 'taxi-turn': '50%', 'taxi-turn-min-distance': 12 } },
    { selector: 'edge.up', style: { width: 3.2, 'line-color': css('--accent'), 'target-arrow-color': css('--accent'), 'z-index': 9 } },
    { selector: 'edge.down', style: { width: 2.6, 'line-color': css('--ok'), 'target-arrow-color': css('--ok'), 'line-style': 'dashed', 'z-index': 8 } },
    { selector: '.faded', style: { opacity: 0.16 } },
  ];

  function status(id) {
    if (state.known.has(id)) return 'known';
    if (state.plan && state.plan.items.some((i) => i.id === id)) return 'planned';
    return state.byId[id].prereqs.every((p) => state.known.has(p)) ? 'available' : 'locked';
  }

  function refresh() {
    if (!cy) return;
    cy.batch(() => cy.nodes().forEach((n) => { n.removeClass('known planned available locked'); n.addClass(status(n.id())); }));
    if (selected && !cy.getElementById(selected).empty()) inspect(selected, true);
  }

  /* ---------- viewport ---------- */
  const wide = () => window.innerWidth > 1000;          /* two columns (graph | inspector) on wide screens */

  function syncInspector() {                             /* inspector scrolls on its own, never taller than the graph */
    $id('inspect').style.maxHeight = wide() ? $id('cy').offsetHeight + 'px' : '';
  }

  function refit() {
    if (!cy || !bb || !cy.nodes().length) return;
    const box = $id('cy'), W = box.clientWidth;
    if (!W) return;                                    /* hidden or not laid out yet: try again later */
    const z0 = Math.min(MAXZ, (W - 2 * PAD) / bb.w), cap = Math.max(480, Math.round(window.innerHeight * 0.78));
    box.style.height = Math.round(Math.min(cap, Math.max(440, bb.h * z0 + 2 * PAD))) + 'px';   /* canvas follows the graph's shape */
    busy = true;
    cy.resize();
    const t = fitTransform(bb, W, box.clientHeight, PAD, MAXZ, cy.minZoom(), 0);
    cy.zoom(t.zoom); cy.pan(t.pan);
    busy = false; userMoved = false; lastW = W;
    syncInspector();
  }

  /* Keeps a selected node on screen without changing the zoom. */
  function ensureVisible(id) {
    const n = cy && cy.getElementById(id);
    if (!n || n.empty()) return;
    const box = $id('cy'), W = box.clientWidth, H = box.clientHeight;
    if (!W) return;
    const z = cy.zoom(), p = n.position(), pan = cy.pan(), hw = (NW / 2) * z + 12, hh = (NH / 2) * z + 12;
    const rx = p.x * z + pan.x, ry = p.y * z + pan.y;
    if (rx - hw >= 0 && rx + hw <= W && ry - hh >= 0 && ry + hh <= H) return;
    busy = true; cy.pan({ x: W / 2 - p.x * z, y: H / 2 - p.y * z }); busy = false;
  }

  /* Called whenever the canvas width may have changed (inspector opened or closed, window resized). */
  function settle() {
    cancelAnimationFrame(raf);
    raf = requestAnimationFrame(() => requestAnimationFrame(() => {
      if (!cy) return;
      const W = $id('cy').clientWidth;
      if (!W) return;
      if (!userMoved) { refit(); return; }              /* untouched view: refit to the new width */
      const dw = W - lastW;                             /* user zoomed/panned: keep zoom and the view's centre */
      busy = true; cy.resize(); cy.pan({ x: cy.pan().x + dw / 2, y: cy.pan().y }); busy = false;
      lastW = W; syncInspector();
      if (selected) ensureVisible(selected);
    }));
  }

  const zoomBy = (f) => {
    const box = $id('cy'), z = Math.min(cy.maxZoom(), Math.max(cy.minZoom(), cy.zoom() * f));
    cy.zoom({ level: z, renderedPosition: { x: box.clientWidth / 2, y: box.clientHeight / 2 } }); userMoved = true;
  };

  /* ---------- scope, building, selection ---------- */
  function scopeIds() {
    return scope === 'all' ? new Set(data.nodes.map((n) => n.id)) : new Set(data.goal_topics[scope.slice(5)] || []);
  }

  function build() {
    const ids = scopeIds(), pos = layoutPositions(ids, data.edges, (id) => state.byId[id].name, (id) => levelById[id]);
    const els = [...ids].map((id) => ({ group: 'nodes', data: { id, name: state.byId[id].name }, position: pos[id] }));
    data.edges.forEach((e) => { if (ids.has(e.source) && ids.has(e.target)) els.push({ group: 'edges', data: { id: e.source + '>' + e.target, source: e.source, target: e.target } }); });
    selected = null; bb = bboxOf(pos); userMoved = false;
    cy.elements().remove();
    cy.add(els);
    refresh();
    mount($id('g-topic'), el('option', { value: '' }, 'Choose a topic'),
      [...ids].sort((a, b) => state.byId[a].name.localeCompare(state.byId[b].name)).map((id) => el('option', { value: id }, state.byId[id].name)));
    $id('inspect').hidden = true; $id('g-stage').classList.remove('has-inspector');
    refit(); settle();
  }

  function clearPath() { cy.elements().removeClass('up down faded').unselect(); selected = null; }
  /* force = the Close button: return to the full-width overview. Background tap: keep a view the user adjusted. */
  function closeInspector(force) {
    clearPath();
    $id('inspect').hidden = true; $id('g-stage').classList.remove('has-inspector'); $id('g-topic').value = '';
    if (force) userMoved = false;
    settle();
  }

  const kv = (k, v) => el('div', {}, el('dt', {}, k), el('dd', {}, v));
  const outside = (t) => cy.getElementById(t.id).empty();      /* not part of the graph currently shown */
  const group = (title, list) => el('div', {}, el('h3', {}, title),
    list.length ? el('div', { class: 'chips', style: 'margin-top:.4rem' }, list.map((t) => el('button', { type: 'button', class: 'chip' + (outside(t) ? ' outside' : ''),
        title: outside(t) ? 'Not in the graph currently shown. Select to open the complete graph.' : '', onclick: () => focusTopic(t.id) }, t.name + (outside(t) ? ' (outside view)' : ''))))
                : el('p', { class: 'hint' }, 'None'));

  async function inspect(id, quiet) {
    const box = $id('inspect');
    box.hidden = false;
    if (!quiet) mount(box, el('p', { class: 'hint' }, 'Loading\u2026'));
    try {
      const d = await api.get('/topic/' + encodeURIComponent(id));
      if (selected !== id) return;
      const st = status(id), label = { known: 'Known', planned: 'Planned', available: 'Available now', locked: 'Locked' }[st];
      mount(box,
        el('div', { class: 'insp-head' }, el('h2', {}, d.name),
          el('button', { class: 'btn close-btn', type: 'button', 'aria-label': 'Close inspector', onclick: () => closeInspector(true) }, 'Close')),
        el('div', { class: 'row wrap' }, el('span', { class: 'badge' }, CAT[d.category] || d.category), el('span', { class: 'badge ' + ({ known: 'ok', planned: 'accent' }[st] || '') }, label)),
        el('p', { class: 'muted' }, d.description),
        el('dl', { class: 'kv' }, kv('Time', fmt(d.hours) + ' h'), kv('Value', d.value + '/10'), kv('Difficulty', d.difficulty + '/5'), kv('All prerequisites', d.all_prerequisites.length + ' (' + fmt(d.prerequisite_hours) + ' h)')),
        group('Needs', d.prereqs.map((i) => state.byId[i])), group('Unlocks', d.unlocks.map((i) => state.byId[i])),
        d.goals.length ? el('p', { class: 'hint' }, 'Part of: ' + d.goals.map((g) => g.name + ' (' + g.role + ')').join(', ')) : null,
        [...d.prereqs, ...d.unlocks].some((i) => outside(state.byId[i])) ? el('p', { class: 'hint' }, 'Topics marked \u201coutside view\u201d are not in the graph currently shown; selecting one opens the complete graph.') : null,
        el('p', { class: 'hint' }, 'Accent path: what it needs. Green dashed path: what it unlocks.'));
    } catch (e) { mount(box, el('p', { class: 'alert', role: 'alert' }, e.message)); }
  }

  function select(id) {
    const n = cy.getElementById(id);
    if (n.empty()) return false;
    clearPath();
    selected = id;
    const up = n.predecessors(), down = n.successors();
    up.addClass('up'); down.addClass('down');
    cy.elements().difference(up.union(down).union(n)).addClass('faded');
    n.select();
    $id('g-topic').value = id;
    $id('inspect').hidden = false; $id('g-stage').classList.add('has-inspector');   /* same path for node clicks and the dropdown */
    inspect(id);
    ensureVisible(id);
    settle();
    return true;
  }

  function focusTopic(id) {                            /* topic outside the current scope: show the complete graph */
    if (cy.getElementById(id).empty()) { scope = 'all'; scopeAuto = false; $id('g-scope').value = 'all'; build(); }
    select(id);
  }

  function init() {
    return api.get('/graph').then((d) => {
      data = d;
      levelById = Object.fromEntries(d.nodes.map((n) => [n.id, n.level]));
      cy = cytoscape({ container: $id('cy'), elements: [], layout: { name: 'preset' }, style: styles(), minZoom: 0.12, maxZoom: 2.5, wheelSensitivity: 0.25, boxSelectionEnabled: false });
      cy.on('tap', 'node', (e) => select(e.target.id()));
      cy.on('tap', (e) => { if (e.target === cy) closeInspector(false); });
      cy.on('zoom pan', () => { if (!busy) userMoved = true; });
      const sc = $id('g-scope');
      mount(sc, state.goals.map((g) => el('option', { value: 'goal:' + g.id }, g.name + ' (' + g.required_topics + ' topics)')), el('option', { value: 'all' }, 'Complete graph (' + data.nodes.length + ' topics)'));
      sc.onchange = () => { scope = sc.value; scopeAuto = false; build(); };
      $id('g-topic').onchange = (e) => { if (e.target.value) select(e.target.value); };
      $id('z-in').onclick = () => zoomBy(1.3);
      $id('z-out').onclick = () => zoomBy(1 / 1.3);
      $id('z-fit').onclick = () => { userMoved = false; refit(); };
      $id('z-reset').onclick = () => { scopeAuto = true; scope = 'goal:' + state.goal; sc.value = scope; build(); };
      const onResize = () => { const W = $id('cy').clientWidth; if (!$id('v-graph').hidden && W && Math.abs(W - lastW) > 2) settle(); };
      if (typeof ResizeObserver !== 'undefined') new ResizeObserver(onResize).observe($id('cy'));
      window.addEventListener('resize', onResize);
    });
  }

  async function show() {
    if (!cy) {
      try { await init(); }
      catch (e) {
        mount($id('cy'), el('div', { style: 'padding:1.2rem' }, el('p', { class: 'alert', role: 'alert' }, e.message), el('button', { class: 'btn', type: 'button', onclick: show }, 'Try again')));
        return;
      }
      scope = null;
    }
    const want = scopeAuto ? 'goal:' + state.goal : scope;
    if (scope !== want || cy.nodes().length === 0) { scope = want; $id('g-scope').value = scope; build(); }
    else { userMoved = false; refit(); settle(); }      /* container just became visible: recompute the viewport */
    refresh();
    if (pending) { focusTopic(pending); pending = null; }
  }

  return { _cy: () => cy, show, refresh, focus: (id) => { pending = id; }, restyle: () => { if (cy) cy.style(styles()); },
    util: { layoutPositions, bboxOf, fitTransform, NW, NH, COL, ROW, PAD, MAXZ } };
})();
