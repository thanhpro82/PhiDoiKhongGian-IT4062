// Cong web: moi the trinh duyet co rieng mot ket noi TCP toi server game, song dung bang luong su kien cua the do.
import { createServer } from 'node:http';
import { createConnection } from 'node:net';
import { spawn } from 'node:child_process';
import { existsSync, readFileSync, readdirSync, statSync } from 'node:fs';
import { createHash, randomUUID } from 'node:crypto';
import { fileURLToPath } from 'node:url';
import { availableParallelism, networkInterfaces } from 'node:os';
import { gzipSync } from 'node:zlib';

const USAGE = `Usage: node play.mjs [--lan] [game-port [web-port]]       build and start a game server on this computer
       node play.mjs [--lan] host game-port [web-port]    use a game server that is already running`;

process.chdir(fileURLToPath(new URL('.', import.meta.url)));
const args = process.argv.slice(2);
const lan = args.includes('--lan');
const positional = args.filter(arg => arg !== '--lan');      // con lai chi duoc la ten may va so cong
const ownServer = !positional.length || /^\d+$/.test(positional[0]);
const [host, tcp = '5500', web = '8080', ...extra] = ownServer ? ['127.0.0.1', ...positional] : positional;
if (extra.length || host.startsWith('-') || ![tcp, web].every(value => /^\d+$/.test(value) && +value > 0 && +value <= 65535)) {
    console.error(USAGE);
    process.exit(1);
}
const at = name => +web === 80 ? name : name + ':' + web;      // Trinh duyet khong ghi cong 80 vao dia chi
const localHosts = new Set([at('127.0.0.1'), at('localhost')]);
const lanAddresses = () => Object.values(networkInterfaces()).flat().filter(info => info.family === 'IPv4' && !info.internal).map(info => info.address);
const allowedHost = value => localHosts.has(value) || (lan && lanAddresses().some(address => value === at(address)));

const windows = process.platform === 'win32';

// Moi tep mot tien trinh gcc, chay song song: tren Windows, goi gcc mot lan cho moi tep mat gan mot phut
async function build(binary, sources) {
    const msys = 'C:/msys64/ucrt64/bin/gcc.exe';
    const cc = process.env.CC || (windows && existsSync(msys) ? msys : 'gcc');
    const run = args => new Promise(resolve =>
        spawn(cc, args, {stdio: 'inherit'}).on('error', () => resolve(false)).on('close', code => resolve(code === 0)));
    const object = file => file.replace(/c$/, windows ? 'obj' : 'o');
    const waiting = [...sources];
    const worker = async () => {
        for (let file; (file = waiting.pop());)
            if (!await run(['-O2', '-Wall', '-Wextra', '-Icommon', '-Isrc/server', '-Isrc/services', '-c', '-o', object(file), file])) return false;
        return true;
    };
    const compiled = await Promise.all(Array.from({length: Math.min(availableParallelism(), 16)}, worker));
    return compiled.every(Boolean) &&
        run(['-o', binary, ...sources.map(object), ...(windows ? ['-lws2_32'] : ['-lcrypto', '-pthread'])]);
}

async function startGame() {
    const binary = windows ? './server.exe' : './server';
    const files = ['common', 'src/server', 'src/services'].flatMap(dir =>
        readdirSync(dir).filter(f => /\.[ch]$/.test(f)).map(f => dir + '/' + f));
    if (!existsSync(binary) || files.some(f => statSync(f).mtimeMs > statSync(binary).mtimeMs)) {
        console.error('Building the game server...');
        if (!await build(binary, files.filter(f => f.endsWith('.c')))) {
            console.error('Build failed. Install GCC, or build the server with make first.');
            process.exit(1);
        }
    }
    const child = spawn(binary, [tcp, '--local'], {stdio: ['ignore', 'pipe', 'inherit']});
    process.on('exit', () => child.kill());
    for (const signal of ['SIGINT', 'SIGTERM', 'SIGHUP', 'SIGBREAK']) process.on(signal, () => process.exit());
    child.on('exit', () => {
        console.error('Game server stopped. To use a running server: node play.mjs 127.0.0.1 ' + tcp);
        process.exit(1);
    });
    // main.c chi in loi chao sau khi listen() thanh cong
    await new Promise((resolve, reject) => {
        child.once('error', reject);
        child.stdout.once('data', resolve);
        child.stdout.resume();
    });
}
if (ownServer) await startGame();

const BEAT_MS = 1000;
const SILENCE_MS = 8000;        // Cap mang bi rut khong bao loi gi, chi co su im lang
const PASSWORD_MS = 30000;      // Server khong tra loi lenh nao khac trong luc bam mat khau
const MAX_SESSIONS = 100;       // Server game nhan 128 ket noi: chua cho cho client dong lenh va cac dich vu
const MAX_TABS = 5;             // Trinh duyet chi mo 6 ket noi toi mot dia chi: moi the giu 1, con 1 de gui lenh

