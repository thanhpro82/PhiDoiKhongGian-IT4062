const colors = ['#57e9ff', '#ff776f'];
const clamp = (n, min, max) => Math.min(max, Math.max(min, n));
const $ = selector => document.querySelector(selector);

function circle(ctx, x, y, radius, fill) {
    ctx.fillStyle = fill;
    ctx.beginPath();
    ctx.arc(x, y, radius, 0, 2*Math.PI);
    ctx.fill();
}

// Paint the static scenery once, leaving the central flight lanes dark.
function starfield() {
    const map = document.createElement('canvas');
    map.width = 1200;
    map.height = 640;
    const ctx = map.getContext('2d');
    let seed = 42;
    const random = () => (seed = seed * 16807 % 2147483647) / 2147483647;
    ctx.fillStyle = '#070d26';
    ctx.fillRect(0,0,1200,640);
    function glow(x,y,r,color) {
        const g = ctx.createRadialGradient(x,y,0,x,y,r);
        g.addColorStop(0,color);
        g.addColorStop(1,'transparent');
        circle(ctx,x,y,r,g);
    }
    glow(40,30,690,'#164668');
    glow(1110,580,670,'#522850');
    for (let i=0; i<110; i++) {
        const x = random()*1200;
        glow(x, 660-x*.5 + random()*180-90, random()*175+20, '#7259dc14');
    }
    for (let i=0; i<1000; i++) {
        const x = random()*1200, y = random()*640;
        const size = random()**6*1.25+.35;
        circle(ctx,x,y,size,'rgba(203,222,255,'+(random()*.65+.1)+')');
        if (size > 1.56) glow(x,y,9,'#84c8ff98');
    }
    // Distant crescent and orbital paths
    glow(925,712,334,'#875cb9');
    const planet = ctx.createRadialGradient(987,779,34,925,712,237);
    planet.addColorStop(0,'#080e26');
    planet.addColorStop(.82,'#1f1e4b');
    planet.addColorStop(.98,'#66469b');
    planet.addColorStop(1,'#b991ec');
    circle(ctx,925,712,237,planet);
    ctx.strokeStyle = '#d2aeff38';
    for (const radius of [308,315,362]) {
        ctx.beginPath();
        ctx.ellipse(925,700,radius,183,-.43,0,2*Math.PI);
        ctx.stroke();
    }
    glow(154,122,82,'#72d6ff45');
    const moon = ctx.createLinearGradient(124,95,174,142);
    moon.addColorStop(0,'#70bced');
    moon.addColorStop(.18,'#326396');
    moon.addColorStop(.6,'#142a4b');
    moon.addColorStop(1,'#101c39');
    circle(ctx,154,122,39,moon);
    ctx.strokeStyle = '#a7ccff0b';
    ctx.beginPath();
    for (let x=0; x<=1200; x+=40) { ctx.moveTo(x,0); ctx.lineTo(x,640); }
    for (let y=0; y<=640; y+=40) { ctx.moveTo(0,y); ctx.lineTo(1200,y); }
    ctx.stroke();
    ctx.setLineDash([6,10]);
    ctx.strokeStyle = '#d1dfff66';
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.moveTo(600,0);
    ctx.lineTo(600,640);
    ctx.stroke();
    for (const side of [0,1]) {
        ctx.fillStyle = colors[side];
        for (let y=0; y<640; y+=80) ctx.fillRect(side ? 1196 : 0,y+18,4,44);
        for (const y of [0,636]) ctx.fillRect(side ? 606 : 552,y,42,4);
    }
    return map;
}

