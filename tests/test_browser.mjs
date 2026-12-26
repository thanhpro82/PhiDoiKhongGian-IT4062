/** Optional real-Chrome UI regression test (Node 22+, local Chrome installed). */
import {spawn} from 'node:child_process';
import {mkdtemp, mkdir, readFile, writeFile, copyFile, rm} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {join, resolve, sep} from 'node:path';
import {createServer} from 'node:net';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
const root = fileURLToPath(new URL('../',import.meta.url));
const folder = await mkdtemp(join(tmpdir(),'space-ui-'));
const sleep = ms => new Promise(r=>setTimeout(r,ms));
const wait = async (f, label) => {
    for (let i=0;i<100;i++) { try { const v=await f(); if(v)return v; } catch {} await sleep(100); }
    throw Error('Timeout: '+label);
};
const freePort = () => new Promise(r=>{const s=createServer();s.listen(0,'127.0.0.1',()=>{const p=s.address().port;s.close(()=>r(p));});});
const children=[];
const launch=(exe,args,options={})=>{const c=spawn(exe,args,{stdio:'ignore',windowsHide:true,...options}); c.on('error',e=>console.error(e.message));children.push(c);return c;};
const chrome = process.env.CHROME_PATH || (process.platform==='win32' ? 'C:/Program Files/Google/Chrome/Application/chrome.exe' : 'google-chrome');
let tabs=[];
try {
    await mkdir(join(folder,'data'));
    await copyFile(join(root,'data/questions.txt'),join(folder,'data/questions.txt'));
    await writeFile(join(folder,'data/accounts.txt'), 'Nova p 3000 1000 0 1 50 0 0 0 0\nOrion p 3000 1000 0 1 50 0 0 0 0\n');
    const tcp=await freePort(), web=await freePort(), debug=await freePort();
    launch(join(root,process.platform==='win32'?'server.exe':'server'),[String(tcp)],{cwd:folder});
    const url='http://127.0.0.1:'+web;
    launch(process.execPath,[join(root,'play.mjs'),'127.0.0.1',String(tcp),String(web)],{cwd:root});
    await wait(async()=> (await fetch(url)).ok,'gateway');
    launch(chrome,['--headless=new','--no-first-run','--disable-gpu','--disable-background-timer-throttling','--disable-renderer-backgrounding','--disable-backgrounding-occluded-windows','--remote-debugging-port='+debug,'--user-data-dir='+join(folder,'chrome'),'about:blank'],{stdio:'inherit'});
    const dev='http://127.0.0.1:'+debug;
    await wait(async()=> (await fetch(dev+'/json/version')).ok,'Chrome');
    async function tab(width,height) {
        const t=await (await fetch(dev+'/json/new?'+encodeURIComponent(url),{method:'PUT'})).json();
        const ws=new WebSocket(t.webSocketDebuggerUrl); tabs.push(ws);
        await new Promise((r,j)=>{ws.onopen=r;ws.onerror=j;});
        let id=0; const pending=new Map(), errors=[];
        ws.onmessage=({data})=>{const m=JSON.parse(data);if(m.id){const {r,j}=pending.get(m.id)||{};pending.delete(m.id);m.error?j?.(Error(m.error.message)):r?.(m.result);}else if(m.method==='Runtime.exceptionThrown') errors.push(m.params.exceptionDetails.text);};
        const call=(method,params={})=>new Promise((r,j)=>{pending.set(++id,{r,j});ws.send(JSON.stringify({id,method,params}));});
        await call('Runtime.enable');
        await call('Emulation.setDeviceMetricsOverride',{width,height,deviceScaleFactor:1,mobile:width<500});
        const evaluate=async expression=>{
            const r=await call('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true});
            if(r.exceptionDetails)throw Error(r.exceptionDetails.exception?.description||r.exceptionDetails.text);
            return r.result.value;
        };
        const visible=selector=>evaluate(`!!document.querySelector(${JSON.stringify(selector)})`);
        const ready=()=>wait(()=>evaluate("!document.querySelector('main').matches('[aria-busy=true]')"),'not busy');
        const click=async selector=>{await ready();await wait(()=>evaluate(`(()=>{const b=document.querySelector(${JSON.stringify(selector)});if(!b||b.disabled||b.getAttribute('aria-disabled')==='true')return false;b.click();return true})()`),selector);};
        const type=async(selector,value)=>evaluate(`document.querySelector(${JSON.stringify(selector)}).value=${JSON.stringify(value)}`);
        return {evaluate,click,type,ready,errors,visible,call};
    }
    const a=await tab(1280,800), b=await tab(360,740);
    async function login(t,name) {
        await wait(()=>t.visible('#account button[type=submit]:enabled'),'login');
        await t.type('#account input[name=username]',name); await t.type('#account input[name=password]','p');
        await t.click('#account button[type=submit]');
        await wait(()=>t.visible('nav [data-value=hangar]'),'hangar').catch(async err=>{
            console.error(await t.evaluate("document.querySelector('#auth-error')?.textContent"), t.errors);
            throw err;
        });
    }
    await login(a,'Nova');await login(b,'Orion');
    const act=(t,key,value)=>t.click('[data-action="'+key+'"]'+(value?'[data-value="'+value+'"]':''));
    const page=(t,value)=>act(t,'page',value);
    // Verify mobile and desktop layouts at each page before entering battle.
    for(const t of [a,b])for(const key of ['hangar','squad','chest','shop','battle']){
        await page(t,key);await t.ready();
        assert(await t.evaluate('document.documentElement.scrollWidth<=innerWidth+1'),key+' overflows horizontally');
    }
    await page(a,'shop');
    await act(a,'buy','LASER');
    assert(await a.evaluate("document.querySelector('dialog').textContent.includes('1,000')"));
    await act(a,'buyNow','LASER');await a.ready();
    assert(await a.evaluate("document.querySelector('header').textContent.includes('2,000')"));
    await page(a,'chest');await act(a,'open','BRONZE');
    assert(await a.evaluate("document.querySelector('dialog').textContent.includes('100')"));
    // Dismiss, resume the current question, then answer through the UI.
    await act(a,'close');await act(a,'resume');
    if(await a.visible('[data-action=answer]'))await act(a,'answer','A');
    else {await a.type('#answer input','incorrect');await a.click('#answer button');}
    await wait(()=>a.evaluate("document.querySelector('dialog').textContent.includes('Correct!')||document.querySelector('dialog').textContent.includes('Incorrect')"),'quiz result');
    await act(a,'close');
    for(const [t,group] of [[a,'Stars'],[b,'Comets']]){
        await page(t,'squad');await act(t,'create');
        await t.type('#name input',group);await t.click('#name button');
        await wait(()=>t.evaluate(`document.querySelector('header').textContent.includes('${group}')`),'squad');
    }
    const contains = (t,selector,text) => t.evaluate(
        'document.querySelector('+JSON.stringify(selector)+')?.textContent.includes('+JSON.stringify(text)+')');
    async function challenge() {
        await page(a,'battle');
        await act(a,'challenge','Comets');
        await page(b,'battle');
        await act(b,'accept','Stars');
        for (const t of [a,b]) {
            await wait(async()=>await contains(t,'#phase','Live') || await contains(t,'#phase','Out of ammo'),'live arena');
            assert(await t.evaluate('document.documentElement.scrollWidth<=innerWidth+1'));
        }
    }
    async function mouse(t,type,u,v) {
        const box = await t.evaluate("document.querySelector('#field').getBoundingClientRect().toJSON()");
        await t.call('Input.dispatchMouseEvent',{type,button:'left',clickCount:1,
            x:box.x+box.width*u,y:box.y+box.height*v});
    }
    async function outcome(t,title,hp) {
        await wait(()=>contains(t,'.outcome',title),title);
        assert(await contains(t,'.outcome',hp),await t.evaluate("document.querySelector('.outcome').innerText"));
    }
    await challenge();
    // Exercise prediction and sequence handling with delayed HTTP responses.
    for (const t of [a,b]) {
        await t.call('Network.enable');
        await t.call('Network.emulateNetworkConditions',{
            offline:false, latency:80, downloadThroughput:-1, uploadThroughput:-1
        });
    }
    await a.call('Input.dispatchKeyEvent',{type:'keyDown',key:'d',code:'KeyD'});
    await sleep(240);
    await a.call('Input.dispatchKeyEvent',{type:'keyUp',key:'d',code:'KeyD'});
    // Nova aims down the lane, Orion deliberately misses. Both empty all 50 rounds.
    await mouse(a,'mousePressed',.875,.5);
    await mouse(b,'mousePressed',.2,.02);
    await wait(()=>b.evaluate("parseInt(document.querySelector('#hull').textContent)<1000"),'first server-confirmed hit');
    if (process.env.ARENA_SCREENSHOT) {
        const image = await a.call('Page.captureScreenshot',{format:'png'});
        await writeFile(process.env.ARENA_SCREENSHOT,Buffer.from(image.data,'base64'));
    }
    await Promise.all([outcome(a,'Victory!','HP 1000-500'),outcome(b,'Defeat','HP 1000-500')]);
    for (const t of [a,b]) assert(await contains(t,'.outcome','Ammunition depleted'));
    const accounts = await readFile(join(folder,'data/accounts.txt'),'utf8');
    for (const name of ['Nova','Orion']) {
        const row = accounts.split('\n').find(line=>line.startsWith(name+' ')).split(' ');
        assert.equal(row[6],'0',name+' should have no cannon rounds left');
        assert.equal(row[3],name==='Nova'?'1000':'500');
    }
    console.log('Both browsers and saved accounts confirmed ammo exhaustion at 1000-500 HP.');
    await mouseRelease(a);
    await mouseRelease(b);
    async function mouseRelease(t) {
        await t.call('Input.dispatchMouseEvent',{type:'mouseReleased',button:'left',x:2,y:2,clickCount:1});
    }
    await page(a,'shop');
    await act(a,'buy','POWER');
    await act(a,'buyNow','POWER');
    await a.ready();
    await challenge();
    await a.click('[data-weapon="2"]');
    await mouse(a,'mousePressed',.875,.5);
    await Promise.all([outcome(a,'Victory!','HP 1000-0'),outcome(b,'Defeat','HP 1000-0')]);
    assert(await contains(a,'.outcome','Victory reward'));
    assert(await b.visible('[data-action=repair]'));
    assert.deepEqual(a.errors,[]);
    assert.deepEqual(b.errors,[]);
    console.log('Chrome UI passed: desktop/mobile, shop, quiz, simultaneous fire, HP tiebreak and elimination.');
} finally {
    for(const ws of tabs)ws.close();
    for(const c of children)c.kill();
    await sleep(500);
    if (resolve(folder).startsWith(resolve(tmpdir())+sep)) { try {await rm(folder,{recursive:true,force:true});}catch{} }
}