const sessions = new Map();

// Server tra loi dung thu tu nhan lenh, nen cau tra loi thu n thuoc ve lenh thu n; null: mat ket noi
function ask(session, command, answer) {
    session.waiting.push(answer);
    session.socket.write(command + '\n');
}

function openSession(req, res) {
    const browser = /\bbrowser=([\w-]+)/.exec(req.headers.cookie)?.[1];
    res.writeHead(200, {'Content-Type': 'text/event-stream', 'Cache-Control': 'no-store'});
    if (browser && [...sessions.values()].filter(session => session.browser === browser).length >= MAX_TABS)
        return res.end('data: {"full":true}\n\n');
    res.flushHeaders();

    const id = randomUUID();
    const socket = createConnection({host, port: +tcp});
    // verb: lenh dang cho tra loi. Sau RESUME thanh cong no duoc giu lai cho toi lenh ke tiep cua trinh duyet.
    const session = {socket, browser, address: req.socket.remoteAddress, verb: '', waiting: [], lastCommand: 0, pilot: false,
        heard: 0, seen: performance.now()};
    const push = data => {
        res.write('data: ' + JSON.stringify(data) + '\n\n');
        if (res.writableLength > 1 << 20) socket.destroy();
    };
    let beat, partial = '';
    const timer = setTimeout(() => socket.destroy(), 6000);
    socket.setNoDelay();
    socket.setEncoding('utf8');
    socket.on('error', () => socket.destroy());
    res.on('close', () => socket.destroy());
    socket.on('close', () => {
        clearInterval(beat);
        clearTimeout(timer);
        sessions.delete(id);
        for (const answer of session.waiting) answer(null);
        res.end();
    });

    function heartbeat() {
        push({beat: true});
        const now = performance.now();
        const patience = /^(LOGIN|REGISTER)$/.test(session.verb) ? PASSWORD_MS : SILENCE_MS;
        // Lenh dau tien sau RESUME lam ve cu het han. Khi chua chac trinh duyet da nhan duoc ve moi, PING se cat
        // duong ve cua no.
        const resumed = session.verb === 'RESUME';
        if (now - session.seen > SILENCE_MS || (!resumed && now - session.heard > patience)) socket.destroy();
        else if (!resumed) ask(session, 'PING', () => {});
    }
    function receive(line) {
        if (!beat && line.startsWith('220 ')) {
            clearTimeout(timer);
            // Het cho, hoac mot may da chiem nua so cho: the chua dang nhap mo lau nhat (cua may do) phai nhuong.
            // Nhu vay khach la khong the chiem het cho cua phi cong.
            const others = [...sessions.values()], neighbours = others.filter(other => other.address === session.address);
            const crowd = neighbours.length >= MAX_SESSIONS / 2 ? neighbours : others;
            if (crowd === neighbours || others.length >= MAX_SESSIONS) {
                const idle = crowd.find(other => !other.pilot && !other.verb);
                if (!idle) return socket.destroy();
                idle.socket.destroy();
            }
            sessions.set(id, session);
            push({id});
            beat = setInterval(heartbeat, BEAT_MS);
        } else if (line.startsWith('210 ')) {
            push({message: line.slice(4)});
        } else session.waiting.shift()?.(line);
    }
    // Khong dung readline: no cat dong ca o U+2028, ma ten doi do nguoi choi dat co the chua ky tu do
    socket.on('data', chunk => {
        session.heard = performance.now();
        const lines = (partial + chunk).split('\n');
        partial = lines.pop();
        lines.forEach(receive);
        if (partial.length > 1 << 16) socket.destroy();
    });
}

async function command(session, req, res) {
    // Trinh duyet tu gui lai mot POST khi ket noi bi ngat giua chung: so thu tu chan viec mua hay ban hai lan
    const serial = +req.headers['x-command'];
    if (!session || !(serial > session.lastCommand)) return res.writeHead(409).end();
    if (!(+req.headers['content-length'] <= 2046)) return res.writeHead(413).end();
    session.lastCommand = serial;
    let body = '';
    req.setEncoding('utf8');
    try {
        for await (const chunk of req) body += chunk;
    } catch { return res.destroy(); }
    const verb = /^\s*(\S*)/.exec(body)[1].toUpperCase();
    if (!verb || /[\r\n\0]/.test(body) || Buffer.byteLength(body) > 2046) return res.writeHead(400).end();
    // Server game tin cac ket noi tu chinh may nay, ke ca khi chua dang nhap; khach cua cong web thi khong
    if (/^(AUTH|TICKET_CHECK|WATCH)$/.test(verb) || (!session.pilot && /^(STATS|LEADERBOARD|HISTORY)$/.test(verb)))
        return res.writeHead(403).end();
    if (session.busy || session.socket.destroyed) return res.writeHead(409).end();
    // Mat mang giua chung co the de lai luong su kien cu nua song nua chet, va server van thay phi cong dang choi.
    // Chi the da mo cac phien do moi biet ma cua chung.
    if (verb === 'RESUME') {
        for (const previous of (req.headers['x-previous-session'] ?? '').split(',').map(id => sessions.get(id)))
            if (previous && previous !== session) previous.socket.destroy();
    }
    res.setHeader('Cache-Control', 'no-store');
    session.busy = true;
    session.verb = verb;
    ask(session, body, line => {
        session.busy = false;
        if (line === null) return res.writeHead(502).end();
        const done = line[0] === '2';
        if (done && /^(LOGIN|RESUME|LOGOUT)$/.test(verb)) session.pilot = verb !== 'LOGOUT';
        if (!done || verb !== 'RESUME') session.verb = '';
        res.end(line);
    });
}

