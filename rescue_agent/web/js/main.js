import { parseLogText } from './log-parser.js';
import { createReplay } from './replay.js';
import { createLive } from './live.js';
import { collectEls, renderAll, setConn, setBanner, setReplayVisible } from './ui.js';

const BASE_LOG = [
  '../build/run.jsonl',
  'build/run.jsonl',
  './build/run.jsonl'
];

const els = collectEls();

const replay = createReplay({
  onRender: (s) => renderAll(els, s.store, s.trail, s.t0, s.cur, s.total, s.playing)
});

const live = createLive({
  onRender: (s) => renderAll(els, s.store, s.trail, s.t0, 0, 0, false),
  onConn: (st, text) => setConn(els, st, text),
  onError: (msg) => setBanner(els, msg)
});

let currentMode = 'replay';

function switchMode(mode) {
  if (mode === currentMode) return;
  if (currentMode === 'replay') {
    replay.dispose();
  } else {
    live.dispose();
  }
  currentMode = mode;

  document.getElementById('mode-replay').classList.toggle('is-active', mode === 'replay');
  document.getElementById('mode-live').classList.toggle('is-active', mode === 'live');

  if (mode === 'live') {
    setReplayVisible(els, false);
    setBanner(els, null);
    live.connect();
  } else {
    setReplayVisible(els, true);
  }
}

async function fetchBaseLog() {
  for (const url of BASE_LOG) {
    try {
      const res = await fetch(url, { cache: 'no-store' });
      if (res.ok) {
        return await res.text();
      }
    } catch (e) {
      /* 继续尝试下一个候选路径 */
    }
  }
  return null;
}

async function loadPlayback() {
  const text = await fetchBaseLog();
  if (text === null) {
    setBanner(els, '未找到日志文件，请先运行程序生成 build/run.jsonl');
    setConn(els, 'error', '未找到日志文件');
    renderAll(els, replay.getState().store, replay.getState().trail, null, 0, 0, false);
    return;
  }

  const { records, skipped } = parseLogText(text);

  if (records.length === 0) {
    setBanner(els, '日志为空，任务尚未开始记录');
    setConn(els, 'error', '日志为空');
    renderAll(els, replay.getState().store, replay.getState().trail, null, 0, 0, false);
    return;
  }

  if (skipped > 0) {
    setBanner(els, '有 ' + skipped + ' 行无法解析，已跳过');
  }

  setConn(els, 'ok', '回放日志已加载');
  replay.load(records);
}

document.getElementById('btn-play').addEventListener('click', () => replay.toggle());
document.getElementById('btn-restart').addEventListener('click', () => replay.replayFromStart());
document.getElementById('select-speed').addEventListener('change', (e) => {
  replay.setSpeed(parseFloat(e.target.value));
});
document.getElementById('range-progress').addEventListener('input', (e) => {
  replay.seek(parseInt(e.target.value, 10));
});
document.getElementById('banner-close').addEventListener('click', () => setBanner(els, null));
document.getElementById('mode-replay').addEventListener('click', () => switchMode('replay'));
document.getElementById('mode-live').addEventListener('click', () => switchMode('live'));

setConn(els, 'idle', '未连接');
loadPlayback();