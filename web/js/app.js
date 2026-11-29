/* app.js - routing, dashboard, planner, saved state. */
'use strict';
const $ = (s, r = document) => r.querySelector(s);
const fmt = (h) => (Number.isInteger(h) ? String(h) : h.toFixed(1));
const CAT = { Foundations: 'Foundations', DSA: 'Data structures & algorithms', Web: 'Web development', ML: 'Machine learning', CP: 'Competitive programming' };
const SAVE_KEY = 'slp.plan.v1';
const state = { goals: [], topics: [], byId: Object.create(null), plan: null, prev: null, known: new Set(), goal: null, hours: 60, saved: false };
let timer, seq = 0;

/* Builds DOM safely (text only, no innerHTML). */
function el(tag, attrs = {}, ...kids) {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs)) {
    if (k.startsWith('on')) e.addEventListener(k.slice(2), v);
    else if (v !== false && v != null) e.setAttribute(k, v === true ? '' : v);
  }
  for (const c of kids.flat()) if (c != null) e.append(c.nodeType ? c : document.createTextNode(c));
  return e;
}
/* Replaces a node's children. Unlike the native Element.replaceChildren(), it drops null/undefined/false
   (conditional parts such as `cond ? el(...) : null`), which the DOM would otherwise turn into the text "null". */
function mount(parent, ...kids) {
  parent.replaceChildren(...kids.flat(Infinity).filter((k) => k != null && k !== false));
  return parent;
}
const errorCard = (msg, retry) => el('div', { class: 'panel alert', role: 'alert' }, el('p', {}, msg), retry ? el('button', { class: 'btn', type: 'button', onclick: retry }, 'Try again') : null);

/* ---------- saved state (localStorage) ---------- */
function persist() {
  try { localStorage.setItem(SAVE_KEY, JSON.stringify({ goal: state.goal, hours: state.hours, known: [...state.known] })); state.saved = true; } catch { /* storage unavailable */ }
}
function restore() {
  try {
    const s = JSON.parse(localStorage.getItem(SAVE_KEY) || 'null');
    if (!s || !state.goals.some((g) => g.id === s.goal) || !Number.isFinite(s.hours) || s.hours < 0) return;
    state.goal = s.goal; state.hours = Math.min(s.hours, 100000);
    state.known = new Set((Array.isArray(s.known) ? s.known : []).filter((id) => typeof id === 'string' && state.byId[id]));
    state.saved = true;
  } catch { /* ignore corrupt data */ }
}
function clearSaved() {
  try { localStorage.removeItem(SAVE_KEY); } catch { /* ignore */ }
  Object.assign(state, { saved: false, plan: null, prev: null, known: new Set(), hours: 60, goal: state.goals[0].id });
  buildPlanner(); renderDashboard();
}

/* ---------- theme ---------- */
function setTheme(t, save) {
  document.documentElement.dataset.theme = t;
  if (save) { try { localStorage.setItem('theme', t); } catch { /* ignore */ } }
  const b = $('#theme');
  $('#theme-label').textContent = t === 'dark' ? 'Light theme' : 'Dark theme';
  b.setAttribute('aria-label', t === 'dark' ? 'Switch to light theme' : 'Switch to dark theme');
  Graph.restyle();
}

/* ---------- routing ---------- */
const ROUTES = { '': 'dashboard', '/': 'dashboard', '/plan': 'plan', '/graph': 'graph', '/how': 'how' };
const TITLES = { dashboard: 'Dashboard', plan: 'Planner', graph: 'Dependency graph', how: 'How it works' };
function route() {
  const [path, query] = location.hash.slice(1).split('?');
  const name = ROUTES[path] || 'dashboard';
  for (const v of Object.keys(TITLES)) $('#v-' + v).hidden = v !== name;
  document.querySelectorAll('nav a').forEach((a) => (a.dataset.route === name ? a.setAttribute('aria-current', 'page') : a.removeAttribute('aria-current')));
  document.title = TITLES[name] + ' · Smart Learning Path';
  if (!state.goals.length) return;
  if (name === 'plan') {
    const g = new URLSearchParams(query || '').get('goal');
    if (g && state.goals.some((x) => x.id === g) && g !== state.goal) { state.goal = g; $('#goal').value = g; runPlan(true); }
    else if (!state.plan) runPlan(false);
  }
  if (name === 'graph') Graph.show();
  window.scrollTo(0, 0);
}

