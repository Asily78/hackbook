// SPDX-License-Identifier: GPL-3.0-or-later
// Takes the reports people send from Setup, for Cloudflare Workers. Needs a KV space called REPORTS and a secret called KEY.
// It keeps what was sent and the time, nothing about the sender, and forgets it after 90 days. Only who has the key can read.
const MOST = 3 << 20, DAYS = 90
const say = (code, text) => new Response(text + "\n", { status: code, headers: { "cache-control": "no-store" } })

async function same(a, b) {
  const [x, y] = await Promise.all([a, b].map(async t => new Uint8Array(await crypto.subtle.digest("SHA-256", new TextEncoder().encode(t)))))
  return x.reduce((d, v, i) => d | (v ^ y[i]), 0) === 0
}

export default {
  async fetch(request, env) {
    const path = new URL(request.url).pathname
    if (request.method === "POST" && path === "/") {
      if (Number(request.headers.get("content-length")) > MOST) return say(413, "too large")
      const body = await request.arrayBuffer()
      if (!body.byteLength || body.byteLength > MOST) return say(413, "too large or empty")
      const name = new Date().toISOString().slice(0, 19).replace(/:/g, ".") + " " + crypto.randomUUID().slice(0, 8)
      await env.REPORTS.put(name, body, { expirationTtl: DAYS * 86400 })
      return say(200, "thank you")
    }
    if (!env.KEY || !await same(request.headers.get("authorization") ?? "", "Bearer " + env.KEY)) return say(404, "nothing here")
    if (path === "/") return say(200, (await env.REPORTS.list()).keys.map(k => k.name).join("\n"))
    const name = decodeURIComponent(path.slice(1))
    if (request.method === "DELETE") { await env.REPORTS.delete(name); return say(200, "deleted") }
    const one = await env.REPORTS.get(name, "arrayBuffer")
    return one ? new Response(one, { headers: { "cache-control": "no-store" } }) : say(404, "nothing here")
  },
}