function fighter(ctx,p,local,now) {
    const tint = colors[p.side];
    ctx.save();
    ctx.translate(p.x,p.y);
    if (p.armor) {
        circle(ctx,0,0,32,tint+'14');
        ctx.strokeStyle = tint+'a0';
        ctx.stroke();
    }
    ctx.rotate(Math.atan2(p.ay-p.y,p.ax-p.x));
    function facet(fill,...vertices) {
        ctx.fillStyle = fill;
        ctx.beginPath();
        for (let i=0; i<vertices.length; i+=2) ctx.lineTo(vertices[i],vertices[i+1]);
        ctx.closePath();
        ctx.fill();
    }
    ctx.shadowBlur = 12;
    ctx.shadowColor = tint;
    const tail = -34 - Math.sin(now/36)*4 - (p.dx || p.dy ? 14 : 0);
    for (const sign of [1,-1]) {
        ctx.save();
        ctx.scale(1,sign);
        facet(tint,-14,4,tail,9,-14,12);
        facet('#fff',-16,6,-29,9,-16,10);
        ctx.shadowBlur = 0;
        facet('#070e24',-21,3,16,3,6,12,-25,29,-18,16);
        facet(p.side ? '#b43856' : '#2464b7',-16,5,11,6,-20,24,-13,12);
        facet(tint,4,7,-20,24,-9,11);
        facet('#c7d5f5',-20,6,0,5,-8,12,-20,12);
        facet('#465477',-20,9,-5,9,-8,12,-20,12);
        facet('#e7f1ff',-13,0,34,0,0,8,-15,5);
        facet('#8b9ed1',-15,5,1,5,34,0,0,8);
        facet('#172653',-8,0,14,0,2,5,-6,4);
        facet(tint,-4,0,10,0,2,3,-3,3);
        ctx.restore();
    }
    ctx.restore();
    const x = clamp(p.x,68,1132), y = p.y-34;
    ctx.fillStyle = '#030821';
    ctx.fillRect(x-35,y-3,70,7);
    ctx.fillStyle = tint;
    ctx.fillRect(x-34,y-2,68*p.hp/1000,5);
    ctx.font = 'bold 15px Trebuchet MS, sans-serif';
    ctx.lineWidth = 3;
    ctx.strokeStyle = '#060922';
    const label = (local ? '◆ ' : '') + p.name;
    const top = y < 23 ? p.y+48 : y-8;
    ctx.strokeText(label,x,top,132);
    ctx.fillStyle = local ? '#ffe38d' : '#fff';
    ctx.fillText(label,x,top,132);
}

function move(p,dx,dy,ms) {
    const step = ms*.3 / (dx && dy ? Math.SQRT2 : 1);
    p.x = clamp(p.x+step*dx,36+p.side*600,564+p.side*600);
    p.y = clamp(p.y+step*dy,48,592);
}

