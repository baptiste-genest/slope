// --export_web end to end: the page must show what the native show does, and
// survive a reader who clicks. Run by ctest, pictures of a failure stay in <work>.
//   node web_export.mjs <program> <deck folder> <work folder>
import { spawn, spawnSync } from 'node:child_process';
import crypto from 'node:crypto';
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [program, source, work] = process.argv.slice(2).map(p => path.resolve(p));
const SKIP = 125;
const W = 1920, H = 1080;

// the slides of web_deck/deck.yaml this test treats apart, from 0
const MESH = 3, CLIPS = 7;
// where each clip moves, in pixels, everything around is still
const MOVING = { gif: [440, 490, 80, 210], mp4: [1400, 490, 80, 210] };

// mean colours are compared by tiles, a whole slide would hide a missing symbol
const COLS = 96, ROWS = 54, TILE = W / COLS;
let MAX_TILE = 12; // of 255, worst tile of a slide

const sleep = ms => new Promise(r => setTimeout(r, ms));
let failures = 0;
const check = (ok, what) => {
  console.log((ok ? 'ok      ' : 'FAILED  ') + what);
  if (!ok) failures++;
};
const skip = why => { console.log('skipped, ' + why); process.exit(SKIP); };

// ── tools ───────────────────────────────────────────────────────────────
const onPath = name => (process.env.PATH ?? '').split(path.delimiter).map(d => path.join(d, name)).find(f => fs.existsSync(f));
const chrome = [process.env.CHROME, ...['google-chrome', 'google-chrome-stable', 'chromium', 'chromium-browser'].map(onPath),
  '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome',
  ...[process.env.PROGRAMFILES, process.env['PROGRAMFILES(X86)'], process.env.LOCALAPPDATA]
    .map(d => d && d + '/Google/Chrome/Application/chrome.exe')].find(f => f && fs.existsSync(f));
if (!chrome) skip('no Chrome, set CHROME to its path');
const ffmpeg = (args, input) => {
  const r = spawnSync('ffmpeg', ['-v', 'error', '-y', ...args], { input, maxBuffer: 1 << 28 });
  if (r.status !== 0) throw new Error('ffmpeg ' + args.join(' ') + '\n' + r.stderr);
  return r.stdout;
};
if (spawnSync('ffmpeg', ['-version']).status !== 0) skip('no ffmpeg');

const tmp = path.join(work, 'tmp');
const run = (project, args, cwd) => {
  const r = spawnSync(program, ['--project_path', project, ...args],
                      { cwd, encoding: 'utf8', maxBuffer: 1 << 28, env: { ...process.env, TMPDIR: tmp, TEMP: tmp, TMP: tmp } });
  return { status: r.status, out: r.stdout + r.stderr };
};

// mean colour of each tile of a png, on white
const tiles = (png, crop = 'null') => {
  const rgba = ffmpeg(['-f', 'image2pipe', '-i', '-', '-vf', `format=rgba,${crop},scale=${COLS}:${ROWS}:flags=area`,
                       '-f', 'rawvideo', '-pix_fmt', 'rgba', '-'], png);
  const rgb = new Float32Array(COLS * ROWS * 3);
  for (let i = 0; i < COLS * ROWS; i++)
    for (let c = 0; c < 3; c++) {
      const a = rgba[4 * i + 3] / 255;
      rgb[3 * i + c] = a * rgba[4 * i + c] + 255 * (1 - a);
    }
  return rgb;
};
const touches = ([x, y, w, h], i) => {
  const tx = (i % COLS) * TILE, ty = Math.floor(i / COLS) * TILE;
  return tx < x + w && tx + TILE > x && ty < y + h && ty + TILE > y;
};
// worst tile outside the boxes left out, or inside "only"
const worst = (a, b, { except = [], only = null } = {}) => {
  let max = 0, at = 0;
  for (let i = 0; i < COLS * ROWS; i++) {
    if (except.some(r => touches(r, i)) || ALWAYS_OUT.some(r => touches(r, i)) || (only && !touches(only, i))) continue;
    for (let c = 0; c < 3; c++) {
      const d = Math.abs(a[3 * i + c] - b[3 * i + c]);
      if (d > max) [max, at] = [d, i];
    }
  }
  return { diff: max, where: `${(at % COLS) * TILE},${Math.floor(at / COLS) * TILE}` };
};

