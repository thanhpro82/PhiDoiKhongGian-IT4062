import {title, icon, sprite} from './art.js';

const $ = selector => document.querySelector(selector);
const modal = $('dialog');
const logo = title();
const pages = {hangar: 'Hangar', squad: 'Squads', chest: 'Chests', shop: 'Shop', battle: 'Battle'};
const prices = [
    ['AMMO30', 'ammo', '30mm ammo', '+50 rounds', 100],
    ['LASER', 'laser', 'Laser cannon', '400 DMG · needs power', 900],
    ['POWER', 'laser', 'Power cell', '+10 laser charges', 100],
    ['MISSILE', 'missile', 'Missile', '950 DMG · single use', 1500],
    ['ARMOR_BASIC', 'armor', 'Basic armor', '+500 armor · 1 layer', 1000],
    ['ARMOR_REINFORCED', 'armor', 'Reinforced armor', '+1,500 armor · 1 layer', 2000]
];
const tiers = {
    BRONZE: ['Bronze', 150, ['#742e28','#b75429','#ee9143','#ffdf89']],
    SILVER: ['Silver', 500, ['#333867','#616fad','#a8bbe8','#f1feff']],
    GOLD: ['Gold', 2000, ['#943d15','#ee8215','#ffca1d','#ffff94']]
};
const shipColors = ['#22235e','#4766be','#b4ccff','#fff','#2ae6ff'];
const esc = value => String(value).replaceAll('&','&amp;').replaceAll('<','&lt;')
    .replaceAll('>','&gt;').replaceAll('"','&quot;').replaceAll("'",'&#39;');
const num = n => n.toLocaleString('en-US');
const coins = n => `<span class="coins">${icon('coin')}${num(n)}</span>`;
const btn = (action, label, style = '', value = '', disabled = false) =>
    `<button type="button" data-action="${action}" data-value="${esc(value)}" class="${style}" ${disabled ? 'disabled' : ''}>${label}</button>`;
const tool = (action, image, label) =>
    `<button type="button" data-action="${action}" class="tool" aria-label="${label}" title="${label}">${icon(image)}</button>`;
const section = (image, label, right = '') => `<div class="section"><h2>${icon(image)}${label}</h2>${right}</div>`;
const empty = text => `<p class="empty">${text}</p>`;
const go = (page, label, style = '') => btn('page', label, style, page);

let page = 'hangar', register = false, sound = localStorage.sound !== 'off';
let stream, session, connection = 'Connecting', toastTimer, audio;
let ship, team, directory = [], battle, target, question, result;
let messages = [], unread = 0, running = false, dirty = false, previous = '';
let nextAction, impact, combatLog = [];
let combatStats = {hits:0,hp:0,armor:0,disabled:0};
function resetCombat() {
    combatLog = []; impact = null; combatStats = {hits:0,hp:0,armor:0,disabled:0};
}
function addCombat(text) {
    combatLog.unshift(text);
    combatLog.length = Math.min(40,combatLog.length);
    previous = '';
}
function recordHit(source, victim, weapon, armor, hp, remaining) {
    impact = {source,victim,weapon,armor:+armor,hp:+hp,until:performance.now()+1100};
    combatStats.hits++; combatStats.hp += +hp; combatStats.armor += +armor;
    if (+remaining === 0) combatStats.disabled++;
    const text = source+' > '+victim+' | '+weapon+' | -'+hp+' HP / -'+armor+' armor'+(+remaining === 0 ? ' | Disabled' : '');
    addCombat(text);
    beep(victim === ship?.name ? 130 : 300,.13);
    return text;
}
function recordOwnHit(reply) {
    const hit = reply.match(/Ban ban '([^']+)' bang (\w+) \(Dam \d+\): giap hap thu (\d+), HP -(\d+) -> HP (\d+)/);
    if (hit) recordHit(ship.name,...hit.slice(1));
}
const locked = () => running === 'action' || !!nextAction;
function busyControls() {
    const busy = locked();
    $('main').setAttribute('aria-busy',String(busy));
    for (const control of document.querySelectorAll('main button, nav button, dialog button, header button')) {
        if (['close','help','sound','fullscreen'].includes(control.dataset.action)) continue;
        if (busy && !control.disabled) control.setAttribute('aria-disabled','true');
        else control.removeAttribute('aria-disabled');
    }
}


function beep(frequency = 600, length = .07) {
    if (!sound || !window.AudioContext) return;
    audio ??= new AudioContext();
    if (audio.state === 'suspended') audio.resume();
    const oscillator = audio.createOscillator(), gain = audio.createGain();
    oscillator.type = 'square';
    oscillator.frequency.value = frequency;
    oscillator.connect(gain).connect(audio.destination);
    gain.gain.value = .035;
    gain.gain.exponentialRampToValueAtTime(.0001, audio.currentTime + length);
    oscillator.start();
    oscillator.stop(audio.currentTime + length);
}

function toast(message, error = false) {
    const node = $('#toast');
    (modal.open ? modal : document.body).append(node);
    node.textContent = message;
    node.className = error ? 'visible error' : 'visible';
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => node.className = '', 3600);
    if (error) beep(135, .25);
}