/* ---------- dashboard ---------- */
function continueCard() {
  const g = state.goals.find((x) => x.id === state.goal), p = state.plan && state.plan.goal.id === state.goal ? state.plan : null;
  if (!state.saved || !g) return null;
  const next = p && p.items[0];
  return el('div', { class: 'panel continue' },
    el('div', { class: 'row between wrap' }, el('h2', {}, 'Continue learning: ' + g.name),
      p ? el('span', { class: 'badge ' + (p.status === 'partial' ? 'warn' : 'ok') }, { complete: 'Complete plan', partial: 'Partial plan', already_known: 'Goal known' }[p.status]) : null),
    !p ? el('p', { class: 'hint' }, 'Loading your saved plan\u2026') : p.status === 'already_known' ? el('p', {}, 'You already know the target topic of this goal.') : [
      el('p', { class: 'next' }, next ? 'Next up: ' + next.name + ' (' + fmt(next.hours) + ' h)' : 'Your time is too short for the first topic.'),
      el('p', { class: 'hint' }, `${p.items.length} topics, ${fmt(p.used_hours)} of ${fmt(p.budget_hours)} h planned. ${state.known.size} topics marked as known.`)],
    el('div', { class: 'actions' }, el('a', { class: 'btn btn-primary', href: '#/plan' }, 'Open planner'),
      el('button', { class: 'btn', type: 'button', onclick: () => { clearSaved(); } }, 'Clear saved plan')));
}

const tile = (v, label) => el('div', {}, el('dt', {}, label), el('dd', {}, String(v)));

function goalCard(g, n) {
  return el('article', { class: 'panel goal' },
    el('div', { class: 'goal-head' }, el('h2', {}, g.name), n ? el('span', { class: 'badge ok' }, `${n}/${g.required_topics} known`) : null),
    el('p', { class: 'desc' }, g.description),
    el('dl', { class: 'tiles' }, tile(g.required_topics, 'required topics'), tile(fmt(g.required_hours), 'hours from scratch'), tile(g.optional.length, 'optional extras')),
    el('div', { class: 'actions' }, el('a', { class: 'btn btn-primary', href: '#/plan?goal=' + g.id }, 'Plan this goal'),
      el('a', { class: 'btn', href: '#/graph', onclick: () => { state.goal = g.id; } }, 'View graph')));
}

function renderDashboard() {
  if (!state.goals.length) return;
  const rows = state.goals.map((g) => ({ g, n: g.required.filter((id) => state.known.has(id)).length }));
  mount($('#v-dashboard'),
    el('div', { class: 'page-head' }, el('div', {}, el('h1', {}, 'Dashboard'), el('p', { class: 'lead' }, 'Choose a goal and get a study order that respects prerequisites and fits the time you have.'))),
    continueCard(),
    el('h2', { class: 'sec' }, 'Learning goals'),
    el('div', { class: 'grid' }, rows.map(({ g, n }) => goalCard(g, n))),
    el('h2', { class: 'sec' }, 'Learning progress'),
    state.known.size
      ? [el('div', { class: 'ptiles' }, rows.map(({ g, n }) => el('div', { class: 'panel ptile' },
          el('span', { class: 'hint' }, g.name), el('span', { class: 'pct' }, Math.round((100 * n) / g.required_topics) + '%'),
          el('progress', { max: g.required_topics, value: n, 'aria-label': g.name + ' progress' }),
          el('span', { class: 'hint' }, `${n} of ${g.required_topics} required topics known`)))),
         el('p', { class: 'hint', style: 'margin-top:.7rem' }, 'Based on the topics you marked as known in the planner. This is separate from the goal coverage of a generated plan.')]
      : el('div', { class: 'panel empty' }, el('h2', {}, 'No progress recorded yet'),
          el('p', { class: 'muted' }, 'Progress is calculated from the topics you mark as known. Nothing is shown until you add some.'),
          el('ol', { class: 'empty-steps' }, el('li', {}, 'Choose a goal'), el('li', {}, 'Mark topics you already know'), el('li', {}, 'Set your study time')),
          el('a', { class: 'btn btn-primary', href: '#/plan' }, 'Start planning')));
}

