/**
 * The web interface in a real browser (#12, #14). Every pilot has an isolated context of ONE headless Chrome or Edge.
 * Needs Node 22 and an installed browser, nothing else. SHOTS=<folder> also saves screenshots of the inspected screens.
 */
import assert from 'node:assert/strict';
import {spawn} from 'node:child_process';
import {existsSync, mkdirSync, mkdtempSync, rmSync, writeFileSync} from 'node:fs';
import {connect, createServer} from 'node:net';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {fileURLToPath} from 'node:url';

const windows = process.platform === 'win32';
const root = fileURLToPath(new URL('../',import.meta.url));
const browser = [process.env.CHROME_PATH, ...(windows ? [
    'C:/Program Files/Google/Chrome/Application/chrome.exe', 'C:/Program Files (x86)/Google/Chrome/Application/chrome.exe',
    process.env.LOCALAPPDATA+'/Google/Chrome/Application/chrome.exe', 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe'
] : ['/usr/bin/google-chrome', '/usr/bin/chromium', '/usr/bin/microsoft-edge',
    '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome'])].find(path => path && existsSync(path));
function skip(reason) {
    console.log('Skipped: '+reason);
    process.exit(77);
}
if (parseInt(process.versions.node) < 22) skip('this test needs Node 22, found '+process.version);
if (!browser) skip('no Chrome or Edge on this computer (CHROME_PATH can name one)');

const LIMIT = 15000;
const sleep = ms => new Promise(resolve => setTimeout(resolve,ms));
const folder = mkdtempSync(join(tmpdir(),'space-ui-'));
if (process.env.SHOTS) mkdirSync(process.env.SHOTS,{recursive:true});

/* === Programs === */

const children = [];
function start(program, args, options) {
    const child = spawn(program,args,{windowsHide:true,stdio:['ignore','pipe','inherit'],...options});
    children.push(child);
    return child;
}
const announced = child => new Promise(resolve => {
    child.stdout.once('data',() => { child.stdout.resume(); resolve(true); });
    child.once('exit',() => resolve(false));
});
const stopped = child => new Promise(resolve => {
    child.once('exit',resolve);
    child.kill();
});
async function onFreePort(program, args, options) {
    // Another program may take the port between the probe and the start: then try the next one
    for (let attempt = 0; attempt < 5; attempt++) {
        const port = await new Promise(resolve => {
            const probe = createServer().listen(0,'127.0.0.1',() => {
                const {port} = probe.address();
                probe.close(() => resolve(port));
            });
        });
        const child = start(program,args(String(port)),options);
        if (await announced(child)) return {port,child};
    }
    throw Error(program+' did not start');
}
const gatewayArgs = (tcp, web) => [join(root,'play.mjs'),'127.0.0.1',String(tcp),String(web)];

// The password "pw", already hashed (see PW_HASH in harness.py)
const HASH = 'pbkdf2-sha256$600000$000102030405060708090a0b0c0d0e0fc11ebcf2dd567526978d9631a9e514464a0b64f6a7f32de31b7555340686560d';
const account = (name, {coins = 0, hp = 1000, armor = 0, ammo = 50, lasers = 0, charges = 0, missiles = 0, layers = 0} = {}) =>
    `${name} ${HASH} ${coins} ${hp} ${armor} 1 ${ammo} ${lasers} ${charges} ${missiles} ${layers}\n`;
async function gameServer(name, binary, accounts, ...options) {
    const cwd = join(folder,name);
    mkdirSync(join(cwd,'data'),{recursive:true});
    writeFileSync(join(cwd,'data/accounts.txt'),accounts.join(''));
    // Questions come from the server: their markup must stay text
    writeFileSync(join(cwd,'data/questions.txt'),
        'BRONZE|Cong nao cua <b>HTTP</b> & "web"? (A. 80 / B. <i>25</i>)|A\nSILVER|Cong cua DNS? (Tra loi so)|53\nGOLD|Cong cua SSH?|22\n');
    const args = port => [port,'--services','off','--first-turn','challenger',...options];
    const {port,child} = await onFreePort(binary,args,{cwd});
    return {port, stop: () => stopped(child), start: () => announced(start(binary,args(String(port)),{cwd}))};
}
const gateway = tcp => onFreePort(process.execPath,web => gatewayArgs(tcp,web));
// A pilot without a browser: sends his lines and stays connected
const terminal = (port, ...lines) => connect(port,'127.0.0.1').on('error',() => {}).unref().write(lines.join('\n')+'\n');

// A network cable in front of a gateway. While it is cut, nothing arrives and neither end is told.
async function cable(web) {
    const plugs = new Set();
    let cut = false;
    const server = createServer(client => {
        const upstream = connect(web,'127.0.0.1');
        for (const [plug,other] of [[client,upstream],[upstream,client]]) {
            plugs.add(plug.on('error',() => {}).on('close',() => { plugs.delete(plug); other.destroy(); }));
            plug.pipe(other);
            if (cut) plug.pause();
        }
    });
    await new Promise(resolve => server.listen(0,'127.0.0.1',resolve));
    server.unref();
    return {port:server.address().port,
        cut() { cut = true; for (const plug of plugs) plug.pause(); },
        repair() { cut = false; for (const plug of plugs) plug.resume(); }};
}

/* === The browser: DevTools protocol over a pipe. No port is needed, and the browser ends together with this process. === */

let chrome, serial = 0;
const answers = new Map(), pages = new Map();
function startBrowser(rules) {
    chrome = start(browser,['--headless=new','--remote-debugging-pipe','--user-data-dir='+join(folder,'browser'),'--no-first-run',
        '--disable-gpu','--mute-audio','--disable-extensions','--disable-background-networking','--disable-component-update',
        `--host-resolver-rules=${rules}, MAP * ~NOTFOUND, EXCLUDE 127.0.0.1`],{stdio:['ignore','ignore','ignore','pipe','pipe']});
    let partial = '';
    chrome.stdio[3].on('error',() => {});
    chrome.stdio[4].setEncoding('utf8').on('data',chunk => {
        const messages = (partial+chunk).split('\0');
        partial = messages.pop();
        for (const text of messages) {
            const {id,result,error,method,params,sessionId} = JSON.parse(text);
            if (!id) { pages.get(sessionId)?.event(method,params); continue; }
            const {resolve,reject} = answers.get(id);
            answers.delete(id);
            error ? reject(Error(error.message)) : resolve(result);
        }
    }).on('close',() => { for (const {reject} of answers.values()) reject(Error('The browser has closed.')); });
}
const call = (method, params = {}, sessionId) => new Promise((resolve,reject) => {
    answers.set(++serial,{resolve,reject});
    chrome.stdio[3].write(JSON.stringify({id:serial,method,params,sessionId})+'\0');
});

const KEYS = {Tab:['Tab',9], Enter:['Enter',13,'\r'], Escape:['Escape',27]};
class Page {
    problems = [];
    held = null;

