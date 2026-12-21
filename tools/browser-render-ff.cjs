// SPDX-License-Identifier: GPL-2.0-only
// tools/browser-render.sh's reference (DESIGN D94, docs/d94-render.md): each page of tools/tests/browser/render/ in
// headless Firefox (puppeteer-core, found through NODE_PATH; never vendored), its text in Zenix's Go fonts (the
// family by the element's computed font: monospace -> Go Mono, 600 and bolder -> Go Medium, else Go), no kerning or
// ligatures (Zenix draws neither). Writes OUT/NAME.ff.txt ("box ID X Y W H" for every element with an id, its border
// box in CSS pixels from the page's top left; "fontpx ID PX" its font size) and OUT/NAME.ff.png (the whole page).
//   node browser-render-ff.cjs OUT WIDTH FONTDIR PROFILE PAGE.html...
const fs = require('fs');
const path = require('path');
const puppeteer = require('puppeteer-core');

(async () => {
    const [out, width, fontdir, profile, ...pages] = process.argv.slice(2);
    const b64 = (f) => fs.readFileSync(path.join(fontdir, f)).toString('base64');
    const faces = `@font-face { font-family: ZGo; src: url(data:font/ttf;base64,${b64('go.ttf')}); font-weight: 1 599 }
@font-face { font-family: ZGo; src: url(data:font/ttf;base64,${b64('go-medium.ttf')}); font-weight: 600 1000 }
@font-face { font-family: ZGoMono; src: url(data:font/ttf;base64,${b64('go-mono.ttf')}) }
@font-face { font-family: ZSym; src: url(data:font/ttf;base64,${b64('zenix-symbols.ttf')}) }
html { scrollbar-width: none !important }
* { font-kerning: none !important; font-variant-ligatures: none !important; font-synthesis: none !important }`;
    const browser = await puppeteer.launch({
        browser: 'firefox', executablePath: process.env.FIREFOX || '/usr/bin/firefox', headless: true,
        userDataDir: profile, extraPrefsFirefox: { 'layout.css.devPixelsPerPx': '1.0', 'font.size.variable.x-western': 16 },
    });
    const page = await browser.newPage();
    await page.setViewport({ width: +width, height: 600 });
    for (const p of pages) {
        const name = path.basename(p, '.html');
        await page.goto('file://' + path.resolve(p), { waitUntil: 'load' });
        await page.evaluate(async (css) => {
            // the families first, from the page's own computed fonts, then the faces (all inline, !important)
            const els = [...document.querySelectorAll('*')];
            const fam = els.map((e) => getComputedStyle(e).fontFamily.toLowerCase());
            // (D107) each element keeps the size its own family gave it: a generic monospace's 13-pixel medium
            // is lost once the family is a named one, so the sizes are read first and set again
            const fsz = els.map((e) => getComputedStyle(e).fontSize);
            // (D117) characters the Go fonts lack from Zenix's symbols font, as zenith-web draws them: the system's
            // fallback font Firefox picked varied from run to run (the symbols page's U+23F8 8 or 13 pixels wide)
            els.forEach((e, i) => e.style.setProperty('font-family', /mono|courier|consol/.test(fam[i]) ? 'ZGoMono, ZSym' : 'ZGo, ZSym', 'important'));
            els.forEach((e, i) => { if (getComputedStyle(e).fontSize !== fsz[i]) e.style.setProperty('font-size', fsz[i], 'important'); });
            const st = document.createElement('style');
            st.textContent = css;
            document.head.appendChild(st);
            await document.fonts.ready;
            await new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
        }, faces);
        const lines = await page.evaluate(() => {
            const o = [`client ${document.documentElement.clientWidth}`];
            for (const e of document.querySelectorAll('[id]')) {
                const cs = getComputedStyle(e);
                if (cs.display === 'none') continue;
                const r = e.getBoundingClientRect();
                o.push(`box ${e.id} ${(r.left + scrollX).toFixed(1)} ${(r.top + scrollY).toFixed(1)} ${r.width.toFixed(1)} ${r.height.toFixed(1)}`);
                o.push(`fontpx ${e.id} ${parseFloat(cs.fontSize)}`);
            }
            return o.join('\n') + '\n';
        });
        fs.writeFileSync(path.join(out, name + '.ff.txt'), lines);
        await page.screenshot({ path: path.join(out, name + '.ff.png'), fullPage: true });
    }
    await browser.close();
})().catch((e) => { console.error(e); process.exit(1); });
