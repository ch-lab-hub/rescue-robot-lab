export function parseLogText(text) {
  const records = [];
  let skipped = 0;
  for (const raw of text.replace(/^\uFEFF/, '').split('\n')) {
    const line = raw.trim();
    if (!line) continue;
    try {
      const rec = JSON.parse(line);
      if (typeof rec.seq === 'number' && typeof rec.type === 'string') {
        records.push(rec);
        continue;
      }
    } catch (e) { /* 不是合法 JSON */ }
    skipped++;
  }
  return { records, skipped };
}