/* ---------- planner inputs ---------- */
function updateCount() { $('#kcount').textContent = state.known.size ? `(${state.known.size} selected)` : ''; }

function renderKnown() {
  const q = $('#filter').value.trim().toLowerCase(), cats = {}, box = $('#known');
  state.topics.forEach((t) => (cats[t.category] ??= []).push(t));
  mount(box);
  for (const [c, list] of Object.entries(cats)) {
    const shown = list.filter((t) => t.name.toLowerCase().includes(q));
    if (!shown.length) continue;
    const n = list.filter((t) => state.known.has(t.id)).length;
    box.append(el('details', { open: q !== '' || n > 0 }, el('summary', {}, (CAT[c] || c) + (n ? ` · ${n}` : '')),
      shown.map((t) => el('label', { class: 'check' },
        el('input', { type: 'checkbox', checked: state.known.has(t.id), onchange: (e) => { e.target.checked ? state.known.add(t.id) : state.known.delete(t.id); updateCount(); changed(); } }),
        t.name, el('span', { class: 'hint' }, fmt(t.hours) + ' h')))));
  }
  if (!box.children.length) box.append(el('p', { class: 'hint', style: 'padding:.6rem' }, 'No topics match your filter.'));
}

function changed() { persist(); schedule(250, true); }

function setHours(v, typing) {
  state.hours = Math.min(v, 100000);
  if (!typing) $('#hours').value = state.hours;
  $('#range').value = Math.min(state.hours, +$('#range').max);
  $('#hours').removeAttribute('aria-invalid');
  changed();
}

function buildPlanner() {
  const sel = $('#goal');
  mount(sel, ...state.goals.map((g) => el('option', { value: g.id }, g.name)));
  sel.value = state.goal;
  sel.onchange = () => { state.goal = sel.value; changed(); };
  $('#range').oninput = (e) => setHours(parseFloat(e.target.value));
  $('#hours').oninput = (e) => {
    const v = parseFloat(e.target.value);
    if (Number.isFinite(v) && v >= 0) setHours(v, true); else e.target.setAttribute('aria-invalid', 'true');
  };
  $('#filter').oninput = renderKnown;
  $('#clear').onclick = () => { state.known.clear(); renderKnown(); updateCount(); changed(); };
  $('#print').onclick = () => window.print();
  $('#hours').value = state.hours; $('#range').value = Math.min(state.hours, +$('#range').max);
  mount($('#result'), el('p', { class: 'hint' }, 'Planning…'));
  renderKnown(); updateCount();
}

/* ---------- planning ---------- */
function schedule(delay, user) { $('#result').setAttribute('aria-busy', 'true'); clearTimeout(timer); timer = setTimeout(() => runPlan(user), delay); }

async function runPlan(user) {
  const mine = ++seq;
  $('#result').setAttribute('aria-busy', 'true');
  try {
    const p = await api.post('/recommend', { goal: state.goal, hours: state.hours, known: [...state.known] });
    if (mine !== seq) return;
    state.prev = user && state.plan && state.plan.goal.id === p.goal.id ? state.plan : null;   /* what-if only after a real change */
    state.plan = p;
    renderResult(); renderDashboard();
  } catch (e) {
    if (mine !== seq) return;
    mount($('#result'), errorCard(e.message, () => runPlan(false)));
    $('#print').disabled = true;
  }
  $('#result').setAttribute('aria-busy', 'false');
}

