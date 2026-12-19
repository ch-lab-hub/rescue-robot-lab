export function createStore() {
  return {
    mission: null, seq: new Set(), skipped: 0,
    state: null, battery: null, x: null, y: null, round: 0,
    explored: null, remaining: null,
    found: new Map(), rescued: new Map(),
    events: [], end: null
  };
}

export function applyRecord(store, rec) {
  if (rec.type === 'mission_start') {
    const skipped = store.skipped;
    Object.assign(store, createStore());
    store.skipped = skipped;
    store.mission = rec.mission;
  } else if (store.seq.has(rec.seq)) {
    return false;
  }
  store.seq.add(rec.seq);
  const p = rec.payload || {};
  switch (rec.type) {
    case 'telemetry':
      store.state = p.state; store.battery = p.battery;
      store.x = p.x; store.y = p.y; store.round = rec.round;
      store.explored = p.explored; store.remaining = p.remaining;
      break;
    case 'state_change': store.state = p.to; break;
    case 'victim_found': store.found.set(p.x + ',' + p.y, { x: p.x, y: p.y }); break;
    case 'victim_rescued':
      store.rescued.set(p.x + ',' + p.y, { x: p.x, y: p.y, index: p.index }); break;
    case 'mission_end': store.end = Object.assign({ mission: rec.mission }, p); break;
  }
  if (rec.type !== 'telemetry') store.events.push(rec);
  return true;
}

const STATE_LABELS = {
  PATROL: '巡航搜索',
  GO_RESCUE: '前往救援',
  RESCUING: '执行救援',
  RETURN: '返航',
  MANUAL: '手动控制',
  ESTOP: '急停',
  DONE: '已结束',
  STANDBY: '待机'
};

const END_STATE_LABELS = {
  ABORTED: '已中止',
  COMPLETED: '已完成'
};

const END_REASON_LABELS = {
  battery_empty: '电量耗尽',
  low_battery: '低电量返航',
  completed: '救援完成',
  operator_quit: '操作员结束任务',
  loop_end: '任务循环结束'
};

export function stateLabel(s) {
  return STATE_LABELS[s] || s;
}

export function endStateLabel(s) {
  return END_STATE_LABELS[s] || s;
}

export function endReasonLabel(s) {
  return END_REASON_LABELS[s] || s;
}

export function formatElapsed(ms) {
  return (ms / 1000).toFixed(1) + ' 秒';
}

export function eventText(rec, t0) {
  const p = rec.payload || {};
  switch (rec.type) {
    case 'mission_start':
      return '任务 ' + rec.mission + ' 开始';
    case 'state_change':
      return '状态切换：' + stateLabel(p.from) + ' → ' + stateLabel(p.to);
    case 'victim_found':
      return '发现被困人员，位置 (' + p.x + ', ' + p.y + ')';
    case 'victim_rescued':
      return '第 ' + p.index + ' 名被困人员救援完成，位置 (' + p.x + ', ' + p.y + ')';
    case 'estop':
      return '操作员急停';
    case 'manual_enter':
      return '进入手动控制';
    case 'manual_exit':
      return '退出手动控制，恢复自动运行';
    case 'mission_end':
      return '任务' + endStateLabel(p.state) + '：' + endReasonLabel(p.reason) +
        '；救援 ' + p.rescued + ' 人，共 ' + p.rounds + ' 回合，用时 ' + formatElapsed(p.elapsed_ms);
    default:
      return rec.type;
  }
}