function dialog(label, body) {
    document.body.append($('#toast'));
    modal.innerHTML = `<div class="section"><h2 id="dialog-title">${label}</h2>${tool('close','close','Close')}</div>${body}`;
    if (!modal.open) modal.showModal();
    modal.querySelector('input')?.focus();
    busyControls();
}

function connectionLabel() {
    const status = connection+(locked() ? ' - Working...' : '');
    if ($('footer').textContent !== status)
        $('footer').innerHTML = `<span class="signal ${session ? 'online' : ''}"></span>${status}`;

    const submit = $('#account button[type=submit]');
    if (submit) submit.disabled = !session;
    busyControls();
}

function reset() {
    ship = team = battle = target = question = result = null;
    page = 'hangar';
    directory = [];
    messages = [];
    resetCombat(); nextAction = null;
    unread = 0;
    previous = '';
    register = false;
    modal.close();
    render();
}

function offline(label = 'Disconnected') {
    stream?.close();
    session = null;
    connection = label;
    reset();
}

function connect() {
    stream?.close();
    connection = 'Connecting';
    connectionLabel();
    stream = new EventSource('/events');
    const current = stream;
    stream.onmessage = event => {
        if (stream !== current) return;
        const {id, message} = JSON.parse(event.data);
        if (id) {
            session = id;
            connection = 'Server online';
            render();
        } else receive(message);
    };
    stream.onerror = () => {
        if (stream === current) offline('Server offline');
    };
}

const errors = [
    ['Sai ten dang nhap', 'Incorrect username or password.'],
    ['hoat dong o phien khac', 'This pilot is already signed in on another tab or device.'],
    ['Tai khoan da ton tai', 'Username already taken. Sign in or choose another one.'],
    ['Khong du coin', 'Not enough coins. Open chests to earn more.'],
    ['Khong the luu', 'Could not save the change. Please try again.'],
    ['Ten doi', 'Squad name already taken.'],
    ['Khong tim thay nguoi choi', 'Pilot not found. Check the username.'],
    ['tu moi', 'You are already in this squad.'],
    ['da thuoc mot doi', 'This pilot is already in a squad.'],
    ['da gui loi moi', 'Invitation already sent.'],
    ['da du', 'This squad is full.'],
    ['Tau da day', 'Your hull is at full health.'],
    ['Da dat gioi han', 'Equipment limit reached.'],
    ['Da het slot', 'No equipment slots available.'],
    ['Can co phao', 'Buy a laser cannon first.']
];

// run() serializes transactions on one TCP session. Push events arrive independently.
async function request(command) {
    const id = session;
    if (!id) throw Error('Session closed.');
    let line;
    try {
        const response = await fetch('/command', {
            method: 'POST', headers: {'X-Session': id}, body: command, signal: AbortSignal.timeout(8000)
        });
        if (!response.ok) throw Error();
        line = await response.text();
    } catch {
        if (session === id) offline();
        throw Error('Connection lost. Reconnect to check your ship.');
    }
    if (session !== id) throw Error('Session closed.');
    const text = line.slice(4);
    if (line[0] !== '2') throw Error(errors.find(([part]) => text.includes(part))?.[1] || text);
    return text;
}

function parseShip(text) {
    const [, user, group, ...stats] = text.split(' | ');
    const [balance,hp,max,armor,layers,maxLayers,cannons,ammo,lasers,power,missiles,maxMissiles] =
        stats.flatMap(field => field.split(': ')[1].match(/\d+/g).map(Number));
    return {name:user.slice(6), squad:group.slice(6), balance,hp,max,armor,layers,maxLayers,cannons,ammo,lasers,power,missiles,maxMissiles};
}

function parseTeam(text) {
    const [,name,state,leader,members,invites,requests,challenge] = text.split(' | ').map(s => s.split(': ')[1]);
    const names = s => s === 'Khong co' ? [] : s.split(', ');
    return {name,leader,members:names(members),invites:names(invites),requests:names(requests),
        fighting:state === 'DANG DAU', challenge:challenge === 'Khong co' ? '' : challenge};
}

function parseDirectory(text) {
    const data = text.split(' ').slice(1), teams = [];
    for (let i = 0; i < data.length; i += 7) {
        const [name,leader,count,busy,invited,requested,sent] = data.slice(i,i+7);
        teams.push({name,leader,count:+count,busy:+busy,invited:+invited,requested:+requested,sent:+sent});
    }
    return teams;
}

function parseMatch(text) {
    const data = text.split(' ').slice(1);
    const sides = [0,1].map(() => {
        const name = data.shift(), count = +data.shift();
        const pilots = Array.from({length:count}, () => ({name:data.shift(),hp:+data.shift(),armor:+data.shift()}));
        return {name, pilots};
    });
    const [,number,pilot,remaining] = data;
    return {sides, number:+number, pilot, deadline: performance.now()+Number(remaining)};
}

async function sync(force = false) {
    const player = parseShip(await request('STATUS'));
    const squads = parseDirectory(await request('TEAM_LIST UI'));
    let mine, match;
    try {
        mine = player.squad === 'Chua co doi' ? null : parseTeam(await request('TEAM_INFO'));
        match = mine?.fighting ? parseMatch(await request('BATTLE_STATUS UI')) : null;
    } catch (error) {
        // A kick or the last hit can arrive between two status requests.
        if (dirty) return;
        throw error;
    }
    const signature = JSON.stringify([player, squads, mine, match && [match.sides,match.number,match.pilot]]);
    if (match && !battle) {
        page = 'battle';
        if (match.number === 1 && !combatLog.length) result = null;
        if (modal.open) modal.close();
    }
    ship = player;
    team = mine;
    directory = squads;
    battle = match;
    if (force || previous !== signature) render();
    if (modal.open && $('#inbox')) inbox();
    previous = signature;
}

