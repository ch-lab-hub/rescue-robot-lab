import { createStore, applyRecord } from './state-store.js';

const BASE_MS = 150;

export function createReplay(hooks) {
  const state = {
    records: [],
    store: createStore(),
    trail: new Set(),
    t0: null,
    cur: 0,
    total: 0,
    playing: false,
    speed: 1,
    timer: null
  };

  function intervalMs() {
    return BASE_MS / state.speed;
  }

  function notify() {
    hooks.onRender({
      store: state.store,
      trail: state.trail,
      t0: state.t0,
      cur: state.cur,
      total: state.total,
      playing: state.playing
    });
  }

  function clearTimer() {
    if (state.timer) {
      clearInterval(state.timer);
      state.timer = null;
    }
  }

  function stop() {
    clearTimer();
    state.playing = false;
  }

  function reset() {
    stop();
    state.store = createStore();
    state.trail = new Set();
    state.cur = 0;
    state.t0 = state.records.length ? state.records[0].t_ms : null;
  }

  function applyOne(rec) {
    if (rec.type === 'mission_start') {
      state.trail.clear();
    }
    const applied = applyRecord(state.store, rec);
    if (!applied) return;
    const p = rec.payload || {};
    if (rec.type === 'telemetry' && typeof p.x === 'number' && typeof p.y === 'number') {
      state.trail.add(p.x + ',' + p.y);
    }
  }

  function applySequence(target) {
    reset();
    const end = Math.min(target, state.records.length);
    for (let i = 0; i < end; i++) {
      applyOne(state.records[i]);
      state.cur = i + 1;
    }
  }

  function load(records) {
    state.records = records.slice();
    state.total = state.records.length;
    reset();
    notify();
  }

  function step() {
    if (state.cur >= state.records.length) {
      stop();
      notify();
      return;
    }
    applyOne(state.records[state.cur]);
    state.cur += 1;
    if (state.cur >= state.records.length) {
      stop();
    }
    notify();
  }

  function start() {
    if (!state.records.length || state.playing) return;
    clearTimer();
    state.playing = true;
    state.timer = setInterval(step, intervalMs());
    notify();
  }

  function pause() {
    if (!state.playing) return;
    stop();
    notify();
  }

  function toggle() {
    if (state.playing) pause();
    else start();
  }

  function setSpeed(s) {
    state.speed = s;
    if (state.playing && state.records.length) {
      clearTimer();
      state.timer = setInterval(step, intervalMs());
    }
    notify();
  }

  function seek(target) {
    applySequence(target);
    notify();
  }

  function restart() {
    applySequence(0);
    notify();
  }

  function replayFromStart() {
    applySequence(0);
    clearTimer();
    state.playing = true;
    state.timer = setInterval(step, intervalMs());
    notify();
  }

  function dispose() {
    stop();
  }

  return {
    load,
    start,
    pause,
    toggle,
    restart,
    replayFromStart,
    setSpeed,
    seek,
    dispose,
    getState: () => state
  };
}