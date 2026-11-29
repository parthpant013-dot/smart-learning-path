/* api.js - thin wrapper around the C server's JSON API. */
const api = (() => {
  async function call(path, opts) {
    let res;
    try { res = await fetch('/api' + path, opts); }
    catch { throw new Error('Cannot reach the server. Is it still running?'); }
    let data = null;
    try { data = await res.json(); } catch { /* non-JSON error body */ }
    if (!res.ok) throw new Error((data && data.error && data.error.message) || 'Request failed (HTTP ' + res.status + ').');
    return data;
  }
  return {
    get: (path) => call(path),
    post: (path, body) => call(path, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) }),
  };
})();