function receive(line) {
    const [kind] = line.split(' ');
    if (kind === 'BATTLE_TURN') {
        const [,turn,,pilot] = line.split(' ');
        if (+turn === 1) { resetCombat(); result = null; }
        addCombat('Turn '+turn+' - '+pilot);
        refresh();
        return;
    }
    if (['BATTLE_PASS','BATTLE_TIMEOUT','BATTLE_SKIP'].includes(kind)) {
        const [,turn,pilot] = line.split(' ');
        addCombat('Turn '+turn+': '+pilot+({BATTLE_PASS:' passed',BATTLE_TIMEOUT:' ran out of time',BATTLE_SKIP:' unavailable'}[kind]));
        refresh();
        return;
    }
    let message = line;
    if (kind === 'BATTLE_START') {
        const start = line.match(/Doi '(\S+)' vs Doi '(\S+)' bat dau!/);
        if (start) message = `Battle started · ${start[1]} vs ${start[2]}`;
    } else if (kind === 'BATTLE_END') {
        const winner = line.match(/Doi '(\S+)' CHIEN THANG!/);
        result = {won: winner ? winner[1] === team?.name : null, winner:winner?.[1], message};
        previous = '';
        page = 'battle';
        modal.close();
        if (winner) beep(result.won ? 1040 : 160, .45);
    } else if (kind === 'BATTLE_HIT') {
        const hit = line.match(/: '([^']+)' \(Doi '[^']+'\) ban '([^']+)' \(Doi '[^']+'\) bang (\w+): Dam \d+, giap hap thu (\d+), HP -(\d+) -> HP (\d+)/);
        if (hit) message = recordHit(...hit.slice(1));
    } else if (kind === 'CHALLENGE') {
        const challenge = line.match(/Doi '(\S+)' \(Doi truong: \S+\) thach dau/);
        if (challenge) message = `${challenge[1]} challenged your squad.`;
    }
    else if (line.includes('TEAM_ACCEPT_INVITE')) message = `Invitation from ${line.split(' ').at(-1)}.`;
    else if (line.includes('TEAM_APPROVE')) message = `${line.split(' ').at(-1)} wants to join your squad.`;
    else if (line.includes('phe duyet')) message = 'Your squad request was approved.';
    else if (line.includes('xoa khoi')) message = `${line.startsWith('Ban ') ? 'You were' : line.split("'")[1] + ' was'} removed from the squad.`;
    else if (line.includes('gia nhap')) message = `${line.split("'")[1]} joined your squad.`;
    else if (line.includes('da roi')) message = `${line.split("'")[1]} left your squad.`;
    messages.unshift({text: message, time:new Date().toLocaleTimeString(), kind});
    messages.length = Math.min(50,messages.length);
    unread++;
    if (kind !== 'BATTLE_HIT') { toast(message); beep(800, .18); }
    if (ship) {
        header();
        if (modal.open && $('#inbox')) inbox();
    }
    refresh();
}

// Coalesce pushes while a transaction is running, without dropping the last update.
async function run(task, background = false) {
    if (running) {
        // Never lose a click to a periodic refresh or a push notification.
        if (running === 'sync' && !nextAction) { nextAction = task; connectionLabel(); }
        return;
    }
    running = background ? 'sync' : 'action';
    connectionLabel();
    try { await task(); }
    catch (error) {
        if ($('#auth-error')) $('#auth-error').textContent = error.message;
        else toast(error.message, true);
    } finally {
        running = false;
        connectionLabel();
        if (nextAction) {
            const next = nextAction;
            nextAction = null;
            if (session) run(next);
        } else if (dirty) {
            dirty = false;
            refresh();
        }
    }
}
function refresh() {
    if (running) { dirty = true; return; }
    if (ship && session) run(() => sync(), true);
}

function header() {
    const focused = document.activeElement?.closest('header button');
    const focusKey = focused?.dataset.action, focusValue = focused?.dataset.value;
    const pilot = ship ? `<div class="pilot">${sprite('fighter',shipColors)}<div><strong>${esc(ship.name)}</strong>
        <small>${team ? esc(team.name) : 'Solo pilot'}</small></div></div>
        ${go('chest',coins(ship.balance)+icon('plus'),'bank')}` : '';
    const fullscreen = document.fullscreenElement;
    $('header').innerHTML = pilot + `<div class="tools">
        ${ship ? tool('inbox','log','Notifications') : ''}
        ${tool('help','help','How to play')}
        ${tool('sound',sound ? 'sound' : 'mute',sound ? 'Mute sounds' : 'Enable sounds')}
        ${document.fullscreenEnabled ? tool('fullscreen',fullscreen ? 'shrink' : 'full',fullscreen ? 'Exit fullscreen' : 'Fullscreen') : ''}
        ${ship ? tool('logout','logout','Account and exit') : ''}
    </div>`;
    if (unread && ship) $('[data-action="inbox"]').classList.add('new');
    busyControls();
    if (focusKey) [...$('header').querySelectorAll('button')].find(b => b.dataset.action === focusKey && b.dataset.value === focusValue)?.focus({preventScroll:true});
}

