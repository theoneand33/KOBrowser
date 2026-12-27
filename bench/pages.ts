// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Generated pages, identical on every run. Each stands for a kind of site
// people open on an e-reader and stresses a different part of the engine.
import { deflateSync } from "node:zlib";

// A small fixed generator: Math.random() would change the pages every run.
function random(seed: number) {
  return () => {
    seed = (seed * 1103515245 + 12345) & 0x7fffffff;
    return seed / 0x7fffffff;
  };
}

const words = ("the of and a to in is was for as on with by he that at from his it an were are which " +
  "this also be had or has first their one its new after but who not they have her she two been other " +
  "when there all during into school time may years more most only over city some world would where " +
  "later up such used many can state about national out known university united then made between " +
  "history government population water language century library reading island mountain railway").split(" ");

function prose(next: () => number, count: number, links = 0) {
  const out: string[] = [];
  for (let i = 0; i < count; i++) {
    let word = words[Math.floor(next() * words.length)];
    if (i % 14 === 0) word = word[0].toUpperCase() + word.slice(1);
    if (next() < links) word = `<a href="#s${i}">${word} ${words[i % words.length]}</a>`;
    out.push(i % 14 === 13 ? word + "." : word);
  }
  return out.join(" ");
}

function png(width: number, height: number, seed: number) {
  const next = random(seed);
  const raw = Buffer.alloc((width * 3 + 1) * height);
  const base = [next() * 200, next() * 200, next() * 200];
  for (let y = 0; y < height; y++) {
    for (let x = 0; x < width; x++) {
      const at = y * (width * 3 + 1) + 1 + x * 3;
      const texture = (Math.sin(x / 9 + seed) + Math.cos(y / 7)) * 20 + next() * 8;
      for (let c = 0; c < 3; c++) raw[at + c] = base[c] + texture + (y / height) * 40;
    }
  }
  const chunk = (type: string, data: Buffer) => {
    const body = Buffer.concat([Buffer.from(type), data]);
    const out = Buffer.alloc(body.length + 8);
    out.writeUInt32BE(data.length, 0);
    body.copy(out, 4);
    out.writeUInt32BE(Bun.hash.crc32(body), body.length + 4);
    return out;
  };
  const header = Buffer.alloc(13);
  header.writeUInt32BE(width, 0);
  header.writeUInt32BE(height, 4);
  header.set([8, 2, 0, 0, 0], 8);
  return Buffer.concat([Buffer.from("\x89PNG\r\n\x1a\n", "latin1"), chunk("IHDR", header),
    chunk("IDAT", deflateSync(raw)), chunk("IEND", Buffer.alloc(0))]);
}

const page = (title: string, style: string, body: string) => `<!doctype html><html lang="en">
<meta charset="utf-8"><meta name="viewport" content="width=device-width"><title>${title}</title>
<style>${style}</style><body>${body}</html>`;

function article() {
  const next = random(1);
  let body = "<header><nav>" + prose(next, 30, 0.5) + "</nav></header><main><h1>Library</h1>" +
    "<table class=info>" + Array.from({ length: 24 }, () =>
      `<tr><th>${prose(next, 2)}<td>${prose(next, 8, 0.2)}`).join("") + "</table>";
  for (let s = 0; s < 24; s++) {
    body += `<h2 id=s${s}>${prose(next, 4)}</h2>`;
    for (let p = 0; p < 7; p++) body += `<p>${prose(next, 90, 0.08)}<sup><a href=#r>[${s * 7 + p}]</a></sup></p>`;
  }
  body += "<ol class=refs>" + Array.from({ length: 300 }, () => `<li>${prose(next, 16, 0.2)}</li>`).join("") + "</ol></main>";
  return page("Article", `body{font:16px/1.5 sans-serif;margin:0 12px}h1,h2{font-family:serif;
    border-bottom:1px solid #aaa}a{color:#36c;text-decoration:none}.info{float:right;width:45%;
    border:1px solid #aaa;font-size:13px;border-collapse:collapse}.info td,.info th{border:1px solid #ddd;padding:3px}
    .refs{font-size:13px;column-width:260px}sup{line-height:0}`, body);
}