// Tren duong truyen cham (VPN di vong qua tram trung chuyen: khoang 10 KB/s) moi KB deu dang ke:
// van ban gui dang nen, va tai lai trang chi hoi "co gi moi khong" thay vi tai lai tat ca
const types = {html: 'text/html', css: 'text/css', js: 'text/javascript', webp: 'image/webp'};
const files = new Map(['index.html', 'game.js', 'records.js', 'ui.js', 'protocol.js', 'art.js', 'style.css', 'sky.webp'].map(name => {
    const body = readFileSync('src/client/web/' + name), type = types[name.split('.').pop()];
    const etag = '"' + createHash('sha256').update(body).digest('hex').slice(0, 16) + '"';
    return ['/' + name, {body, type, etag, zipped: type.startsWith('text/') && gzipSync(body)}];
}));
// Ket noi khong noi gi, hoac gui do dang, chi duoc giu 10 giay
const server = createServer({headersTimeout: 10000, requestTimeout: 10000, connectionsCheckingInterval: 2000}, (req, res) => {
    res.setHeader('X-Content-Type-Options', 'nosniff');
    res.setHeader('Content-Security-Policy', "default-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; frame-ancestors 'none'; base-uri 'none'; form-action 'none'");
    if (!allowedHost(req.headers.host) || (req.headers.origin && req.headers.origin !== 'http://' + req.headers.host)
        || req.headers['sec-fetch-site'] === 'cross-site') return res.writeHead(403).end();
    const path = req.url.split('?')[0];     // Ung dung nhan tin hay gan them ?... vao lien ket duoc chia se
    if (req.method === 'GET') {
        if (path === '/events') return openSession(req, res);
        const asset = files.get(path === '/' ? '/index.html' : path);
        if (asset) {
            if (path === '/' && !/\bbrowser=/.test(req.headers.cookie))
                res.setHeader('Set-Cookie', 'browser=' + randomUUID() + '; HttpOnly; SameSite=Strict');
            const zip = asset.zipped && /\bgzip\b/.test(req.headers['accept-encoding']);
            const headers = {'Cache-Control': 'no-cache', ETag: asset.etag, Vary: 'Accept-Encoding'};
            if (req.headers['if-none-match'] === asset.etag) return res.writeHead(304, headers).end();
            if (zip) headers['Content-Encoding'] = 'gzip';
            return res.writeHead(200, {...headers, 'Content-Type': asset.type}).end(zip ? asset.zipped : asset.body);
        }
    }
    if (req.method === 'POST') {
        const session = sessions.get(req.headers['x-session']);
        if (session) session.seen = performance.now();
        if (path === '/alive') return res.writeHead(session ? 204 : 409).end();
        if (path === '/command') return command(session, req, res);
    }
    res.writeHead(404).end();
});
server.maxConnections = 6 * MAX_SESSIONS;
// Mot may khong the chiem het cho cua nhung nguoi khac
const connections = new Map();
server.on('connection', socket => {
    const address = socket.remoteAddress, count = (connections.get(address) ?? 0) + 1;
    if (count > server.maxConnections / 2) return socket.destroy();
    connections.set(address, count);
    socket.on('close', () => {
        const left = connections.get(address) - 1;
        left ? connections.set(address, left) : connections.delete(address);
    });
});
server.keepAliveTimeout = 30000;            // Mac dinh 5 giay: mo ket noi moi giua luc nghen thi nhip tim ve khong kip
server.timeout = PASSWORD_MS + 10000;       // Ben kia ngung doc: ket noi khong nhuc nhich nua thi duoc tha
server.on('error', error => {
    console.error(error.code === 'EADDRINUSE' ? 'Web port ' + web + ' is already in use, choose another one.\n' + USAGE : error.message);
    process.exit(1);
});
server.listen(+web, lan ? '0.0.0.0' : '127.0.0.1', () => {
    console.log('Space Squadron | http://' + at('127.0.0.1') + ' | Ctrl+C to stop');
    if (lan) {
        for (const address of lanAddresses()) console.log('Share: http://' + at(address));
        console.log('LAN/VPN mode: use a trusted private network; do not expose this HTTP service to the public Internet.');
    }
});
