import {title, icon, sprite} from './art.js';
import {$, btn, coins, empty, esc, findSame, focusedKey, go, meter, num, paint, row, section, stat, tool, who} from './ui.js';
import {blockers, describeEvent, explain, listBlockers, notices, parseBattle, parseDirectory, parseHistory, parseLeaderboard,
    parseLog, parseRecord, parseShip, parseShop, parseStats, parseTeam, translate} from './protocol.js';
import {outcome, recordsPage, resultCard} from './records.js';

const modal = $('dialog');
const logo = title();
const pages = {hangar:'Hangar', squad:'Squads', chest:'Chests', shop:'Shop', battle:'Battle', records:'Records'};
const tiers = {
    BRONZE: ['Bronze', 'Easy', ['#742e28','#b75429','#ee9143','#ffdf89']],
    SILVER: ['Silver', 'Intermediate', ['#333867','#616fad','#a8bbe8','#f1feff']],
    GOLD: ['Gold', 'Advanced', ['#943d15','#ee8215','#ffca1d','#ffff94']]
};
const ownColors = ['#22235e','#4766be','#b4ccff','#fff','#2ae6ff'];
const rivalColors = ['#5c2549','#ac3750','#ff8056','#ffe8ce','#ffca39'];
const SEAT_MS = 30000;          // Server giu cho trong tran bang nay lau (RECOVERY_MS)
const OFFER_MS = 60000;         // Loi moi, don xin va thach dau het han sau bang nay lau (LOBBY_TTL_MS)
const LAST_SHOT_MS = 1600;      // Cho hieu ung cua phat ban quyet dinh chay xong roi moi hien ket qua
const SILENCE_MS = 9000;        // Cong web gui moi giay mot nhip; im lang lau hon: luong su kien da chet
const RELEASED = 'Your seat was released. Please sign in again.';

// Trinh duyet chan cookie thi cam luon hai kho nay: van choi duoc, chi la khong nho gi khi tai lai trang
function store(kind) {
    try { return window[kind]; } catch { return {}; }
}
const memory = store('localStorage'), tabMemory = store('sessionStorage');

let page = 'hangar', register = false, problem = '', sound = memory.sound !== 'off', audio, toastTimer;
let ship, team, directory = [], battle, log, target, question, result, waiting = [], catalog;
let records = {metric:'WINS', everyone:false};
let messages = [], unread = 0;

/* === Am thanh, thong bao, hop thoai === */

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
    const node = $('#toast'), home = modal.open ? modal : document.body;
    if (node.parentNode !== home) home.append(node);
    node.textContent = message;
    node.className = error ? 'visible error' : 'visible';
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => node.className = node.textContent = '', 4000);
    if (error) beep(135, .25);
}

let opener;
function dialog(label, body) {
    const update = modal.open && $('#dialog-title').textContent === label;
    if (!modal.open) opener = focusedKey(document);
    const note = $('#toast');
    document.body.append(note);         // paint() bo het noi dung cu cua hop thoai
    if (!update) paint(modal,'');       // chu go do o hop thoai truoc khong thuoc ve hop thoai nay
    paint(modal, `<div class="section"><h2 id="dialog-title">${label}</h2>${tool('close','close','Close')}</div>${body}`);
    modal.append(note);                 // nam san o day: trinh doc man hinh hay bo sot vung thong bao vua duoc them vao
    if (update) return;
    if (!modal.open) modal.showModal();
    (modal.querySelector('input') ?? modal.querySelector('.primary') ?? modal.querySelector('button')).focus();
}
modal.addEventListener('close', () => {
    document.body.append($('#toast'));
    // Nut da mo hop thoai co the vua duoc ve lai, khi do trinh duyet khong tu tra focus ve duoc
    const focused = document.activeElement;
    if (focused === document.body || modal.contains(focused)) (findSame(document,opener) ?? $('main')).focus({preventScroll:true});
});

/* === Ket noi === */

/*
 * Cho cua phi cong tren server: {ticket, stale: cac phien cu tren cong web co the chua dong, until: han giu cho}.
 * Ve chi nam trong bo nho cua the. No vao sessionStorage dung luc trang dong lai va duoc lay ra ngay khi trang mo,
 * nen mot the nhan ban (trinh duyet chep ca sessionStorage) khong bao gio tranh cho voi the goc.
 */
let seat = JSON.parse(tabMemory.seat ?? 'null');
delete tabMemory.seat;
if (seat?.until < Date.now()) seat = null;
if (seat) {
    page = seat.page;
    result = seat.result && {...readResult(seat.result), shown:true};
}

let stream, session, flight, retryTimer, heard = 0, serial = 0;
let status = 'Connecting…', full = false, closed = false;
const signedIn = () => session && seat && !seat.until;

class Lost extends Error {}         // Khong biet lenh da toi server hay chua
class Refused extends Error {}      // Server (hoac trang) tu choi, kem ly do de noi voi nguoi choi

function connect() {
    clearTimeout(retryTimer);
    stream?.close();
    heard = Date.now();
    const current = stream = new EventSource('/events');
    current.onmessage = event => {
        if (stream !== current) return;
        heard = Date.now();
        const data = JSON.parse(event.data);
        if (data.beat) fetch('/alive',{method:'POST',headers:{'X-Session':session}}).catch(() => {});
        else if (data.message) receive(data.message);
        else if (data.id) opened(data.id);
        else {
            full = true;
            offline('Too many tabs');
        }
    };
    current.onerror = () => { if (stream === current) offline(); };
}

async function opened(id) {
    session = id;
    full = false;
    status = seat ? 'Restoring your seat…' : 'Server online';
    render();
    while (session === id && seat) {
        try {
            const reply = await request('RESUME '+seat.ticket);
            seat = {ticket:reply.split(' ')[1], stale:[], until:0};
            status = 'Server online';
            return run(enter);
        } catch (error) {
            // 401: cho da mat, vi du sau khi may ngu day. Con lai la server tuong ket noi cu dang song: hoi lai moi
            // giay cho toi khi het han giu cho.
            if (error.code === '401' && seat) seat.until = 0;
            else if (error instanceof Refused) await new Promise(resolve => setTimeout(resolve,1000));
        }
        if (session === id && Date.now() > seat?.until) forget(RELEASED);
    }
}

