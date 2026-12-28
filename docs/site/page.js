// SPDX-License-Identifier: GPL-3.0-or-later
const $ = (s, e = document) => e.querySelector(s), all = (s, e = document) => [...e.querySelectorAll(s)]
const still = matchMedia("(prefers-reduced-motion: reduce)").matches
if (still) for (const v of document.querySelectorAll("video")) { v.autoplay = false; v.pause(); v.controls = true }
const clamp = v => Math.min(1, Math.max(0, v)), choose = (list, n) => list.forEach((e, i) => e.classList.toggle("on", i === n))

// Things come into focus when they are reached
const seen = new IntersectionObserver(list => list.forEach(e => { if (e.isIntersecting) { e.target.classList.add("seen"); seen.unobserve(e.target) } }), { threshold: .12 })
all(".reveal").forEach(e => { e.style.transitionDelay = Math.min(3, [...e.parentElement.children].indexOf(e)) * 90 + "ms"; seen.observe(e) })

// The laptop closes while the page moves
const hero = $(".hero"), title = $(".title"), after = $(".after"), bar = $(".top"), draw = $(".hero canvas").getContext("2d")
const frames = [...Array(still ? 1 : 36)].map((_, i) => { const p = new Image(); p.onload = () => { if (i === shown || i === 0) paint(true) }; p.src = `pictures/hero/${String(i).padStart(2, "0")}.webp`; return p })
let shown = 0
function paint(again) {
  const t = still ? 0 : clamp(scrollY / (hero.offsetHeight - innerHeight)), n = Math.round(t * (frames.length - 1))
  title.style.opacity = 1 - clamp(t * 3); title.style.filter = t ? `blur(${clamp(t * 3) * 18}px)` : ""; title.style.visibility = t > .34 ? "hidden" : ""
  after.style.opacity = clamp((t - .5) * 4); after.style.filter = `blur(${(1 - clamp((t - .5) * 4)) * 14}px)`
  bar.classList.toggle("far", scrollY > innerHeight * .8)
  if (n === shown && !again) return
  shown = n; const p = frames[n]; if (p.complete && p.naturalWidth) draw.drawImage(p, 0, 0, 1440, 810)
}

const links = all(".top nav a"), parts = links.map(a => $(a.hash))
function place() { let n = -1; parts.forEach((p, i) => { if (p.getBoundingClientRect().top < innerHeight * .5) n = i }); choose(links, n) }
let waiting = false
addEventListener("scroll", () => { if (!waiting) { waiting = true; requestAnimationFrame(() => { waiting = false; paint(); place() }) } }, { passive: true })
addEventListener("resize", () => paint(true)); paint(true); place()

const dots = (box, count) => { box.innerHTML = "<i></i>".repeat(count); return [...box.children] }

// The row of facts
{ const row = $(".facts ul"), items = [...row.children], marks = dots($(".facts .dots"), items.length), [back, next] = all(".facts .arrow")
  const now = () => { if (row.scrollLeft + row.clientWidth > row.scrollWidth - 4) return items.length - 1; if (row.scrollLeft < 4) return 0; const m = row.scrollLeft + row.clientWidth / 2; return items.reduce((b, e, i) => Math.abs(e.offsetLeft + e.offsetWidth / 2 - m) < Math.abs(items[b].offsetLeft + items[b].offsetWidth / 2 - m) ? i : b, 0) }
  const go = d => row.scrollBy({ left: d * (items[1].offsetLeft - items[0].offsetLeft), behavior: still ? "auto" : "smooth" })
  back.onclick = () => go(-1); next.onclick = () => go(1); row.addEventListener("scroll", () => choose(marks, now()), { passive: true }); choose(marks, 0) }

// Four pictures, one after the other
{ const box = $(".sequence"), items = all("li", box), pictures = all(".stage img", box), pause = $(".pause", box); let n = 0, held = false, visible = false, left = 6000, last = 0, timer
  const show = i => { n = i; left = 6000; choose(items, n); choose(pictures, n); run() }
  const run = () => { clearTimeout(timer); box.classList.toggle("held", held || !visible); if (!still && !held && visible) { last = Date.now(); timer = setTimeout(() => show((n + 1) % items.length), left) } }
  const stop = () => { if (last && !held && visible) left = Math.max(300, left - (Date.now() - last)) }
  items.forEach((e, i) => $("button", e).onclick = () => show(i))
  pause.onclick = () => { stop(); held = !held; pause.classList.toggle("off", held); pause.ariaLabel = held ? "Play" : "Pause"; run() }
  new IntersectionObserver(([e]) => { stop(); visible = e.isIntersecting; run() }, { threshold: .3 }).observe(box) }

// The pages of My Mac
{ const box = $(".cinema"), items = all("li", box), marks = dots($(".dots", box), items.length), [back, next] = all(".arrow", box); let n = 0, x = 0
  const show = i => { n = (i + items.length) % items.length; items.forEach((e, k) => { let d = (k - n + items.length) % items.length; if (d > items.length / 2) d -= items.length; e.style.setProperty("--at", d); e.style.setProperty("--far", Math.min(1, Math.abs(d))) }); choose(items, n); choose(marks, n) }
  back.onclick = () => show(n - 1); next.onclick = () => show(n + 1)
  box.addEventListener("touchstart", e => x = e.touches[0].clientX, { passive: true }); box.addEventListener("touchend", e => { const d = e.changedTouches[0].clientX - x; if (Math.abs(d) > 40) show(n + (d < 0 ? 1 : -1)) }); show(0) }

// The laptop that shows what you choose
{ const picks = all(".picks button"), screens = all(".screens img"); picks.forEach((b, i) => b.onclick = () => { choose(screens, i); picks.forEach((p, k) => p.ariaPressed = k === i) }) }

// Dots that move like water
all(".wave canvas").forEach(c => {
  const g = c.getContext("2d"); let on = false
  const frame = time => {
    const s = Math.min(2, devicePixelRatio), w = c.clientWidth, h = c.clientHeight; if (c.width !== w * s || c.height !== h * s) { c.width = w * s; c.height = h * s }
    g.setTransform(s, 0, 0, s, 0, 0); g.clearRect(0, 0, w, h); const t = time / 2600
    for (let r = 0; r < 26; r++) { const near = r / 25, z = near * near, gap = 13 + 20 * z, count = Math.ceil(w / gap / 2) + 1
      for (let i = -count; i <= count; i++) { const u = i * gap / w, up = Math.sin(u * 5 + t + near * 3) * .5 + Math.sin(u * 9 - t * 1.3 + near * 5) * .3, y = h * (.24 + .72 * z) - up * h * (.07 + .11 * near), a = Math.min(1, (.25 + 1.1 * near) * (.4 + .75 * clamp(up + .55)) * (1.15 - Math.abs(u)))
        if (a > .03) { g.fillStyle = `rgba(${50 + 90 * clamp(up)},${120 + 80 * clamp(up)},255,${a})`; g.beginPath(); g.arc(w / 2 + i * gap, y, 1 + 2.4 * z, 0, 7); g.fill() } } }
    if (on && !still) requestAnimationFrame(frame) }
  new IntersectionObserver(([e]) => { const was = on; on = e.isIntersecting; if (on && !was) requestAnimationFrame(frame) }).observe(c) })