    static async open(name, width, url, {height = {320:640,360:740,768:1024}[width] ?? 800, still, colors = false, lateResult} = {}) {
        const {browserContextId} = await call('Target.createBrowserContext');
        const {targetId} = await call('Target.createTarget',{url:'about:blank',browserContextId});
        const page = await Page.attach(name,targetId,browserContextId);
        Object.assign(page,{width,height,colors});
        await page.resize(height);
        if (still) await page.call('Emulation.setEmulatedMedia',{features:[{name:'prefers-reduced-motion',value:'reduce'}]});
        // Events come over another connection than the answers to commands, so an answer may tell of the end of a match first
        if (lateResult) await page.call('Page.addScriptToEvaluateOnNewDocument',{source:`window.EventSource = class extends EventSource {
            set onmessage(handler) { super.onmessage = event => setTimeout(handler,event.data.includes('BATTLE_RESULT') ? 500 : 0,event); }
        }`});
        await page.visit(url);
        return page;
    }
    static async attach(name, targetId, context) {
        const {sessionId} = await call('Target.attachToTarget',{targetId,flatten:true});
        const page = Object.assign(new Page(),{name,context,sessionId});
        pages.set(sessionId,page);
        // Everything the page says to a screen reader is written down
        await page.call('Page.addScriptToEvaluateOnNewDocument',{source:`addEventListener('DOMContentLoaded',() => {
            const live = document.querySelector('#live');
            window.spoken = [];
            if (live) new MutationObserver(() => spoken.push(live.textContent)).observe(live,{childList:true});
        })`});
        for (const method of ['Page.enable','Runtime.enable','Log.enable']) await page.call(method);
        await page.call('Emulation.setFocusEmulationEnabled',{enabled:true});
        return page;
    }
    // Tabs that the page itself opened share its context, its cookies and a copy of its sessionStorage
    async openTab(name) {
        const known = new Set((await call('Target.getTargets')).targetInfos.map(target => target.targetId));
        await this.call('Runtime.evaluate',{expression:"window.open('/')",userGesture:true});
        for (;;) {
            const target = (await call('Target.getTargets')).targetInfos.find(target =>
                target.type === 'page' && target.browserContextId === this.context && !known.has(target.targetId));
            if (target) return Page.attach(name,target.targetId,this.context);
            await sleep(20);
        }
    }

    call(method, params) { return call(method,params,this.sessionId); }
    event(method, params) {
        if (method === 'Runtime.exceptionThrown') this.problems.push(params.exceptionDetails.exception?.description ?? params.exceptionDetails.text);
        if (method === 'Runtime.consoleAPICalled' && params.type === 'error') this.problems.push(JSON.stringify(params.args));
        // Connections that this test breaks on purpose are the only network errors
        if (method === 'Log.entryAdded' && params.entry.level === 'error' && params.entry.source !== 'network') this.problems.push(params.entry.text);
        if (method === 'Fetch.requestPaused') {
            if (this.held && params.request.postData?.startsWith(this.held.command)) this.held.arrived(params.requestId);
            else this.call('Fetch.continueRequest',{requestId:params.requestId}).catch(() => {});
        }
    }
    async eval(fn, ...args) {
        const {result,exceptionDetails} = await this.call('Runtime.evaluate',
            {expression:`(${fn})(...${JSON.stringify(args)})`,returnByValue:true,awaitPromise:true});
        if (exceptionDetails) throw Error(exceptionDetails.exception?.description ?? exceptionDetails.text);
        return result.value;
    }
    // Asks again and again, inside the page, until `fn` returns something. A page that is loading is asked anew.
    async until(what, fn, ...args) {
        const deadline = performance.now()+LIMIT;
        while (performance.now() < deadline) {
            const value = await this.eval(`async (limit,...args) => {
                for (const end = performance.now()+limit; performance.now() < end; await new Promise(resolve => setTimeout(resolve,20)))
                    try { const value = (${fn})(...args); if (value) return value; } catch { /* the element is not there yet */ }
            }`,deadline-performance.now(),...args).catch(() => sleep(20));
            if (value) return value;
        }
        throw Error(`${this.name} ${what}. The page shows:\n${await this.eval(() => (document.querySelector('dialog[open]') ?? document.body)
            .innerText+'\nLast toast: '+document.querySelector('#toast')?.textContent).catch(error => error.message)}`);
    }
    see(selector, text = '') {
        return this.until(`never saw "${text}" in ${selector}`,(selector,text) => {
            const node = [...document.querySelectorAll(selector)].find(node => node.checkVisibility() && node.textContent.includes(text));
            return node && {text:node.innerText.replace(/\s+/g,' ')};
        },selector,text).then(found => found.text);
    }
    gone(selector) { return this.until('still shows '+selector,selector => !document.querySelector(selector),selector); }

    // A real click: it only counts when nothing covers the button. `meanwhile` runs while the mouse button is down.
    // `clickCount` 2: the second click of a double click.
    // News from the server may move the button away just before the mouse goes down: that press does nothing and is repeated.
    async click(selector, meanwhile, clickCount = 1) {
        for (let hit = false; !hit;) {
            const {x,y} = await this.until('could not click '+selector,selector => {
                const node = (document.querySelector('dialog[open]') ?? document).querySelector(selector);
                if (!node || node.getAttribute('aria-disabled') === 'true' || document.querySelector('main[aria-busy=true]')) return;
                node.scrollIntoView({block:'nearest'});
                const box = node.getBoundingClientRect(), x = box.x+box.width/2, y = box.y+box.height/2;
                if (!node.contains(document.elementFromPoint(x,y))) return;
                window.aim?.abort();
                window.aim = new AbortController();
                window.hit = undefined;
                for (const type of ['pointerdown','mousedown','pointerup','mouseup','click']) addEventListener(type,event => {
                    window.hit ??= !!event.target.closest(selector);
                    if (window.hit) return;
                    event.stopImmediatePropagation();
                    event.preventDefault();
                },{capture:true,signal:window.aim.signal});
                return {x,y};
            },selector);
            const mouse = type => this.call('Input.dispatchMouseEvent',{type,x,y,button:'left',clickCount});
            await mouse('mousePressed');
            hit = await this.eval(() => window.hit !== false);
            if (hit) await meanwhile?.();
            await mouse('mouseReleased');
        }
    }
    act(action, value, meanwhile) { return this.click(act(action,value),meanwhile); }
    async page(name) {
        await this.act('page',name);
        await this.see(`nav [data-value=${name}].selected`);
        await this.see('main[aria-busy=false]');
    }
    type(text) { return this.call('Input.insertText',{text}); }
    async fill(selector, text) {
        await this.until('has no '+selector,selector => {
            const input = document.querySelector(selector);
            input.focus();
            input.select();
            return true;
        },selector);
        await this.type(text);
    }
    async submit(selector, text) {
        await this.fill(selector+' input',text);
        await this.click(selector+' .primary');
    }

