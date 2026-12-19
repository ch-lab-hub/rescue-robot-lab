import { createStore, applyRecord } from './state-store.js';

const BRIDGE = 'http://127.0.0.1:8000';
const HEALTH_URL = BRIDGE + '/health';
const EVENTS_URL = BRIDGE + '/events';
const HEALTH_RETRY_MS = 3000;

/* ★ 实时模式历史补齐：切实时前先尝试拉取这几个路径的 run.jsonl，
 * 把已产生的历史记录一次性灌入 store（回放能力复用 renderAll），
 * 再订阅 SSE 增量。避免"用户打开页面时日志已有 50 条，却只看到
 * 从当前时刻开始的新数据"的割裂体验。 */
const BASE_LOG = [
  '../build/run.jsonl',
  'build/run.jsonl',
  './build/run.jsonl'
];

function fetchBaseLog() {
  return Promise.resolve().then(function () {
    // 依次尝试，有一个成功就返回文本，全部失败返回 null
    const chain = BASE_LOG.reduce(function (acc, url) {
      return acc.catch(function () {
        return fetch(url, { cache: 'no-store' }).then(function (res) {
          if (res.ok) return res.text();
          throw new Error('not ok');
        });
      });
    }, Promise.reject(new Error('start')));
    return chain.catch(function () { return null; });
  });
}

export function createLive(hooks) {
  const state = {
    store: createStore(),
    trail: new Set(),
    t0: null
  };

  let es = null;
  let healthTimer = null;
  let renderScheduled = false;
  let historyLoaded = false;

  function emitConn(connState, text) {
    hooks.onConn(connState, text);
  }

  function emitError(msg) {
    hooks.onError(msg);
  }

  function emitRender() {
    renderScheduled = false;
    hooks.onRender({
      store: state.store,
      trail: state.trail,
      t0: state.t0,
      cur: 0,
      total: 0,
      playing: false
    });
  }

  function scheduleRender() {
    if (renderScheduled) return;
    renderScheduled = true;
    requestAnimationFrame(emitRender);
  }

  function storeFirstTms(rec) {
    if (state.t0 === null && typeof rec.t_ms === 'number') {
      state.t0 = rec.t_ms;
    }
  }

  function handleData(data) {
    const lines = String(data || '').replace(/^\uFEFF/, '').split('\n');
    for (const raw of lines) {
      const line = raw.trim();
      if (!line) continue;
      let rec;
      try {
        rec = JSON.parse(line);
      } catch (e) {
        continue;
      }
      if (typeof rec.seq !== 'number' || typeof rec.type !== 'string') continue;
      storeFirstTms(rec);
      if (rec.type === 'mission_start') {
        state.trail.clear();
      }
      const applied = applyRecord(state.store, rec);
      if (!applied) continue;
      const p = rec.payload || {};
      if (rec.type === 'telemetry' && typeof p.x === 'number' && typeof p.y === 'number') {
        state.trail.add(p.x + ',' + p.y);
      }
    }
    scheduleRender();
  }

  function openStream() {
    es = new EventSource(EVENTS_URL);
    es.onopen = function () {
      emitConn('ok', '实时服务已连接');
    };
    es.onmessage = function (ev) {
      handleData(ev.data);
    };
    es.onerror = function () {
      emitConn('error', '实时服务未连接');
      emitError('实时服务未连接，请先运行 web\\start_web.bat，等待自动重连…');
    };
  }

  function connect() {
    emitConn('idle', '正在连接…');
    const probe = function () {
      return fetch(HEALTH_URL)
        .then(function (res) {
          return res.ok;
        })
        .then(function (ok) {
          if (ok) {
            clearTimeout(healthTimer);
            openStream();
          } else {
            failHealth();
          }
        })
        .catch(failHealth);
    };
    if (!historyLoaded) {
      historyLoaded = true;
      fetchBaseLog().then(function (text) {
        if (text) handleData(text);   /* 先灌入历史，渲染完整轨迹 */
        probe();
      });
    } else {
      probe();
    }
  }

  function failHealth() {
    emitConn('error', '实时服务未连接');
    emitError('实时服务未连接，请先运行 web\\start_web.bat');
    clearTimeout(healthTimer);
    healthTimer = setTimeout(function () {
      connect();
    }, HEALTH_RETRY_MS);
  }

  function dispose() {
    clearTimeout(healthTimer);
    healthTimer = null;
    if (es) {
      es.close();
      es = null;
    }
  }

  return {
    connect,
    dispose
  };
}