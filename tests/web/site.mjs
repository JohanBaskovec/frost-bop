/* What the web tests share: the built game (FB_WEB_BUILD, default
 * build-web/) staged as a site (web/stage.mjs), a local `wrangler dev` serving it with the
 * room server, and headless Chrome. */
import { existsSync, mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

import { stage } from "../../web/stage.mjs";
import { Browser } from "./browser.mjs";
import { ROOT, startServer } from "./wrangler.mjs";

/* { base, browser, version, site (its directory), stop() } */
export async function startSite() {
    const build = process.env.FB_WEB_BUILD ?? join(ROOT, "build-web");
    for (const f of ["frostbop.html", "frostbop-data.js"])
        if (!existsSync(join(build, f))) throw new Error(`${join(build, f)} is missing: build the web version first`);
    const site = mkdtempSync(join(tmpdir(), "fb-site-"));
    const version = stage(build, site);
    const server = await startServer({ assets: site });
    const browser = await Browser.launch();
    return {
        base: server.base,
        browser,
        version,
        site,
        async stop() {
            await browser.close();
            server.stop();
            rmSync(site, { recursive: true, force: true });
        },
    };
}