    // `autoRepeat`: what the keyboard sends while the key is held down
    async press(key, autoRepeat = false) {
        const [code,windowsVirtualKeyCode,text] = KEYS[key] ?? [(/\d/.test(key) ? 'Digit' : 'Key')+key.toUpperCase(),key.toUpperCase().charCodeAt(),key];
        await Promise.all([this.call('Input.dispatchKeyEvent',{type:text ? 'keyDown' : 'rawKeyDown',key,code,windowsVirtualKeyCode,text,autoRepeat}),
            this.call('Input.dispatchKeyEvent',{type:'keyUp',key,code,windowsVirtualKeyCode})]);
    }
    // One Tab key press. Every stop has to be visible: in the window, not covered, with a focus ring.
    async tab() {
        await this.press('Tab');
        const stop = await this.eval(() => {
            const node = document.activeElement, box = node.getBoundingClientRect(), ring = node.closest('.field') ?? node;
            if (node === document.body || node.matches('main')) return {key:''};
            const seen = [.5,.1,.9].some(part => node.contains(document.elementFromPoint(box.x+box.width*part,box.y+box.height/2)));
            const style = getComputedStyle(node), field = getComputedStyle(ring);
            const marked = style.outlineStyle !== 'none' && parseFloat(style.outlineWidth) >= 2 || (ring !== node && field.boxShadow !== 'none');
            return {key:node.outerHTML.slice(0,120), problem:!seen ? 'is outside the window or covered' : !marked ? 'shows no focus' : ''};
        });
        assert(!stop.problem,`${this.name}: ${stop.key} ${stop.problem}`);
        return stop.key;
    }
    async tabTo(selector) {
        await this.until('has no enabled '+selector,selector => {
            const node = (document.querySelector('dialog[open]') ?? document).querySelector(selector);
            return node && node.getAttribute('aria-disabled') !== 'true' && !document.querySelector('main[aria-busy=true]');
        },selector);
        for (let presses = 0; presses < 90; presses++) {
            if (await this.eval(selector => document.activeElement.matches(selector),selector)) return;
            await this.tab();
        }
        throw Error(`${this.name}: the Tab key never reaches ${selector}`);
    }
    async key(selector) {
        await this.tabTo(selector);
        await this.press('Enter');
    }

    // Keeps the next request that starts with `command` on the way until release() is called
    async hold(command) {
        await this.call('Fetch.enable',{patterns:[{urlPattern:'*/command'}]});
        const requestId = new Promise(arrived => { this.held = {command,arrived}; });
        return {arrived:requestId, release:async () => {
            this.held = null;
            await this.call('Fetch.continueRequest',{requestId:await requestId});
            await this.call('Fetch.disable');
        }};
    }

    async visit(url) { await this.call('Page.navigate',{url}); }
    resize(height) { return this.call('Emulation.setDeviceMetricsOverride',{width:this.width,height,deviceScaleFactor:1,mobile:false}); }
    async picture() { return (await this.call('Page.captureScreenshot',{format:'png',optimizeForSpeed:true})).data; }

    // Overlaps, clipped text and unreachable buttons; `colors` also measures the contrast of every word.
    // The page may be repainted during a look: only what three looks in a row report is a problem.
    async inspect(label, colors = this.colors) {
        const words = problem => problem.replace(/[\d.]+/g,'');
        let problems;
        for (let look = 0; look < 3 && problems?.length !== 0; look++) {
            if (look) await sleep(200);
            const found = await this.eval(layoutProblems);
            if (colors) found.push(...await this.contrast(label));
            problems = found.filter(problem => !problems || problems.some(before => words(before) === words(problem)));
        }
        this.problems.push(...problems.map(problem => `${label} at ${this.width}px: ${problem}`));
    }
    async contrast(label) {
        // The whole page at once, as far as that does not turn a wide window into a tall one with another layout.
        // Twice, because a higher window has more generous margins.
        for (let round = 0; round < 2; round++) {
            const full = Math.ceil(await this.eval(() => {
                const dialog = document.querySelector('dialog[open]');
                return dialog ? dialog.scrollHeight/.85+10 : document.documentElement.scrollHeight;
            }));
            if (full > this.height && (this.width < this.height || full < this.width)) await this.resize(full);
        }
        if (process.env.SHOTS) writeFileSync(join(process.env.SHOTS,`${label}_${this.width}.png`),await this.picture(),'base64');
        await this.eval(() => {
            const style = document.head.appendChild(document.createElement('style'));
            style.id = 'measuring';
            style.textContent = `*,*::before,*::after,*::placeholder{color:transparent!important;-webkit-text-fill-color:transparent!important;
                text-shadow:none!important;transition:none!important}#toast,.damage-fx{visibility:hidden!important}`;
        });
        const png = await this.picture();
        await this.eval(() => document.querySelector('#measuring').remove());
        const problems = await this.eval(contrastProblems,png);
        await this.resize(this.height);
        return problems;
    }
    // Whoever aims at a weapon must not hit another button because a turn, a shield or some armor changed
    watchWeapons() {
        return this.eval(() => {
            window.moves = [];
            let before;
            const look = () => {
                const weapons = document.querySelector('.attacks');
                const now = weapons && {top:Math.round(weapons.getBoundingClientRect().top+scrollY), height:innerHeight,
                    target:document.querySelector('.target').textContent, turn:document.querySelector('.turn-banner').textContent};
                if (now && before && now.height === before.height && now.target === before.target && now.top !== before.top)
                    moves.push(`the weapons move from ${before.top} to ${now.top}: ${now.turn}`);
                before = now;
            };
            look();
            new MutationObserver(look).observe(document.querySelector('main'),{childList:true,subtree:true});
            addEventListener('resize',look);
        });
    }
    async close() {
        this.problems.push(...await this.eval(() => window.moves ?? []));
        await this.call('Page.close').catch(() => {});
        pages.delete(this.sessionId);
        assert(!this.problems.length,`${this.name} had problems:\n  ${this.problems.join('\n  ')}`);
    }
}
const act = (action, value) => `[data-action=${action}]`+(value === undefined ? '' : `[data-value="${value}"]`);