function news() {
  const next = random(2);
  const card = (i: number) => `<article class="card c${i % 5}"><a href="#${i}"><img src="/img/${i}.png" alt=""
    width=300 height=200><h3>${prose(next, 9)}</h3></a><p>${prose(next, 28)}</p>
    <footer><span>${i + 1} min</span><span class=tag>${prose(next, 1)}</span></footer></article>`;
  return page("News", `body{margin:0;font:15px/1.4 sans-serif;background:#f4f4f4}
    header{position:sticky;top:0;background:#fff;box-shadow:0 1px 4px #0004;padding:12px;z-index:2}
    .grid{display:grid;grid-template-columns:1fr 1fr;gap:12px;padding:12px}
    .card{background:#fff;border-radius:8px;overflow:hidden;box-shadow:0 1px 3px #0003}
    .card img{width:100%;height:auto;display:block;object-fit:cover}.c0{grid-column:1/3}
    h3,p,footer{margin:8px 12px}footer{display:flex;justify-content:space-between;color:#666}
    .tag{background:linear-gradient(#eee,#ddd);border-radius:9px;padding:0 8px}`,
    `<header><b>Daily</b> ${prose(next, 6, 0.9)}</header><div class=grid>${
      Array.from({ length: 60 }, (_, i) => card(i)).join("")}</div>`);
}

function forum() {
  const next = random(3);
  let count = 0;
  const comment = (depth: number): string => {
    if (count++ > 700) return "";
    const replies = depth < 7 ? Math.floor(next() * 4) : 0;
    return `<div class=c><div class=by><a href=#>${prose(next, 1)}</a> ${count} points</div>
      <div class=t>${prose(next, 20 + Math.floor(next() * 40), 0.02)}</div>${
      Array.from({ length: replies }, () => comment(depth + 1)).join("")}</div>`;
  };
  let body = "";
  while (count < 700) body += comment(0);
  return page("Forum", `body{font:14px/1.4 sans-serif;margin:8px}.c{border-left:2px solid #ccc;
    margin:8px 0 0 4px;padding-left:10px}.by{color:#777;font-size:12px}.c>.c:nth-child(odd){background:#fafafa}`, body);
}

