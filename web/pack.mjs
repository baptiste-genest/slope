// Packs a deck in one page, or in a folder when it is too heavy for one.
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import { fileURLToPath } from 'node:url';

const [projectArg, title, latex, poster, build, program, out] = process.argv.slice(2);
const here = path.dirname(fileURLToPath(import.meta.url)), project = path.resolve(projectArg);
const ONE_PAGE = 50e6, PART = 45e6;

const pack = [];
const add = (at, src) => pack.push({ at, src, size: fs.statSync(src).size });
const addFolder = (at, dir, skip = () => false) => {
  for (const name of fs.readdirSync(dir)) {
    const src = path.join(dir, name);
    if (skip(src, name) || !fs.existsSync(src)) continue;
    if (fs.statSync(src).isDirectory()) addFolder(at + '/' + name, src, skip);
    else add(at + '/' + name, src);
  }
};

// the whole project, but hidden files, videos no browser plays, builds and what was exported before
const left = [path.dirname(build), out + '.html', out + '_web', path.join(project, title + '.pdf'),
              path.join(project, title + '.mp4')].map(f => path.resolve(f));
addFolder('/deck', project, (src, name) =>
  name[0] === '.' || name === 'imgui.ini' || /\.(mkv|avi)$/i.test(name) || left.includes(src));
const listed = pack.map(({ src, size }) => [size, path.relative(project, src)]).sort((a, b) => b[0] - a[0]);
addFolder('/slope/slope_cache', latex);
addFolder('/slope/shaders', path.join(here, '../src/shaders'));
addFolder('/slope/queries', build + '/slope_queries');
add('wasm', program + '.wasm');
add('js', program + '.js');

// [length of the index] [index] [files], gzipped
let end = 0;
const index = Buffer.from(JSON.stringify({
  files: pack.map(({ at, size }) => [at, end, end += size]),
}));
const head = Buffer.alloc(4);
head.writeUInt32LE(index.length);
const gz = await new Promise((ok, no) => {
  const z = zlib.createGzip({ level: 6 }), chunks = [];
  z.on('data', c => chunks.push(c)).on('end', () => ok(Buffer.concat(chunks))).on('error', no);
  (async () => {
    z.write(head);
    z.write(index);
    for (const { src } of pack)
      if (!z.write(fs.readFileSync(src))) await new Promise(r => z.once('drain', r));
    z.end();
  })().catch(no);
});

const escape = s => s.replace(/[&<>"]/g, c => `&#${c.charCodeAt(0)};`);
const image = `data:image/${path.extname(poster).slice(1).replace('jpg', 'jpeg')};base64,` + fs.readFileSync(poster, 'base64');
const page = (parts, data) => fs.readFileSync(here + '/shell.html', 'utf8')
  .replaceAll('@TITLE@', () => escape(title)).replace('@POSTER@', () => image)
  .replace('@PARTS@', () => JSON.stringify(parts)).replace('@PACK@', () => data);

const mb = n => n >= 1e6 ? (n / 1e6).toFixed(n < 1e7 ? 1 : 0) + ' MB' : Math.ceil(n / 1e3) + ' KB';
let target, weight;
if (gz.length * 4 / 3 <= ONE_PAGE) {
  target = out + '.html';
  fs.writeFileSync(target, page([], gz.toString('base64')));
  weight = fs.statSync(target).size;
} else {
  target = out + '_web/index.html';
  const dir = path.dirname(target);
  fs.mkdirSync(dir, { recursive: true });
  for (const f of fs.readdirSync(dir)) if (/^deck\.\d+\.bin$/.test(f)) fs.unlinkSync(path.join(dir, f));
  const parts = [];
  for (let i = 0; i < gz.length; i += PART) {
    const chunk = gz.subarray(i, i + PART);
    parts.push([`deck.${parts.length}.bin`, chunk.length]);
    fs.writeFileSync(path.join(dir, parts.at(-1)[0]), chunk);
  }
  fs.writeFileSync(target, page(parts, ''));
  weight = gz.length;
}

// what is about to become public
console.log(`\nThe page holds all ${listed.length} files of ${project}`);
for (const [size, f] of listed.slice(0, 8)) console.log('  ' + mb(size).padStart(8) + '  ' + f);
if (listed.length > 8) console.log(`            and ${listed.length - 8} smaller ones`);
const src = target.endsWith('/index.html') ? path.basename(path.dirname(target)) + '/' : path.basename(target);
console.log(`\n${target}  (${mb(weight)})`);
if (src.endsWith('/')) console.log('Too heavy for a single file, so it is a folder. It has to be on a web server to open.');
console.log(`\nTo place it in a page:\n  <iframe src="${src}" allowfullscreen style="width:100%; aspect-ratio:16/9; border:0"></iframe>\n`);