// Runs in the page
function layoutProblems() {
    const problems = [], root = document.querySelector('dialog[open]') ?? document.body;
    const name = node => `"${(node.textContent.trim() || node.ariaLabel || node.placeholder || node.tagName).replace(/\s+/g,' ').slice(0,40)}"`;
    const shown = node => node.checkVisibility({visibilityProperty:true}) && !node.closest('.unseen,.skip-link,#toast,.damage-fx');
    const zone = node => node.closest('nav') ? 'nav' : 'page';      // the page scrolls under the navigation bar
    const cross = (a, b) => [Math.min(a.right,b.right)-Math.max(a.left,b.left),Math.min(a.bottom,b.bottom)-Math.max(a.top,b.top)];
    const overlaps = (items, width, height) => items.forEach(([a,boxA],i) => items.slice(i+1).forEach(([b,boxB]) => {
        const [x,y] = cross(boxA,boxB);
        if (x > width && y > height && a !== b && !a.contains(b) && !b.contains(a) && zone(a) === zone(b)) problems.push(`${name(a)} overlaps ${name(b)}`);
    }));
    if (document.documentElement.scrollWidth > innerWidth) problems.push(`the page is ${document.documentElement.scrollWidth}px wide`);
    const frame = root.getBoundingClientRect();
    if (root !== document.body && (frame.top < 0 || frame.bottom > innerHeight)) problems.push('the dialog is not completely in the window');

    const words = [], walker = document.createTreeWalker(root,NodeFilter.SHOW_TEXT);
    while (walker.nextNode()) {
        const text = walker.currentNode, parent = text.parentElement;
        if (!text.data.trim() || !shown(parent)) continue;
        const frame = parent.closest('.shield,button,summary,td,th,.pilot-card,.state,.panel,dialog,header,footer,nav'), box = frame.getBoundingClientRect();
        const range = document.createRange();
        for (const word of text.data.matchAll(/\S+/g)) {
            range.setStart(text,word.index);
            range.setEnd(text,word.index+word[0].length);
            if (word[0].length < 13 && new Set([...range.getClientRects()].map(rect => rect.top)).size > 1) problems.push(`the word "${word[0]}" is broken`);
        }
        range.selectNodeContents(text);
        const end = getComputedStyle(parent).textOverflow === 'ellipsis' ? parent.getBoundingClientRect().right : Infinity;
        for (const {left,top,right,bottom} of range.getClientRects()) {
            const rect = {left,top,right:Math.min(right,end),bottom};
            if (rect.left < box.left-1 || rect.right > box.right+1 || (getComputedStyle(frame).overflowY === 'visible' &&
                (rect.top < box.top-1 || rect.bottom > box.bottom+1))) problems.push(`${name(parent)} does not fit into ${name(frame)}`);
            words.push([parent,rect]);
        }
    }
    overlaps(words,2,4);

    const controls = [...root.querySelectorAll('button,input,summary,a')].filter(shown);
    overlaps(controls.map(node => [node,node.getBoundingClientRect()]),1,1);
    // Whoever only hears the page must be able to tell its buttons apart
    const heard = new Map();
    for (const node of controls.filter(node => node.tagName === 'BUTTON')) {
        const label = (node.ariaLabel || node.textContent).trim(), purpose = [node.dataset.action,node.dataset.value].join();
        if ((heard.get(label) ?? purpose) !== purpose) problems.push(`two buttons are called "${label}"`);
        heard.set(label,purpose);
    }
    const pen = document.createElement('canvas').getContext('2d');
    for (const node of controls) {
        node.scrollIntoView({block:'nearest'});     // what the browser does for keyboard focus
        const box = node.getBoundingClientRect(), hit = document.elementFromPoint(box.x+box.width/2,box.y+box.height/2);
        if (box.width < 24 || box.height < 24) problems.push(`${name(node)} is too small to tap: ${box.width}x${box.height}`);
        if (!node.contains(hit)) problems.push(`${name(node)} is covered by ${hit ? name(hit) : 'the edge of the window'}`);
        if (node.placeholder) {
            const style = getComputedStyle(node);
            pen.font = style.font;
            if (pen.measureText(node.placeholder).width > node.clientWidth-parseFloat(style.paddingLeft)-parseFloat(style.paddingRight))
                problems.push(`placeholder ${name(node)} is cut off`);
        }
    }
    root.scrollTop = 0;
    window.scrollTo(0,0);
    return problems;
}

// Runs in the page. `png` shows the page without its text: the real background behind every word.
async function contrastProblems(png) {
    const image = new Image();
    image.src = 'data:image/png;base64,'+png;
    await image.decode();
    const pen = new OffscreenCanvas(image.width,image.height).getContext('2d',{willReadFrequently:true});
    pen.drawImage(image,0,0);
    const channel = value => (value /= 255) <= .04045 ? value/12.92 : ((value+.055)/1.055)**2.4;
    const light = (r, g, b) => .2126*channel(r)+.7152*channel(g)+.0722*channel(b);
    const problems = [], root = document.querySelector('dialog[open]') ?? document.body;
    const bar = document.querySelector('nav').getBoundingClientRect();
    function measure(node, text, color, rect) {
        const x = Math.ceil(rect.left), y = Math.ceil(rect.top), width = Math.floor(rect.right)-x, height = Math.floor(rect.bottom)-y;
        // Out of sight, or passing under the navigation bar
        if (width < 1 || y < 0 || y+height > innerHeight || (root === document.body && bar.height && y+height > bar.top && !node.closest('nav'))) return;
        const ink = light(...color.match(/[\d.]+/g).map(Number)), {data} = pen.getImageData(x,y,width,height), ratios = [];
        for (let i = 0; i < data.length; i += 4) {
            const paper = light(data[i],data[i+1],data[i+2]);
            ratios.push((Math.max(ink,paper)+.05)/(Math.min(ink,paper)+.05));
        }
        // Single bright pixels (a star, a border) do not make a word unreadable
        const ratio = ratios.sort((a,b) => a-b)[Math.floor(ratios.length*.05)];
        if (ratio < 4.5) problems.push(`"${text.trim().slice(0,40)}" has a contrast of only ${ratio.toFixed(2)}:1 (${color})`);
    }
    const walker = document.createTreeWalker(root,NodeFilter.SHOW_TEXT);
    while (walker.nextNode()) {
        const text = walker.currentNode, node = text.parentElement;
        if (!text.data.trim() || !node.checkVisibility({visibilityProperty:true}) || node.closest('.unseen,.skip-link,#toast,.damage-fx')) continue;
        const range = document.createRange();
        range.selectNodeContents(text);
        for (const rect of range.getClientRects()) measure(node,text.data,getComputedStyle(node).color,rect);
    }
    for (const input of root.querySelectorAll('input[placeholder]')) {
        const {left,right,top,bottom} = input.getBoundingClientRect();
        measure(input,input.placeholder,getComputedStyle(input,'::placeholder').color,{left:left+9,right:right-9,top:top+9,bottom:bottom-9});
    }
    return problems;
}

/* === Scenarios: independent of each other, they run side by side === */

// On a computer that is much too busy the signs of life of a page may arrive too late: the gateway gives the page up,
// the page says so, and the pilot presses the button again.
async function entered(page) {
    while (await page.until('never got into the hangar',() => document.querySelector('nav button') ? 'yes' :
        document.querySelector('#auth-error').textContent.includes('connection was lost') && 'no') === 'no')
        await page.click('#account [type=submit]');
}
async function signIn(page) {
    await page.see('#account [type=submit][aria-disabled=false]');
    await page.fill('[name=username]',page.name);
    await page.fill('[name=password]','pw');
    await page.click('#account [type=submit]');
    await entered(page);
}
async function pilot(name, width, url, options) {
    const page = await Page.open(name,width,url,options);
    await signIn(page);
    return page;
}
async function lead(page, squad) {
    await page.page('squad');
    await page.act('create');
    await page.submit('#name',squad);
    await page.see('header .pilot',squad);
}
const ready = pages => Promise.all(pages.map(async page => {
    await page.page('battle');
    await page.act('ready');
    await page.see(act('unready'));
}));
async function battle([challenger,own,...mates], [defender,rival,...others]) {
    const everyone = [challenger,...mates,defender,...others];
    await challenger.page('battle');
    await challenger.act('challenge',rival);
    await ready(everyone);
    await defender.act('accept',own);
    await Promise.all(everyone.map(page => page.see('.arena')));
}
const log = '.events', result = '.outcome';