// Script-heavy: builds, diffs and re-renders a list the way UI frameworks do.
function app() {
  return page("App", `body{font:15px sans-serif;margin:8px}.row{display:flex;border-bottom:1px solid #ddd;
    padding:6px}.row b{flex:1}.on{background:#eee}`, `<div id=root></div><script>
  const data = JSON.stringify(Array.from({length:3000}, (_, i) => ({id:i, name:"item " + (i * 7919 % 3000),
    tags:["t" + i % 7, "u" + i % 11], when:"2026-0" + (1 + i % 9) + "-1" + i % 10, score:i * 31 % 997})));
  const h = (tag, props, ...kids) => ({tag, props:props || {}, kids:kids.flat()});
  const make = v => {
    if (typeof v === "string") return document.createTextNode(v);
    const e = document.createElement(v.tag);
    for (const k in v.props) e.setAttribute(k, v.props[k]);
    for (const k of v.kids) e.append(make(k));
    return e;
  };
  const patch = (parent, node, a, b) => {
    if (!a) { parent.append(make(b)); return; }
    if (!b) { node.remove(); return; }
    if (typeof a === "string" || typeof b === "string") { if (a !== b) node.replaceWith(make(b)); return; }
    if (a.tag !== b.tag) { node.replaceWith(make(b)); return; }
    for (const k in {...a.props, ...b.props}) if (a.props[k] !== b.props[k]) node.setAttribute(k, b.props[k] ?? "");
    const kids = [...node.childNodes];
    for (let i = 0; i < Math.max(a.kids.length, b.kids.length); i++) patch(node, kids[i], a.kids[i], b.kids[i]);
  };
  class Store {
    constructor(items) { this.items = items; this.cache = new Map(); }
    query(text, key) {
      const re = new RegExp("(^|\\\\s)" + text, "i");
      return this.items.filter(i => re.test(i.name) && /^(\\d{4})-(\\d\\d)-(\\d\\d)$/.test(i.when))
        .map(i => ({...i, label:i.name.replace(/item/g, "Item").trim(), rank:this.rank(i)}))
        .sort((x, y) => x[key] < y[key] ? -1 : x[key] > y[key] ? 1 : x.id - y.id);
    }
    rank(i) {
      const k = i.tags.join("/");
      if (!this.cache.has(k)) this.cache.set(k, [...k].reduce((s, c) => (s * 33 + c.charCodeAt(0)) >>> 0, 5381));
      return this.cache.get(k) % 100 + i.score;
    }
  }
  const store = new Store(JSON.parse(data));
  const view = (rows, active) => h("div", {class:"list"}, h("h1", null, rows.length + " rows"),
    rows.slice(0, 200).map((r, i) => h("div", {class:"row" + (i === active ? " on" : ""), "data-id":String(r.id)},
      h("b", null, r.label), h("span", null, r.when), h("i", null, String(r.rank)))));
  let old = null;
  const root = document.getElementById("root");
  for (let step = 0; step < 24; step++) {
    const next = view(store.query(step % 3 ? "item " + step % 10 : "item", step % 2 ? "rank" : "name"), step);
    patch(root, root.firstChild, old, next);
    old = next;
    root.offsetHeight;
  }
  </script>`);
}

// A single-page application: a large bundle whose modules mostly run once,
// then a component tree that keeps updating. The first half shows what
// compiling costs, the second what compiled code gains.
function spa() {
  // Module zero is the shared dependency of every model.
  const modules = Array.from({ length: 1500 }, (_, i) => `(m, req) => {
    const base = ${i ? "req(0)" : "{size: 1}"};
    class Model${i} {
      constructor(o) { this.id = o.id; this.kind = "k${i % 13}"; this.size = (base.size || 1) + ${i % 5}; }
      describe(p) { return p ? this.kind + ":" + this.id + (p.suffix || "") : null; }
      merge(o) { const r = {...this, ...o}; for (const k in r) if (r[k] === undefined) delete r[k]; return r; }
    }
    const parse = (t, sep = "${i % 2 ? "," : ";"}") => t.split(sep).map(p => p.trim()).filter(Boolean)
      .reduce((a, p) => { const [k, v] = p.split("="); a[k] = v === undefined ? true : v; return a; }, {});
    function unused(a, b) { switch (a) { case ${i}: return b + 1; case "x": return [a, b]; default: return {a, b}; } }
    const one = new Model${i}({id: ${i}});
    m.exports = {Model: Model${i}, parse, unused, size: one.size % 9, text: one.describe(parse("suffix=a, on"))};
  }`).join(",\n");
  return page("SPA", `body{font:15px sans-serif;margin:8px}.row{display:flex;padding:4px}.row b{flex:1}.on{background:#eee}`,
    `<div id=root></div><script>
  const modules = [${modules}], loaded = [];
  const req = i => { if (!loaded[i]) { loaded[i] = {exports:{}}; modules[i](loaded[i], req); } return loaded[i].exports; };
  for (let i = 0; i < modules.length; i++) req(i);
  const h = (type, props, ...kids) => ({type, props:props || {}, kids:kids.flat(), node:null, out:null});
  const same = (a, b) => { for (const k in b) if (a[k] !== b[k]) return false; return true; };
  const update = (parent, old, next) => {
    if (typeof next !== "object") {
      if (typeof old !== "object") { if (old !== next) parent.textContent = next; }
      else parent.textContent = next;
      return next;
    }
    if (typeof next.type === "function") {
      if (old && old.type === next.type && same(old.props, next.props)) return old;
      next.out = update(parent, old && old.type === next.type ? old.out : null, next.type(next.props));
      return next;
    }
    next.node = old ? old.node : parent.appendChild(document.createElement(next.type));
    for (const k in next.props) if (!old || old.props[k] !== next.props[k]) next.node.setAttribute(k, next.props[k]);
    for (let i = 0; i < next.kids.length; i++) next.kids[i] = update(next.node, old ? old.kids[i] : null, next.kids[i]);
    return next;
  };
  const reduce = (state, action) => action.type === "vote"
    ? {...state, items:state.items.map(i => i.id === action.id ? {...i, score:i.score + 1} : i)}
    : {...state, active:action.id};
  const Row = p => h("div", {class:"row" + (p.on ? " on" : "")}, h("b", null, p.name), h("i", null, "" + p.score));
  const App = s => h("div", null, s.items.map(i => h(Row, {name:i.name, score:i.score, on:i.id === s.active})));
  let state = {active:0, items:Array.from({length:300}, (_, id) => ({id, name:"item " + id, score:id * 31 % 97}))};
  let tree = null;
  const root = document.getElementById("root");
  for (let step = 0; step < 400; step++) {
    state = reduce(state, {type:step % 3 ? "vote" : "select", id:step * 7 % 300});
    tree = update(root, tree, App(state));
    if (step % 20 === 0) root.offsetHeight;
  }
  </script>`);
}

