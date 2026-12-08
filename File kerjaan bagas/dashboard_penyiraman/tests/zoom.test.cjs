const {test} = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");
const app = fs.readFileSync(path.join(__dirname, "../static/app.js"), "utf8");

// Exercise the dashboard controls with two short recording sessions separated by a gap.
function dashboard() {
  const end = 1700000000000;
  const rows = [end - 3300000, end - 3299000, end - 2000, end - 1000]
    .map(epoch_ms => ({epoch_ms, light_lux: 125}));
  const elements = new Map();
  const noop = () => {};
  const ctx = new Proxy({}, {get: () => noop});
  function element(id) {
    if (!elements.has(id)) elements.set(id, {
      id, style: {}, previousElementSibling: {textContent: id}, classList: {toggle: noop},
      after(el) { this.nextElementSibling = el; }, setAttribute: noop, replaceChildren: noop,
      addEventListener(name, fn) { this[name] = fn; },
      getContext: () => ctx, getBoundingClientRect: () => ({width: 600, height: 200, left: 0})
    });
    return elements.get(id);
  }
  const buttons = ["15m", "1h", "24h"].map(range => Object.assign(element(range), {dataset: {range}}));
  const requests = [];
  async function fetch(url) {
    if (!url.startsWith("/api/history")) return new Promise(noop);
    const query = new URL(url, "http://localhost").searchParams;
    const duration = {"15m": 900000, "1h": 3600000, "24h": 86400000}[query.get("range")];
    const start = Number(query.get("start_ms") ?? end - duration);
    const stop = Number(query.get("end_ms") ?? end);
    const data = {start_ms: start, end_ms: stop, samples: rows.filter(r => r.epoch_ms >= start && r.epoch_ms <= stop)};
    const reply = await new Promise(resolve => requests.push({resolve, data}));
    return {ok: !!reply, headers: {get: () => "application/json"}, json: async () => data};
  }
  const env = vm.createContext({window: {addEventListener: noop}, URLSearchParams, fetch,
    document: {body: {dataset: {mode: "demo"}}, getElementById: element, createElement: () => ({}),
      querySelectorAll: sel => sel === ".range-button" ? buttons : []}, setInterval: noop});
  vm.runInContext(app, env);
  return {element, requests, read: code => vm.runInContext(code, env), rows};
}

for (const range of ["1h", "24h"]) {
  test(range + " retains sparse data through repeated zoom and delayed replies", async () => {
    const {element, requests, read, rows} = dashboard();
    const initial = requests.shift();
    const change = element(range).click();
    requests.shift().resolve(true);
    await change;
    initial.resolve(true); // stale preset response
    for (const anchor of [rows.at(-1), rows[0]]) {
      if (anchor === rows[0]) {
        const reset = element(range).click();
        requests.shift().resolve(true); await reset;
        read("selectSample(state.history[0])");
      }
      while (!element("zoomIn").disabled) {
        const pending = element("zoomIn").onclick();
        const request = requests.shift();
        assert.ok(request.data.samples.some(r => r.epoch_ms === anchor.epoch_ms));
        assert.ok(read("state.history.length") > 0);
        assert.ok(element("zoomIn").disabled);
        request.resolve(true); await pending;
      }
      assert.equal(read("chartView.end - chartView.start"), 10000);
      const start = read("chartView.start");
      const failed = element("zoomOut").onclick();
      requests.shift().resolve(false); await failed;
      assert.equal(read("chartView.start"), start);
      assert.ok(read("state.history.length") > 0);
      const out = element("zoomOut").onclick();
      requests.shift().resolve(true); await out;
      assert.equal(read("chartView.end - chartView.start"), 20000);
    }
  });
}
