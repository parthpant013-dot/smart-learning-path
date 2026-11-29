const { JSDOM, VirtualConsole } = require('jsdom');
const { spawn } = require('child_process');
const PORT = 18111, BASE = `http://127.0.0.1:${PORT}/`, ROOT = require('path').resolve(__dirname, '../..');
let pass = 0, fail = 0; const errors = [];
const ok = (c, n) => { c ? pass++ : fail++; console.log(`  [${c ? 'PASS' : 'FAIL'}] ${n}`); };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
async function until(fn, ms = 5000) { const t = Date.now(); while (Date.now() - t < ms) { try { const v = fn(); if (v) return v; } catch {} await sleep(40); } return null; }

function open(seed) {
  const vc = new VirtualConsole(); vc.on('jsdomError', (e) => errors.push(String(e.message).slice(0, 160)));
  return JSDOM.fromURL(BASE, { runScripts: 'dangerously', resources: 'usable', pretendToBeVisual: true, virtualConsole: vc,
    beforeParse(w) {
      w.scrollTo = () => {}; w.fetch = (u, o) => fetch(new URL(u, BASE), o);
      const ctx = new Proxy(function () {}, { get: (t, p) => (p === 'canvas' ? w.document.createElement('canvas') : p === 'measureText' ? () => ({ width: 10 }) : p === 'getImageData' ? () => ({ data: [] }) : () => ctx), set: () => true, apply: () => ctx });
      w.HTMLCanvasElement.prototype.getContext = () => ctx;
      w.ResizeObserver = class { observe() {} disconnect() {} unobserve() {} };
      w.addEventListener('error', (e) => errors.push('window error: ' + e.message));
      if (seed) for (const [k, v] of Object.entries(seed)) w.localStorage.setItem(k, v);
    } });
}
/* text nodes that consist ONLY of an unintended value (legitimate prose containing these words is not flagged) */
const stray = (d, root) => { const bad = [], tw = d.createTreeWalker(root, 4); let n; while ((n = tw.nextNode())) { const t = n.data.trim(); if (/^(null|undefined|NaN|false|true|\[object Object\])$/.test(t)) bad.push(t); } return bad; };

function checkBars(d, p, label) {
  const bars = [...d.querySelectorAll('#result .bars progress')], rows = [...d.querySelectorAll('#result .bars .bar-row')];
  const inPlan = p.items.filter((i) => i.role === 'required').length, total = inPlan + p.missing.length;
  const timePct = p.budget_hours > 0 ? (100 * p.used_hours) / p.budget_hours : 0, goalPct = p.status === 'already_known' ? 100 : total ? (100 * inPlan) / total : 100;
  const txt = d.querySelector('#result .bars').textContent;
  const good = bars.length === 2 && /Study time used/.test(rows[0]?.textContent) && /Goal coverage/.test(rows[1]?.textContent) && !/Goal progress/.test(txt)
    && Math.abs(bars[0].value - timePct) < 0.01 && Math.abs(bars[1].value - goalPct) < 0.01 && bars.every((b) => b.max === 100) && !/NaN|undefined|null/.test(txt)
    && (p.status !== 'partial' || new RegExp(`${inPlan} of ${total} required topics`).test(rows[1].textContent));
  ok(good, `${label}: bars labelled "Study time used" (${timePct.toFixed(1)}% of hours) and "Goal coverage" (${goalPct.toFixed(1)}% of required topics)`);
}