// 1v1. Ann never touches the mouse, bob never touches the keyboard.
async function duel({web, server}) {
    const [ann,bob] = await Promise.all([Page.open('ann',1280,web),pilot('bob',360,web,{lateResult:true})]);
    await ann.tabTo('[name=username]');
    await ann.type('ann');
    await ann.tab();
    // The same wrong password twice: both times the page says so
    await ann.type('no');
    for (let i = 0; i < 2; i++) {
        await ann.see('#account [type=submit][aria-disabled=false]');
        await ann.press('Enter');
        await ann.see('#auth-error','Incorrect username or password.');
        await ann.type('no');
        await ann.see('main[aria-busy=false]');
        assert.equal(await ann.eval(() => document.querySelector('#auth-error').textContent),'');
    }
    await ann.fill('[name=password]','pw');
    await ann.press('Enter');
    await entered(ann);

    // A dialog keeps the focus and gives it back to the button that opened it
    await ann.press('4');
    await ann.key(act('buy','MISSILE'));
    assert.match(await ann.see('dialog','Buy Missile?'),/950 DMG.*Missiles 0 1 Coins 9,000 8,200/);
    // The Enter key is still down, and the focus is on the button that pays
    for (let i = 0; i < 3; i++) await ann.press('Enter',true);
    for (let i = 0; i < 5; i++) {
        await ann.press('Tab');
        assert(await ann.eval(() => document.activeElement === document.body || !!document.activeElement.closest('dialog')),'Tab left the dialog');
    }
    await ann.press('Escape');
    await ann.gone('dialog[open]');
    assert(await ann.eval(selector => document.activeElement.matches(selector),act('buy','MISSILE')),'the focus did not return');
    await ann.press('Enter');
    await ann.eval(selector => { const pay = document.querySelector(selector); pay.click(); pay.click(); },act('buyNow','MISSILE'));
    await ann.see('#toast','Missile fitted. Missiles: 1. 8,200 coins left.');
    await ann.see('header .bank','8,200');

    // Questions of the server stay text, whatever they contain
    await bob.page('chest');
    await bob.act('open','BRONZE');
    await bob.see('dialog .question','Cong nao cua <b>HTTP</b> & "web"?');
    await bob.click(act('answer','B'),undefined,2);     // the second half of a double click is no answer
    await bob.act('close');
    await bob.act('resume');
    await bob.act('answer','B');
    await bob.see('dialog','Incorrect');
    await bob.act('open','BRONZE');
    await bob.act('answer','A');
    await bob.see('dialog','You earned 150');
    await bob.act('open','BRONZE');
    await bob.act('close');
    assert.match(await bob.see(act('open','GOLD')),/2,000/);
    await bob.act('resume');
    await bob.act('answer','A');
    await bob.see('header .bank','800');
    await bob.press('Escape');
    await bob.gone('dialog[open]');
    await bob.until('lost the focus: the button that opened the dialog is gone',() => document.activeElement.tagName === 'MAIN');

    // A dialog stands in the window and does not move the page behind it
    await bob.page('shop');
    await bob.eval(() => scrollTo(0,120));
    await bob.act('buy','AMMO30');
    assert.deepEqual(await bob.eval(() => {
        const {top,bottom} = document.querySelector('dialog').getBoundingClientRect();
        return [scrollY,Math.abs(top-(innerHeight-bottom)) < 2];
    }),[120,true]);
    await bob.act('close');
    await bob.gone('dialog[open]');
    assert.equal(await bob.eval(() => scrollY),120);

    await bob.page('squad');
    await bob.act('create');
    await bob.submit('#name','Những_người_giữ_trời_xanh');      // 25 letters, but 34 bytes
    await bob.see('#toast.error','a letter with accents counts as two or three');
    await bob.submit('#name','Comets');
    await bob.see('header .pilot','Comets');
    await ann.press('2');
    await ann.key(act('create'));
    await ann.type('Stars');
    await ann.press('Enter');
    await ann.see('header .pilot','Stars');
    await ann.press('5');
    await bob.page('battle');
    // Two squads may challenge a third one at the same time
    terminal(server.port,'LOGIN dan pw','TEAM_CREATE Loners','CHALLENGE_SEND Comets');
    await bob.see('.challenge','Challenge from Loners');
    // The challenge repaints bob's page between the press and the release of his mouse button
    await bob.act('ready',undefined,async () => {
        await ann.key(act('challenge','Comets'));
        await bob.see('.challenge','Challenge from Stars');
    });
    await bob.click(act('unready'),undefined,2);        // the second half of a double click does not take it back
    await bob.see('main[aria-busy=false]');
    await bob.see(act('unready'));
    await bob.act('decline','Loners');
    await bob.see('#toast','Challenge declined.');
    await bob.until('still shows the declined challenge',() => document.querySelectorAll('.challenge').length === 1);
    await ann.see('.waiting','ann (not ready), bob (not ready).');
    await bob.act('accept','Stars');
    await bob.see('#toast.error','Every pilot has to press Ready first. Waiting for ann (not ready).');
    await ann.key(act('ready'));
    await ann.see(act('unready'),'Cancel ready');
    assert.match(await ann.see('.waiting'),/not set: bob \(not ready\)\.$/);     // her own part is done
    await bob.act('accept','Stars');
    await Promise.all([ann.see('.your-turn','TURN 1'),bob.see('.arena','Waiting for ann')]);

    // Defend, and a shot into the shield. Two clicks in a row are one shot.
    await ann.press('đ');       // what a Vietnamese typing program makes of D D
    for (const page of [ann,bob]) {
        await page.see(log,'ann raised a 400-point shield.');
        await page.see('.shielded[data-value=ann]','400 shield');
    }
    await bob.see('.your-turn');
    await bob.eval(selector => { const fire = document.querySelector(selector); fire.click(); fire.click(); },act('fire','CANNON30'));
    for (const page of [ann,bob]) {
        await page.see('[data-value=ann].block-fx .damage-fx','200 blocked');
        await page.see(log,'bob hit ann with the 30mm cannon: shield blocked 200.');
    }
    await bob.see(act('fire','CANNON30'),'× 49');

    // Not twice in a row; the reason is on the button
    await ann.see('.your-turn','TURN 3');
    await ann.see(act('defend')+'[aria-disabled=true]','Not twice in a row');
    await ann.press('6');
    await Promise.all([ann.press('e'),bob.until('never saw a moving picture of the hit',() =>
        document.querySelector('[data-value=bob].hit-fx') && document.getAnimations().length > 1)]);
    for (const page of [ann,bob]) await page.see('[data-value=bob].hit-fx .damage-fx','-950 HP');

    // A reload in the middle of the battle brings back the seat, the page and the log
    await bob.call('Page.reload');
    await bob.see('.your-turn','TURN 4');
    assert.match(await bob.see(log),/ann hit bob with a missile: -950 HP.*bob hit ann.*ann raised/);

    // Ann looks at the shop when it is her turn: a message says so, and the title of the tab
    await ann.press('4');
    await ann.see('.products');
    await bob.act('pass');
    await ann.see('#toast.visible','Your turn.');
    assert.equal(await ann.eval(() => document.title),'Your turn · Shop · Space Squadron');
    await ann.press('5');
    await ann.see(log,'bob passed.');
    await ann.see('.your-turn');
    // A question that is answered during a battle disappears
    await bob.page('chest');
    await bob.act('open','BRONZE');
    await bob.act('answer','A');
    await bob.see('#toast','Correct: 150 coins earned.');
    await bob.gone('dialog[open]');
    await bob.page('battle');

    // Everybody sees the deciding shot before the result takes its place
    await Promise.all([ann.press('q'),...[ann,bob].map(page => page.until('never saw the deciding shot',() =>
        [['.turn-banner','The battle is over.'],['.disabled-ship.hit-fx .damage-fx','-50 HP'],['.events','bob is disabled!']]
            .every(([selector,text]) => document.querySelector(selector).textContent.includes(text))))]);
    assert.match(await ann.see(result,'Victory!'),/Stars disabled every ship of Comets. 1v1 .*Turns 5 .*ann 1,000 1,000 .*bob 0 Disabled 1,000 coins earned.*Counts as a win/);
    assert.match(await bob.see(result,'Defeat'),/No coins.*Counts as a loss/);
    await bob.see('main','Your ship is disabled.');
    await ann.see('header .bank','9,200');
    // A screen reader hears each event once and nothing else ("Your turn." was the message in the shop, which it reads too)
    assert.equal((await ann.eval(() => spoken)).join(' '),'Your turn. ann raised a 400-point shield. bob is next. '+
        'bob hit ann with the 30mm cannon: shield blocked 200. Your turn. ann hit bob with a missile: -950 HP. bob is next. '+
        'bob lost the connection. bob is back. bob passed. ann hit bob with the 30mm cannon: -50 HP. bob is disabled! Victory!');

    // Rematch: both see who is missing. Then ann gives up before anybody was hit.
    await ann.key(act('rematch'));
    await ann.see('.waiting','ann (not ready), bob (needs repair).');
    await ann.see(result,'Rematch requested: bob has to accept.');
    await bob.act('rematch');
    await bob.see('#toast.error','All your ships are disabled. Repair them first.');
    await bob.act('repair');
    await bob.fill('#repair input','400');
    await bob.see('#cost','400');
    await bob.submit('#repair','400');
    await bob.see('#toast','Hull repaired.');
    await bob.act('ready');
    await ann.key(act('ready'));
    await ann.see(act('unready'));
    await bob.see(act('rematch'),'Accept rematch');
    await bob.act('rematch');
    await ann.see('.your-turn','TURN 1');
    await ann.key(act('logout'));
    await ann.see('dialog','both buttons give up your seat at once');
    await ann.press('Escape');
    await ann.key(act('surrender'));
    assert.equal(await ann.eval(() => document.activeElement.textContent),'Cancel');
    await ann.key(act('surrenderNow'));
    await ann.see(result,'Stars surrendered to Comets.');
    assert.match(await bob.see(result,'Victory!'),/No coins: your squad dealt no damage. Not counted in the statistics/);
    await bob.act('rematch');
    await bob.see('.waiting','bob (not ready), ann (not ready).');
    await ann.key(act('decline','Comets'));
    await bob.see('#toast','Stars declined the challenge from Comets.');
    await bob.gone('.waiting');

    // Pilots of the other scenarios are in the table too
    await ann.press('r');
    assert.match(await ann.see('.panel','Leaderboard'),/Rank \d of \d+ Wins \/ losses 1 \/ 0 Win rate 100.0% Damage dealt 1,000/);
    await ann.key(act('metric','RATE'));
    assert.match(await ann.see('.board','Win rate'),/ ann 1 \/ 0 100% .* bob 0 \/ 1 0%/);
    await ann.key(act('metric','DAMAGE'));
    assert.match(await ann.see('.board','Damage'),/ ann 1 \/ 0 1,000 .* bob 0 \/ 1 0/);
    await ann.key(act('history','all'));
    await ann.see(act('history','all')+'[aria-pressed=true]');
    await ann.key('.match:has(.Won) > summary');
    await ann.see('details[open]','Stars disabled every ship of Comets.');

    // Nothing is left of the pilot after signing out, also after a reload
    await ann.key(act('logout'));
    await ann.key(act('signout'));
    await ann.see('#account');
    await signIn(ann);
    await ann.see('nav [aria-current=page]','Hangar');
    await ann.key(act('logout'));
    await ann.key(act('signout'));
    await ann.see('#account');
    await ann.call('Page.reload');
    await ann.see('#account [aria-disabled=false]');
    const addresses = await bob.eval(() => performance.getEntriesByType('resource').map(entry => new URL(entry.name).pathname));
    for (const path of addresses) assert.match(path,/^\/(events|command|alive|sky\.webp|style\.css|\w+\.js)$/);
    await Promise.all([ann.close(),bob.close()]);
}