/* Two separate indicators: how much of the study time the plan uses, and how much of the goal it covers. */
function coverage(p) {
  const inPlan = p.items.filter((i) => i.role === 'required').length, total = inPlan + p.missing.length;
  return { inPlan, total, pct: total ? (100 * inPlan) / total : 100 };
}

function progressBars(p) {
  const time = p.budget_hours > 0 ? Math.min(100, (100 * p.used_hours) / p.budget_hours) : 0, c = coverage(p);
  const goalText = p.status === 'already_known' ? 'Target topic already known'
    : p.status === 'complete' ? `All ${c.total} required topics included`
    : `${c.inPlan} of ${c.total} required topics included (${fmt(p.covered_required_hours)} of ${fmt(p.required_hours)} h)`;
  const bar = (label, text, pct) => el('div', { class: 'bar-row' },
    el('div', { class: 'row between wrap' }, el('span', { class: 'bar-label' }, label), el('span', { class: 'bar-val' }, text + ' \u00b7 ' + Math.round(pct) + '%')),
    el('progress', { max: 100, value: pct, 'aria-label': label + ': ' + Math.round(pct) + ' percent' }));
  return el('div', { class: 'panel bars' }, bar('Study time used', `${fmt(p.used_hours)} of ${fmt(p.budget_hours)} h`, time), bar('Goal coverage', goalText, c.pct));
}

const stat = (k, v, sub) => el('div', {}, el('dt', {}, k), el('dd', {}, v, sub ? el('small', {}, ' ' + sub) : null));

function quantiles(items) {
  const v = items.map((i) => i.priority).sort((a, b) => a - b);
  return [v[Math.floor((v.length - 1) / 3)], v[Math.floor(((v.length - 1) * 2) / 3)]];
}

function stepView(it, [lo, hi]) {
  const req = it.role === 'required', lvl = it.priority > hi ? 3 : it.priority > lo ? 2 : 1;
  return el('li', { class: 'step ' + (req ? 'req' : 'extra') },
    el('div', { class: 'marker', 'aria-hidden': 'true' }, it.order),
    el('div', { class: 'panel' },
      el('div', { class: 'row between wrap' }, el('h3', {}, it.name),
        el('div', { class: 'tags' }, el('span', { class: 'badge' + (req ? ' accent' : '') }, req ? 'Required' : 'Extra'), el('span', { class: 'hours' }, fmt(it.hours) + ' h'))),
      el('p', { class: 'why' }, it.why),
      el('div', { class: 'chips' }, el('span', { class: 'hint' }, 'Needs'), it.prereqs.length
        ? it.prereqs.map((q) => el('span', { class: 'chip ' + q.status }, q.name + (q.status === 'known' ? ' · known' : ' · earlier in plan')))
        : el('span', { class: 'hint' }, 'nothing, you can start here')),
      el('div', { class: 'meta' },
        el('span', {}, el('span', { class: 'prio p' + lvl, 'aria-hidden': 'true' }, el('i'), el('i'), el('i')), el('b', {}, ['Low', 'Medium', 'High'][lvl - 1]), ' priority'),
        el('span', {}, 'Value ', el('b', {}, it.value + '/10')), el('span', {}, 'Difficulty ', el('b', {}, it.difficulty + '/5')),
        el('span', {}, 'Cumulative ', el('b', {}, fmt(it.cumulative_hours) + ' h'))),
      el('button', { class: 'link noprint', type: 'button', style: 'align-self:flex-start', onclick: () => { Graph.focus(it.id); location.hash = '#/graph'; } }, 'View in graph')));
}