function login() {
    const lost = !session && connection !== 'Connecting';
    return `<div class="entry">
        <h1>${logo}</h1>
        <div class="panel auth">
            <div class="tabs">
                ${btn('signin','Sign in',register ? '' : 'selected')}
                ${btn('register','Register',register ? 'selected' : '')}
            </div>
            <form id="account">
                <label>Username<span class="field">${icon('user')}<input name="username" placeholder="Enter username" autocomplete="username" maxlength="31" required></span></label>
                <label>Password<span class="field">${icon('lock')}<input type="password" name="password" placeholder="${register ? 'Create password' : 'Enter password'}"
                    autocomplete="${register ? 'new-password' : 'current-password'}" maxlength="31" required>${tool('eye','eye','Show password')}</span></label>
                <div id="auth-error" role="alert"></div>
                ${lost ? btn('connect',icon('refresh')+' Reconnect','primary') :
                    `<button class="primary" type="submit" ${session ? '' : 'disabled'}>${icon('play')}${register ? 'Create pilot' : 'Enter hangar'}</button>`}
            </form>
        </div>
    </div>`;
}

function meter(hp, max) {
    return `<div class="meter" role="meter" aria-label="Hull health" aria-valuenow="${hp}" aria-valuemin="0" aria-valuemax="${max}">
        <div style="width:${100*hp/max}%"></div></div>`;
}
function stat(key, title, value) {
    return `<div class="stat">${icon(key)}${title}<strong>${value}</strong></div>`;
}
function hangar() {
    return `<div class="panel deck">
        ${section('hangar','My ship',tool('refresh','refresh','Refresh ship'))}
        ${stat('heart','Hull',num(ship.hp)+' / '+num(ship.max)+' HP')}
        ${meter(ship.hp,ship.max)}
        ${stat('armor','Armor',num(ship.armor)+' · '+ship.layers+'/'+ship.maxLayers+' layers')}
        <div class="rule"></div>
        ${stat('ammo','30mm × '+ship.cannons, num(ship.ammo)+' rounds')}
        ${stat('laser','Laser × '+ship.lasers, num(ship.power)+' charges')}
        ${stat('missile','Missiles',ship.missiles+' / '+ship.maxMissiles)}
        <div class="actions">${btn('repair',icon('tool')+'Repair', '', '', ship.hp === ship.max || !!battle)}
        ${go('shop',icon('shop')+'Shop','primary')}</div>
        ${!ship.balance ? go('chest',icon('chest')+'Answer quizzes to earn coins','link') : ''}
        ${pending()}
    </div>`;
}

function pending() {
    const invites = directory.filter(t => t.invited);
    if (battle) return go('battle','Return to battle','hot');
    if (team?.challenge) return go('battle','Challenge from '+esc(team.challenge),'hot');
    if (team?.requests.length && team.leader === ship.name) return go('squad','Review join requests','hot');
    if (invites.length) return go('squad','View squad invitations','hot');
    return '';
}

function row(label, controls = '', extra = '') {
    return `<div class="row"><div>${label}${extra ? '<small>'+extra+'</small>' : ''}</div>${controls}</div>`;
}

function roster() {
    if (!team) return `<h3>Fly together</h3><p>Join a squad from the directory or lead a new squad of up to three pilots.</p>
        ${btn('create',icon('plus')+'Create squad','primary')}`;
    const lead = team.leader === ship.name;
    const room = team.members.length < 3 && !battle;
    return `<h3>${esc(team.name)} <small>${team.members.length}/3</small></h3>
        ${team.members.map(name => row(
            (name === team.leader ? icon('crown') : icon('user')) + esc(name) + (name === ship.name ? ' (you)' : ''),
            lead && name !== ship.name && !battle ? btn('kick','Remove','minor danger',name) : ''
        )).join('')}
        <div class="actions">${lead && room ? btn('invite', 'Invite pilot','primary') : ''}
        ${battle ? go('battle','In battle') : btn('leave','Leave','danger')}</div>
        ${team.requests.length ? '<h4>Join requests</h4>'+team.requests.map(name => row(esc(name),
            lead && room ? btn('approve','Approve','minor',name) : '')).join('') : ''}
        ${team.invites.length ? '<h4>Invited</h4><p>'+team.invites.map(esc).join(', ')+'</p>' : ''}
        ${team.challenge && !battle ? pending() : ''}`;
}

function teamsList(challenges) {
    const others = directory.filter(t => t.name !== team?.name).sort((a,b) => b.invited-a.invited);
    return others.map(t => {
        let control = '';
        if (t.busy) control = '<small>In battle</small>';
        else if (challenges) control = t.count !== team.members.length ? '<small>Different squad size</small>' : t.sent ? '<small>Sent</small>' :
            btn('challenge', `${t.count}v${t.count} challenge`,'minor',t.name, !ship.hp && team.members.length === 1);
        else if (!team) {
            if (t.count >= 3) control = '<small>Full</small>';
            else if (t.invited) control = btn('acceptInvite','Accept invite','minor primary',t.name);
            else if (t.requested) control = '<small>Requested</small>';
            else control = btn('join','Request','minor',t.name);
        }
        return row(esc(t.name),control,`${t.count}/3 · Led by ${esc(t.leader)}`);
    }).join('') || empty(challenges ? 'Waiting for another squad. A second pilot can create one in a separate tab.' :
        'No other squads yet. Create one or invite another pilot to play.');
}
function squads() {
    return `<div class="panel wide">${section('squad','Squads',tool('refresh','refresh','Refresh squads'))}
        <div class="columns"><div>${roster()}</div><div><h3>Directory</h3>${teamsList(false)}</div></div></div>`;
}