function offline(reason = 'Server offline') {
    clearTimeout(retryTimer);
    stream?.close();
    stream = null;
    flight?.abort();
    if (seat && session) {
        seat.stale.push(session);
        // May vua ngu day: cho cua phi cong co the da het han tu lau, du trang vua moi nhan ra
        seat.until ||= Math.min(Date.now()+SEAT_MS, heard+SILENCE_MS+SEAT_MS);
    }
    if (ship) modal.close();
    session = queued = ship = team = battle = question = null;
    status = closed ? 'Disconnected' : seat ? 'Reconnecting…' : reason;
    if (!closed) retryTimer = setTimeout(connect, seat ? 1000 : 2000);
    if (seat && Date.now() > seat.until) forget(RELEASED);
    else render();
}

// Tro ve man hinh dang nhap; khong con gi cua phi cong cu o lai
function forget(message = '') {
    seat = ship = team = battle = log = question = result = null;
    records = {metric:'WINS', everyone:false};
    messages = [];
    unread = 0;
    waiting = [];
    page = 'hangar';
    problem = message;
    if (session) status = 'Server online';
    modal.close();
    render();
}

window.addEventListener('pagehide', () => {
    if (seat) tabMemory.seat = JSON.stringify({...seat, stale:[...seat.stale,session].filter(Boolean),
        until:seat.until || Date.now()+SEAT_MS, page, result:result?.row});
    seat = null;
    stream?.close();
});
window.addEventListener('pageshow', event => { if (event.persisted) location.reload(); });

// Moi lenh chi gui dung mot lan. Mat phan hoi: noi lai va doc trang thai moi, khong gui lai lenh.
async function request(command) {
    const id = session, controller = flight = new AbortController();
    if (!id) throw new Lost();
    const headers = {'X-Session':id, 'X-Command':++serial};
    if (command.startsWith('RESUME ')) headers['X-Previous-Session'] = seat.stale.join();
    const timer = setTimeout(() => controller.abort(), /^(LOGIN|REGISTER) /.test(command) ? 32000 : 8000);
    let line;
    try {
        const response = await fetch('/command',{method:'POST',headers,body:command,signal:controller.signal});
        if (response.ok) line = await response.text();
    } catch { /* Khong co `line`: xu ly nhu mat ket noi */ }
    clearTimeout(timer);
    if (session !== id) throw new Lost();
    if (!line) {
        offline();
        throw new Lost();
    }
    const text = line.slice(4);
    if (/^(CHALLENGE_|REMATCH)/.test(command)) waiting = blockers(text);
    if (line[0] === '2') return text;
    const {text:message, harmless} = explain(text);
    throw Object.assign(new Refused(message),{harmless, code:line.slice(0,3)});
}

/* === Thu tu cong viec: mot ket noi, moi luc mot giao dich === */

let running = '', dirty = false, queued = null;
const locked = () => running === 'action' || !!queued;

async function run(task) {
    if (running) {
        queued = task;      // Cu bam trung luc trang dang tu lam moi khong bi mat: no chay ngay sau do
        return showStatus();
    }
    running = task === sync ? 'sync' : 'action';
    showStatus();
    try { await task(); }
    catch (error) {
        if (error instanceof Refused && ship) {
            toast(error.message,!error.harmless);
            dirty = true;   // Bi tu choi thuong la vi man hinh da cu
        } else if (error instanceof Refused || (error instanceof Lost && !seat && !closed)) {
            problem = error.message || problem || 'The connection was lost. Please try again.';
            render();
        } else if (!(error instanceof Lost)) {
            console.error(error);
            toast('Something went wrong. Reload the page.',true);
        }
    }
    running = '';
    showStatus();
    const next = queued ?? (dirty && signedIn() && sync);
    queued = null;
    if (next) run(next);
}
function refresh() {
    if (running) dirty = true;
    else if (signedIn()) run(sync);
}

async function enter() {
    catalog = parseShop(await request('SHOP_LIST'));
    await sync();
}

// Doc lai toan bo trang thai tu server; moi thong bao day chi la loi nhac goi ham nay
async function sync() {
    dirty = false;
    let player, mine = null, match = null, history, squads = directory;
    try {
        player = parseShip(await request('STATUS'));
        if (player.squad) mine = parseTeam(await request('TEAM_INFO'));
        if (mine?.fighting) {
            const asked = performance.now();
            match = parseBattle(await request('BATTLE_STATUS UI'));
            const answered = performance.now();
            match.deadline = answered+match.left-(answered-asked)/2;
            history = parseLog(await request('BATTLE_LOG'));
        }
        if (!match || page === 'squad') squads = parseDirectory(await request('TEAM_LIST UI'));
        if (page === 'records') Object.assign(records,{
            stats:parseStats(await request('STATS')),
            board:parseLeaderboard(await request('LEADERBOARD '+records.metric+' 10')),
            history:parseHistory(await request('HISTORY 16'+(records.everyone ? ' *' : '')))
        });
    } catch (error) {
        if (!(error instanceof Refused)) throw error;
        setTimeout(refresh,200);    // Bi xoa khoi doi, hoac tran vua ket thuc, giua hai lenh
        return;
    }
    if (battle && !match && !result) return;    // Tran vua xong: cho ket qua cua no, di theo luong su kien nen co the toi sau
    // Nhat ky cua tran vua xong: chi hoi mot lan, va doi co the da giai tan nen khong con nhat ky nao
    if (!match && result && !result.events) {
        history = await request('BATTLE_LOG').then(parseLog,error => { if (error instanceof Lost) throw error; });
        Object.assign(result,history?.match === result.id ? history : {events:[], total:0});
    }
    const missed = history && log?.match === history.match ? history.total-log.total : 0;
    const news = missed ? history.events.slice(-missed).slice(-3) : [];
    const speech = news.map(describeEvent);
    const entered = match && match.id !== battle?.id, nextTurn = match && (entered || match.turn !== battle.turn);
    const finished = !match && result && !result.shown;

    ship = player;
    if (finished && result.outcome === 'VICTORY' && battle?.id === result.id && result.events.length)
        await showLastShot(news.length ? news : result.events.slice(-1),history);
    if (match || !(mine?.challenges.length || squads.some(t => t.sent))) waiting = [];
    if (match && match.id !== result?.id) result = null;
    if (finished) {
        result.shown = true;
        speech.push(outcome(result,player.name));
        beep(outcome(result,player.name) === 'Victory!' ? 1040 : 160,.45);
    }
    if (entered || finished) {
        page = 'battle';
        modal.close();
        window.scrollTo(0,0);
    }
    team = mine;
    battle = match;
    directory = squads;
    log = history ?? log;
    render();
    if (modal.open && $('#inbox')) inbox();
    if (match) showEffects(news);
    if (nextTurn) {
        const own = match.pilot === ship.name;
        if (own) beep(880,.12);
        if (own && (page !== 'battle' || modal.open)) toast('Your turn.');
        else speech.push(own ? 'Your turn.' : match.pilot+' is next.');
    }
    if (speech.length) $('#live').textContent = speech.join(' ');
}

