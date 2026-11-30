/* What the web tests share: the built game (FB_WEB_BUILD, default
 * build-web/) staged as a site, a local `wrangler dev` serving it with the
 * room server, and headless Chrome. */
import { copyFileSync, existsSync, mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

import { Browser } from "./browser.mjs";
import { ROOT, startServer } from "./wrangler.mjs";

/* { base, browser, stop() } */
export async function startSite() {
    const build = process.env.FB_WEB_BUILD ?? join(ROOT, "build-web");
    for (const f of ["frostbop.html", "frostbop-data.js"])
        if (!existsSync(join(build, f))) throw new Error(`${join(build, f)} is missing: build the web version first`);
    const site = mkdtempSync(join(tmpdir(), "fb-site-"));
    copyFileSync(join(build, "frostbop.html"), join(site, "index.html"));
    copyFileSync(join(build, "frostbop-data.js"), join(site, "frostbop-data.js"));
    const server = await startServer({ assets: site });
    const browser = await Browser.launch();
    return {
        base: server.base,
        browser,
        async stop() {
            await browser.close();
            server.stop();
            rmSync(site, { recursive: true, force: true });
        },
    };
}
