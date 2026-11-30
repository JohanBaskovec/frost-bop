/* A local `wrangler dev` of the Worker (wrangler.jsonc) for the tests,
 * serving `assets` (a directory) as the site. FB_SERVER_URL=http://host:port
 * uses a server that's already running instead. */
import { spawn } from "node:child_process";
import { mkdtempSync, rmSync } from "node:fs";
import { createServer } from "node:net";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

export const ROOT = join(dirname(fileURLToPath(import.meta.url)), "..", "..");

function freePort() {
    return new Promise((resolve, reject) => {
        const s = createServer().listen(0, "127.0.0.1", () => {
            const { port } = s.address();
            s.close(() => resolve(port));
        });
        s.on("error", reject);
    });
}

/* { base: "http://127.0.0.1:port", stop() } once it answers. */
export async function startServer({ assets } = {}) {
    if (process.env.FB_SERVER_URL) return { base: process.env.FB_SERVER_URL.replace(/\/$/, ""), stop() {} };
    const port = await freePort(), inspector = await freePort();   /* (each its own, so that test files can run side by side) */
    const state = mkdtempSync(join(tmpdir(), "fb-wrangler-"));
    assets ??= state;   /* (an empty site will do for the room server's tests) */
    const proc = spawn("npx", ["--yes", "wrangler@4", "dev", "--ip", "127.0.0.1", "--port", String(port),
                               "--inspector-port", String(inspector), "--assets", assets,
                               "--show-interactive-dev-session=false", "--persist-to", join(state, ".state")],
                       { cwd: ROOT, stdio: ["ignore", "pipe", "pipe"], detached: true });
    let output = "";
    proc.stdout.on("data", d => (output += d));
    proc.stderr.on("data", d => (output += d));
    const base = `http://127.0.0.1:${port}`;
    const stop = () => {
        if (proc.exitCode === null) process.kill(-proc.pid, "SIGTERM");   /* npx and everything it started */
        rmSync(state, { recursive: true, force: true });
    };
    const deadline = Date.now() + 120_000;
    for (;;) {
        if (proc.exitCode !== null) throw new Error(`wrangler dev exited:\n${output}`);
        try {
            await fetch(`${base}/api/salle`);
            return { base, stop };
        } catch {
            if (Date.now() > deadline) {
                stop();
                throw new Error(`wrangler dev didn't start:\n${output}`);
            }
            await new Promise(r => setTimeout(r, 250));
        }
    }
}