function chests() {
    return `<div class="panel wide">${section('chest','Quiz chests')}
        <p>Answer networking questions to earn coins. Questions rotate without repeats until the tier is exhausted.</p>
        ${question ? btn('resume','Resume '+tiers[question.tier][0]+' question','link') : ''}
        <div class="chests">${Object.entries(tiers).map(([key,[name,reward,palette]]) =>
            btn('open',`${sprite('crate',palette)}<h3>${name}</h3>${coins(reward)}<span>${{BRONZE:"Easy",SILVER:"Intermediate",GOLD:"Advanced"}[key]}</span>`,'crate '+key,key,!!question)
        ).join('')}</div></div>`;
}

function quiz() {
    const {tier,text,reward} = question;
    const parts = text.match(/^(.*?)\s*\((A\..*?)\)$/);
    const options = parts?.[2].split(' / ');
    const choices = options?.length > 1;
    dialog(tiers[tier][0]+' chest '+coins(reward),`<p class="question" lang="vi">${esc(choices ? parts[1] : text)}</p>
        ${choices ? `<div class="choices">${options.map(o => btn('answer',esc(o),'',o[0])).join('')}</div>` :
        `<form id="answer"><input name="value" placeholder="Your answer" aria-label="Your answer" maxlength="63" autocomplete="off" required>
        <button class="primary">Submit answer</button></form>`}`);
}

function shop() {
    const closed = ship.hp === ship.max || !!battle;
    return `<div class="panel wide">${section('shop','Ship shop',btn('repair',icon('tool')+'Repair','minor','',closed))}
        <div class="capacity"><span>${ship.cannons+ship.lasers}/4 cannons</span><span>${ship.layers}/2 armor layers</span>
        <span>${ship.missiles}/4 missiles</span><span>${ship.hp} HP</span></div>
        <p class="shop-tip">Review equipment effects and confirm the price before buying. Repair: 1 coin per HP.</p><div class="products">${prices.map(([key,image,label,desc,cost]) => {
            const full = (key === 'LASER' && ship.cannons+ship.lasers >= 4) ||
                (key === 'MISSILE' && ship.missiles >= ship.maxMissiles) ||
                (key.startsWith('ARMOR') && ship.layers >= ship.maxLayers);
            const reason = battle && key.startsWith('ARMOR') ? 'After battle' :
                full ? 'Slots full' : key === 'POWER' && !ship.lasers ? 'Needs laser' :
                cost > ship.balance ? 'Need coins' : '';
            return `<div class="product ${key}">${icon(image)}
                <div><h3>${label}</h3><small>${desc}</small></div>
                ${btn('buy',(reason || 'Buy')+' '+coins(cost),'minor',key, !!reason)}</div>`;
        }).join('')}</div>${go('chest',icon('chest')+'Earn coins','link')}</div>`;
}

function repair() {
    const max = Math.min(ship.max-ship.hp,ship.balance);
    dialog('Repair hull',`<p>${ship.hp} / ${ship.max} HP · 1 coin per HP</p>
        ${max ? `<form id="repair"><label>HP to restore<input type="number" name="value" min="1" max="${max}" value="${max}" required></label>
        <button class="primary">Repair <span id="cost">${coins(max)}</span></button></form>` :
        '<p>Earn coins from a quiz chest first.</p>'+go('chest','Open chests','primary')}`);
}

function lobby() {
    const lead = team?.leader === ship.name;
    const challenge = team?.challenge;
    const rivalSize = directory.find(t => t.name === challenge)?.count;
    const mismatch = challenge && rivalSize !== team?.members.length;
    return `<div class="panel wide">${section('battle','Battle',tool('refresh','refresh','Refresh challenges'))}
        ${result ? `<div class="outcome ${result.won ? 'won' : ''}"><h3>${result.won === null ? 'Match cancelled' : result.won ? 'Victory!' : 'Defeat'}</h3><p>${result.winner ? 'Winning squad: '+esc(result.winner) : 'No winning squad'}${result.message.includes('dau hang') ? ' - surrender' : result.message.includes('bo cuoc') ? ' - forfeit' : ''}</p>
            <div class="summary-grid"><span>Hits <strong>${combatStats.hits}</strong></span><span>Hull damage <strong>${combatStats.hp}</strong></span><span>Armor absorbed <strong>${combatStats.armor}</strong></span><span>Ships disabled <strong>${combatStats.disabled}</strong></span></div>
            <small>Observed since joining this match. ${result.won && result.message.includes('+1000 coin') ? 'Victory reward: 1,000 coins.' : ''}</small>
            ${btn('dismissResult','Dismiss summary','minor')}</div>` : ''}
        ${!ship.hp ? `<p>Your ship is disabled. Repair the hull before flying again.</p>${btn('repair','Repair hull','primary')}` : ''}
        ${!team ? '<p>Join or create a squad for 1v1, 2v2 or 3v3 battles.</p>'+go('squad','Find a squad','primary') :
        `<p>Match mode: <strong>${team.members.length}v${team.members.length}</strong>. All pilots must be online and have HP before starting.</p>${challenge ? `<div class="challenge"><h3>Challenge from ${esc(challenge)}</h3>
            ${mismatch ? '<p>Squad sizes no longer match.</p>' : ''}${lead ? `<div class="actions">${btn('accept','Accept','primary',challenge,!!mismatch)}${btn('decline','Decline','danger',challenge)}</div>` : ''}</div>` : ''}
            ${lead ? `<h3>Rival squads</h3>${teamsList(true)}` :
            `<p>${esc(team.leader)} leads your squad and manages challenges. You’ll enter battle together when a challenge is accepted.</p>${go('shop','Equip ship')}`}`}
    </div>`;
}