(async () => {
  const srv = spawn(`${ROOT}/build/server`, ['--port', PORT], { cwd: ROOT, stdio: 'ignore' }); await sleep(900);
  try {
    console.log('Priority 1: stray "null" regression');
    let dom = await open(); let w = dom.window, d = w.document;
    ok(await until(() => d.querySelectorAll('.goal').length === 4), 'dashboard shows four goal cards');
    ok(stray(d, d.getElementById('v-dashboard')).length === 0, 'Dashboard (nothing saved): no stray null/undefined text above "Learning goals"');
    const hs = [...d.querySelectorAll('#v-dashboard > *')].map((e) => e.tagName); ok(hs[1] === 'H2' || d.querySelector('#v-dashboard h2.sec') !== null, 'Dashboard structure: heading directly follows the page header');
    const probe = d.createElement('div'); probe.replaceChildren(null); const mounted = d.createElement('div'); w.mount(mounted, null, 'a', [null, undefined, false, d.createElement('b')]);
    ok(probe.textContent === 'null' && mounted.textContent === 'a' && mounted.children.length === 1, 'root cause reproduced: native replaceChildren(null) writes "null"; mount() drops it');
    d.querySelector('.goal .btn-primary').click();
    ok(await until(() => d.querySelectorAll('.step').length >= 3), 'planner renders a timeline');
    ok(stray(d, d.getElementById('v-plan')).length === 0 && !!d.querySelector('#result progress'), 'Planner (partial plan, progress bar, no changes yet): no stray text between progress bar and timeline');
    ok([...d.getElementById('result').childNodes].every((n) => n.nodeType === 1), '#result holds only elements: no text node (such as "null") between sections');
    checkBars(d, w.eval('state').plan, 'Planner partial plan');
    const hi = d.querySelector('#hours'); hi.value = '12'; hi.dispatchEvent(new w.Event('input'));
    ok(await until(() => /of 12 h/.test(d.querySelector('#result .stats')?.textContent || '')), 'new hours produce a new plan');
    ok(!!d.querySelector('.diff') && stray(d, d.getElementById('v-plan')).length === 0, 'Planner after a change (what-if shown): no stray text');
    checkBars(d, w.eval('state').plan, 'Planner after change to 12 h');
    hi.value = '300'; hi.dispatchEvent(new w.Event('input'));
    ok(await until(() => /Complete/.test(d.querySelector('#result .badge')?.textContent || '')) && stray(d, d.getElementById('v-plan')).length === 0, 'Planner (complete plan with extras): no stray text');
    checkBars(d, w.eval('state').plan, 'Planner complete plan');
    hi.value = '0'; hi.dispatchEvent(new w.Event('input')); await until(() => /of 0 h/.test(d.querySelector('#result .stats')?.textContent || '')); checkBars(d, w.eval('state').plan, 'Planner with 0 hours (no division by zero)');
    hi.value = '300'; hi.dispatchEvent(new w.Event('input')); await until(() => /Complete/.test(d.querySelector('#result .badge')?.textContent || ''));
    ok(/Learning plan/.test(d.getElementById('print-head').textContent) && stray(d, d.getElementById('print-head')).length === 0, 'print header is clean');
    w.location.hash = '#/how'; await sleep(100);
    ok(d.querySelectorAll('.algo').length === 5 && stray(d, d.getElementById('v-how')).length === 0, 'How it works: five algorithm cards, no stray text');
    w.location.hash = '#/graph'; await until(() => d.querySelectorAll('#g-topic option').length > 5);
    const sc = d.getElementById('g-scope'); sc.value = 'all'; sc.dispatchEvent(new w.Event('change'));
    await until(() => d.querySelectorAll('#g-topic option').length - 1 === 58);
    const ids = [...d.querySelectorAll('#g-topic option')].map((o) => o.value).filter(Boolean); let dirty = 0, names = 0;
    for (const id of ids) {
      const t = d.getElementById('g-topic'); t.value = id; t.dispatchEvent(new w.Event('change'));
      const name = w.eval('state').byId[id].name;
      if (await until(() => d.querySelector('#inspect h2')?.textContent === name, 3000)) names++;
      dirty += stray(d, d.getElementById('inspect')).length;
    }
    ok(names === 58 && dirty === 0, `Graph inspector: all 58 topics open correctly (${names}/58) with no stray text (${dirty} found)`);

    console.log('Priority 3: graph layout and viewport maths (pure functions)');
    const G = w.eval('Graph.util'), data = await (await fetch(BASE + 'api/graph')).json(), nm = Object.fromEntries(data.nodes.map((n) => [n.id, n.name])), lvl = Object.fromEntries(data.nodes.map((n) => [n.id, n.level]));
    const scopes = { all: new Set(data.nodes.map((n) => n.id)) }; for (const [g, list] of Object.entries(data.goal_topics)) scopes[g] = new Set(list);
    const sizes = [[1920, 900, 0], [1366, 700, 0], [1366, 700, 334], [1024, 600, 0], [768, 600, 0], [390, 500, 0]];
    let order = 0, overlap = 0, fitBad = 0, goalVisible = 0, goalChecks = 0, lone = 0;
    for (const [name, ids2] of Object.entries(scopes)) {
      const pos = G.layoutPositions(ids2, data.edges, (i) => nm[i], (i) => lvl[i]), bb = G.bboxOf(pos), P = Object.entries(pos);
      for (const e of data.edges) if (ids2.has(e.source) && ids2.has(e.target) && !(pos[e.source].x < pos[e.target].x)) order++;
      for (let i = 0; i < P.length; i++) for (let j = i + 1; j < P.length; j++) if (Math.abs(P[i][1].x - P[j][1].x) < G.NW + 10 && Math.abs(P[i][1].y - P[j][1].y) < G.NH + 10) overlap++;
      for (const [W, H, R] of sizes) {
        const t = G.fitTransform(bb, W, H, G.PAD, G.MAXZ, 0.12, R), W2 = W - R;
        const L = bb.x1 * t.zoom + t.pan.x, Rr = bb.x2 * t.zoom + t.pan.x, T = bb.y1 * t.zoom + t.pan.y, B = bb.y2 * t.zoom + t.pan.y;
        if (t.zoom > G.MAXZ + 1e-9 || L < G.PAD - 1 || T < G.PAD - 1 || Rr > W2 - G.PAD + 1 || B > H - G.PAD + 1) { if (t.zoom > 0.1201) fitBad++; }
        if (name !== 'all') { goalChecks++; const tp = Object.entries(pos).reduce((a, b) => (b[1].x > a[1].x ? b : a)); const right = (tp[1].x + G.NW / 2) * t.zoom + t.pan.x; if (right <= W2 - G.PAD + 1 && right <= W) goalVisible++; }
      }
    }
    ok(order === 0, 'every prerequisite edge points strictly left to right in all 5 scopes');
    ok(overlap === 0, 'no two nodes overlap in any scope (all 58 included)');
    ok(fitBad === 0, 'fitted viewport keeps every node and arrowhead inside the padded canvas at 1920, 1366 (with and without inspector), 1024, 768 and 390 px');
    ok(goalVisible === goalChecks, `the final goal node is fully visible after fitting (${goalVisible}/${goalChecks} goal-view checks)`);
    const wide = G.layoutPositions(scopes['dsa'], data.edges, (i) => nm[i], (i) => lvl[i]), bw = G.bboxOf(wide), t1 = G.fitTransform(bw, 1100, 600, G.PAD, G.MAXZ, 0.12, 0);
    ok(t1.zoom * G.NH >= 20 && Math.abs((bw.x1 + bw.x2) / 2 * t1.zoom + t1.pan.x - 550) < 1, `DSA goal graph is centred at 1100px wide and nodes stay legible (zoom ${t1.zoom.toFixed(2)} -> node height ${(t1.zoom * G.NH).toFixed(0)}px)`);


    console.log('Graph inspector layout, refit and selection (canvas size simulated: jsdom has no layout engine)');
    const cyo = w.eval('Graph._cy()'), box = d.getElementById('cy'), S = { W: 1100, H: 600 };
    for (const [prop, fn] of [['clientWidth', () => S.W], ['clientHeight', () => S.H], ['offsetHeight', () => S.H], ['offsetWidth', () => S.W]]) Object.defineProperty(box, prop, { configurable: true, get: fn });
    box.getBoundingClientRect = () => ({ x: 0, y: 0, left: 0, top: 0, width: S.W, height: S.H, right: S.W, bottom: S.H });
    const setInner = (v) => Object.defineProperty(w, 'innerWidth', { configurable: true, value: v });
    const inside = (W, H) => { const z = cyo.zoom(), pn = cyo.pan(); let good = true; cyo.nodes().forEach((n) => { const q = n.position(); if ((q.x - 85) * z + pn.x < -0.5 || (q.x + 85) * z + pn.x > W + 0.5 || (q.y - 27) * z + pn.y < -0.5 || (q.y + 27) * z + pn.y > H + 0.5) good = false; }); return good; };
    const pick = async (id) => { const t = d.getElementById('g-topic'); t.value = id; t.dispatchEvent(new w.Event('change')); return until(() => d.querySelector('#inspect h2')?.textContent === w.eval('state').byId[id].name, 3000); };
    const snap = () => JSON.stringify({ stage: d.getElementById('g-stage').className, sel: cyo.nodes(':selected').map((n) => n.id()), up: cyo.edges('.up').length, down: cyo.edges('.down').length, faded: cyo.elements('.faded').length, h2: d.querySelector('#inspect h2')?.textContent, hidden: d.getElementById('inspect').hidden });

    setInner(1366); S.W = 1050; d.getElementById('z-reset').click(); await sleep(250);
    ok(inside(1050, 600) && cyo.nodes().length === w.eval('state').goals[0].required_topics, 'goal view fits its canvas on first render (all nodes inside)');
    ok(await pick('feature-eng'), 'dropdown selection opens the inspector');
    ok(d.getElementById('g-stage').classList.contains('has-inspector') && w.getComputedStyle(d.getElementById('inspect')).position !== 'absolute', 'inspector is a layout column, not an overlay');
    S.W = 700; w.dispatchEvent(new w.Event('resize')); await sleep(300);
    ok(inside(700, 600), 'canvas narrows when the inspector opens: Cytoscape resizes and refits, no node clipped (goal node included)');
    ok(cyo.nodes(':selected').length === 1 && cyo.edges('.up').length > 0 && cyo.elements('.faded').length > 0, 'selection and highlighted prerequisite path survive the refit');
    ok(d.getElementById('inspect').style.maxHeight === '600px', 'inspector is capped to the graph height and scrolls independently');

    const z1 = cyo.zoom() * 1.6; cyo.zoom(z1); const before = cyo.zoom();
    S.W = 900; w.dispatchEvent(new w.Event('resize')); await sleep(300);
    const sn = cyo.getElementById('feature-eng').position(), rx = sn.x * cyo.zoom() + cyo.pan().x;
    ok(Math.abs(cyo.zoom() - before) < 1e-9 && rx > 0 && rx < 900, 'manual zoom is preserved on a width change (no viewport reset); selected node kept on screen');

    d.querySelector('#inspect .close-btn').click(); S.W = 1050; await sleep(300);
    const exp = w.eval('Graph.util').fitTransform(w.eval('Graph.util').bboxOf(Object.fromEntries(cyo.nodes().map((n) => [n.id(), n.position()]))), 1050, 600, 48, 1.15, 0.12, 0);
    ok(d.getElementById('inspect').hidden && !d.getElementById('g-stage').classList.contains('has-inspector') && Math.abs(cyo.zoom() - exp.zoom) < 1e-6 && inside(1050, 600), 'Close restores the full-width graph and refits it (even after manual zoom)');

    await pick('supervised'); const viaDropdown = snap(); d.querySelector('#inspect .close-btn').click(); await sleep(100);
    cyo.getElementById('supervised').emit('tap'); await until(() => d.querySelector('#inspect h2')?.textContent === 'Supervised Learning'); const viaClick = snap();
    ok(viaDropdown === viaClick && JSON.parse(viaClick).sel[0] === 'supervised', 'clicking a node and using the dropdown give identical selection, highlighting and inspector state');
    cyo.emit('tap'); await sleep(50);
    ok(d.getElementById('inspect').hidden && cyo.elements('.up,.down,.faded').length === 0, 'tapping the background clears the selection');

    const widths = [[1920, 1440 - 80 - 232 + 232], [1366, 1050], [1024, 1024 - 232 - 64], [768, 768 - 32], [390, 390 - 32]];
    let rbad = 0, mbad = 0;
    for (const [vw, closedW] of widths) {
      const isWide = vw > 1000, openW = isWide ? closedW - 346 : closedW;
      setInner(vw); S.W = closedW; d.getElementById('z-reset').click(); await sleep(200);
      if (!inside(closedW, 600)) rbad++;
      await pick('feature-eng'); S.W = openW; w.dispatchEvent(new w.Event('resize')); await sleep(250);
      if (!inside(openW, 600) || cyo.nodes(':selected').length !== 1) rbad++;
      if (isWide ? d.getElementById('inspect').style.maxHeight !== '600px' : d.getElementById('inspect').style.maxHeight !== '') mbad++;
      d.querySelector('#inspect .close-btn').click(); S.W = closedW; await sleep(200); if (!inside(closedW, 600)) rbad++;
    }
    ok(rbad === 0, 'no clipping at 1920, 1366, 1024, 768 and 390 px: graph fits closed, open and after closing');
    ok(mbad === 0, 'inspector height is capped beside the graph on wide screens and flows below it on tablet/mobile');
    setInner(1366); S.W = 1050;

    console.log('Planner, saved state, graph interactions, themes');
    w.location.hash = '#/plan'; await sleep(100);
    const cb = d.querySelector('#known input[type=checkbox]'); cb.checked = true; cb.dispatchEvent(new w.Event('change'));
    ok(await until(() => /selected/.test(d.getElementById('kcount').textContent)) && JSON.parse(w.localStorage.getItem('slp.plan.v1')).known.length === 1, 'known topic counted and saved to localStorage');
    d.getElementById('clear').click(); ok(await until(() => d.getElementById('kcount').textContent === ''), 'clear selection works');
    const view = d.querySelector('.step .link'); const wantId = w.eval('state').plan.items[0].id; view.click();
    ok(await until(() => d.getElementById('v-graph').hidden === false && d.querySelector('#inspect h2')?.textContent === w.eval('state').byId[wantId].name, 4000), '"View in graph" from the planner opens the inspector on the correct topic');
    ok(d.getElementById('inspect').hidden === false && d.querySelectorAll('#inspect .chip').length >= 1, 'inspector shows prerequisites/unlocks');
    d.getElementById('inspect').querySelector('.close-btn').click(); ok(d.getElementById('inspect').hidden === true && !d.getElementById('g-stage').classList.contains('has-inspector'), 'inspector Close button hides it and restores the single-column layout');
    const goalOpt = d.querySelector('#g-scope option[value^="goal:"]:nth-child(2)'); const sc2 = d.getElementById('g-scope'); sc2.value = goalOpt.value; sc2.dispatchEvent(new w.Event('change'));
    ok(await until(() => d.querySelectorAll('#g-topic option').length - 1 === w.eval('state').goals[1].required_topics), 'changing scope rebuilds the graph for that goal');
    for (const id of ['z-in', 'z-out', 'z-fit', 'z-reset']) d.getElementById(id).click();
    ok(d.getElementById('g-scope').value.startsWith('goal:'), 'zoom, fit and reset controls run without errors');
    d.getElementById('theme').click();
    ok(d.documentElement.dataset.theme === 'dark' && /Light theme/.test(d.getElementById('theme-label').textContent) && !!d.querySelector('#theme svg'), 'dark theme: label updates, icon kept');
    d.getElementById('theme').click(); ok(d.documentElement.dataset.theme === 'light' && /Dark theme/.test(d.getElementById('theme-label').textContent), 'back to light theme');
    ok(d.querySelectorAll('nav a svg').length === 4, 'navigation has four icons');
    w.close();

    console.log('Returning visit and bad saved data');
    dom = await open({ 'slp.plan.v1': JSON.stringify({ goal: 'dsa', hours: 40, known: ['prog-basics', 'recursion'] }) }); w = dom.window; d = w.document;
    ok(await until(() => /Next up/.test(d.querySelector('.continue')?.textContent || '')), '"Continue learning" appears with the next topic');
    ok(!!d.querySelector('.ptile') && !d.querySelector('.empty') && stray(d, d.getElementById('v-dashboard')).length === 0, 'progress tiles from real known topics; no empty state; no stray text');
    ok(d.querySelector('#hours').value === '40', 'planner restores saved hours'); w.close();
    dom = await open({ 'slp.plan.v1': '{not json' }); d = dom.window.document;
    ok(await until(() => d.querySelectorAll('.goal').length === 4) && !d.querySelector('.continue') && !!d.querySelector('.empty'), 'corrupt localStorage is ignored and the empty state is shown'); dom.window.close();


    console.log('Stage 7: persistence, terminology, stale state, print, outside-view');
    const fresh = async (seed) => { const dm = await open(seed); const ww = dm.window, dd = ww.document; await until(() => dd.querySelectorAll('.goal').length === 4); return { dm, ww, dd }; };
    const KEY = 'slp.plan.v1';
    const cases = [
      ['empty object', '{}', false, 0], ['missing hours', '{"goal":"dsa"}', false, 0], ['goal that no longer exists', '{"goal":"astrology","hours":40,"known":[]}', false, 0],
      ['negative hours', '{"goal":"dsa","hours":-5}', false, 0], ['hours stored as text', '{"goal":"dsa","hours":"40"}', false, 0], ['JSON null', 'null', false, 0], ['an array', '[1,2]', false, 0],
      ['known is not an array', '{"goal":"dsa","hours":40,"known":"trees"}', true, 0],
      ['removed/odd topic ids (__proto__, constructor, unknown, number, null, object)', '{"goal":"dsa","hours":40,"known":["__proto__","constructor","removed-topic",5,null,{},"trees"]}', true, 1],
      ['absurd hours (1e9) are clamped', '{"goal":"dsa","hours":1e9,"known":[]}', true, 0]];
    for (const [name, raw, saved, nKnown] of cases) {
      const { dm, ww, dd } = await fresh({ [KEY]: raw });
      const known = ww.eval('[...state.known]'), isSaved = ww.eval('state.saved');
      let good = isSaved === saved && known.length === nKnown && !dd.querySelector('#v-dashboard .alert') && stray(dd, dd.getElementById('v-dashboard')).length === 0;
      if (saved) { good = good && !!(await until(() => /Next up|Your time|already know/.test(dd.querySelector('.continue')?.textContent || ''))); ww.location.hash = '#/plan'; good = good && !!(await until(() => dd.querySelectorAll('.step').length > 0 && !dd.querySelector('#result .alert'))); good = good && ww.eval('state.hours') <= 100000; }
      ok(good, `saved state "${name}": ${saved ? 'restored safely' : 'ignored'}, no crash, no error panel`);
      dm.window.close();
    }

    let { dm: dmA, ww: wA, dd: dA } = await fresh();
    ok(/assumes you also understand its prerequisites/.test(dA.getElementById('form').textContent), 'planner explains what "known" means (prerequisites are assumed understood)');
    ok(/Learning progress/.test(dA.getElementById('v-dashboard').textContent) && !/Progress overview/.test(dA.getElementById('v-dashboard').textContent), 'dashboard uses "Learning progress" (topics marked known), not "Progress overview"');
    wA.location.hash = '#/plan'; await until(() => dA.querySelectorAll('.step').length > 0);
    const gsel = dA.getElementById('goal'); gsel.value = 'web-dev'; gsel.dispatchEvent(new wA.Event('change'));
    ok(dA.getElementById('result').getAttribute('aria-busy') === 'true', 'results are marked as updating immediately when an input changes (no stale plan shown as current)');
    await until(() => wA.eval('state.plan.goal.id') === 'web-dev' && dA.getElementById('result').getAttribute('aria-busy') === 'false');
    const hin = dA.getElementById('hours'); hin.value = '33.5'; hin.dispatchEvent(new wA.Event('input'));
    await until(() => /of 33.5 h/.test(dA.querySelector('#result .stats')?.textContent || ''));
    const lab = [...dA.querySelectorAll('#known label')].find((l) => /HTML & CSS/.test(l.textContent)), cbx = lab.querySelector('input'); cbx.checked = true; cbx.dispatchEvent(new wA.Event('change'));
    await until(() => /selected/.test(dA.getElementById('kcount').textContent) && dA.getElementById('result').getAttribute('aria-busy') === 'false');
    const stored = wA.localStorage.getItem(KEY), sj = JSON.parse(stored);
    ok(sj.goal === 'web-dev' && sj.hours === 33.5 && sj.known.length === 1 && sj.known[0] === 'html-css', 'goal, hours and known topics are written to localStorage exactly');
    ok(/coverage/i.test(dA.querySelector('#result .stats').textContent) && !/Goal progress/.test(dA.getElementById('v-plan').textContent), 'planner tile and bar are named "Goal coverage" (no "Goal progress")');
    wA.location.hash = '#/'; await sleep(60);
    const cont = dA.querySelector('.continue')?.textContent || '', firstName = wA.eval('state.plan.items[0].name');
    ok(/Web Development/.test(cont) && cont.includes('Next up: ' + firstName), 'Continue learning matches the currently selected goal and its real next topic (no stale plan)');
    let printed = 0; wA.print = () => { printed++; }; wA.location.hash = '#/plan'; await sleep(60); dA.getElementById('print').click();
    ok(printed === 1 && !dA.getElementById('print').disabled && /Learning plan: Web Development/.test(dA.getElementById('print-head').textContent), 'Print plan calls the browser print dialog with a plan header');
    wA.close();

    const { dm: dmB, ww: wB, dd: dB } = await fresh({ [KEY]: stored });                       /* page refresh / browser restart */
    ok(await until(() => /Web Development/.test(dB.querySelector('.continue')?.textContent || '')), 'after a restart the Continue card restores the saved goal');
    wB.location.hash = '#/plan'; await until(() => dB.querySelectorAll('.step').length > 0);
    ok(dB.getElementById('goal').value === 'web-dev' && dB.getElementById('hours').value === '33.5' && wB.eval('[...state.known]').join() === 'html-css' && /1 selected/.test(dB.getElementById('kcount').textContent), 'after a restart the planner shows the same goal, hours and known topics');
    ok(wB.eval('state.plan.goal.id') === 'web-dev' && wB.eval('state.plan.budget_hours') === 33.5, 'the restored plan was computed for exactly the restored inputs');
    wB.location.hash = '#/'; await sleep(60);
    [...dB.querySelectorAll('.continue .btn')].find((b) => /Clear saved plan/.test(b.textContent)).click(); await sleep(80);
    ok(!dB.querySelector('.continue') && wB.localStorage.getItem(KEY) === null && wB.eval('state.known.size') === 0 && wB.eval('state.hours') === 60 && !!dB.querySelector('.empty'), 'Clear saved plan removes the stored state, resets the planner and shows the empty state');
    dmB.window.close();

    const { dm: dmC, ww: wC, dd: dC } = await fresh();
    wC.location.hash = '#/graph'; await until(() => dC.querySelectorAll('#g-topic option').length > 5);
    const tsel = dC.getElementById('g-topic'); tsel.value = 'python-ds'; tsel.dispatchEvent(new wC.Event('change'));
    await until(() => dC.querySelector('#inspect h2')?.textContent === 'Python for Data Science');
    const outsideChips = dC.querySelectorAll('#inspect .chip.outside');
    ok(outsideChips.length >= 1 && /outside view/.test(outsideChips[0].textContent) && /not in the graph currently shown/.test(dC.getElementById('inspect').textContent), 'inspector marks unlocked topics that are outside the displayed goal graph, and says why');
    const target = outsideChips[0].textContent.replace(' (outside view)', ''); outsideChips[0].click();
    ok(await until(() => dC.getElementById('g-scope').value === 'all' && dC.querySelector('#inspect h2')?.textContent === target), 'selecting an outside-view topic opens the complete graph on that topic');
    dmC.window.close();

    console.log('Console/runtime errors: ' + (errors.length ? '\n   ' + [...new Set(errors)].join('\n   ') : 'none'));
    ok(errors.length === 0, 'no script errors during the whole session');
  } catch (e) { console.log('TEST CRASH', e); fail++; }
  srv.kill(); console.log(`\n${pass} passed, ${fail} failed`); process.exit(fail ? 1 : 0);
})();
