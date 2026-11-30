/* Puts the web build's files together as the site to serve:
 *   node web/stage.mjs [BUILD [SITE]]      (default build-web and build-web/site)
 * index.html (the page, frostbop.html), frostbop-data.js, the service worker,
 * the app manifest and icons. The game's version, a hash of the page and its
 * data, goes into the page (so that only the same versions play together
 * online) and the service worker (whose cache it names). */
import { createHash } from "node:crypto";
import { cpSync, mkdirSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const WEB = dirname(fileURLToPath(import.meta.url));

/* The version it staged. */
export function stage(build, site) {
    const page = readFileSync(join(build, "frostbop.html")), data = readFileSync(join(build, "frostbop-data.js"));
    const version = createHash("sha256").update(page).update(data).digest("hex").slice(0, 12);
    const versioned = file => readFileSync(file, "utf8").replaceAll("@FB_VERSION@", version);
    rmSync(site, { recursive: true, force: true });
    mkdirSync(site, { recursive: true });
    writeFileSync(join(site, "index.html"), versioned(join(build, "frostbop.html")));
    writeFileSync(join(site, "frostbop-data.js"), data);
    writeFileSync(join(site, "sw.js"), versioned(join(WEB, "sw.js")));
    cpSync(join(WEB, "manifest.webmanifest"), join(site, "manifest.webmanifest"));
    cpSync(join(WEB, "icons"), join(site, "icons"), { recursive: true });
    return version;
}

if (resolve(process.argv[1] ?? "") === fileURLToPath(import.meta.url)) {
    const build = process.argv[2] ?? "build-web", site = process.argv[3] ?? join(build, "site");
    console.log(`staged version ${stage(build, site)} in ${site}`);
}