function arena() {
    if (!battle) return lobby();
    const mine = battle.sides.find(side => side.name === team.name);
    const rival = battle.sides.find(side => side !== mine);
    const myTurn = battle.pilot === ship.name && performance.now() < battle.deadline;
    if (!rival.pilots.some(p => p.name === target && p.hp))
        target = rival.pilots.find(p => p.hp)?.name;
    function sideView(side, enemy) {
        const palette = enemy ? ['#5c2549','#ac3750','#ff8056','#ffe8ce','#ffca39'] : shipColors;
        const fx = impact && performance.now() < impact.until ? impact : null;
        return `<div class="${enemy ? 'enemy' : ''}"><h3>${esc(side.name)}</h3>
            ${side.pilots.map(p => {
                const hit = fx?.victim === p.name, fired = fx?.source === p.name;
                const indicator = hit ? `<span class="damage-fx" aria-hidden="true">-${fx.hp} HP${fx.armor ? ' / -'+fx.armor+' ARM' : ''}</span>` : '';
                return btn('target', `${sprite('fighter',palette)}<span><strong>${esc(p.name)}</strong>${meter(p.hp,1000)}
                <small>${p.hp ? p.hp+' HP · '+p.armor+' armor' : 'Disabled'}</small></span>${indicator}`,
                'pilot-card '+(p.name === target ? 'focus ' : '')+(p.name === battle.pilot ? 'active-pilot ' : '')+(!p.hp ? 'disabled-ship ' : '')+(hit ? 'hit-fx ' : '')+(fired ? 'fire-fx ' : ''),p.name,!enemy || !p.hp);
            }).join('')}</div>`;
    }
    return `<div class="panel wide arena">${section('battle','Live battle',tool('refresh','refresh','Refresh battle'))}
        <div class="turn-banner ${myTurn ? 'your-turn' : ''}"><div><small>TURN ${battle.number} | Active: ${esc(battle.pilot)}</small><strong>${myTurn ? 'YOUR TURN — choose a weapon' : 'Waiting for '+esc(battle.pilot)}</strong></div><strong id="turn-clock" aria-label="Seconds remaining">${Math.max(0,Math.ceil((battle.deadline-performance.now())/1000))}s</strong></div>
        <div class="columns">${sideView(mine,false)}${sideView(rival,true)}</div>
        <p>${ship.hp ? 'Target · <strong>'+esc(target)+'</strong>' : 'Ship disabled · Spectating'}</p>
        <div class="attacks">${[
            ['CANNON30','ammo','30mm',200,ship.ammo],
            ['LASER','laser','Laser',400,ship.lasers && ship.power],
            ['MISSILE','missile','Missile',950,ship.missiles]
        ].map(([code,image,name,damage,left]) =>
            btn('fire',`${icon(image)}${name} × ${left}<small>${damage} DMG</small>`,'',code,!myTurn || !ship.hp || !left || !target)
        ).join('')}</div>
        <div class="actions">${btn('pass','Pass turn','minor','',!myTurn)}${team.leader === ship.name ? btn('surrender','Surrender','minor danger') : ''}</div>
        <div class="combat-feed" aria-label="Recent battle events"><h3>Battle log</h3>
            ${combatLog.slice(0,6).map(text=>`<p>${esc(text)}</p>`).join('') || '<p>Select a rival ship to attack.</p>'}</div>
    </div>`;
}

