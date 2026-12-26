/** Optional real-Chrome UI regression test (Node 22+, local Chrome installed). */
import {spawn} from 'node:child_process';
import {mkdtemp, mkdir, writeFile, copyFile, rm} from 'node:fs/promises';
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
    launch(chrome,['--headless=new','--no-first-run','--disable-gpu','--remote-debugging-port='+debug,'--user-data-dir='+join(folder,'chrome'),'about:blank'],{stdio:'inherit'});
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
        await wait(()=>t.visible('#account input[name=username]'),'login');
        await t.type('#account input[name=username]',name); await t.type('#account input[name=password]','p');
        await t.click('#account button[type=submit]');
        await wait(()=>t.visible('nav [data-value=hangar]'),'hangar');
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
    assert(await a.evaluate("document.querySelector('dialog').textContent.includes('900')"));
    await act(a,'buyNow','LASER');await a.ready();
    assert(await a.evaluate("document.querySelector('header').textContent.includes('2,100')"));
    await page(a,'chest');await act(a,'open','BRONZE');
    assert(await a.evaluate("document.querySelector('dialog').textContent.includes('150')"));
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
    await page(a,'battle'); await act(a,'challenge','Comets');
    await page(b,'battle'); await act(b,'accept','Stars');
    await wait(()=>a.visible('[data-action=fire]'),'battle entered');
    // Rapid repeated clicks must consume one round, not two.
    await a.evaluate("(()=>{const x=document.querySelector('[data-action=fire][data-value=CANNON30]');x.click();x.click()})()");
    await wait(()=>b.evaluate("document.querySelector('.combat-feed')?.textContent.includes('-200 HP')"),'remote hit');
    await wait(()=>a.evaluate("document.querySelector('.combat-feed')?.textContent.includes('-200 HP')"),'shooter hit');
    assert(await b.evaluate("document.querySelector('.arena').textContent.includes('800 HP')"));
    assert(await a.evaluate("document.querySelector('[data-action=fire][data-value=CANNON30]').textContent.includes('49')"));
    assert(await b.evaluate('document.documentElement.scrollWidth<=innerWidth+1'));
    await act(b,'pass');await wait(()=>a.evaluate("document.querySelector('.combat-feed')?.textContent.includes('passed')"),'pass event');
    await act(b,'surrender');await act(b,'surrenderNow');
    await wait(()=>a.evaluate("document.querySelector('.outcome')?.textContent.includes('Victory!')"),'victory');
    await wait(()=>b.evaluate("document.querySelector('.outcome')?.textContent.includes('Defeat')"),'defeat');
    assert(await a.evaluate("document.querySelector('.outcome').textContent.includes('200')"));
    assert.deepEqual(a.errors,[]);assert.deepEqual(b.errors,[]);
    console.log('Chrome UI passed: desktop/mobile pages, purchase, quiz, duplicate fire, damage, pass and result.');
} finally {
    for(const ws of tabs)ws.close();
    for(const c of children)c.kill();
    await sleep(500);
    if (resolve(folder).startsWith(resolve(tmpdir())+sep)) { try {await rm(folder,{recursive:true,force:true});}catch{} }
}