const WIDE = 'W'.repeat(31), LONG = 'Commander_Alexandria.Sunrider-1';
const REDS = 'M'.repeat(31), BLUES = '<b>Interstellar&amp;"Rangers"</';

// 3v3, then 2v2, with the longest names the server accepts. Each pilot has another window and inspects what he sees.
async function squads({web}) {
    const colors = true, still = true;
    const crew = await Promise.all([[WIDE,1280,{colors}],['x2',360,{colors}],['Ada_Lovelace-2nd.Class',768],[LONG,320,{colors}],
        ['b2',1280,{still}],['Zoe',360,{still}]].map(async ([name,width,options]) => {
            if (options?.still) return pilot(name,width,web,options);
            const page = await Page.open(name,width,web,options);
            await page.see('#account [aria-disabled=false]');
            await page.inspect('login',colors);
            await page.act('register');
            await page.inspect('register');
            await page.act('signin');
            await signIn(page);
            for (const key of ['hangar','squad','chest','battle','records','shop']) {
                await page.page(key);
                await page.inspect(key,colors);
            }
            for (const [open,label] of [[act('buy','AMMO30'),'buy'],[act('help'),'help'],[act('inbox'),'inbox'],[act('logout'),'account']]) {
                await page.click(open);
                await page.inspect(label);
                await page.act('close');
            }
            return page;
        }));
    // All the widths in between: a name of 22 letters takes two lines (three on the narrowest phones), nothing sticks out
    const ada = crew[2];
    for (let width = 320; width <= 1280; width += 16) {
        await ada.call('Emulation.setDeviceMetricsOverride',{width,height:800,deviceScaleFactor:1,mobile:false});
        const [lines,wide] = await ada.eval(() => {
            const range = document.createRange();
            range.selectNodeContents(document.querySelector('header .pilot strong'));
            return [new Set([...range.getClientRects()].map(box => box.top)).size,document.documentElement.scrollWidth];
        });
        assert(lines <= (width < 360 ? 3 : 2) && wide <= width,`${width}px: the name takes ${lines} lines, the page is ${wide}px wide`);
    }
    await ada.resize(1024);
    const inspect = label => Promise.all(crew.map(page => page.inspect(label)));
    const [red,red2,red3,blue,blue2,blue3] = crew;

    // One pilot is invited, the other one asks
    await Promise.all([lead(red,REDS),lead(blue,BLUES)]);
    await Promise.all([[red,red2,red3],[blue,blue2,blue3]].map(async ([leader,invited,asking]) => {
        await leader.act('invite');
        assert.equal(await leader.eval(() => document.querySelector('dialog input').value),'','a dialog shows what was typed into the one before');
        await leader.inspect('invite');
        await leader.submit('#name',invited.name);
        const squad = leader === red ? REDS : BLUES, value = squad.replaceAll('"','\\"');
        await invited.page('squad');
        await invited.act('acceptInvite',value);
        await invited.see('header .pilot',squad);
        await asking.page('squad');
        await asking.act('join',value);
        await leader.act('approve',asking.name);
        await asking.see('header .pilot',squad);
    }));
    await inspect('squads');

    await Promise.all(crew.map(page => page.page('battle')));
    await red.act('challenge',BLUES.replaceAll('"','\\"'));
    await blue.act('accept',REDS);
    await blue.see('.waiting','Zoe (not ready)');
    await inspect('lobby');
    await red2.see('main',WIDE+' leads your squad');
    await ready(crew);
    await blue.act('accept',REDS);
    await Promise.all(crew.map(page => page.see('.arena','TURN 1')));
    await Promise.all(crew.map(page => page.watchWeapons()));
    await inspect('arena');
    await red2.act('logout');
    await red2.inspect('leaving');
    await red2.act('close');

    // A chosen target, a disabled ship, a shield
    await red.act('target','b2');
    await red.see('.focus','b2');
    await red.act('fire','CANNON30');
    await Promise.all(crew.map(page => page.see(log,'b2 is disabled!')));
    await blue2.see('.target','Ship disabled · Spectating');
    assert.equal(await blue2.eval(() => document.querySelectorAll('.attacks [aria-disabled=true]').length),4);
    assert(await blue2.eval(() => document.getAnimations().every(({animationName}) => animationName === 'vanish')),
        'something moves although the pilot asked for reduced motion');
    await blue.act('defend');
    await Promise.all(crew.map(page => page.see('.shielded','400 shield')));
    await inspect('shield');
    await red2.see('.your-turn');
    await red2.act('fire','MISSILE');
    await Promise.all(crew.map(page => page.see(log,'-200 HP, shield blocked 400')));
    await blue3.act('pass');
    await red3.act('pass');
    assert.equal(await blue3.eval(() => document.querySelectorAll('[data-action=surrender]').length),0,'only leaders may surrender');
    await blue.act('surrender');
    await blue.inspect('surrender');
    await blue.act('surrenderNow');
    await Promise.all(crew.map(page => page.see(result,'3v3')));
    assert.match(await red3.see(result),/Victory!.*surrendered to M+\..*W 200 1,000 x2 200 .*133 coins earned.*leads your squad and can ask/);
    await inspect('result');

    // One pilot of each squad leaves: the rematch is 2v2
    for (const page of [red3,blue2]) {
        await page.page('squad');
        await page.act('leave');
        await page.act('leaveNow');
        await page.see('header .pilot','Solo pilot');
    }
    await red.act('rematch');
    await red.see('.waiting',LONG+' (needs repair)');
    await blue.see('.challenge','Challenge from '+REDS);
    await inspect('rematch');
    await blue.act('repair');
    await blue.inspect('repair');
    await blue.submit('#repair','150');
    const four = [red,red2,blue,blue3];
    await ready(four);
    await blue.act('rematch');
    await Promise.all(four.map(page => page.see('.arena','TURN 1')));
    await red.act('target',LONG);
    assert.equal(await red.eval(() => document.querySelectorAll('.pilot-card').length),4);
    await red.act('fire','LASER');
    await Promise.all(four.map(page => page.see(log,LONG+' is disabled!')));
    await blue3.act('pass');
    await red2.see('.focus','Zoe');
    await red2.act('fire','CANNON30');
    await Promise.all(four.map(page => page.see(result,'2v2')));
    assert.match(await blue3.see(result),/Defeat.*disabled every ship/);

    await Promise.all(crew.map(async page => {
        await page.page('records');
        await page.see('.match','3v3');         // the table above has its final height now
        await page.act('history','all');
        await page.see('.match','2v2');
        await page.click('.match summary');
        await page.see('details[open]','Damage');
        await page.inspect('history');
        await page.page('chest');
        await page.act('open','SILVER');
        await page.inspect('quiz');
    }));
    await Promise.all(crew.map(page => page.close()));
}