// Tran dau ket thuc ngay voi phat ban ha con tau cuoi cung: cho nguoi choi thay no truoc khi hien ket qua
async function showLastShot(news, history) {
    const id = session;
    for (const pilot of battle.sides.flatMap(side => side.pilots)) pilot.hp = result.pilots.find(({name}) => name === pilot.name).hp;
    Object.assign(battle,{over:true, ended:true, deadline:0});
    log = history;
    page = 'battle';
    modal.close();
    render();
    showEffects(news);
    await new Promise(resolve => setTimeout(resolve,LAST_SHOT_MS));
    if (session !== id) throw new Lost();
}

function readResult(line) {
    return {...parseRecord(line), row:line};
}
function receive(line) {
    if (line.startsWith('BATTLE_RESULT ')) result = readResult(line.slice(14));
    const notice = translate(notices,line);
    if (notice) {
        messages.unshift({text:notice.text, time:new Date().toLocaleTimeString()});
        messages.length = Math.min(50,messages.length);
        unread++;
        toast(notice.text);
        beep(800,.18);
    }
    refresh();
}

/* === Khung trang === */

function showStatus() {
    if ($('#status').textContent !== status) $('#status').textContent = status;
    $('footer').classList.toggle('online',!!session);
    document.body.classList.toggle('working',locked());
    $('main').setAttribute('aria-busy',String(locked()));
    $('#account [type=submit]')?.setAttribute('aria-disabled',String(!session));
}

function header() {
    const pilot = ship ? `<div class="pilot">${sprite('fighter',ownColors)}<div><strong>${esc(ship.name)}</strong>
        <small>${team ? esc(team.name) : 'Solo pilot'}</small></div></div>
        ${btn('page',coins(ship.balance)+icon('plus'),'bank','chest',false,`aria-label="${num(ship.balance)} coins, open chests to earn more"`)}` : '';
    const fullscreen = document.fullscreenElement;
    paint($('header'),pilot+`<div class="tools">
        ${ship ? tool('inbox','log',unread ? 'Notifications: '+unread+' new' : 'Notifications') : ''}
        ${tool('help','help','How to play')}
        ${tool('sound',sound ? 'sound' : 'mute',sound ? 'Mute sounds' : 'Enable sounds')}
        ${document.fullscreenEnabled ? tool('fullscreen',fullscreen ? 'shrink' : 'full',fullscreen ? 'Exit fullscreen' : 'Fullscreen') : ''}
        ${ship ? tool('logout','logout','Account and exit') : ''}
    </div>`);
    $('[data-action="inbox"]')?.classList.toggle('new',unread > 0);
}

function render() {
    const views = {hangar,squad:squads,chest:chests,shop,battle:arena,records:() => recordsPage(records,ship.name)};
    document.body.dataset.screen = ship ? page : 'entry';
    document.title = (ship && battle?.pilot === ship.name && !battle.over ? 'Your turn · ' : '')+(ship ? pages[page]+' · ' : '')+'Space Squadron';
    header();
    paint($('main'),ship ? views[page]() : login());
    const alerts = {battle:battle ? 'in progress' : team?.challenges.length && 'new challenge',
        squad:directory.some(t => t.invited) ? 'new invitation' : team?.requests.length && 'new join request'};
    paint($('nav'),ship ? Object.entries(pages).map(([key,label]) => btn('page',icon(key)+label,
        (key === page ? 'selected ' : '')+(alerts[key] ? 'new' : ''),key,false,
        (key === page ? 'aria-current="page" ' : '')+(alerts[key] ? `aria-label="${label}, ${alerts[key]}"` : ''))).join('') : '');
    showStatus();
    tick();
}

// Dong ho chi de xem va de khoa nut; luot nao da het la do server quyet dinh
function tick() {
    if (stream && Date.now()-heard > SILENCE_MS) offline();
    const countdown = $('#seat-clock');
    if (countdown && seat) countdown.textContent = Math.max(0,Math.ceil((seat.until-Date.now())/1000));
    if (!battle) return;
    const left = battle.deadline-performance.now(), clock = $('#turn-clock');
    if (clock) clock.textContent = Math.max(0,Math.ceil(left/1000))+'s';
    if (left <= 0 && !battle.over) {
        battle.over = true;
        render();
        refresh();
    }
}