function render() {
    const focused = document.activeElement;
    const focusKey = focused?.dataset?.action, focusValue = focused?.dataset?.value;
    const focusRegion = focused?.closest('header, main, nav')?.tagName.toLowerCase();
    const views = {hangar,squad:squads,chest:chests,shop,battle:arena};
    document.body.dataset.screen = ship ? page : 'entry';
    header();
    $('main').innerHTML = ship ? views[page]() : login();
    $('nav').innerHTML = ship ? Object.entries(pages).map(([key,label]) =>
        go(key,icon(key)+label,(key === page ? 'selected' : '')+
            (key === 'battle' && (battle || team?.challenge) || key === 'squad' &&
            (directory.some(t=>t.invited) || team?.requests.length) ? ' new' : ''))).join('') : '';
    $('nav').querySelector('[data-value="'+page+'"]')?.setAttribute('aria-current','page');
    document.querySelectorAll('.pilot-card:not(:disabled)').forEach(b => b.setAttribute('aria-pressed',String(b.dataset.value === target)));
    connectionLabel();
    if (focusRegion && focusKey && !modal.open) {
        const match = [...document.querySelectorAll(focusRegion+' button[data-action]')].find(b => b.dataset.action === focusKey && b.dataset.value === focusValue && !b.disabled);
        match?.focus({preventScroll:true});
    }
}
function inbox() {
    unread = 0;
    header();
    dialog('Notifications',`<div id="inbox">${pending()}${messages.map(m =>
        `<div class="note"><small>${m.time}</small>${esc(m.text)}</div>`).join('') || empty('No messages yet.')}</div>`);
}
function howTo() {
    dialog('How to play',`<div class="guide">
        <h3>${icon('chest')} Earn coins</h3><p>Answer the Vietnamese networking quizzes in Chests. Bronze pays 150, Silver 500 and Gold 2,000 coins.</p>
        <h3>${icon('shop')} Equip your ship</h3><p>Start with 1,000 HP and 50 rounds. Buy supplies in the shop. Armor absorbs damage before your hull. A repair costs one coin per HP.</p>
        <h3>${icon('squad')} Form a squad</h3><p>Create a squad or ask to join one. Leaders can invite pilots, approve requests and challenge rival squads. To play locally, sign in with a second account in another tab.</p>
        <h3>${icon('battle')} Win a battle</h3><p>Each team alternates one pilot at a time. You have 12 seconds to choose a target and attack or pass. Missed turns pass automatically. Use the shop or earn coins if you run out. Disable every rival ship to win. Repair and buy armor after the match.</p><h3>Keyboard</h3><p>Use 1-5 to switch pages, Q/W/E to fire, P to pass, Tab to navigate, and Escape to close dialogs.</p></div>`);
}
function promptName(action, label, placeholder, submit) {
    dialog(label,`<form id="name" data-action="${action}"><input name="value" maxlength="31" required autocomplete="off" placeholder="${placeholder}" aria-label="${placeholder}">
        <button class="primary">${submit}</button></form>`);
}

function confirmAction(label, detail, action, value = '') {
    dialog(label,`<p>${detail}</p><div class="actions">${btn('close','Cancel')}${btn(action,'Confirm','primary',value)}</div>`);
}
function checked(value) {
    if (!value || /\s/.test(value) || new TextEncoder().encode(value).length > 31)
        throw Error('Use 1–31 bytes without spaces.');
    return value;
}

async function change(command, notice) {
    const reply = await request(command);
    if (command.startsWith('ATTACK ')) recordOwnHit(reply);
    modal.close();
    await sync(true);
    if (notice) toast(notice);
}
async function answer(value) {
    if (!value.trim()) throw Error('Enter your answer first.');
    const reply = await request('CHEST_ANSWER '+value);
    const {tier,reward} = question;
    question = null;
    await sync(true);
    const won = reply.includes('+'+reward+' coin');
    beep(won ? 980 : 160,.3);
    dialog(won ? 'Correct!' : 'Incorrect',`<div class="prize">${sprite('crate',tiers[tier][2])}
        <p>${won ? 'You earned '+coins(reward) : 'No coins this time. Try another question.'}</p></div>
        <div class="actions">${btn('close','Back') }${btn('open','Play again','primary',tier)}</div>`);
}

const commands = {
    join:['TEAM_REQUEST','Request sent.'], acceptInvite:['TEAM_ACCEPT_INVITE','Joined squad.'],
    approve:['TEAM_APPROVE','Pilot approved.'], remove:['TEAM_KICK','Pilot removed.'],
    challenge:['CHALLENGE_SEND','Challenge sent.'], accept:['CHALLENGE_ACCEPT'],
    decline:['CHALLENGE_DECLINE','Challenge declined.'], leaveNow:['TEAM_LEAVE','Left squad.']
};
async function action(key, value) {
    if (Object.hasOwn(commands,key)) {
        const [cmd, notice] = commands[key];
        await change((cmd+' '+value).trim(),notice);
        return;
    }
    switch (key) {
        case 'page': modal.close(); page = value; render(); window.scrollTo(0,0); await sync(); break;
        case 'refresh': await sync(true); toast('Up to date.'); break;
        case 'open': {
            if (question) { quiz(); break; }
            const [,tier,reward,text] = (await request('CHEST_OPEN '+value)).split('|');
            question = {tier,reward:+reward,text};
            render(); quiz(); break;
        }
        case 'answer': await answer(value); break;
        case 'buyNow': await change('SHOP_BUY '+value,prices.find(p => p[0] === value)[2]+' purchased.'); break;
        case 'target': target = value; render(); break;
        case 'dismissResult': result = null; render(); break;
        case 'fire': await change('ATTACK '+target+' '+value); break;
        case 'pass': await change('BATTLE_PASS'); break;
        case 'surrenderNow': await change('BATTLE_SURRENDER'); break;
        case 'signout': await request('LOGOUT'); reset(); break;
        case 'quit': {
            // QUIT closes the event stream as well as the game socket.
            stream.onerror = null;
            try { await request('QUIT'); } finally { offline(); }
            break;
        }
    }
}

