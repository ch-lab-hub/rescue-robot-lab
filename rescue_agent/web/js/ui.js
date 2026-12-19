import {
  stateLabel,
  endStateLabel,
  endReasonLabel,
  formatElapsed,
  eventText
} from './state-store.js';

const GRID = 20;
const MAX_TL = 200;

export function collectEls() {
  const get = (id) => document.getElementById(id);
  return {
    connPill: get('conn-pill'),
    connText: get('conn-text'),
    banner: get('banner'),
    bannerMsg: get('banner-msg'),
    bannerClose: get('banner-close'),
    mapWrap: get('map-wrap'),
    mapMission: get('map-mission'),
    panelReplay: get('panel-replay'),
    btnPlay: get('btn-play'),
    btnRestart: get('btn-restart'),
    speedSel: get('select-speed'),
    rangeProgress: get('range-progress'),
    replayCount: get('replay-count'),
    batteryFill: get('dash-battery-fill'),
    batteryText: get('dash-battery'),
    batteryWarn: get('dash-battery-warn'),
    posText: get('dash-pos'),
    roundText: get('dash-round'),
    exploredFill: get('dash-explored-fill'),
    exploredText: get('dash-explored'),
    foundText: get('dash-found'),
    rescuedText: get('dash-rescued'),
    remainingText: get('dash-remaining'),
    dashEta: get('dash-eta'),
    statusState: get('status-state'),
    statusMeta: get('status-meta'),
    timeline: get('timeline'),
    timelineCount: get('timeline-count'),
    panelEnd: get('panel-end'),
    endBody: get('end-body')
  };
}

function fmtRel(t_ms, t0) {
  if (typeof t0 !== 'number') return 'T+?.? 秒';
  return 'T+' + ((t_ms - t0) / 1000).toFixed(1) + ' 秒';
}

function buildGrid(els) {
  els.mapWrap.replaceChildren();
  const cells = new Map();
  for (let y = 0; y < GRID; y++) {
    for (let x = 0; x < GRID; x++) {
      const cell = document.createElement('div');
      cell.className = 'map-cell';
      cell.dataset.slot = x + ',' + y;
      els.mapWrap.appendChild(cell);
      cells.set(x + ',' + y, cell);
    }
  }
  els.mapCells = cells;

  const robot = document.createElement('div');
  robot.className = 'robot-dot is-hidden';
  els.mapWrap.appendChild(robot);
  els.robot = robot;
}

function setClassIfNeeded(el, cls) {
  if (el.dataset.cur !== cls) {
    el.className = cls;
    el.dataset.cur = cls;
  }
}

export function renderMap(els, store, trail) {
  if (!els.mapCells) buildGrid(els);
  els.mapMission.textContent = store.mission ? '任务 ' + store.mission : '';

  const foundK = new Set(store.found ? store.found.keys() : []);
  const rescuedK = new Set(store.rescued ? store.rescued.keys() : []);

  for (let y = 0; y < GRID; y++) {
    for (let x = 0; x < GRID; x++) {
      const key = x + ',' + y;
      let cls = 'map-cell';
      if (trail.has(key)) cls += ' trail';
      cls += rescuedK.has(key) ? ' rescued' : (foundK.has(key) ? ' found' : '');
      setClassIfNeeded(els.mapCells.get(key), cls);
    }
  }

  const hasPos = typeof store.x === 'number' && typeof store.y === 'number';
  els.robot.classList.toggle('is-hidden', !hasPos);
  if (hasPos) {
    els.robot.style.left = ((store.x + 0.5) / GRID * 100) + '%';
    els.robot.style.top = ((store.y + 0.5) / GRID * 100) + '%';
  }
}

export function renderDash(els, store) {
  const hasTele = store.battery !== null;
  const bat = hasTele ? Math.max(0, Math.min(100, store.battery)) : 0;

  els.batteryFill.style.width = bat + '%';
  els.batteryFill.classList.toggle('warn', hasTele && store.battery < 20);
  els.batteryText.textContent = hasTele ? store.battery : '—';
  els.batteryWarn.hidden = !(hasTele && store.battery < 20);

  els.posText.textContent = hasTele && store.x !== null ? '(' + store.x + ', ' + store.y + ')' : '—';
  els.roundText.textContent = hasTele ? '第 ' + store.round + ' 回合' : '第 — 回合';

  const ex = hasTele && store.explored !== null ? store.explored : 0;
  els.exploredFill.style.width = ex + '%';
  els.exploredText.textContent = hasTele && store.explored !== null ? store.explored + '%' : '—';

  if (hasTele) {
    els.foundText.textContent = store.found.size;
    els.rescuedText.textContent = store.rescued.size;
    els.remainingText.textContent = store.remaining === null ? '—' : store.remaining;
  } else {
    els.foundText.textContent = '—';
    els.rescuedText.textContent = '—';
    els.remainingText.textContent = '—';
  }

  /* 返航评估：电量 = 剩余可走步数（每走一格耗电 1）；
   * 到基地 (0,0) 所需步数 = 曼哈顿距离 |x| + |y|。
   * 剩余 ≥ 所需 → 安全绿；否则红色警告并显示差额。 */
  if (hasTele && typeof store.x === 'number' && typeof store.y === 'number') {
    const homeDist = Math.abs(store.x) + Math.abs(store.y);
    const stepsLeft = store.battery;
    const margin = stepsLeft - homeDist;
    if (margin >= 0) {
      els.dashEta.textContent = '够用 +' + margin + ' 步';
      els.dashEta.classList.remove('eta-danger');
    } else {
      els.dashEta.textContent = '缺 ' + (-margin) + ' 步';
      els.dashEta.classList.add('eta-danger');
    }
  } else {
    els.dashEta.textContent = '—';
    els.dashEta.classList.remove('eta-danger');
  }
}