function login() {
    if (seat) return `<div class="entry"><h1>${logo}</h1><div class="panel auth restoring"><h2>Reconnecting…</h2>
        <p>The server keeps your seat for up to <strong id="seat-clock"></strong> more seconds. Your squad can keep playing.</p>
        ${btn('abandon','Sign in instead')}</div></div>`;
    const waits = session || closed || status === 'Connecting…';
    const trouble = problem || (waits ? '' : 'The game server does not answer. This page keeps trying.');
    return `<div class="entry">
        <h1>${logo}</h1>
        <div class="panel auth">
            <div class="tabs">
                ${btn('signin','Sign in',register ? '' : 'selected','',false,`aria-pressed="${!register}"`)}
                ${btn('register','Register',register ? 'selected' : '','',false,`aria-pressed="${register}"`)}
            </div>
            <form id="account">
                <label>Username<span class="field">${icon('user')}<input name="username" placeholder="Enter username" autocomplete="username" maxlength="31" required></span></label>
                <label>Password<span class="field">${icon('lock')}<input type="password" name="password" placeholder="${register ? 'Create password' : 'Enter password'}"
                    autocomplete="${register ? 'new-password' : 'current-password'}" maxlength="31" required>${tool('eye','eye','Show password')}</span></label>
                <div id="auth-error" role="alert">${full ? `This browser can hold five pilots per address. Use a private window or another browser${
                    location.hostname === '127.0.0.1' ? ', or open http://'+location.host.replace('127.0.0.1','localhost') : ''}.` : esc(trouble)}</div>
                ${closed ? btn('connect',icon('refresh')+'Reconnect','primary') :
                    `<button class="primary" type="submit">${icon('play')}${register ? 'Create pilot' : 'Enter hangar'}</button>`}
            </form>
        </div>
    </div>`;
}

/* === Cac trang === */