document.addEventListener('click', event => {
    const button = event.target.closest('button[data-action]');
    if (!button || button.disabled) return;
    const {action:key,value} = button.dataset;
    if (locked() && !['close','help','sound','fullscreen'].includes(key)) return;
    if (key !== 'sound') beep();
    switch (key) {
        case 'help': howTo(); break;
        case 'close': modal.close(); break;
        case 'connect': connect(); render(); break;
        case 'signin': case 'register': {
            if (register === (key === 'register')) break;
            const name = $('#account input').value;
            register = !register;
            render(); $('#account input').value = name; break;
        }
        case 'eye': {
            const input = $('#account input[name=password]');
            const show = input.type === 'password';
            input.type = show ? 'text' : 'password';
            button.innerHTML = icon(show ? 'hidden' : 'eye');
            button.title = show ? 'Hide password' : 'Show password';
            button.setAttribute('aria-label',button.title); break;
        }
        case 'sound': sound = !sound; localStorage.sound = sound ? 'on' : 'off'; header(); beep(); break;
        case 'fullscreen': (document.fullscreenElement ? document.exitFullscreen() :
            document.documentElement.requestFullscreen()).catch(() => toast('Fullscreen unavailable.',true)); break;
        case 'inbox': inbox(); break;
        case 'logout': dialog('Pilot account',`<p>Signed in as <strong>${esc(ship.name)}</strong></p>
            <div class="actions">${btn('signout','Sign out','primary')}${btn('quit','Disconnect')}</div>`); break;
        case 'create': promptName('TEAM_CREATE','Create squad','Squad name','Create'); break;
        case 'invite': promptName('TEAM_INVITE','Invite pilot','Pilot username','Send invite'); break;
        case 'kick': confirmAction('Remove pilot?',`Remove ${esc(value)} from your squad?`,'remove',value); break;
        case 'leave': confirmAction('Leave squad?',team.members.length === 1 ? 'This will disband your squad.' :
            team.leader === ship.name ? esc(team.members[1])+' will become leader.' : esc(team.name),'leaveNow'); break;
        case 'resume': quiz(); break;
        case 'repair': repair(); break;
        case 'buy': {
            const [, , label, desc, cost] = prices.find(p => p[0] === value);
            confirmAction('Purchase '+label+'?',esc(desc)+'<br>Price: '+coins(cost)+'<br>Balance after purchase: '+coins(ship.balance-cost),'buyNow',value);
            break;
        }
        case 'surrender': confirmAction('Surrender?', 'Your squad will lose the match.', 'surrenderNow'); break;
        default: {
            const currentTurn = battle?.number, chosenTarget = target;
            run(() => {
                if (key === 'fire' || key === 'pass') {
                    if (!battle || battle.number !== currentTurn || battle.pilot !== ship.name || performance.now() >= battle.deadline) return;
                    if (key === 'fire') return change('ATTACK '+chosenTarget+' '+value);
                }
                return action(key,value);
            });
        }
    }
});

document.addEventListener('submit', event => {
    event.preventDefault();
    if (locked()) return;
    const form = event.target;
    const data = new FormData(form), value = data.get('value');
    beep();
    run(async () => {
        if (form.id === 'account') {
            const name = checked(data.get('username'));
            if (name.startsWith('#')) throw Error('Choose a username that does not start with #.');
            const args = name+' '+checked(data.get('password'));
            if (register) await request('REGISTER '+args);
            await request('LOGIN '+args);
            await sync(true);
        }
        if (form.id === 'name') await change(form.dataset.action+' '+checked(value),
            form.dataset.action === 'TEAM_CREATE' ? 'Squad created.' : 'Invitation sent.');
        if (form.id === 'answer') await answer(value);
        if (form.id === 'repair') await change('SHIP_REPAIR '+Number(value),'Hull repaired.');
    });
});
document.addEventListener('keydown', event => {
    if (!ship || modal.open || event.repeat || event.altKey || event.ctrlKey || event.metaKey ||
        event.target.closest('input,textarea,select,[contenteditable]')) return;
    const key = event.key.toLowerCase();
    const navPage = Object.keys(pages)[Number(key)-1];
    const weapons = {q:'CANNON30',w:'LASER',e:'MISSILE'};
    const button = navPage && /^[1-5]$/.test(key) ? $('nav [data-value="'+navPage+'"]') :
        page === 'battle' && weapons[key] ? $('[data-action="fire"][data-value="'+weapons[key]+'"]') :
        page === 'battle' && key === 'p' ? $('[data-action="pass"]') : null;
    if (button && !button.disabled) { event.preventDefault(); button.click(); }
});
document.addEventListener('input', event => {
    if ($('#auth-error')) $('#auth-error').textContent = '';
    if (event.target.closest('#repair')) $('#cost').innerHTML = coins(Number(event.target.value));
});
document.addEventListener('fullscreenchange',header);
modal.addEventListener('close',() => document.body.append($('#toast')));
window.addEventListener('pagehide', () => stream?.close());
window.addEventListener('pageshow', e => { if (e.persisted) { offline(); connect(); } });
setInterval(() => {
    if (!document.hidden && ship && (page === 'squad' || page === 'battle' || battle)) refresh();
}, 4500);
setInterval(() => {
    const clock = $('#turn-clock');
    if (!clock || !battle) return;
    const left = Math.max(0,Math.ceil((battle.deadline-performance.now())/1000));
    clock.textContent = left+'s';
    if (!left) document.querySelectorAll('[data-action="fire"],[data-action="pass"]').forEach(b => b.disabled = true);
}, 200);
render();
connect();