export function startArena(match,ship,request,beep) {
    const canvas = $('#field'), ctx = canvas.getContext('2d'), map = starfield();
    const controls = new AbortController();
    const listen = (node,type,fn) => node.addEventListener(type,fn,{signal:controls.signal});
    const pilots = match.sides.flatMap((team,side) => team.pilots.map((pilot,i)=>({
        ...pilot, side, x:side ? 1050 : 150, y:Math.floor(640*(i+1)/(team.pilots.length+1)),
        ax:side ? 0 : 1200, ay:320, dx:0, dy:0
    })));
    const me = pilots.find(p=>p.name===ship.name);
    let ax = me.ax, ay = me.y, weapon = 1, trigger = false;
    const keys = new Set(), buttons = [...document.querySelectorAll('[data-weapon]')];
    let tick = -100, seq = match.seq, shots = [], effects = [], history = [];
    let lastFrame = 0, lastSent = -Infinity, lastInput = '', inFlight = 0;
    let stickX = 0, stickY = 0, pointer = null, flash = 0, nextFlash = 0;
    let drawId, lastDraw = performance.now(), stopped = false;
    const modal = $('dialog');
    const direction = () => {
        const right = keys.has('d') || keys.has('arrowright');
        const left = keys.has('a') || keys.has('arrowleft');
        const up = keys.has('w') || keys.has('arrowup');
        const down = keys.has('s') || keys.has('arrowdown');
        return [stickX || right-left, stickY || down-up];
    };
    function transmit(force=false) {
        if (stopped || !me.hp || !lastFrame || inFlight>=5) return;
        const now = performance.now();
        const [dx,dy] = direction();
        const fire = +(trigger || keys.has(' '));
        const input = [dx,dy,ax,ay,weapon,fire].join(' ');
        if (!force && now-lastSent < (lastInput===input ? 90 : 32)) return;
        lastInput = input;
        lastSent = now;
        history.push({seq:++seq,dx,dy,now});
        if (history.length>32) history.shift();
        inFlight++;
        request('INPUT '+match.id+' '+seq+' '+input)
            .catch(()=>{ lastInput = ''; }) // Rejection or stale input is resolved by the next frame.
            .finally(()=>inFlight--);
    }
    function choose(n) {
        if (buttons[n-1].disabled) return;
        weapon = n;
        buttons.forEach((button,i)=>button.setAttribute('aria-pressed',String(i+1===weapon)));
        transmit(true);
    }
    buttons.forEach((button,i)=>listen(button,'click',()=>choose(i+1)));
    function aim(e) {
        const box = canvas.getBoundingClientRect();
        ax = clamp(Math.round((e.clientX-box.left)*1200/box.width),0,1200);
        ay = clamp(Math.round((e.clientY-box.top)*640/box.height),0,640);
    }
    listen(canvas,'pointermove',aim);
    listen(canvas,'pointerdown',e=>{
        if (e.button!==0) return;
        canvas.setPointerCapture(e.pointerId);
        aim(e);
        trigger = true;
        transmit(true);
    });
    function releaseTrigger() {
        if (!trigger) return;
        trigger = false;
        transmit(true);
    }
    listen(canvas,'pointerup',releaseTrigger);
    listen(canvas,'lostpointercapture',releaseTrigger);
    const stick = $('#stick');
    function steer(e) {
        if (e.pointerId!==pointer) return;
        const box = stick.getBoundingClientRect();
        stickX = clamp(Math.round((e.clientX-box.left-box.width/2)/24),-1,1);
        stickY = clamp(Math.round((e.clientY-box.top-box.height/2)/24),-1,1);
    }
    listen(stick,'pointerdown',e=>{
        pointer = e.pointerId;
        stick.setPointerCapture(pointer);
        steer(e);
        transmit(true);
    });
    listen(stick,'pointermove',steer);
    listen(stick,'lostpointercapture',()=>{ pointer=null; stickX=stickY=0; transmit(true); });
    listen(window,'keydown',e=>{
        if (modal.open || e.altKey || e.ctrlKey || e.metaKey) return;
        const key = e.key.toLowerCase();
        if (/^[123]$/.test(key)) { if (!e.repeat) choose(+key); return; }
        if (!['w','a','s','d','arrowup','arrowdown','arrowleft','arrowright',' '].includes(key)) return;
        e.preventDefault();
        if (!e.repeat) { keys.add(key); transmit(true); }
    });
    listen(window,'keyup',e=>{ if (keys.delete(e.key.toLowerCase())) transmit(true); });
    function release() {
        keys.clear();
        stickX = stickY = 0;
        trigger = false;
        transmit(true);
    }
    listen(window,'blur',release);
    listen(document,'visibilitychange',release);
    listen(modal,'focusin',release);

    function frame(line) {
        const [roster,projectiles] = line.split(' |');
        const [_,id,step,...states] = roster.split(' ');
        if (+id!==match.id || +step<tick) return;
        tick = +step;
        lastFrame = performance.now();
        states.forEach((data,i)=>{
            const [x,y,dx,dy,aimX,aimY,hp,armor,ammo,power,missiles,ack,ready] = data.split(',').map(Number);
            const p = pilots[i];
            Object.assign(p,{dx,dy,hp,armor,ready,ammo:[ammo,power,missiles],ax:aimX,ay:aimY});
            p.goal = {x,y,side:p.side};
            if (p === me) {
                history = history.filter(h=>h.seq>ack);
                // Replay only inputs the server has not acknowledged yet.
                history.forEach((h,j)=>{
                    const end = history[j+1]?.now ?? lastFrame;
                    if (tick>=0) move(p.goal,h.dx,h.dy,Math.min(100,end-h.now));
                });
                buttons.forEach((button,j)=>{
                    button.querySelector('b').textContent = p.ammo[j];
                    button.disabled = !p.ammo[j] || !hp;
                });
                if (!lastInput) choose(p.ammo.findIndex(n=>n>0)+1 || 1);
                $('#hull').textContent = hp+' HP';
                $('#shield').textContent = armor+' armor';
                $('#phase').textContent = tick<0 ? 'Ready • '+Math.ceil(-tick/50) :
                    !hp ? 'Spectating' : !p.ammo.some(Boolean) ? 'Out of ammo' : !p.ammo[weapon-1] ? 'Switch weapon' : 'Live';
            }
        });
        for (const side of [0,1]) {
            const total = pilots.filter(p=>p.side===side).reduce((sum,p)=>sum+p.hp,0);
            $('#score'+side).textContent = total+' HP';
        }
        shots = projectiles.trim().split(' ').filter(Boolean).map(data=>data.split(',').map(Number));
    }

    function hit(name,hp,armor,remaining) {
        const p = pilots.find(p=>p.name===name);
        if (!p) return;
        effects.push({x:p.x,y:p.y,damage:hp+armor,color:hp?'#ffb26a':'#84f7ff',dead:!remaining,time:performance.now()});
    }
    function draw(now) {
        const dt = Math.min(50,now-lastDraw);
        lastDraw = now;
        const age = Math.min(75,Math.max(0,now-lastFrame));
        const [dx,dy] = direction();
        ctx.drawImage(map,0,0);
        ctx.textAlign = 'center';
        for (const p of pilots) {
            if (!p.hp) continue;
            const local = p===me;
            if (p.goal && tick>=0) {
                if (local) move(p,dx,dy,dt);
                const target = {...p.goal};
                if (local) move(target,dx,dy,age);
                else move(target,p.dx,p.dy,age);
                const blend = 1-Math.exp(-dt/(local ? 75 : 28));
                p.x += (target.x-p.x)*blend;
                p.y += (target.y-p.y)*blend;
            }
            if (local) { p.ax=ax; p.ay=ay; }
            fighter(ctx,p,local,now);
        }
        ctx.save();
        ctx.lineCap = 'round';
        for (const [owner,type,x,y,vx,vy] of shots) {
            const color = type===3 ? '#ffb74c' : type===2 ? '#d994ff' : colors[pilots[owner].side];
            ctx.save();
            ctx.translate(x+vx*age/200,y+vy*age/200);
            ctx.rotate(Math.atan2(vy,vx));
            ctx.shadowBlur = 13;
            ctx.shadowColor = color;
            ctx.fillStyle = color;
            const length = [0,17,57,32][type];
            ctx.fillRect(-length,-2,length,4);
            ctx.fillStyle = '#fff';
            ctx.fillRect(-length*.6,-1,length*.6,2);
            if (type===3) {
                ctx.fillRect(-16,-5,17,10);
                ctx.fillStyle = '#f35546';
                ctx.fillRect(-4,-5,6,10);
            }
            ctx.restore();
        }
        effects = effects.filter(f=>now-f.time<460);
        for (const f of effects) {
            const t = (now-f.time)/460;
            ctx.globalAlpha = 1-t;
            for (let i=0; i<13; i++) {
                const r = (f.dead ? 105 : 46)*Math.sqrt(t)*(1-i%3*.16);
                circle(ctx,f.x+r*Math.cos(i*2.4),f.y+r*Math.sin(i*2.4),f.dead ? 6 : 3,f.color);
            }
            ctx.font = 'bold 22px monospace';
            ctx.fillText('−'+f.damage,clamp(f.x+43,32,1168),f.y+16-t*32);
        }
        ctx.restore();
        if (me.hp) {
            if (tick>=0 && me.ammo?.[weapon-1] && (trigger || keys.has(' ')) && now>=nextFlash && tick+2>=me.ready) {
                flash = now+65;
                nextFlash = now+[0,120,440-80*(ship.lasers-1),1100][weapon];
                beep([0,480,860,100][weapon],.05);
            }
            if (now<flash) {
                const angle = Math.atan2(ay-me.y,ax-me.x);
                circle(ctx,me.x+Math.cos(angle)*36,me.y+Math.sin(angle)*36,8,'#fff3ae');
            }
            ctx.strokeStyle = '#ffe886';
            ctx.lineWidth = 2;
            ctx.beginPath();
            ctx.arc(ax,ay,13,0,Math.PI*2);
            ctx.stroke();
            circle(ctx,ax,ay,2,'#fff');
        }
        if (tick<0 || now-lastFrame>600) {
            ctx.font = 'bold 24px Trebuchet MS, sans-serif';
            ctx.fillStyle = '#080e27eb';
            ctx.fillRect(451,292,298,56);
            ctx.fillStyle = '#ffe486';
            ctx.fillText(!lastFrame || now-lastFrame>600 ? 'Syncing…' : 'Launch in '+Math.ceil(-tick/50),600,329);
        }
        drawId = requestAnimationFrame(draw);
    }
    const timer = setInterval(()=>transmit(),32);
    drawId = requestAnimationFrame(draw);
    return {
        id:match.id, frame, hit, release,
        updateLeader(leader) { $('.arena [data-action=surrender]').hidden = !leader; },
        stop() {
            stopped = true;
            controls.abort();
            clearInterval(timer);
            cancelAnimationFrame(drawId);
        }
    };
}
