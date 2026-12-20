#!/usr/bin/env node
// Drive the web URC in a headless Chrome, as tools/urc_console.py drives the
// URC: run touch steps, take screenshots, inject packets. Chrome keeps
// running between calls (on DevTools port 9333), so the page keeps its state.
//
//   node tools/web_console.mjs open http://localhost:8090/     # (re)load the page
//   node tools/web_console.mjs do "tap:240,200" "wait:500" "snap:a.png"
//   node tools/web_console.mjs snap shot.png
//   node tools/web_console.mjs eval "urc.nav.current().name"
//   node tools/web_console.mjs quit
//
// Steps are web/js/main.js's runScript ones (tap, down, move, up, wait, swipe,
// hold, rx), plus snap:FILE. Needs Node 22 (its WebSocket) and google-chrome.

import { spawn } from 'node:child_process';
import { writeFileSync, mkdirSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

const PORT = Number(process.env.URC_CDP_PORT || 9333); // one Chrome (and page) per port
// URC_SIZE: the window, e.g. 480 (square) or 412x915 (a phone, portrait).
const [WIDTH, HEIGHT = WIDTH] = String(process.env.URC_SIZE || 480).split('x').map(Number);

async function version() {
  try {
    return await (await fetch(`http://127.0.0.1:${PORT}/json/version`)).json();
  } catch {
    return null;
  }
}

async function ensureChrome() {
  if (await version()) return;
  const dir = join(tmpdir(), `urc-web-console-${PORT}`);
  mkdirSync(dir, { recursive: true });
  const chrome = spawn('google-chrome', [
    '--headless=new', '--disable-gpu', '--no-sandbox', '--hide-scrollbars', `--remote-debugging-port=${PORT}`,
    // A fake camera, allowed without asking: for the camera pane (js/camera.js).
    '--use-fake-device-for-media-stream', '--use-fake-ui-for-media-stream',
    `--user-data-dir=${dir}`, `--window-size=${WIDTH},${HEIGHT}`, 'about:blank',
  ], { detached: true, stdio: 'ignore' });
  chrome.unref();
  for (let i = 0; i < 50; i++) {
    if (await version()) return;
    await new Promise((r) => setTimeout(r, 100));
  }
  throw new Error('Chrome did not start');
}

async function page() {
  const list = await (await fetch(`http://127.0.0.1:${PORT}/json/list`)).json();
  const p = list.find((t) => t.type === 'page');
  if (!p) throw new Error('no page');
  const ws = new WebSocket(p.webSocketDebuggerUrl);
  await new Promise((res, rej) => { ws.onopen = res; ws.onerror = rej; });
  let id = 0;
  const pending = new Map();
  ws.onmessage = (e) => {
    const m = JSON.parse(e.data);
    if (m.id && pending.has(m.id)) {
      pending.get(m.id)(m);
      pending.delete(m.id);
    }
  };
  const send = (method, params = {}) => new Promise((res) => {
    const n = ++id;
    pending.set(n, res);
    ws.send(JSON.stringify({ id: n, method, params }));
  });
  return { send, close: () => ws.close() };
}

async function evaluate(p, expr) {
  const r = await p.send('Runtime.evaluate', { expression: expr, awaitPromise: true, returnByValue: true });
  if (r.result?.exceptionDetails) throw new Error(r.result.exceptionDetails.exception?.description || 'eval failed');
  return r.result?.result?.value;
}

async function snap(p, file) {
  const r = await p.send('Page.captureScreenshot', { format: 'png', clip: { x: 0, y: 0, width: WIDTH, height: HEIGHT, scale: 1 } });
  writeFileSync(file, Buffer.from(r.result.data, 'base64'));
  console.log(file);
}

async function main() {
  const [cmd, ...args] = process.argv.slice(2);
  if (cmd === 'quit') {
    const v = await version();
    if (v) {
      const p = await page();
      await p.send('Browser.close');
    }
    return;
  }
  await ensureChrome();
  const p = await page();
  await p.send('Emulation.setDeviceMetricsOverride', { width: WIDTH, height: HEIGHT, deviceScaleFactor: 1, mobile: false });
  try {
    if (cmd === 'open') {
      await p.send('Page.navigate', { url: args[0] || 'http://localhost:8090/' });
      for (let i = 0; i < 50; i++) {
        await new Promise((r) => setTimeout(r, 100));
        try { if (await evaluate(p, 'typeof urc !== "undefined"')) break; } catch { /* loading */ }
      }
      await new Promise((r) => setTimeout(r, 400));
    } else if (cmd === 'snap') {
      await snap(p, args[0] || 'shot.png');
    } else if (cmd === 'eval') {
      console.log(JSON.stringify(await evaluate(p, args.join(' '))));
    } else if (cmd === 'do') {
      for (const step of args) {
        if (step.startsWith('snap:')) {
          await new Promise((r) => setTimeout(r, 50));
          await snap(p, step.slice(5));
        } else {
          await evaluate(p, `urc.runScript(${JSON.stringify(step)})`);
        }
      }
    } else {
      console.error('usage: open URL | do STEP... | snap FILE | eval EXPR | quit');
      process.exitCode = 2;
    }
  } finally {
    p.close();
  }
}

main().catch((e) => {
  console.error(e.message);
  process.exit(1);
});