function diffView(p, prev) {
  const a = new Set(prev.items.map((i) => i.id)), b = new Set(p.items.map((i) => i.id));
  const added = p.items.filter((i) => !a.has(i.id)), removed = prev.items.filter((i) => !b.has(i.id));
  if (!added.length && !removed.length) return null;
  const names = (l) => l.map((i) => i.name).join(', ');
  return el('div', { class: 'panel diff' }, el('h2', {}, 'What changed'),
    el('ul', {}, added.length ? el('li', {}, 'Added: ' + names(added)) : null, removed.length ? el('li', {}, 'Removed: ' + names(removed)) : null,
      el('li', {}, `Planned time: ${fmt(prev.used_hours)} h \u2192 ${fmt(p.used_hours)} h`)));
}

function renderResult() {
  const p = state.plan;
  const [label, tone] = { complete: ['Complete plan', 'ok'], partial: ['Partial plan', 'warn'], already_known: ['Goal already known', 'ok'] }[p.status];
  const range = $('#range');
  range.max = Math.max(200, Math.ceil((p.required_hours * 1.5) / 10) * 10);
  range.value = Math.min(state.hours, +range.max);
  $('#need').textContent = p.status === 'already_known' ? 'You already know the target topic.' : `This goal needs ${fmt(p.required_hours)} h with the topics you selected.`;
  $('#print').disabled = false;
  mount($('#print-head'), el('h1', {}, 'Learning plan: ' + p.goal.name), el('p', {}, `${label}. ${fmt(p.budget_hours)} h available, ${fmt(p.used_hours)} h planned. ${new Date().toLocaleDateString()}`));
  const q = p.items.length ? quantiles(p.items) : [0, 0];

  mount($('#result'), 
    el('div', { class: 'panel summary ' + tone },
      el('div', { class: 'row between wrap' }, el('h2', {}, p.goal.name), el('span', { class: 'badge ' + tone }, label)),
      el('p', {}, p.summary), el('p', { class: 'hint' }, p.guarantee),
      p.status === 'partial' ? el('button', { class: 'btn noprint', type: 'button', style: 'align-self:flex-start;margin-top:.3rem', onclick: () => setHours(p.required_hours) }, `Set study time to ${fmt(p.required_hours)} h`) : null),
    el('dl', { class: 'stats' }, stat('Planned time', fmt(p.used_hours), 'of ' + fmt(p.budget_hours) + ' h'), stat('Needed for goal', fmt(p.required_hours), 'h'),
      stat('Topics', p.items.length, p.status === 'partial' ? 'of ' + (p.items.length + p.missing.length) : ''), stat('Goal coverage', Math.round(coverage(p).pct) + '%')),
    progressBars(p),
    state.prev ? diffView(p, state.prev) : null,
    p.items.length ? el('ol', { class: 'timeline', 'aria-label': 'Recommended study order' }, p.items.map((it) => stepView(it, q))) : null,
    p.missing.length ? el('div', { class: 'panel miss' }, el('h2', {}, p.items.length ? 'Required topics not covered by this time' : 'Required topics for this goal'),
      el('ul', {}, p.missing.map((m) => el('li', {}, `${m.name} (${fmt(m.hours)} h)`)))) : null);
  Graph.refresh();
}

/* ---------- start ---------- */
async function load() {
  mount($('#v-dashboard'), el('p', { class: 'hint' }, 'Loading…'));
  try {
    const [g, t] = await Promise.all([api.get('/goals'), api.get('/topics')]);
    state.goals = g.goals; state.topics = t.topics;
    t.topics.forEach((x) => (state.byId[x.id] = x));
  } catch (e) {
    mount($('#v-dashboard'), errorCard(e.message, load));
    return;
  }
  state.goal = state.goals[0].id;
  restore();
  buildPlanner(); renderDashboard(); route();
  if (state.saved && !state.plan) runPlan(false);
}

function init() {
  setTheme(document.documentElement.dataset.theme, false);
  $('#theme').onclick = () => setTheme(document.documentElement.dataset.theme === 'dark' ? 'light' : 'dark', true);
  window.addEventListener('hashchange', route);
  load();
}
init();