const repairButton = (style = '') => btn('repair',icon('tool')+(battle ? 'After battle' : ship.hp === ship.max ? 'Hull intact' : 'Repair'),
    style,'',ship.hp === ship.max || !!battle);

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
        <div class="actions">${repairButton()}
        ${go('shop',icon('shop')+'Shop','primary')}</div>
        ${!ship.balance ? go('chest',icon('chest')+'Answer quizzes to earn coins','link') : ''}
        ${pending()}
    </div>`;
}

function pending() {
    const invites = directory.filter(t => t.invited);
    if (battle) return go('battle','Return to battle','hot');
    if (team?.challenges.length > 1) return go('battle',team.challenges.length+' challenges','hot');
    if (team?.challenges.length) return go('battle','Challenge from '+esc(team.challenges[0]),'hot');
    if (team?.requests.length && team.leader === ship.name) return go('squad','Review join requests','hot');
    if (invites.length) return go('squad','View squad invitations','hot');
    return '';
}

const STATES = {'Online/Ready':['ready','Ready'], 'Online/Not ready':['idle','Not ready'], Offline:['away','Offline']};
function stateOf(name) {
    const [style,label] = STATES[team.states.get(name)];
    return `<span class="state ${style}">${label}</span>`;
}
const member = name => who(name === team.leader ? 'crown' : 'user',esc(name)+(name === ship.name ? ' (you)' : ''));

function readiness() {
    if (!ship.hp) return btn('repair','Repair hull','primary');
    const ready = team.states.get(ship.name) === 'Online/Ready';
    return btn(ready ? 'unready' : 'ready', ready ? 'Cancel ready' : 'Ready up', ready ? '' : 'primary');
}

function roster() {
    if (!team) return `<h3>Fly together</h3><p>Join a squad from the directory or lead a new squad of up to three pilots.</p>
        ${btn('create',icon('plus')+'Create squad','primary')}`;
    const lead = team.leader === ship.name;
    const room = team.members.length < 3 && !battle;
    return `<h3>${esc(team.name)} <small>${team.members.length}/3</small></h3>
        ${team.members.map(name => row(member(name)+(battle ? '' : stateOf(name)),
            lead && name !== ship.name && !battle ? btn('kick','Remove','minor danger',name,false,`aria-label="Remove ${esc(name)}"`) : '')).join('')}
        <div class="actions">${battle ? go('battle','In battle') : readiness()+(lead && room ? btn('invite','Invite pilot') : '')+btn('leave','Leave','danger')}</div>
        ${team.requests.length ? '<h4>Join requests</h4>'+team.requests.map(name => row(esc(name),
            lead && room ? btn('approve','Approve','minor',name,false,`aria-label="Approve ${esc(name)}"`) : '')).join('') : ''}
        ${team.invites.length ? '<h4>Invited</h4><p>'+team.invites.map(esc).join(', ')+'</p>' : ''}
        ${team.challenges.length && !battle ? pending() : ''}`;
}

function teamsList(challenges) {
    const others = directory.filter(t => t.name !== team?.name).sort((a,b) => b.invited-a.invited);
    return others.map(t => {
        let control = '';
        if (t.busy) control = '<small>In battle</small>';
        else if (challenges) control = t.count !== team.members.length ? '<small>Different squad size</small>' : t.sent ? '<small>Challenge sent</small>' :
            btn('challenge',`${t.count}v${t.count} challenge`,'minor',t.name,false,`aria-label="${t.count}v${t.count} challenge to ${esc(t.name)}"`);
        else if (!team) {
            if (t.count >= 3) control = '<small>Full</small>';
            else if (t.invited) control = btn('acceptInvite','Accept invite','minor primary',t.name,false,`aria-label="Accept invite to ${esc(t.name)}"`);
            else if (t.requested) control = '<small>Requested</small>';
            else control = btn('join','Request','minor',t.name,false,`aria-label="Request to join ${esc(t.name)}"`);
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
        <div class="chests">${Object.entries(tiers).map(([key,[name,level,palette]]) =>
            btn('open',`${sprite('crate',palette)}<h3>${name}</h3>${coins(catalog['REWARD_'+key].cost)}<span>${level}</span>`,'crate '+key,key,!!question)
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

const laserDamage = lasers => lasers && catalog.LASER.damage+(lasers-1)*catalog.LASER_EXTRA.damage;
// Mot mon hang: `changes` la cac chi so [ten, truoc, sau khi mua], `reason` la ly do chua mua duoc
function offer(key) {
    const {cost,amount,damage} = catalog[key];
    const armor = {image:'armor', text:`+${num(amount)} armor · 1 layer`, changes:[['Armor',ship.armor,ship.armor+amount],['Armor layers',ship.layers,ship.layers+1]],
        reason:battle ? 'After battle' : ship.layers >= ship.maxLayers ? 'Slots full' : ''};
    const item = {
        AMMO30: {label:'30mm ammo', image:'ammo', text:`+${amount} rounds · ${damage} DMG each`,
            changes:[['30mm rounds',ship.ammo,ship.ammo+amount]]},
        LASER: {label:'Laser cannon', image:'laser', text:`${damage} DMG, +${catalog.LASER_EXTRA.damage} per extra laser · needs power`,
            changes:[['Laser cannons',ship.lasers,ship.lasers+1],['Laser damage',laserDamage(ship.lasers),laserDamage(ship.lasers+1)]],
            reason:ship.cannons+ship.lasers >= catalog.CANNON_SLOTS.amount ? 'Slots full' : ''},
        POWER: {label:'Power cell', image:'laser', text:`+${amount} laser charges`,
            changes:[['Laser charges',ship.power,ship.power+amount]], reason:ship.lasers ? '' : 'Needs laser'},
        MISSILE: {label:'Missile', image:'missile', text:`${damage} DMG · single use`,
            changes:[['Missiles',ship.missiles,ship.missiles+1]], reason:ship.missiles >= ship.maxMissiles ? 'Slots full' : ''},
        ARMOR_BASIC: {label:'Basic armor', ...armor},
        ARMOR_REINFORCED: {label:'Reinforced armor', ...armor}
    }[key];
    return {...item, cost, reason:item.reason || (cost > ship.balance ? 'Need coins' : '')};
}

function shop() {
    return `<div class="panel wide">${section('shop','Ship shop',repairButton('minor'))}
        <div class="capacity"><span>${ship.cannons+ship.lasers}/${catalog.CANNON_SLOTS.amount} cannons</span><span>${ship.layers}/${ship.maxLayers} armor layers</span>
        <span>${ship.missiles}/${ship.maxMissiles} missiles</span><span>${num(ship.hp)} HP</span></div>
        <p class="shop-tip">Every purchase shows its effect before you pay. Repair: ${catalog.REPAIR.cost} coin per HP.</p>
        <div class="products">${['AMMO30','LASER','POWER','MISSILE','ARMOR_BASIC','ARMOR_REINFORCED'].map(key => {
            const {image,label,text,cost,reason} = offer(key);
            return `<div class="product ${key}">${icon(image)}<div><h3>${label}</h3><small>${text}</small></div>
                ${btn('buy',(reason || 'Buy')+' '+coins(cost),'minor',key,!!reason,`aria-label="${reason || 'Buy'}: ${label}, ${num(cost)} coins"`)}</div>`;
        }).join('')}</div>${go('chest',icon('chest')+'Earn coins','link')}</div>`;
}

function confirmPurchase(key) {
    const {label,text,cost,changes} = offer(key);
    dialog('Buy '+label+'?',`<p>${text}</p><table><thead><tr><th scope="col">Your ship</th><th scope="col">Now</th><th scope="col">After</th></tr></thead>
        <tbody>${[...changes,['Coins',ship.balance,ship.balance-cost]].map(([name,before,after]) =>
            `<tr><th scope="row">${name}</th><td>${num(before)}</td><td>${num(after)}</td></tr>`).join('')}</tbody></table>
        <div class="actions">${btn('close','Cancel')}${btn('buyNow','Buy '+coins(cost),'primary',key)}</div>`);
}

function repair() {
    const price = catalog.REPAIR.cost, max = Math.min(ship.max-ship.hp,Math.floor(ship.balance/price));
    dialog('Repair hull',`<p>${num(ship.hp)} / ${num(ship.max)} HP · ${price} coin per HP</p>
        ${max ? `<form id="repair"><label>HP to restore<input type="number" name="value" min="1" max="${max}" value="${max}" required></label>
        <button class="primary">Repair <span id="cost">${coins(max*price)}</span></button></form>` :
        '<p>Earn coins from a quiz chest first.</p>'+go('chest','Open chests','primary')}`);
}

function rematch() {
    const own = result.pilots.find(pilot => pilot.name === ship.name).team, other = result.teams.find(name => name !== own);
    const rival = directory.find(t => t.name === other);
    if (team?.name !== own) return `<p>You are no longer in ${esc(own)}.</p>`;
    if (!rival) return `<p>${esc(other)} has disbanded.</p>`;
    if (rival.busy) return `<p>${esc(other)} is already in another battle.</p>`;
    if (rival.sent) return `<p>Rematch requested: ${esc(rival.leader)} has to accept.</p>`;
    if (team.leader !== ship.name) return `<p>${esc(team.leader)} leads your squad and can ask ${esc(other)} for a rematch.</p>`;
    return btn('rematch',icon('battle')+(team.challenges.includes(other) ? 'Accept rematch' : 'Rematch'),'primary');
}

// Tu luc thach dau toi gio: bo nhung dieu ma chinh trang nay thay la da xong
const solved = ({name,need}) => ({
    'not ready':team.states.get(name) === 'Online/Ready', offline:team.states.get(name)?.startsWith('Online'),
    'needs repair':name === ship.name && ship.hp > 0
}[need]);

function challengeCard(name) {
    const mismatch = directory.find(t => t.name === name)?.count !== team.members.length;
    const answer = (action, label, style, off) => btn(action,label,style,name,off,`aria-label="${label} the challenge from ${esc(name)}"`);
    return `<div class="challenge"><h3>Challenge from ${esc(name)}</h3>
        ${mismatch ? '<p>Squad sizes no longer match.</p>' : ''}
        ${team.leader === ship.name ? `<div class="actions">${answer('accept','Accept','primary',mismatch)}${answer('decline','Decline','danger')}</div>` :
            `<p>${esc(team.leader)} decides for your squad.</p>`}</div>`;
}

function lobby() {
    const lead = team?.leader === ship.name, unset = team ? waiting.filter(pilot => !solved(pilot)) : [];
    return `<div class="panel wide">${section('battle','Battle',tool('refresh','refresh','Refresh challenges'))}
        ${result ? resultCard(result,ship.name,catalog.REWARD_WIN.cost,rematch()) : ''}
        ${!ship.hp ? `<p>Your ship is disabled. Repair the hull before flying again.</p>${team ? '' : readiness()}` : ''}
        ${!team ? '<p>Join or create a squad for 1v1, 2v2 or 3v3 battles.</p>'+go('squad','Find a squad','primary') :
        `<p>Match mode: <strong>${esc(team.mode)}</strong>. All pilots must be online, ready and have HP.</p>
            ${team.members.map(name => row(member(name),stateOf(name))).join('')}
            <div class="actions">${readiness()}</div>
            ${unset.length ? `<p class="waiting">When you asked, these pilots were not set: ${esc(listBlockers(unset))}.</p>` : ''}
            ${team.challenges.map(challengeCard).join('')}
            ${lead ? `<h3 class="rivals">Rival squads</h3>${teamsList(true)}` :
            `<p>${esc(team.leader)} leads your squad and manages challenges. You’ll enter battle together when a challenge is accepted.</p>${go('shop','Equip ship')}`}`}
    </div>`;
}

const eventList = (events, limit) => events.length ? `<ul class="events">${events.slice(-limit).reverse().map(event =>
    `<li><small>Turn&nbsp;${event.turn}</small> ${esc(describeEvent(event))}</li>`).join('')}</ul>` : empty('Nothing has happened yet.');

function arena() {
    if (!battle) return lobby();
    const mine = battle.sides.find(side => side.name === team.name);
    const rival = battle.sides.find(side => side !== mine);
    const myTurn = battle.pilot === ship.name && !battle.over, idle = !myTurn || !ship.hp;
    if (!rival.pilots.some(p => p.name === target && p.hp)) target = rival.pilots.find(p => p.hp)?.name;
    const card = (p, enemy) => {
        const body = `${sprite('fighter',enemy ? rivalColors : ownColors)}<span class="pilot-info"><strong>${esc(p.name)}</strong>${meter(p.hp,ship.max)}
            <small>${p.hp ? num(p.hp)+'&nbsp;HP · '+num(p.armor)+'&nbsp;armor' : 'Disabled'}</small>
            ${p.shield ? `<small class="shield">${icon('shield')}${p.shield} shield</small>` : ''}</span>`;
        const style = 'pilot-card '+(p.name === battle.pilot ? 'active-pilot ' : '')+(p.hp ? '' : 'disabled-ship ')+(p.shield ? 'shielded ' : '');
        return enemy ? btn('target',body,style+(p.name === target ? 'focus' : ''),p.name,!p.hp,`aria-pressed="${p.name === target}"`) :
            `<div class="${style}" data-value="${esc(p.name)}">${body}</div>`;
    };
    const side = ({name,pilots}, enemy) => `<div class="${enemy ? 'enemy' : ''}"><h3>${esc(name)}</h3>${pilots.map(p => card(p,enemy)).join('')}</div>`;
    const key = letter => `<kbd aria-hidden="true">${letter}</kbd>`;
    const weapon = (code, image, name, letter, damage, left, missing) => btn('fire',`${icon(image)}<span>${name} <span class="count">× ${num(left)}</span></span>
        <small>${left ? damage+' DMG' : missing}${key(letter)}</small>`,'',code,idle || !left,`aria-keyshortcuts="${letter}"`);
    return `<div class="panel wide arena">${section('battle','Live battle',tool('refresh','refresh','Refresh battle'))}
        <div class="turn-banner ${myTurn ? 'your-turn' : ''}"><div><small>TURN ${battle.turn}</small>
            <strong>${battle.ended ? 'The battle is over.' : battle.over ? 'Time is up. Waiting for the server…' : myTurn ? 'YOUR TURN — choose an action' :
                `Waiting for <span class="name">${esc(battle.pilot)}</span>`}</strong></div>
            <strong id="turn-clock" role="timer" aria-label="Seconds left in this turn"></strong></div>
        <div class="columns">${side(mine,false)}${side(rival,true)}</div>
        <p class="target">${ship.hp ? 'Target · <strong>'+esc(target)+'</strong>' : 'Ship disabled · Spectating'}</p>
        <div class="attacks">
            ${weapon('CANNON30','ammo','30mm','Q',catalog.AMMO30.damage,ship.cannons && ship.ammo,'No rounds')}
            ${weapon('LASER','laser','Laser','W',laserDamage(ship.lasers),ship.lasers && ship.power,ship.lasers ? 'No charges' : 'No laser cannon')}
            ${weapon('MISSILE','missile','Missile','E',catalog.MISSILE.damage,ship.missiles,'No missiles')}
            ${btn('defend',`${icon('shield')}Defend<small>${battle.mayDefend ? 'Blocks '+catalog.DEFEND.amount+' DMG' : 'Not twice in a row'}${key('D')}</small>`,
                '','',idle || !battle.mayDefend,'aria-keyshortcuts="D 6"')}
        </div>
        <div class="actions">${btn('pass','Pass turn'+key('P'),'minor','',idle,'aria-keyshortcuts="P"')}
            ${team.leader === ship.name && !battle.ended ? btn('surrender','Surrender','minor danger') : ''}</div>
        <div class="combat-feed"><h3>Battle log</h3>${eventList(log.events,5)}
            ${log.events.length > 5 ? btn('log','Show more','link') : ''}</div>
    </div>`;
}

// Cac lop hieu ung gan thang vao the phi thuyen, nen tu bien mat o lan ve lai ke tiep
function showEffects(news) {
    const cards = new Map([...document.querySelectorAll('.pilot-card')].map(card => [card.dataset.value,card]));
    for (const event of news) {
        const source = cards.get(event.actor), victim = cards.get(event.target);
        if (event.kind === 'DEFEND') {
            source?.classList.add('defend-fx');
            beep(520,.2);
        }
        if (event.kind !== 'HIT') continue;
        beep(event.target === ship.name ? 130 : 300,.13);
        source?.classList.add('fire-fx');
        victim?.classList.add(event.shield ? 'block-fx' : 'hit-fx');
        victim?.querySelector('.damage-fx')?.remove();
        victim?.insertAdjacentHTML('beforeend',`<span class="damage-fx" aria-hidden="true">${[event.hpLost && `-${event.hpLost} HP`,
            event.armorLost && `-${event.armorLost} ARM`, event.shield && event.shield+' blocked'].filter(Boolean).join(' / ')}</span>`);
    }
}

/* === Hop thoai === */

function inbox() {
    unread = 0;
    header();
    dialog('Notifications',`<div id="inbox">${pending()}${messages.map(m =>
        `<div class="note"><small>${m.time}</small>${esc(m.text)}</div>`).join('') || empty('No messages yet.')}</div>`);
}
function howTo() {
    dialog('How to play',`<div class="guide">
        <h3>${icon('chest')} Earn coins</h3><p>Answer the Vietnamese networking quizzes in Chests. Harder chests pay more.</p>
        <h3>${icon('shop')} Equip your ship</h3><p>Buy ammunition, cannons, missiles and armor in the shop. Damage goes to the shield first, then to the armor, then to the hull. Repair the hull after the battle.</p>
        <h3>${icon('squad')} Form a squad</h3><p>Create a squad or ask to join one. Leaders invite pilots, approve requests and challenge rival squads of the same size. Invitations, requests and challenges stay open for ${OFFER_MS/1000} seconds. To play on one computer, sign in with a second account in another tab.</p>
        <h3>${icon('battle')} Win a battle</h3><p>The squads take turns, one pilot at a time. Attack, defend or pass before the clock runs out: a missed turn is lost. Defending raises a shield until your next turn, but not twice in a row. Disable every rival ship to win.</p>
        <h3>${icon('refresh')} Lost the connection?</h3><p>The server keeps your seat for ${SEAT_MS/1000} seconds. This page reconnects by itself, also after a reload.</p>
        <h3>Keyboard</h3><p><kbd>1</kbd> to <kbd>5</kbd> switch pages and <kbd>R</kbd> opens the records. In battle: <kbd>Q</kbd> 30mm, <kbd>W</kbd> laser, <kbd>E</kbd> missile, <kbd>D</kbd> or <kbd>6</kbd> defend, <kbd>P</kbd> pass. <kbd>Tab</kbd> moves between controls and <kbd>Esc</kbd> closes dialogs.</p></div>`);
}
function promptName(action, label, placeholder, submit) {
    dialog(label,`<form id="name" data-action="${action}"><input name="value" maxlength="31" required autocomplete="off" placeholder="${placeholder}" aria-label="${placeholder}">
        <button class="primary">${submit}</button></form>`);
}
// Nhung viec khong lay lai duoc: nut duoc chon san la Cancel
function confirmAction(label, detail, action, value = '') {
    dialog(label+'?',`<p>${detail}</p><div class="actions">${btn('close','Cancel','primary')}${btn(action,label,'danger',value)}</div>`);
}
function account() {
    dialog('Pilot account',`<p>Signed in as <strong>${esc(ship.name)}</strong>. Disconnect also closes the connection to the server.</p>
        ${battle ? `<p>You are in a battle: both buttons give up your seat at once. If you only reload the page, it is kept for ${SEAT_MS/1000} seconds.</p>` : ''}
        <div class="actions">${btn('signout','Sign out',battle ? 'danger' : 'primary')}${btn('quit','Disconnect',battle ? 'danger' : '')}</div>`);
}

/* === Lenh cua nguoi choi === */

// Khoang trang se tach mot ten thanh hai tham so; do dai tinh bang byte nhu server
function word(value) {
    if (!value || /\s/.test(value)) throw new Refused('Use 1–31 characters without spaces.');
    if (new TextEncoder().encode(value).length > 31)
        throw new Refused('Too long: 31 letters at most, and a letter with accents counts as two or three.');
    return value;
}

async function change(command, notice) {
    await request(command);
    modal.close();
    if (notice) toast(notice);
    await sync();
}
async function answer(value) {
    if (!value.trim()) throw new Refused('Enter your answer first.');
    const won = (await request('CHEST_ANSWER '+value)).startsWith('Tra loi dung');
    const {tier,reward} = question;
    question = null;
    await sync();
    beep(won ? 980 : 160,.3);
    if (battle) {
        modal.close();
        toast(won ? 'Correct: '+num(reward)+' coins earned.' : 'Incorrect answer.');
    } else dialog(won ? 'Correct!' : 'Incorrect',`<div class="prize">${sprite('crate',tiers[tier][2])}
        <p role="alert">${won ? 'You earned '+coins(reward) : 'No coins this time. Try another question.'}</p></div>
        <div class="actions">${btn('close','Back')}${btn('open','Play again','primary',tier)}</div>`);
}
async function buy(key) {
    await change('SHOP_BUY '+key);
    const {label,changes} = offer(key);
    toast(`${label} fitted. ${changes.map(([name,now]) => name+': '+num(now)).join(', ')}. ${num(ship.balance)} coins left.`);
}
async function signIn(data) {
    problem = '';
    render();       // xoa ly do cu: bi tu choi dung nhu lan truoc thi ly do van hien ra lai
    const pilot = word(data.get('username'))+' '+word(data.get('password'));
    if (register) await request('REGISTER '+pilot);
    await request('LOGIN '+pilot);
    seat = {ticket:(await request('SESSION')).split(' ')[1], stale:[], until:0};
    register = false;
    await enter();
}

const commands = {
    ready:['TEAM_READY 1','Ready for battle.'], unready:['TEAM_READY 0','No longer ready.'],
    join:['TEAM_REQUEST','Request sent.'], acceptInvite:['TEAM_ACCEPT_INVITE','Joined squad.'],
    approve:['TEAM_APPROVE','Pilot approved.'], remove:['TEAM_KICK','Pilot removed.'],
    challenge:['CHALLENGE_SEND','Challenge sent.'], accept:['CHALLENGE_ACCEPT'], rematch:['REMATCH'],
    decline:['CHALLENGE_DECLINE','Challenge declined.'], leaveNow:['TEAM_LEAVE','Left squad.'],
    surrenderNow:['BATTLE_SURRENDER']
};
// `turn`, `victim` la cua luc bam: neu lenh toi khi da sang luot khac thi server tu choi no
async function action(key, value, turn, victim) {
    if (Object.hasOwn(commands,key)) {
        const [command,notice] = commands[key];
        return change((command+' '+value).trim(),notice);
    }
    switch (key) {
        case 'refresh': await sync(); toast('Up to date.'); break;
        case 'metric': records.metric = value; await sync(); break;
        case 'history': records.everyone = value === 'all'; await sync(); break;
        case 'open': {
            if (!question) {
                const [,tier,reward,text] = (await request('CHEST_OPEN '+value)).split('|');
                question = {tier,reward:+reward,text};
                render();
            }
            quiz(); break;
        }
        case 'answer': await answer(value); break;
        case 'buyNow': await buy(value); break;
        case 'fire': await change(`ATTACK ${victim} ${value} ${turn}`); break;
        case 'defend': await change('DEFEND '+turn); break;
        case 'pass': await change('BATTLE_PASS '+turn); break;
        case 'signout': seat = null; await request('LOGOUT'); forget(); break;
        case 'quit':
            seat = null;
            closed = true;
            try { await request('QUIT'); } finally {
                if (session) offline();
                forget();
            }
    }
}

document.addEventListener('click', event => {
    const button = event.target.closest('button[data-action]');
    if (!button || button.getAttribute('aria-disabled') === 'true') return;
    const {action:key,value} = button.dataset;
    if (locked() && !['close','help','sound','fullscreen','page','target'].includes(key)) return;
    if (key !== 'sound') beep();
    switch (key) {
        case 'help': howTo(); break;
        case 'close': modal.close(); break;
        case 'connect': closed = false; status = 'Connecting…'; connect(); render(); break;
        case 'abandon': forget(); break;
        case 'signin': case 'register': register = key === 'register'; problem = ''; render(); break;
        case 'eye': {
            const input = $('#account input[name=password]');
            const show = input.type === 'password';
            input.type = show ? 'text' : 'password';
            button.innerHTML = icon(show ? 'hidden' : 'eye');
            button.title = show ? 'Hide password' : 'Show password';
            button.setAttribute('aria-label',button.title); break;
        }
        case 'sound': sound = !sound; memory.sound = sound ? 'on' : 'off'; header(); beep(); break;
        case 'fullscreen': (document.fullscreenElement ? document.exitFullscreen() :
            document.documentElement.requestFullscreen()).catch(() => toast('Fullscreen unavailable.',true)); break;
        case 'inbox': inbox(); break;
        case 'logout': account(); break;
        case 'page': modal.close(); page = value; render(); window.scrollTo(0,0); refresh(); break;
        case 'target': target = value; render(); break;
        case 'dismiss': result = null; render(); break;
        case 'log': {
            const {events,total} = battle ? log : result;
            dialog('Battle log',(total > events.length ? `<p>The last ${events.length} of ${total} events.</p>` : '')+eventList(events,total)); break;
        }
        case 'create': promptName('TEAM_CREATE','Create squad','Squad name','Create'); break;
        case 'invite': promptName('TEAM_INVITE','Invite pilot','Pilot username','Send invite'); break;
        case 'kick': confirmAction('Remove pilot',`Remove ${esc(value)} from your squad?`,'remove',value); break;
        case 'leave': confirmAction('Leave squad',team.members.length === 1 ? 'This will disband your squad.' :
            team.leader === ship.name ? `Another pilot will lead ${esc(team.name)}.` : `${esc(team.name)} will fly without you.`,'leaveNow'); break;
        case 'resume': quiz(); break;
        case 'repair': repair(); break;
        case 'buy': confirmPurchase(value); break;
        case 'surrender': confirmAction('Surrender','Your squad will lose the match.','surrenderNow'); break;
        default: {
            const turn = battle?.turn, victim = target;
            run(() => action(key,value,turn,victim));
        }
    }
});

document.addEventListener('submit', event => {
    event.preventDefault();
    if (locked() || !session) return;
    const form = event.target;
    const data = new FormData(form), value = data.get('value');
    beep();
    run(async () => {
        if (form.id === 'account') await signIn(data);
        if (form.id === 'name') await change(form.dataset.action+' '+word(value),
            form.dataset.action === 'TEAM_CREATE' ? 'Squad created.' : 'Invitation sent.');
        if (form.id === 'answer') await answer(value);
        if (form.id === 'repair') await change('SHIP_REPAIR '+Number(value),'Hull repaired.');
    });
});
document.addEventListener('keydown', event => {
    if (!ship || modal.open || event.repeat || event.altKey || event.ctrlKey || event.metaKey ||
        event.target.closest('input,textarea,select,[contenteditable]')) return;
    // Bo go tieng Viet kieu Telex doi W thanh chu u co moc, EE va DD thanh chu e va d co dau
    const typed = event.key.toLowerCase(), key = {'\u01b0':'w', '\u00ea':'e', '\u0111':'d'}[typed] ?? typed;
    const weapons = {q:'CANNON30',w:'LASER',e:'MISSILE'}, orders = {d:'defend',6:'defend',p:'pass'};
    const selector = /^[1-5r]$/.test(key) ? `nav [data-value="${key === 'r' ? 'records' : Object.keys(pages)[key-1]}"]` :
        weapons[key] ? `[data-action="fire"][data-value="${weapons[key]}"]` : orders[key] ? `[data-action="${orders[key]}"]` : '';
    const button = selector && $(selector);
    if (button) {
        event.preventDefault();
        button.click();
    }
});
document.addEventListener('input', event => {
    if (problem) $('#auth-error').textContent = problem = '';
    if (event.target.closest('#repair')) $('#cost').innerHTML = coins(Number(event.target.value)*catalog.REPAIR.cost);
});
document.addEventListener('fullscreenchange',header);
document.addEventListener('visibilitychange',() => { if (!document.hidden) refresh(); });
setInterval(() => { if (!document.hidden) refresh(); },4500);
setInterval(tick,200);
render();
connect();
