// SPDX-License-Identifier: GPL-3.0-or-later
// The way of a report from Setup to report/worker.js and back, on this computer only. node report.mjs FOLDER
import { createServer } from "node:http"
import { execFileSync, execFile } from "node:child_process"
import { mkdirSync, rmSync, writeFileSync, readFileSync } from "node:fs"
import { inflateRawSync } from "node:zlib"
import { dirname, join } from "node:path"
import { fileURLToPath } from "node:url"
const here = dirname(fileURLToPath(import.meta.url)), w = process.argv[2]
const text = readFileSync(join(here, "../report/worker.js"), "utf8")
const worker = (await import("data:text/javascript," + encodeURIComponent(text))).default
let n = 0
const is = (what, a, b) => { if (JSON.stringify(a) !== JSON.stringify(b)) { console.log("FAIL", what, a); process.exit(1) } n++ }
const kept = new Map(), life = []
const env = { KEY: "secret", REPORTS: {
  put: async (k, v, o) => { kept.set(k, v); life.push(o.expirationTtl) }, get: async k => kept.get(k) ?? null,
  delete: async k => kept.delete(k), list: async () => ({ keys: [...kept.keys()].map(name => ({ name })) }) } }
const server = createServer(async (q, a) => {
  const parts = []
  for await (const c of q) parts.push(c)
  const r = await worker.fetch(new Request("http://localhost" + q.url, { method: q.method, headers: q.headers, body: q.method === "POST" ? Buffer.concat(parts) : undefined }), env)
  a.writeHead(r.status); a.end(Buffer.from(await r.arrayBuffer()))
}).listen(0, "127.0.0.1")
await new Promise(r => server.on("listening", r))
const at = `http://127.0.0.1:${server.address().port}/`
mkdirSync(w, { recursive: true })
const f = join(w, "report")
rmSync(f, { recursive: true, force: true }); mkdirSync(f)
writeFileSync(join(f, "Loader.txt"), "loader"); writeFileSync(join(f, "GooglebookOS.txt"), "line\n".repeat(200000))
execFileSync("sh", [join(here, "setup/build.sh"), "send", join(w, "send")])
const send = to => new Promise(r => execFile(join(w, "send"), [f, to], (e, o) => r(o.trim())))
is("sent", await send(at), "sent"); is("one is kept", kept.size, 1); is("for 90 days", life, [7776000])
const name = [...kept.keys()][0], one = at + encodeURIComponent(name), key = { authorization: "Bearer secret" }
is("nobody reads the list", (await fetch(at)).status, 404)
is("a wrong key", (await fetch(at, { headers: { authorization: "Bearer no" } })).status, 404)
is("nobody reads one", (await fetch(one)).status, 404)
is("nobody deletes", (await fetch(one, { method: "DELETE" })).status, 404)
is("the list", (await (await fetch(at, { headers: key })).text()).trim(), name)
const back = JSON.parse(inflateRawSync(Buffer.from(await (await fetch(one, { headers: key })).arrayBuffer())))
is("what came", [back.mac, back.hackbook, back.words, back.files["Loader.txt"], back.files["GooglebookOS.txt"].length], ["J815", "27.2", "No sound, write to (mail)", "loader", 1000000])
is("too large", (await fetch(at, { method: "POST", body: new Uint8Array((3 << 20) + 1) })).status, 413)
is("empty", (await fetch(at, { method: "POST" })).status, 413)
await fetch(one, { method: "DELETE", headers: key }); is("deleted", kept.size, 0)
const java = "/opt/homebrew/opt/openjdk/bin/", app = to => new Promise(r => execFile(java + "java", ["-cp", join(w, "app"), "io.github.asily78.mymac.Send", to], (e, o) => r(o.trim())))
execFileSync(java + "javac", ["-nowarn", "-d", join(w, "app"), join(here, "../mymac/src/Report.java"), join(here, "Send.java")], { stdio: "pipe" })
is("sent by My Mac", await app(at), "sent")
const other = JSON.parse(inflateRawSync(Buffer.from([...kept.values()][0])))
is("what came from it", [other.mac, other.words, other.files["State.txt"], other.files["Now.txt"] === "wlan0 (address)\n\u0001".repeat(5000)], ["MacBook Air", 'It froze "twice"\\\nö (mail)', "driver.gpu yes\n", true])
server.close(); server.closeAllConnections()
is("nobody there", await send(at), "The report was not sent. Check the internet connection and try again.")
is("nobody there for My Mac", await app(at), "not sent")
console.log(`PASS ${n} checks`)
process.exit(0)
