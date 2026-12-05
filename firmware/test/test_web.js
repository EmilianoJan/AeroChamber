'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const html = fs.readFileSync(path.join(__dirname, '../data/index.html'), 'utf8');
const script = html.match(/<script>([\s\S]*?)<\/script>/)[1].replace(
  '        loadLocalState();',
  '        globalThis.testApi = { state, loadSensors, recordSamples, runPlotPoints, exportCsv, toggleLapse };\n        return;\n        loadLocalState();'
);

function setup() {
  const elements = new Map();
  function element(id) {
    if (!elements.has(id)) elements.set(id, {
      style: {}, textContent: '', value: '', replaceChildren() {}, append() {},
      appendChild() {}, addEventListener() {}, setAttribute() {},
      getBoundingClientRect() { return { width: 0, height: 0 }; }
    });
    return elements.get(id);
  }
  const requests = [];
  const timers = [];
  const context = {
    document: {
      getElementById: element, createElement: element, createTextNode: () => ({}),
    },
    window: {
      setTimeout(fn, delay) { const timer = { fn, delay, cleared: false }; timers.push(timer); return timer; },
      clearTimeout(timer) { timer.cleared = true; },
      addEventListener() {}
    },
    localStorage: { getItem() { return null; }, setItem() {} },
    fetch: async (url, options) => {
      requests.push({ url, options });
      if (!context.response) throw new Error('red no disponible');
      return context.response(url, options);
    },
    URLSearchParams, AbortController, Date, Number, Math, Array, JSON, String,
    Error, Promise, console
  };
  vm.createContext(context);
  vm.runInContext(script, context);
  return { context, api: context.testApi, elements, requests, timers };
}

function sample(sampleNumber, timestampMs, valid1 = true, valid2 = true) {
  return {
    sampleNumber, timestampMs, pressure1Pa: 100001, temperature1C: 20,
    pressure2Pa: 100000, temperature2C: 21, valid1, valid2
  };
}

function response(samples, overrides = {}) {
  return {
    session: '0123456789abcdef', sessionChanged: false, uptimeMs: 1000,
    lost: 0, hasMore: false, samples, freeHeap: 10000, minFreeHeap: 8000,
    clients: 1, overwritten: 0, ...overrides
  };
}

