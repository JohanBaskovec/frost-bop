/* Headless Chrome for the web tests, over the DevTools protocol with Node's
 * own WebSocket (no packages): launch it, open pages, evaluate JavaScript,
 * click and type into the game's canvas, take screenshots.
 * CHROME=path picks the browser (default: google-chrome, chromium...). */
import { spawn, execFileSync } from "node:child_process";
import { mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

function findChrome() {
    if (process.env.CHROME) return process.env.CHROME;
    for (const name of ["google-chrome", "google-chrome-stable", "chromium", "chromium-browser", "chrome"]) {
        try {
            return execFileSync("which", [name], { encoding: "utf8" }).trim();
        } catch {
            /* next */
        }
    }
    throw new Error("no Chrome found (set CHROME=path)");
}

const sleep = ms => new Promise(r => setTimeout(r, ms));

export class Browser {
    static async launch() {
        const profile = mkdtempSync(join(tmpdir(), "fb-chrome-"));
        const proc = spawn(findChrome(), [
            "--headless=new", "--no-sandbox", "--no-first-run", "--no-default-browser-check", "--mute-audio",
            "--autoplay-policy=no-user-gesture-required", "--disable-background-timer-throttling",
            "--disable-renderer-backgrounding", "--disable-backgrounding-occluded-windows",
            "--enable-unsafe-swiftshader", "--remote-debugging-port=0", `--user-data-dir=${profile}`, "about:blank",
        ], { stdio: ["ignore", "ignore", "pipe"] });
        const wsUrl = await new Promise((resolve, reject) => {
            let err = "";
            proc.stderr.on("data", d => {
                err += d;
                const m = err.match(/DevTools listening on (ws:\/\/\S+)/);
                if (m) resolve(m[1]);
            });
            proc.on("exit", code => reject(new Error(`Chrome exited (${code}):\n${err}`)));
        });
        const b = new Browser(proc, profile, new URL(wsUrl));
        await b.connect(wsUrl);
        return b;
    }

    constructor(proc, profile, url) {
        this.proc = proc;
        this.profile = profile;
        this.http = `http://${url.host}`;
    }

    connect(wsUrl) {
        this.ws = new WebSocket(wsUrl);
        this.nextId = 1;
        this.pending = new Map();
        this.listeners = [];
        this.ws.addEventListener("message", e => {
            const msg = JSON.parse(e.data);
            if (msg.id && this.pending.has(msg.id)) {
                const { resolve, reject } = this.pending.get(msg.id);
                this.pending.delete(msg.id);
                if (msg.error) reject(new Error(msg.error.message));
                else resolve(msg.result);
            } else if (msg.method) {
                for (const l of this.listeners) l(msg);
            }
        });
        return new Promise((resolve, reject) => {
            this.ws.addEventListener("open", resolve);
            this.ws.addEventListener("error", reject);
        });
    }

    send(method, params = {}, sessionId) {
        const id = this.nextId++;
        this.ws.send(JSON.stringify({ id, method, params, sessionId }));
        return new Promise((resolve, reject) => this.pending.set(id, { resolve, reject }));
    }

    /* A page at `url`; { mobile: { width, height } } makes it a phone's touch screen of that size;
     * { script } is JavaScript run in it before the page's own. */
    async newPage(url, { mobile, script } = {}) {
        const { targetId } = await this.send("Target.createTarget", { url: "about:blank" });
        const { sessionId } = await this.send("Target.attachToTarget", { targetId, flatten: true });
        const page = new Page(this, sessionId, targetId);
        await page.init(mobile);
        if (script) await page.send("Page.addScriptToEvaluateOnNewDocument", { source: script });
        await page.goto(url);
        return page;
    }

    async close() {
        try {
            await this.send("Browser.close");
        } catch {
            /* gone */
        }
        await Promise.race([new Promise(r => this.proc.once("exit", r)), sleep(3000)]);
        if (this.proc.exitCode === null) this.proc.kill("SIGKILL");
        rmSync(this.profile, { recursive: true, force: true });
    }
}

export class Page {
    constructor(browser, sessionId, targetId) {
        this.b = browser;
        this.session = sessionId;
        this.target = targetId;
        this.console = [];
        this.loads = 0;   /* pages loaded in it (navigations of its main frame) */
        browser.listeners.push(msg => {
            if (msg.sessionId !== sessionId) return;
            if (msg.method === "Page.frameNavigated" && !msg.params.frame.parentId) this.loads++;
            if (msg.method === "Runtime.consoleAPICalled")
                this.console.push(msg.params.args.map(a => a.value ?? a.description ?? "").join(" "));
            if (msg.method === "Runtime.exceptionThrown")
                this.console.push("exception: " + (msg.params.exceptionDetails.exception?.description ?? msg.params.exceptionDetails.text));
        });
    }
    send(method, params) { return this.b.send(method, params, this.session); }

    async init(mobile) {
        await this.send("Runtime.enable");
        await this.send("Page.enable");
        if (mobile) {
            await this.send("Emulation.setDeviceMetricsOverride", { width: mobile.width, height: mobile.height, deviceScaleFactor: 2, mobile: true,
                screenOrientation: mobile.width > mobile.height ? { type: "landscapePrimary", angle: 90 } : { type: "portraitPrimary", angle: 0 } });
            await this.send("Emulation.setTouchEmulationEnabled", { enabled: true, maxTouchPoints: 5 });
        } else {
            await this.send("Emulation.setDeviceMetricsOverride", { width: 900, height: 760, deviceScaleFactor: 1, mobile: false });
        }
        await this.send("Browser.grantPermissions", { permissions: ["clipboardReadWrite", "clipboardSanitizedWrite"] }).catch(() => {});
    }

    async goto(url) {
        await this.send("Page.navigate", { url });
        await this.waitFor("document.readyState === 'complete'", 20_000);
    }

    async eval(expression) {
        const r = await this.send("Runtime.evaluate", { expression, awaitPromise: true, returnByValue: true });
        if (r.exceptionDetails) throw new Error(`${expression}: ${r.exceptionDetails.exception?.description ?? r.exceptionDetails.text}`);
        return r.result.value;
    }

    async waitFor(expression, ms = 10_000, what = expression) {
        const deadline = Date.now() + ms;
        for (;;) {
            try {   /* (an evaluation as the page changes can go unanswered: given up after a while, and asked again) */
                if (await Promise.race([this.eval(expression), sleep(5000).then(() => false)])) return;
            } catch {
                /* not yet */
            }
            if (Date.now() > deadline) throw new Error(`timed out waiting for ${what}\nconsole:\n${this.console.slice(-20).join("\n")}`);
            await sleep(50);
        }
    }

    /* A click at game pixel (x, y) on the 640x480 canvas. */
    async click(x, y) {
        const r = await this.eval(`(() => { const b = document.getElementById("canvas").getBoundingClientRect();
                                            return [b.left, b.top, b.width / 640, b.height / 480]; })()`);
        const px = r[0] + x * r[2], py = r[1] + y * r[3];
        await this.send("Input.dispatchMouseEvent", { type: "mouseMoved", x: px, y: py });
        await sleep(100);
        await this.send("Input.dispatchMouseEvent", { type: "mousePressed", x: px, y: py, button: "left", clickCount: 1 });
        await sleep(100);
        await this.send("Input.dispatchMouseEvent", { type: "mouseReleased", x: px, y: py, button: "left", clickCount: 1 });
        await sleep(150);
    }

    /* Keys by DOM key name ("ArrowLeft", " ", "Enter", "a"...). */
    async key(key, type = "press") {
        const codes = { ArrowLeft: 37, ArrowUp: 38, ArrowRight: 39, ArrowDown: 40, Enter: 13, Escape: 27, Backspace: 8, " ": 32 };
        const code = key.length === 1 && key !== " " ? `Key${key.toUpperCase()}` : key === " " ? "Space" : key;
        const vk = codes[key] ?? key.toUpperCase().charCodeAt(0);
        const base = { key, code, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk };
        if (type !== "up")
            await this.send("Input.dispatchKeyEvent", { type: "keyDown", ...base, text: key.length === 1 ? key : key === "Enter" ? "\r" : undefined });
        if (type === "press") await sleep(60);
        if (type !== "down") await this.send("Input.dispatchKeyEvent", { type: "keyUp", ...base });
        if (type === "press") await sleep(60);
    }

    async type(text) { for (const ch of text) await this.key(ch); }

    /* Text as a phone's keyboard gives it, into the focused field (input events, no keys). */
    insertText(text) { return this.send("Input.insertText", { text }); }

    /* Loads the page again, and waits until the new one has loaded (not the old one). */
    async reload() {
        await this.eval("window.fbOldPage = true");
        await this.send("Page.reload", {});
        await this.waitFor("!window.fbOldPage && document.readyState === 'complete'", 20_000, "the page to load again");
    }

    /* No network (true) or back (false). */
    async offline(on) {
        await this.send("Network.enable", {});
        await this.send("Network.emulateNetworkConditions", { offline: on, latency: 0, downloadThroughput: -1, uploadThroughput: -1 });
    }

    /* The page hidden (as when the phone goes to another app) or shown again, as its JavaScript sees it.
     * (Headless Chrome's own visibility can't be relied on: only its newest tab counts as shown.) */
    setHidden(on) {
        return this.eval(`Object.defineProperty(document, "hidden", { configurable: true, get: () => ${on} });
                          Object.defineProperty(document, "visibilityState", { configurable: true, get: () => "${on ? "hidden" : "visible"}" });
                          document.dispatchEvent(new Event("visibilitychange"));`);
    }

    /* An element's box (page pixels): { left, top, right, bottom, width, height }, or null if it isn't shown. */
    rect(selector) {
        return this.eval(`(() => { const e = document.querySelector(${JSON.stringify(selector)});
            if (!e || !e.getClientRects().length) return null;
            const r = e.getBoundingClientRect();
            return { left: r.left, top: r.top, right: r.right, bottom: r.bottom, width: r.width, height: r.height }; })()`);
    }

    /* Touch: fingers [{ x, y, id }] in page pixels; type "touchStart", "touchMove" or "touchEnd". */
    touch(type, points) {
        return this.send("Input.dispatchTouchEvent", { type, touchPoints: type === "touchEnd" ? [] : points.map(p => ({ id: 0, ...p })) });
    }

    async tap(x, y) {
        await this.touch("touchStart", [{ x, y }]);
        await sleep(120);
        await this.touch("touchEnd", []);
        await sleep(150);
    }

    /* A tap at game pixel (x, y) on the 640x480 canvas. */
    async tapGame(x, y) {
        const r = await this.rect("#canvas");
        await this.tap(r.left + x * r.width / 640, r.top + y * r.height / 480);
    }

    /* Lines the page logged matching `re` (a RegExp): their matches. */
    logged(re) { return this.console.map(line => line.match(re)).filter(Boolean); }

    async waitForLog(re, ms = 10_000) {
        const deadline = Date.now() + ms;
        for (;;) {
            const found = this.logged(re)[0];
            if (found) return found;
            if (Date.now() > deadline) throw new Error(`timed out waiting for a log line like ${re}\nconsole:\n${this.console.slice(-20).join("\n")}`);
            await sleep(50);
        }
    }

    async close() { await this.b.send("Target.closeTarget", { targetId: this.target }); }

    async screenshot(path) {
        const { data } = await this.send("Page.captureScreenshot", { format: "png" });
        const { writeFileSync } = await import("node:fs");
        writeFileSync(path, Buffer.from(data, "base64"));
    }
}

export { sleep };
