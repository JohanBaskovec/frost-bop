/* Frost Bop's service worker: keeps the game (the page and its 9 MB of
 * data) in this browser, so that it starts at once, and offline. Each
 * version of the game has its own cache (web/stage.mjs puts the version
 * in); a new version is fetched in the background and used from the next
 * start. The room server (/api/) is always the network's. */
"use strict";
const VERSION = "@FB_VERSION@";
const CACHE = "frostbop-" + VERSION;
const FILES = ["./", "frostbop-data.js", "manifest.webmanifest", "icons/icon-192.png", "icons/icon-512.png",
               "icons/apple-touch-icon.png"];

self.addEventListener("install", e => {
    e.waitUntil(caches.open(CACHE).then(c => c.addAll(FILES.map(f => new Request(f, { cache: "reload" }))))
                      .then(() => self.skipWaiting()));
});

self.addEventListener("activate", e => {
    e.waitUntil(caches.keys()
        .then(keys => Promise.all(keys.filter(k => k.startsWith("frostbop-") && k !== CACHE).map(k => caches.delete(k))))
        .then(() => self.clients.claim()));
});

self.addEventListener("fetch", e => {
    const req = e.request, url = new URL(req.url);
    if (req.method !== "GET" || url.origin !== location.origin || url.pathname.startsWith("/api/")) return;
    const key = req.mode === "navigate" ? "./" : req;   /* the page, whatever its ?query */
    e.respondWith(caches.open(CACHE).then(c => c.match(key, { ignoreSearch: req.mode === "navigate" }))
                        .then(hit => hit || fetch(req)));
});