export function renderStatus(els, store) {
  const st = store.state;
  els.statusState.textContent = st ? stateLabel(st) : '—';
  els.statusState.dataset.state = st || '';
  if (!store.mission) {
    els.statusMeta.textContent = '待机';
  } else if (store.end) {
    els.statusMeta.textContent = '任务' + endStateLabel(store.end.state) + ' / 任务编号 ' + store.mission;
  } else {
    els.statusMeta.textContent = '任务进行中';
  }
}

export function renderTimeline(els, store, t0) {
  const evs = store.events.slice(-MAX_TL);
  els.timelineCount.textContent = evs.length ? '共 ' + evs.length + ' 条事件' : '';

  const frag = document.createDocumentFragment();
  for (const ev of evs) {
    const row = document.createElement('div');
    let cls = 'tl-row';
    const evType = ev.type;
    switch (evType) {
      case 'mission_start':
        cls += ' tl-mission';
        break;
      case 'victim_found':
        cls += ' tl-found';
        break;
      case 'victim_rescued':
        cls += ' tl-rescued';
        break;
      case 'state_change':
        cls += ' tl-state';
        break;
      case 'estop':
        cls += ' tl-estop';
        break;
      case 'manual_enter':
      case 'manual_exit':
        cls += ' tl-manual';
        break;
      case 'mission_end':
        cls += (ev.payload || {}).state === 'ABORTED' ? ' tl-end-aborted' : ' tl-end-ok';
        break;
      default:
        break;
    }
    row.className = cls;

    const time = document.createElement('span');
    time.className = 'tl-time';
    time.textContent = fmtRel(ev.t_ms, t0);

    const text = document.createElement('span');
    text.className = 'tl-text';
    text.textContent = eventText(ev);

    row.appendChild(time);
    row.appendChild(text);
    frag.appendChild(row);
  }
  els.timeline.replaceChildren(frag);
  els.timeline.scrollTop = els.timeline.scrollHeight;
}

export function renderEnd(els, store) {
  if (!store.end) {
    els.panelEnd.hidden = true;
    return;
  }
  const e = store.end;
  els.panelEnd.hidden = false;
  els.panelEnd.dataset.result = e.state;

  const rows = [
    ['任务编号', e.mission],
    ['结束状态', endStateLabel(e.state)],
    ['结束原因', endReasonLabel(e.reason)],
    ['救援人数', e.rescued + ' 人'],
    ['回合数', e.rounds + ' 回合'],
    ['用时', formatElapsed(e.elapsed_ms)]
  ];

  els.endBody.replaceChildren();
  const head = document.createElement('div');
  head.className = 'end-head';
  head.textContent = '任务' + endStateLabel(e.state);
  els.endBody.appendChild(head);

  const grid = document.createElement('div');
  grid.className = 'end-grid';
  for (const [k, v] of rows) {
    const key = document.createElement('span');
    key.className = 'key';
    key.textContent = k;
    const val = document.createElement('span');
    val.className = 'val';
    val.textContent = v;
    grid.appendChild(key);
    grid.appendChild(val);
  }
  els.endBody.appendChild(grid);
}

export function renderReplay(els, cur, total, playing) {
  els.btnPlay.textContent = playing ? '暂停' : '播放';
  els.btnPlay.disabled = total === 0;
  els.btnRestart.disabled = total === 0;
  els.rangeProgress.max = String(total);
  els.rangeProgress.value = String(cur);
  els.replayCount.textContent = (total > 0 && cur === 0)
    ? '共 ' + total + ' 条记录'
    : '第 ' + cur + '/' + total + ' 条';
}

export function setConn(els, state, text) {
  els.connPill.dataset.state = state;
  els.connText.textContent = text;
}

export function setBanner(els, msg) {
  els.bannerMsg.textContent = msg || '';
  els.banner.hidden = !msg;
}

export function setReplayVisible(els, visible) {
  els.panelReplay.style.display = visible ? '' : 'none';
}

export function renderAll(els, store, trail, t0, cur, total, playing) {
  renderMap(els, store, trail);
  renderDash(els, store);
  renderStatus(els, store);
  renderTimeline(els, store, t0);
  renderEnd(els, store);
  renderReplay(els, cur, total, playing);
}