const row = (i: number) => {
  const next = random(i + 9);
  const url = `https://example.org/wiki/${prose(next, 6).replaceAll(" ", "_")}?id=${i}`;
  return `<li><a class="go" href="${url}"><span class="t">${prose(next, 7)}</span><span class="u">${url}</span></a>` +
    `<span class="when">${String(i % 24).padStart(2, "0")}:30</span></li>\n`;
};

// The browser's own history page at its 500-entry limit, with the style
// sheet that ships in kindle_browser_data.cc.
async function history(project: string) {
  const source = await Bun.file(project + "/build/kindle-shell/content/shell/browser/kindle_browser_data.cc").text();
  const style = /kStyle\[\] = R"\(([\s\S]*?)\)"/.exec(source)![1];
  let body = `<title>History</title>\n<h1>History</h1>\n`;
  const perList = Number(/kRowsPerList = (\d+)/.exec(source)?.[1] ?? 500);  // one list per day in older versions
  for (let i = 0; i < 500;) {
    if (i % 40 === 0) body += `<div class="day">Day ${i / 40}</div>\n`;
    const count = Math.min(perList, 40 - i % 40, 500 - i);
    body += `<ul style="contain-intrinsic-height: auto ${count * 67}px">\n`;
    for (const end = i + count; i < end; i++) body += row(i);
    body += "</ul>\n";
  }
  return style + body;
}

export const names = ["article", "news", "forum", "app", "spa", "history"] as const;
export type PageName = typeof names[number];

export async function servePages() {
  const html: Record<string, string> = {
    article: article(), news: news(), forum: forum(), app: app(), spa: spa(),
  };
  const images = new Map<string, Buffer>();
  for (let i = 0; i < 60; i++) images.set(`/img/${i}.png`, png(600, 400, i + 1));
  return Bun.serve({
    port: 0, hostname: "127.0.0.1",
    async fetch(request) {
      const { pathname: path, searchParams } = new URL(request.url);
      const image = images.get(path);
      if (image) return new Response(image, { headers: { "content-type": "image/png", "cache-control": "max-age=3600" } });
      const text = path === "/history" ? await history(searchParams.get("source") ?? import.meta.dir + "/..") : html[path.slice(1)];
      return text ? new Response(text, { headers: { "content-type": "text/html" } })
        : new Response("", { status: 404 });
    },
  });
}