// Server with one-second turns. Cy sits behind a cable that can be cut.
async function clock({fastWeb, fastCabled, fastCable}) {
    const [cy,dee] = await Promise.all([pilot('cy',768,fastCabled),pilot('dee',1280,fastWeb)]);
    await Promise.all([lead(cy,'Cys'),lead(dee,'Dees')]);
    await battle([cy,'Cys'],[dee,'Dees']);
    for (const page of [cy,dee]) await page.see(log,'cy ran out of time.');

    // A click that arrives when the pilot is already in a later turn does nothing
    for (const [command,...button] of [['ATTACK dee CANNON30','fire','CANNON30'],['BATTLE_PASS','pass']]) {
        await cy.see('.your-turn');
        const late = await cy.hold(command);
        await cy.act(...button);
        await late.arrived;
        const turn = parseInt((await dee.see('.turn-banner')).split('TURN ')[1]);
        await dee.until('never saw the next turn of cy',turn => {
            const [,now] = /TURN (\d+)\s+Waiting for cy/.exec(document.querySelector('.turn-banner').textContent);
            return now > turn+1;
        },turn);
        await late.release();
        await cy.see('#toast','too late');
        assert(await cy.eval(() => !document.querySelector('#toast.error')),'a late click is not an error');
        await cy.gone('#toast.visible');
    }
    await cy.see(act('fire','CANNON30'),'× 50');
    assert(!(await dee.see(log)).includes('hit'),'the late shot was fired');

    // The clock runs out while nothing arrives: the buttons lock, and only the server unlocks them
    await cy.see('.your-turn');
    fastCable.cut();
    await cy.see('.turn-banner','Time is up. Waiting for the server…');
    assert.equal(await cy.eval(() => document.querySelectorAll('.attacks button:not([aria-disabled=true])').length),0);
    fastCable.repair();
    await cy.see('.your-turn');

    // Nobody of the other squad comes back in time
    await dee.close();
    assert.match(await cy.see(result),/Victory!.*Nobody from Dees was online any more, so Cys wins by forfeit/);
    await cy.close();
}