async function main() {
  const { context, api, elements, requests, timers } = setup();
  let next = response([sample(1, 900), sample(2, 920)], { hasMore: true });
  context.response = async () => ({ ok: true, json: async () => next });
  await api.loadSensors();
  assert.equal(requests[0].url, '/api/sensors');
  assert.equal(api.state.pressure.length, 2);
  assert.equal(api.state.pressure[0].rawDifferencePa, 1);
  assert.equal(timers.at(-1).delay, 0);

  next = response([sample(3, 940)]);
  await api.loadSensors();
  assert.match(requests[1].url, /session=0123456789abcdef&after=2/);
  assert.equal(api.state.lastSampleNumber, 3);

  context.response = null;
  await api.loadSensors();
  assert.match(elements.get('status').textContent, /Reconectando/);
  assert.equal(timers.at(-1).delay, 1000);
  await api.loadSensors();
  assert.equal(timers.at(-1).delay, 2000);
  assert.equal(api.state.lastSampleNumber, 3);

  next = response([sample(7, 960), sample(8, 980, false), sample(9, 1000)], { lost: 3 });
  context.response = async () => ({ ok: true, json: async () => next });
  await api.loadSensors();
  assert.equal(api.state.lostSamples, 3);
  assert.equal(api.state.pressure[3].gapBefore, true);
  assert.equal(api.state.pressure[4].sensor1Pa, null);
  assert.equal(api.state.difference.at(-1).gapBefore, true);
  assert.match(elements.get('data-warning').textContent, /3 muestras/);

  next = response([sample(1, 10)], {
    session: 'fedcba9876543210', sessionChanged: true, uptimeMs: 20
  });
  await api.loadSensors();
  assert.equal(api.state.lastSampleNumber, 1);
  assert.equal(api.state.pressure.at(-1).gapBefore, true);
  assert.match(elements.get('data-warning').textContent, /reinició/);
  next = response([sample(2, 20)], { session: 'fedcba9876543210', uptimeMs: 30 });
  await api.loadSensors();
  assert.equal(api.state.lastSampleNumber, 2);

  next = response([sample(4, 30)], { session: 'fedcba9876543210', lost: 0 });
  await api.loadSensors();
  assert.equal(api.state.lastSampleNumber, 2);
  assert.match(elements.get('status').textContent, /inconsistente/);

  const wrap = setup();
  let wrapResponse = response([sample(0xffffffff, 0xfffffff0)], { uptimeMs: 0xfffffff5 });
  wrap.context.response = async () => ({ ok: true, json: async () => wrapResponse });
  await wrap.api.loadSensors();
  wrapResponse = response([sample(0, 5)], { uptimeMs: 10 });
  await wrap.api.loadSensors();
  assert.equal(wrap.api.state.lastSampleNumber, 0);
  assert.equal(Date.parse(wrap.api.state.pressure[1].timestamp) -
    Date.parse(wrap.api.state.pressure[0].timestamp), 21);

  const backlog = setup();
  backlog.context.response = async (url) => {
    const cursor = Number(new URLSearchParams(url.split('?')[1] || '').get('after') || 0);
    const end = Math.min(cursor + 50, 500);
    const samples = [];
    for (let i = cursor + 1; i <= end; i += 1) samples.push(sample(i, i * 20));
    return { ok: true, json: async () => response(samples, { uptimeMs: 10000, hasMore: end < 500 }) };
  };
  for (let page = 0; page < 10; page += 1) await backlog.api.loadSensors();
  assert.equal(backlog.api.state.pressure.length, 500);
  assert.equal(backlog.api.state.lastSampleNumber, 500);
  assert.equal(backlog.api.state.lostSamples, 0);
  assert.equal(backlog.api.state.dataReady, true);

  backlog.api.toggleLapse();
  assert.ok(backlog.api.state.currentRun);
  backlog.api.state.currentRun.startedAtMs -= 1000;
  backlog.api.toggleLapse();
  assert.ok(backlog.api.state.currentRun.endedAtMs);
  assert.match(backlog.elements.get('lapse-status').textContent, /Recuperando/);
  backlog.api.toggleLapse();
  assert.equal(backlog.api.state.runs.length, 0);
  assert.match(backlog.elements.get('lapse-status').textContent, /no contiene muestras/);

  backlog.api.state.currentRun.points.push({
    sampleNumber: 500, elapsedSeconds: 1, correctedDifferencePa: 1,
    timestamp: new Date().toISOString(), gapBefore: false
  });
  backlog.api.toggleLapse();
  assert.equal(backlog.api.state.runs[0].incomplete, true);
  assert.match(backlog.elements.get('lapse-status').textContent, /incompleto guardado/);

  const finish = setup();
  let finishResponse = response([sample(1, 1000)]);
  finish.context.response = async () => ({ ok: true, json: async () => finishResponse });
  await finish.api.loadSensors();
  finish.api.toggleLapse();
  const offset = finish.api.state.clockOffsetMs;
  finish.api.state.currentRun.startedAtMs = offset + 1100;
  finish.api.state.currentRun.endedAtMs = offset + 2000;
  finishResponse = response([sample(2, 1500)], { uptimeMs: 1500 });
  await finish.api.loadSensors();
  assert.ok(finish.api.state.currentRun);
  assert.equal(finish.api.state.currentRun.points.length, 1);
  finishResponse = response([sample(3, 2100)], { uptimeMs: 2100 });
  await finish.api.loadSensors();
  assert.equal(finish.api.state.currentRun, null);
  assert.equal(finish.api.state.runs[0].points.length, 1);
  assert.equal(finish.api.state.runs[0].points[0].sampleNumber, 2);

  finishResponse = response([], { uptimeMs: 6000 });
  await finish.api.loadSensors();
  assert.equal(finish.api.state.dataReady, false);
  assert.match(finish.elements.get('status').textContent, /no llegan muestras nuevas/);

  const timeout = setup();
  timeout.context.response = (_url, options) => new Promise((_resolve, reject) => {
    options.signal.addEventListener('abort', () => {
      const error = new Error('aborted');
      error.name = 'AbortError';
      reject(error);
    });
  });
  const pending = timeout.api.loadSensors();
  timeout.timers.find((timer) => timer.delay === 4000).fn();
  await pending;
  assert.match(timeout.elements.get('status').textContent, /tiempo de espera agotado/);
  assert.equal(timeout.timers.at(-1).delay, 1000);

  console.log('Web protocol tests passed');
}

main().catch((error) => { console.error(error); process.exitCode = 1; });
