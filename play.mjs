// Local UI gateway. A tab owns one TCP connection until its event stream closes.
// Run "node play.mjs" for a local game or "node play.mjs HOST PORT [WEB_PORT]".
import { createServer } from 'node:http';
import { createConnection } from 'node:net';
import { spawn, spawnSync } from 'node:child_process';
import { existsSync, readFileSync, readdirSync, statSync } from 'node:fs';
import { randomUUID } from 'node:crypto';
import { fileURLToPath } from 'node:url';
import { createInterface } from 'node:readline';
import { networkInterfaces } from 'node:os';

process.chdir(fileURLToPath(new URL('.', import.meta.url)));
const args = process.argv.slice(2);
const lan = args.includes('--lan');
const positional = args.filter(arg => arg !== '--lan');
const [host = '127.0.0.1', tcp = '5500', web = '8080'] = positional;
if (![tcp, web].every(value => /^\d+$/.test(value) && +value > 0 && +value <= 65535))
    throw new Error('Usage: node play.mjs [--lan] [host tcp-port [web-port]]');
const origin = 'http://127.0.0.1:' + web;
const localHosts = new Set(['127.0.0.1:' + web, 'localhost:' + web]);
const lanAddresses = () => Object.values(networkInterfaces()).flat().filter(info => info.family === 'IPv4' && !info.internal).map(info => info.address);
const allowedHost = value => localHosts.has(value) || (lan && lanAddresses().some(address => value === address + ':' + web));

async function startGame() {
    const windows = process.platform === 'win32';
    const binary = windows ? './server.exe' : './server';
    const files = ['common', 'src/server'].flatMap(dir =>
        readdirSync(dir).filter(f => /\.[ch]$/.test(f)).map(f => dir + '/' + f));
    if (!existsSync(binary) || files.some(f => statSync(f).mtimeMs > statSync(binary).mtimeMs)) {
        const msys = 'C:/msys64/ucrt64/bin/gcc.exe';
        const cc = process.env.CC || (windows && existsSync(msys) ? msys : 'gcc');
        const build = spawnSync(cc, ['-O2', '-Wall', '-Wextra', '-Icommon', '-Isrc/server',
            '-o', binary, ...files.filter(f => f.endsWith('.c')), ...(windows ? ['-lws2_32'] : ['-lcrypto'])],
            {stdio: 'inherit'});
        if (build.error || build.status !== 0) throw new Error('Build failed. Install GCC or build the server with make first.');
    }
    const child = spawn(binary, [tcp, '--local'], {stdio: ['ignore', 'pipe', 'inherit']});
    process.on('exit', () => child.kill());
    process.on('SIGINT', () => process.exit());
    process.on('SIGTERM', () => process.exit());
    child.on('exit', () => {
        console.error('Game server stopped. To use a running server: node play.mjs 127.0.0.1 ' + tcp);
        process.exit(1);
    });
    // main.c flushes the welcome banner after listen() succeeds.
    await new Promise((resolve, reject) => {
        child.once('error', reject);
        child.stdout.once('data', resolve);
        child.stdout.resume();
    });
}
if (positional.length === 0) await startGame();

const sessions = new Map();
function openSession(res) {
    const id = randomUUID();
    const socket = createConnection({host, port: +tcp});
    const session = {socket, pending: null};
    res.writeHead(200, {'Content-Type': 'text/event-stream', 'Cache-Control': 'no-store'});
    res.flushHeaders();
    const push = data => res.write('data: ' + JSON.stringify(data) + '\n\n');
    const keepAlive = setInterval(() => res.write(': heartbeat\n\n'), 15000);
    const timer = setTimeout(() => socket.destroy(), 6000);
    socket.setNoDelay();
    socket.on('error', () => socket.destroy());
    res.on('close', () => socket.destroy());
    socket.on('close', () => {
        clearInterval(keepAlive);
        clearTimeout(timer);
        sessions.delete(id);
        session.pending?.writeHead(502).end();
        res.end();
    });
    createInterface({input: socket, crlfDelay: Infinity}).on('line', line => {
        if (line.startsWith('220 ')) {
            clearTimeout(timer);
            sessions.set(id, session);
            push({id});
        } else if (line.startsWith('210 ')) {
            push({message: line.slice(4)});
        } else if (session.pending) {
            session.pending.end(line);
            session.pending = null;
        }
    });
}

const types = {html: 'text/html', css: 'text/css', js: 'text/javascript', png: 'image/png'};
const files = new Map(['index.html', 'game.js', 'art.js', 'style.css', 'sky.png'].map(name =>
    ['/' + name, {body: readFileSync('src/client/web/' + name), type: types[name.split('.').pop()]}]));
createServer(async (req, res) => {
    res.setHeader('X-Content-Type-Options', 'nosniff');
    res.setHeader('Content-Security-Policy', "default-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; frame-ancestors 'none'; base-uri 'none'");
    if (!allowedHost(req.headers.host) || (req.headers.origin && req.headers.origin !== 'http://' + req.headers.host)
        || req.headers['sec-fetch-site'] === 'cross-site') return res.writeHead(403).end();
    if (req.method === 'GET') {
        if (req.url === '/events') return openSession(res);
        const asset = files.get(req.url === '/' ? '/index.html' : req.url);
        if (asset) return res.writeHead(200, {'Content-Type': asset.type}).end(asset.body);
    }
    if (req.method === 'POST' && req.url === '/command') {
        const session = sessions.get(req.headers['x-session']);
        if (!session || session.pending) return res.writeHead(409).end();
        if (!(+req.headers['content-length'] <= 2046)) return res.writeHead(413).end();
        let body = '';
        req.setEncoding('utf8');
        try {
            for await (const chunk of req) body += chunk;
        } catch { return res.destroy(); }
        if (!body.trim() || /[\r\n\0]/.test(body) || Buffer.byteLength(body) > 2046)
            return res.writeHead(400).end();
        if (session.pending || session.socket.destroyed) return res.writeHead(409).end();
        // A dropped LAN link can leave the previous event stream half-open.
        // Only the tab holding its opaque gateway ID can release that socket.
        if (body.startsWith('RESUME ')) {
            const previous = sessions.get(req.headers['x-previous-session']);
            if (previous && previous !== session) previous.socket.destroy();
        }
        res.setHeader('Cache-Control', 'no-store');
        session.pending = res;
        session.socket.write(body + '\n');
        return;
    }
    res.writeHead(404).end();
}).listen(+web, lan ? '0.0.0.0' : '127.0.0.1', () => {
    console.log('Space Squadron | ' + origin + ' | Ctrl+C to stop');
    if (lan) {
        for (const address of lanAddresses()) console.log('Share: http://' + address + ':' + web);
        console.log('LAN/VPN mode: use a trusted private network; do not expose this HTTP service to the public Internet.');
    }
});