// Reloads, a second tab, a dead cable, a restarted gateway and a result that waits for a pilot who was away
async function recovery({ownServer, ownWeb, ownCabled, ownCable, ownGateway}) {
    const [rex,sam] = await Promise.all([pilot('rex',1280,ownCabled),pilot('sam',360,ownWeb)]);
    await Promise.all([lead(rex,'Reds'),lead(sam,'Blues')]);
    await battle([sam,'Blues'],[rex,'Reds']);

    // A tab that copies the sessionStorage of this one gets no ticket and does not disturb it
    await rex.call('Page.reload');
    await rex.see('.arena');
    const copy = await rex.openTab('copy');
    await copy.see('#account [aria-disabled=false]');
    assert.equal(await copy.eval(() => sessionStorage.length),0);
    await copy.close();
    await sam.act('pass');
    await rex.see('.your-turn','TURN 2');

    // Nobody tells the page that the cable is dead, only the silence does
    ownCable.cut();
    await rex.see('.restoring','Reconnecting…');
    await rex.inspect('reconnecting');
    await rex.see('#status','Reconnecting…');
    await sam.see(log,'rex lost the connection.');
    ownCable.repair();
    await rex.see('.arena');
    await rex.see('#status','Server online');
    await sam.see(log,'rex is back.');

    // The gateway is restarted: both pages return by themselves
    ownGateway.child.kill();
    await Promise.all([rex,sam].map(page => page.see('.restoring','keeps your seat for')));
    await announced(start(process.execPath,gatewayArgs(ownServer.port,ownGateway.port)));
    await Promise.all([rex,sam].map(page => page.see('.arena')));

    // Rex looks at another page of the same address when the match ends. (On the way to another site a busy browser
    // may end the page before it has put its ticket away: then the pilot signs in again.)
    await rex.visit(ownCabled+'/style.css');
    await sam.see(log,'rex lost the connection.');
    await sam.see('.your-turn');
    await sam.act('fire','MISSILE');
    await sam.see(result,'Victory!');
    await rex.visit(ownCabled);
    assert.match(await rex.see(result),/Defeat.*Blues disabled every ship of Reds/);

    // The computer slept longer than the seat was kept
    ownCable.cut();
    await rex.eval(() => { const real = Date.now; Date.now = () => real()+60000; });
    await rex.see('#auth-error','Your seat was released. Please sign in again.');
    ownCable.repair();
    await signIn(rex);

    // A server that was started again knows no tickets: the page says so at once and does not wait for the limit
    await ownServer.stop();
    await sam.see('.restoring','keeps your seat for');
    await ownServer.start();
    const back = Date.now();
    await sam.see('#auth-error','Your seat was released. Please sign in again.');
    assert.ok(Date.now()-back < 6000,'a ticket that is not valid ends the waiting');
    await Promise.all([rex.close(),sam.close()]);
}

// A browser opens six connections to one address at most: a sixth tab gets an explanation instead of hanging
async function tabs({web, lonelyWeb}) {
    const early = await Page.open('early',360,lonelyWeb);
    await early.see('#auth-error','The game server does not answer. This page keeps trying.');
    await early.inspect('offline',true);
    await early.close();

    const eve = await pilot('eve',1280,web), others = [];
    for (let i = 2; i <= 6; i++) others.push(await eve.openTab('tab '+i));
    for (const tab of others.slice(0,4)) await tab.see('#account [aria-disabled=false]');
    const sixth = others[4];
    assert.match(await sixth.see('#auth-error','five pilots'),/open http:\/\/localhost:\d+\.$/);
    await eve.page('shop');
    await others[0].close();
    await sixth.see('#account [aria-disabled=false]');
    await Promise.all([eve,...others.slice(1)].map(page => page.close()));
}

/* === Run === */

const only = process.argv.slice(2), failed = [];
try {
    const server = process.env.SPACE_SERVER || join(root,windows ? 'server.exe' : 'server');
    const fast = process.env.SPACE_SERVER_FAST || join(root,windows ? 'server_fast.exe' : 'server_fast');
    const [normalServer,ownServer,fastServer] = await Promise.all([
        // Long turns: on a busy computer it takes a while to look at six windows
        gameServer('normal',server,[account('ann',{coins:9000}),account('bob',{coins:500}),account('dan'),account('eve'),
            account(WIDE,{coins:1234567890,armor:3000,layers:2,lasers:3,charges:90,ammo:5000}),account('x2',{coins:100,missiles:4}),
            account('Ada_Lovelace-2nd.Class',{coins:90000}),account(LONG,{hp:200,coins:5000}),account('b2',{hp:200}),account('Zoe',{hp:200})],
            '--turn-seconds','120'),
        gameServer('own',server,[account('rex',{hp:900}),account('sam',{missiles:2})]),
        gameServer('fast',fast,[account('cy'),account('dee')])]);
    // Nothing listens at the first port of a computer: a gateway that was started too early
    const [normal,quick,ownGateway,lonely] = await Promise.all([normalServer.port,fastServer.port,ownServer.port,1].map(gateway));
    const [fastCable,ownCable] = await Promise.all([cable(quick.port),cable(ownGateway.port)]);
    startBrowser(`MAP localhost:${quick.port} 127.0.0.1:${fastCable.port}, MAP localhost:${ownGateway.port} 127.0.0.1:${ownCable.port}`);
    const network = {server:normalServer, ownServer, web:'http://127.0.0.1:'+normal.port, fastWeb:'http://127.0.0.1:'+quick.port, fastCabled:'http://localhost:'+quick.port,
        fastCable, lonelyWeb:'http://127.0.0.1:'+lonely.port, ownWeb:'http://127.0.0.1:'+ownGateway.port, ownCabled:'http://localhost:'+ownGateway.port, ownCable, ownGateway};
    await Promise.all([duel,squads,clock,recovery,tabs].filter(({name}) => !only.length || only.includes(name)).map(async scenario => {
        const began = performance.now();
        try {
            await scenario(network);
            console.log(`${scenario.name}: passed (${((performance.now()-began)/1000).toFixed(1)}s)`);
        } catch (error) {
            failed.push(scenario.name);
            console.log(`${scenario.name}: FAILED\n${error.stack}`);
            for (const {name,problems} of pages.values()) if (problems.length) console.log(`${name} so far:\n  ${problems.join('\n  ')}`);
        }
    }));
    await call('Browser.close').catch(() => {});
} finally {
    for (const child of children) if (child !== chrome) child.kill();
    const gone = child => child.exitCode !== null || child.signalCode !== null || new Promise(resolve => child.once('exit',resolve));
    await Promise.race([Promise.all(children.map(gone)),sleep(5000).then(() => chrome?.kill())]);
    // Helpers of the browser may hold their files for a moment longer
    for (let attempt = 0; existsSync(folder); attempt++) {
        try { rmSync(folder,{recursive:true,force:true}); }
        catch (error) {
            if (attempt === 100) { console.log('Could not remove '+folder+': '+error.message); break; }
            await sleep(100);
        }
    }
}
if (failed.length) {
    console.log('FAILED: '+failed.join(', '));
    process.exit(1);
}
console.log('Browser tests passed: '+browser);
process.exit(0);