// ── a browser driven through its debugging pipe ─────────────────────────
class Page {
  static async open(url) {
    const p = new Page();
    p.errors = [];
    const profile = fs.mkdtempSync(work + '/chrome-');
    p.process = spawn(chrome, ['--headless=new', '--remote-debugging-pipe', '--user-data-dir=' + profile, '--no-first-run',
      ...(process.platform === 'linux' ? ['--use-angle=gl'] : []), '--ignore-gpu-blocklist', '--enable-unsafe-swiftshader', `--window-size=${W},${H}`, 'about:blank'],
      { stdio: ['ignore', 'ignore', 'ignore', 'pipe', 'pipe'] });
    p.waiting = new Map();
    p.id = 0;
    let rest = '';
    p.process.stdio[4].setEncoding('utf8').on('data', d => {
      const parts = (rest + d).split('\0');
      rest = parts.pop();
      for (const m of parts) p.receive(JSON.parse(m));
    });
    const { targetInfos } = await p.send('Target.getTargets');
    const target = targetInfos.find(t => t.type === 'page').targetId;
    p.session = (await p.send('Target.attachToTarget', { targetId: target, flatten: true })).sessionId;
    for (const d of ['Runtime', 'Log', 'Page']) await p.send(d + '.enable');
    await p.screen(W, H, 1);
    await p.send('Page.navigate', { url });
    for (let i = 0; i < 100 && !(await p.eval(`!!document.getElementById('cover')`)); i++) await sleep(100);
    return p;
  }
  receive(m) {
    if (m.id) {
      this.waiting.get(m.id)?.(m);
      this.waiting.delete(m.id);
    } else if (m.method === 'Runtime.exceptionThrown') {
      const e = m.params.exceptionDetails;
      this.errors.push(e.exception?.description ?? e.text);
    } else if (m.method === 'Runtime.consoleAPICalled' && m.params.type === 'error')
      this.errors.push(m.params.args.map(a => a.value ?? a.description).join(' '));
    else if (m.method === 'Log.entryAdded' && m.params.entry.level === 'error')
      this.errors.push(m.params.entry.text);
  }
  send(method, params = {}) {
    return new Promise((ok, no) => {
      const id = ++this.id;
      const late = setTimeout(() => no(new Error('the page hangs, no answer to ' + method)), 30000);
      this.waiting.set(id, m => { clearTimeout(late); m.error ? no(new Error(method + ': ' + m.error.message)) : ok(m.result); });
      this.process.stdio[3].write(JSON.stringify({ id, method, params, sessionId: this.session }) + '\0');
    });
  }
  async eval(expression) {
    return (await this.send('Runtime.evaluate', { expression, returnByValue: true })).result.value;
  }
  // size in css pixels, density in screen pixels per css pixel
  screen(width, height, density) {
    return this.send('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: density, mobile: false });
  }
  async shot() {
    return Buffer.from((await this.send('Page.captureScreenshot', { format: 'png' })).data, 'base64');
  }
  mouse(type, x, y, more = {}) {
    return this.send('Input.dispatchMouseEvent', { type, x, y, button: 'left', ...more });
  }
  // a frame or more between each event, ImGui reads the mouse once per frame
  async click(x, y, count = 1) {
    await this.mouse('mouseMoved', x, y, { button: 'none' });
    for (let i = 1; i <= count; i++) {
      await sleep(40);
      await this.mouse('mousePressed', x, y, { buttons: 1, clickCount: i });
      await sleep(40);
      await this.mouse('mouseReleased', x, y, { clickCount: i });
    }
    await sleep(40);
  }
  async drag(x, y, dx, dy) {
    await this.mouse('mouseMoved', x, y, { button: 'none' });
    await sleep(40);
    await this.mouse('mousePressed', x, y, { buttons: 1, clickCount: 1 });
    for (let i = 1; i <= 10; i++) {
      await sleep(40);
      await this.mouse('mouseMoved', x + dx * i / 10, y + dy * i / 10, { buttons: 1 });
    }
    await this.mouse('mouseReleased', x + dx, y + dy, { clickCount: 1 });
    await sleep(40);
  }
  async wheel(x, y, deltaY) {
    await this.send('Input.dispatchMouseEvent', { type: 'mouseWheel', x, y, deltaX: 0, deltaY });
    await sleep(100);
  }
  // the down arrow skips transitions
  async next() {
    const k = { key: 'ArrowDown', code: 'ArrowDown', windowsVirtualKeyCode: 40, nativeVirtualKeyCode: 40 };
    await this.send('Input.dispatchKeyEvent', { type: 'rawKeyDown', ...k });
    await sleep(80);
    await this.send('Input.dispatchKeyEvent', { type: 'keyUp', ...k });
  }
  // a real click, as a browser plays a clip only after one
  async start() {
    await this.click(W / 2, H / 2);
    for (const t0 = Date.now(); Date.now() - t0 < 120000; await sleep(200)) {
      if (await this.eval('ready')) return true;
      if (/stopped/.test(await this.status())) return false;
    }
    return false;
  }
  status() { return this.eval(`document.getElementById('status').textContent`); }
  // frames still come, and the cover that reports a crash is not back
  async alive() {
    await this.send('Runtime.evaluate', { awaitPromise: true,
      expression: `new Promise(ok => { let n = 0; (function f() { ++n > 3 ? ok() : requestAnimationFrame(f); })(); })` });
    return this.eval(`document.getElementById('cover').style.display === 'none'`);
  }
  // waits for the slide to look like the native one
  async matches(native, except, file) {
    let best = null, png;
    for (const t0 = Date.now(); Date.now() - t0 < 8000; await sleep(300)) {
      png = await this.shot();
      const w = worst(tiles(png), native, { except });
      if (!best || w.diff < best.diff) best = w;
      if (best.diff <= MAX_TILE) break;
    }
    fs.writeFileSync(file, png);
    return best;
  }
  async close() {
    const gone = new Promise(r => this.process.once('exit', r));
    this.session = undefined;
    this.send('Browser.close').catch(() => {});
    await Promise.race([gone, sleep(5000)]);
    this.process.kill('SIGKILL');
  }
}

// ── the decks ───────────────────────────────────────────────────────────
fs.rmSync(work, { recursive: true, force: true });
for (const d of ['tmp', 'out', 'shots']) fs.mkdirSync(path.join(work, d), { recursive: true });
const deck = work + '/deck';
fs.cpSync(source, deck, { recursive: true });

// a white square going up and down on a plain colour
const clip = (file, color, more) => ffmpeg(['-f', 'lavfi', '-i',
  `color=${color}:s=480x320:r=10:d=2[a];color=white:s=60x60:r=10:d=2[b];[a][b]overlay=x=210:y='130+60*sin(PI*t)'`, ...more, file]);
clip(deck + '/loop.gif', '0x2F7FD1', []);
clip(deck + '/clip.mp4', '0xD1502F', ['-pix_fmt', 'yuv420p']);

const native = run(deck, ['--export'], work + '/out');
if (native.status !== 0) {
  console.log(native.out);
  throw new Error('the native show does not export');
}
// a slide broken on both sides would look the same
const broken = native.out.split('\n').filter(l => /failed|error/i.test(l.replace(/\b0 failed/, '')));
check(!broken.length, 'the native show has no error ' + broken.join('\n  '));
const stills = [];
const ALWAYS_OUT = []; // left out of every comparison
for (let i; fs.existsSync(`${work}/tmp/slope_export_slide_${i = stills.length}.png`);) {
  const png = fs.readFileSync(`${work}/tmp/slope_export_slide_${i}.png`);
  const w = png.readUInt32BE(16), h = png.readUInt32BE(20);
  let crop;
  if (w !== W || h !== H) { // a screen too small for the window, the slide is between two bars
    const cw = Math.min(w, Math.round(h * W / H)), ch = Math.min(h, Math.round(w * H / W));
    crop = `crop=${cw}:${ch}:${Math.round((w - cw) / 2)}:${Math.round((h - ch) / 2)}`;
    // the edges share a pixel with the bars, the slide number has a fixed size in pixels
    if (!i) ALWAYS_OUT.push([0, 0, W, 1], [0, H - 1, W, 1], [0, 0, 1, H], [W - 1, 0, 1, H], [W * 0.9, H * 0.9, W, H]);
    if (!i) MAX_TILE += 100 * (1 - cw / W); // text and thin lines weigh more in a smaller picture
    if (!i) console.log(`the window was cut to ${w}x${h}, the slides are compared without its bars, up to ${MAX_TILE.toFixed(0)}`);
  }
  stills.push(tiles(png, crop));
}
console.log(`${stills.length} native slides`);

// ── the author is told ──────────────────────────────────────────────────
{
  const outside = work + '/outside';
  fs.mkdirSync(outside);
  ffmpeg(['-f', 'lavfi', '-i', 'color=red:s=32x32', '-frames:v', '1', work + '/elsewhere.png']);
  fs.writeFileSync(outside + '/deck.yaml', 'slides:\n  - frame:\n      - image: ../elsewhere.png\n');
  const r = run(outside, ['--export_web'], work + '/out');
  check(r.status !== 0 && r.out.includes('elsewhere.png'), 'a file outside the project stops the export and is named');
}

// ── one page, opened from the disk ──────────────────────────────────────
const name = path.basename(program, '.exe');
{
  const r = run(deck, ['--export_web'], work + '/out');
  if (r.status !== 0) {
    console.log(r.out);
    throw new Error('the export failed');
  }
  // macOS has no driver that checks a shader by the browser's rules
  check(!r.out.includes('will not show') || (r.out.includes('cannot check the shaders') && !/\[web\]   (shader|video)/.test(r.out)),
        'the export reports no problem');

  const url = pathToFileURL(`${work}/out/${name}.html`).href;
  let page = await Page.open(url);
  try {
    check(await page.start(), 'the page starts');
    check(await page.eval(`document.getElementById('canvas').getContext('webgl2').getContextAttributes().powerPreference`) === 'high-performance',
          'the page asks for the fast graphics card');
    for (let i = 0; i < stills.length; i++) {
      const w = await page.matches(stills[i], i === CLIPS ? Object.values(MOVING) : [], `${work}/shots/${i}.png`);
      check(w.diff <= MAX_TILE, `slide ${i} looks like the native one, worst tile ${w.diff.toFixed(0)} at ${w.where}`);
      if (i === CLIPS) {
        const before = tiles(await page.shot());
        for (const [clip, box] of Object.entries(MOVING)) {
          let d = 0;
          for (let k = 0; k < 20 && d < 60; k++, await sleep(150)) d = worst(tiles(await page.shot()), before, { only: box }).diff;
          check(d >= 60, `the ${clip} plays`);
        }
      }
      await page.next();
    }
  } catch (e) { check(false, e.message); }
  check(!page.errors.length, 'no error in the page ' + [...new Set(page.errors)].slice(0, 5).join('\n  '));
  await page.close();

  // a second reader, who touches everything
  page = await Page.open(url);
  try {
    await page.start();
    for (let i = 0; i < stills.length; i++) {
      if (i === MESH) {
        const before = tiles(await page.shot());
        await page.drag(W / 2, H / 2, 300, 120);
        const d = worst(tiles(await page.shot()), before, { only: [600, 250, 700, 600] }).diff;
        check(d > 40, 'dragging rotates the mesh');
        const still = tiles(await page.shot());
        await page.wheel(W / 2, H / 2, -240);
        const z = worst(tiles(await page.shot()), still, { only: [600, 250, 700, 600] }).diff;
        check(z > 40, 'the wheel zooms on the mesh');
      }
      for (const [x, y] of [[0.5, 0.5], [0.25, 0.55], [0.75, 0.55], [0.05, 0.95]]) {
        await page.click(x * W, y * H);
        await sleep(400); // or the next one makes it a double click
        await page.click(x * W, y * H, 2);
      }
      for (const deltaY of [-120, 120]) await page.wheel(W / 2, H / 2, deltaY);
      await sleep(100);
      const ok = await page.alive();
      check(ok, `slide ${i} survives clicks, double clicks and the wheel` + (ok ? '' : ', ' + await page.status()));
      if (!ok) break;
      if (i + 1 < stills.length) await page.next();
    }
    const w = await page.matches(stills.at(-1), [], `${work}/shots/after_clicks.png`);
    check(w.diff <= MAX_TILE, `the last slide is still right after them, worst tile ${w.diff.toFixed(0)} at ${w.where}`);
  } catch (e) { check(false, e.message); }
  check(!page.errors.length, 'no error in the page ' + [...new Set(page.errors)].slice(0, 5).join('\n  '));
  await page.close();
}

// ── other screens ───────────────────────────────────────────────────────
{
  const page = await Page.open(pathToFileURL(`${work}/out/${name}.html`).href);
  try {
    await page.start();
    // a picture the browser has to scale is blurry
    for (const [w, h, density, width, height] of [[1280, 720, 2, 2560, 1440], [1000, 900, 1.5, 1500, 844], [1600, 600, 1, 1067, 600]]) {
      await page.screen(w, h, density);
      await sleep(500);
      const got = await page.eval(`(() => {
        const r = canvas.getBoundingClientRect(), d = devicePixelRatio;
        return [canvas.width, canvas.height, r.width * d, r.height * d, r.left * d, r.top * d].map(x => Math.round(x * 20) / 20).join(' '); })()`);
      const [cw, ch, sw, sh, x, y] = got.split(' ').map(Number);
      check(cw === width && ch === height && sw === cw && sh === ch && Number.isInteger(x) && Number.isInteger(y),
            `a ${w}x${h} page at ${density} pixels per unit is drawn in ${width}x${height}, not scaled (${got})`);
    }
    await page.screen(1280, 720, 2);
    for (let i = 0; i < stills.length; i++) {
      const s = await page.matches(stills[i], i === CLIPS ? Object.values(MOVING) : [], `${work}/shots/dense${i}.png`);
      check(s.diff <= MAX_TILE, `slide ${i} is the same on a dense screen, worst tile ${s.diff.toFixed(0)} at ${s.where}`);
      await page.next();
    }
  } catch (e) { check(false, e.message); }
  check(!page.errors.length, 'no error in the page ' + [...new Set(page.errors)].slice(0, 5).join('\n  '));
  await page.close();
}

// ── too heavy for a page: a folder, on a server ─────────────────────────
{
  const heavy = work + '/heavy';
  fs.cpSync(deck, heavy, { recursive: true });
  fs.writeFileSync(heavy + '/ballast.bin', crypto.randomBytes(40e6));
  // an int variable times a float, which desktop GL takes
  fs.writeFileSync(heavy + '/refused.frag', 'void main() {\n  int n = 2;\n  fragColor = vec4(n*gl_FragCoord.x);\n}\n');
  fs.appendFileSync(heavy + '/deck.yaml', '\n  - frame:\n      - shader: refused.frag\n        at: [0.5, 0.5]\n');
  const r = run(heavy, ['--export_web'], work + '/out');
  check(r.status === 0, 'a heavy deck exports');
  const told = r.out.slice(r.out.indexOf('will not show'));
  check(told.includes('refused.frag') || told.includes('cannot check the shaders'), 'a shader a browser refuses is listed');

  const folder = `${work}/out/${name}_web`;
  const server = http.createServer((q, a) => {
    const file = path.join(folder, q.url === '/' ? 'index.html' : path.basename(q.url));
    if (!fs.existsSync(file)) return a.writeHead(q.url === '/favicon.ico' ? 204 : 404).end();
    a.writeHead(200, { 'content-type': file.endsWith('.html') ? 'text/html' : 'application/octet-stream' });
    fs.createReadStream(file).pipe(a);
  });
  await new Promise(ok => server.listen(0, '127.0.0.1', ok));
  const page = await Page.open(`http://127.0.0.1:${server.address().port}/`);
  try {
    check(await page.start(), 'the folder starts from a server');
    // but for the slide number, this deck has one slide more
    const w = await page.matches(stills[0], [[W * 0.9, H * 0.9, W, H]], work + '/shots/folder.png');
    check(w.diff <= MAX_TILE, `its first slide is right, worst tile ${w.diff.toFixed(0)} at ${w.where}`);
  } catch (e) { check(false, e.message); }
  await page.close();
  server.close();
  fs.rmSync(heavy, { recursive: true });
}

for (const f of fs.readdirSync(work)) if (f.startsWith('chrome-')) fs.rmSync(path.join(work, f), { recursive: true, force: true });
console.log(failures ? `${failures} check(s) failed, see ${work}/shots and ${work}/tmp` : 'web export tests passed');
process.exit(failures ? 1 : 0);
