// Moi dieu server game noi, doc va dich cho giao dien. Tep nay khong dung toi trang web: test_ui.py chay no bang Node.

// '*' thay cho mot ten hoac mot so. Mau phai khop CA cau: ten doi do nguoi choi dat khong the gia thanh mot loi khac.
const rules = table => table.map(([text, ...rest]) =>
    [RegExp('^' + text.replace(/[.*+?^${}()|[\]\\]/g, '\\$&').replaceAll('\\*', '(.*?)') + '$', 's'), ...rest]);

// Phan tu thu ba danh dau cac cau vo hai: cu bam chuot chi den cham hon tran dau mot chut
export const errors = rules([
    ['Cu phap: *', 'The server did not understand that request.'],
    ['Lenh khong hop le! *', 'The server does not know that command.'],
    ['Dong lenh qua dai!', 'That text is too long.'],
    ['Dong lenh chua ky tu khong hop le!', 'That text contains characters the server does not accept.'],
    ['Error', 'Only letters and digits can be decoded.'],

    ["Ten dang nhap chi gom chu, so, '_', '-', '.' (toi da 31 ky tu)!", 'Usernames may use letters, digits, _ - and . (31 characters at most).'],
    ['Mat khau phai co 1-31 ky tu khong dau, khong chua khoang trang!', 'Passwords can have up to 31 letters, digits and signs, but no spaces and no accents.'],
    ['Tai khoan da ton tai!', 'Username already taken. Sign in or choose another one.'],
    ['He thong da dat gioi han tai khoan!', 'The server has no room for more pilots.'],
    ['Server dang xu ly qua nhieu yeu cau. Thu lai sau.', 'The server is busy. Try again in a moment.'],
    ['Khong bam duoc mat khau. Vui long thu lai.', 'The server cannot check passwords right now. Try again later.'],
    ['Khong the luu tai khoan.', 'The server could not save the new pilot. Try again.'],
    ['Tai khoan da bi khoa. Hay lien he nguoi quan ly server.', 'This account is locked. Ask the server administrator to unlock it.'],
    ['Tai khoan dang bi khoa vi sai mat khau qua * lan. Thu lai sau * giay.', 'Too many wrong passwords. This account is locked for $2 more seconds.'],
    ['Sai ten dang nhap hoac mat khau!', 'Incorrect username or password.'],
    ['Ban da dang nhap roi. Hay LOGOUT truoc!', 'You are already signed in. Sign out first.'],
    ['Lenh nay chi danh cho cac dich vu chay cung may voi server.', 'That command is reserved for the services of the server.'],
    ['Tai khoan nay dang hoat dong o phien khac! *', 'This pilot is already signed in on another tab or device.'],
    ['Ban chua dang nhap!', 'Please sign in first.'],
    ['Vui long dang nhap truoc!', 'Please sign in first.'],
    ['Phien nay van dang hoat dong tren mot ket noi khac.', 'Your earlier connection is still open.'],
    ['Ban ra vao qua nhieu lan. Hay doi mot giay.', 'You are reconnecting too often. Wait a second.'],
    ['Khong tao duoc ve. Vui long thu lai.', 'The server could not create a session. Try again.'],
    ['Ve khong hop le hoac da het han.', 'That ticket is not valid any more.'],

    ['Chua toi luot cua ban.', 'Too late: it is another pilot’s turn now.', true],
    ['Luot da thay doi: dang la luot *.', 'That click came too late: turn $1 has already started.', true],
    ['Doi ban hien khong trong tran dau nao!', 'The battle is already over.', true],
    ['So luot khong hop le!', 'That turn number is not valid.'],
    ['Khong the phong thu hai luot lien tiep! *', 'You cannot defend two turns in a row. Attack or pass.'],
    ['Vu khi khong hop le! *', 'Unknown weapon.'],
    ['Phi thuyen cua ban khong co phao 30mm!', 'Your ship has no 30mm cannon.'],
    ['Het dan 30mm! *', 'No 30mm rounds left. Buy ammo in the shop.'],
    ['Phi thuyen cua ban khong co phao laze! *', 'Your ship has no laser cannon.'],
    ['Het nguon laze! *', 'No laser charges left. Buy a power cell in the shop.'],
    ['Het ten lua! *', 'No missiles left. Buy one in the shop.'],
    ['Phi thuyen cua ban da bi ha, khong the tan cong!', 'Your ship is disabled and cannot attack.'],
    ["Khong tim thay phi cong '*'!", 'Pilot $1 does not exist.'],
    ['Khong the tan cong phi thuyen cung doi!', 'You cannot attack your own squad.'],
    ["Phi cong '*' khong thuoc doi doi phuong trong tran #*!", '$1 is not one of your opponents.'],
    ["Phi thuyen '*' da bi ha, hay chon muc tieu khac!", '$1 is already disabled. Choose another target.'],
    ['Khong co tau doi phuong o vi tri nay!', 'There is no enemy ship at that position.'],
    ['Khong the luu ket qua tran dau. Vui long thu lai.', 'The server could not save that shot. Try again.'],
    ['Doi ban chua co tran dau nao de xem lai!', 'Your squad has no battle log yet.'],
    ['Nhat ky tran #* khong con tren server. *', 'The log of battle #$1 is no longer on the server. ARCHIVE still has its report.'],

    ['Doi ban dang trong tran dau!', 'Your squad is in a battle.'],
    ["Khong tim thay doi '*'!", 'Squad $1 does not exist any more.'],
    ['Khong the thach dau chinh doi cua minh!', 'You cannot challenge your own squad.'],
    ["Doi '*' dang trong tran dau khac!", '$1 is already in a battle.'],
    ['Doi ban khong con phi thuyen nao con HP! Hay sua chua tau truoc.', 'All your ships are disabled. Repair them first.'],
    ["Doi '*' khong con phi thuyen nao con HP!", 'All ships of $1 are disabled. They have to repair first.'],
    ['Hai doi phai co so phi cong bang nhau (1v1, 2v2 hoac 3v3).', 'Both squads need the same number of pilots (1v1, 2v2 or 3v3).'],
    ["Doi '*' da thach dau doi ban! Dung lenh: CHALLENGE_ACCEPT *", '$1 has already challenged you. Accept their challenge.'],
    ["Ban da gui loi moi thach dau toi doi '*' truoc do!", 'You have already challenged $1. Wait for their answer.'],
    ["Doi '*' vua tu choi doi ban. Thu lai sau * giay.", '$1 has just declined. You can ask again in $2 seconds.'],
    ['Doi ban chua dau tran nao de dau lai!', 'Your squad has no earlier battle to repeat.'],
    ['Doi thu cua tran truoc da giai tan!', 'Your last opponents have disbanded.'],
    ["Khong co loi moi thach dau nao tu doi '*'!", 'The challenge from $1 is no longer open.'],
    ["Doi '*' hien khong co phi cong nao truc tuyen! Thu lai sau.", 'Nobody from $1 is online. Try again later.'],
    ['Moi phi cong cua hai doi phai truc tuyen va con HP.', 'Every pilot must be online with a working ship.'],
    ['Moi phi cong cua hai doi phai san sang.', 'Every pilot has to press Ready first.'],
    ['He thong da dat gioi han so tran dau dong thoi! Thu lai sau.', 'The server cannot host more battles right now. Try again later.'],
    ['Ban dang gui qua nhieu loi moi. Hay doi vai giay.', 'You are contacting other pilots too often. Wait a few seconds.'],

    ['Ban dang co 1 ruong chua tra loi! Hay dung CHEST_ANSWER truoc.', 'Answer the open question first.'],
    ['Khong co cau hoi cho loai ruong nay.', 'There are no questions for this chest yet.'],
    ['Ban chua mo ruong.', 'Open a chest first.'],
    ['So du coin da dat gioi han.', 'You cannot carry more coins.'],
    ['Khong the luu phan thuong. Vui long thu lai.', 'The server could not save your reward. Answer again.'],

    ['Khong du coin.', 'Not enough coins. Open chests to earn more.'],
    ['Khong the luu giao dich. Vui long thu lai.', 'The server could not save the purchase. Try again.'],
    ['Da dat gioi han dan 30mm.', 'You cannot carry more 30mm rounds.'],
    ['Da het slot phao.', 'All cannon slots are in use.'],
    ['Can co phao laze truoc khi mua bo nguon.', 'Buy a laser cannon first.'],
    ['Da dat gioi han luot ban laze.', 'You cannot carry more laser charges.'],
    ['Da het slot ten lua.', 'All missile slots are in use.'],
    ['Vat pham khong hop le.', 'The shop does not sell that item.'],
    ['Khong the lap giap khi dang trong tran dau!', 'Armor cannot be fitted during a battle.'],
    ['Da dat gioi han giap.', 'Your ship cannot carry more armor.'],
    ['Khong the sua chua tau khi dang trong tran dau!', 'Ships cannot be repaired during a battle.'],
    ['Tau da day HP.', 'Your hull is at full health.'],
    ['Khong tim thay phi cong nay!', 'That pilot does not exist.'],

    ['Chi Doi truong moi co quyen *!', 'Only the squad leader can do that.'],
    ['Ban chua tham gia doi nao!', 'You are not in a squad.'],
    ['Tau cua ban khong con HP! Hay sua tau truoc.', 'Your ship is disabled. Repair it first.'],
    ['Ten doi qua dai (toi da 31 byte, chu co dau tinh 2-3 byte)!', 'That squad name is too long.'],
    ["Ten doi khong duoc chua ky tu |, ', ky tu dieu khien hay ky tu khong phai UTF-8, hoac chi la dau -!", 'Squad names cannot contain | or ’ and cannot be a single dash.'],
    ["Ban da thuoc doi '*'! Hay roi doi truoc khi *.", 'You already belong to $1. Leave that squad first.'],
    ["Ten doi '*' da ton tai!", 'Squad name $1 is already taken.'],
    ['He thong da dat gioi han so doi hoat dong!', 'The server has no room for more squads.'],
    ['Khong the * khi doi dang trong tran dau!', 'The squad cannot change during a battle.'],
    ['Doi da du */* thanh vien!', 'Your squad is full.'],
    ["Doi '*' da du */* thanh vien!", '$1 is full.'],
    ['Khong the tu moi chinh minh!', 'You cannot invite yourself.'],
    ["Khong tim thay nguoi choi '*'!", 'Pilot $1 does not exist. Check the username.'],
    ["Nguoi choi '*' da thuoc mot doi khac!", '$1 already belongs to another squad.'],
    ["Nguoi choi '*' da gia nhap mot doi khac!", '$1 has joined another squad.'],
    ["Ban da gui loi moi cho '*' truoc do!", '$1 has already been invited.'],
    ['Danh sach loi moi cua doi da day!', 'Your squad has too many open invitations.'],
    ["Ban khong co loi moi nao tu doi '*'!", 'The invitation from $1 is no longer open.'],
    ["Doi '*' dang trong tran dau, khong the * luc nay!", '$1 is in a battle. Try again when it is over.'],
    ["Ban da gui yeu cau xin gia nhap doi '*' truoc do!", 'You have already asked to join $1.'],
    ["Danh sach yeu cau vao doi '*' da day!", '$1 has too many open requests.'],
    ["Khong tim thay yeu cau gia nhap cua '*'!", '$1 no longer asks to join.'],
    ['Doi truong khong the tu xoa chinh minh! Hay dung TEAM_LEAVE.', 'Leaders cannot remove themselves. Leave the squad instead.'],
    ["Thanh vien '*' khong thuoc doi cua ban!", '$1 is not in your squad.']
]);

// Cac thong bao 210 vao hop thu. Thong bao khong co o day chi lam giao dien hoi lai trang thai.
export const notices = rules([
    ["CHALLENGE | Doi '*' (Doi truong: *) thach dau doi '*'! *", '$1 challenges your squad.'],
    ["CHALLENGE | Doi '*' (Doi truong: *) thach dau lai doi '*'! *", '$1 wants a rematch.'],
    ["CHALLENGE | Doi '*' da tu choi loi moi thach dau cua doi '*'.", '$1 declined the challenge from $2.'],
    ["CHALLENGE | Loi thach dau cua doi '*' gui doi '*' da bi huy: doi '*' da vao tran.", '$3 is in a battle now, so the challenge from $1 to $2 was cancelled.'],
    ["CHALLENGE | Loi thach dau cua doi '*' gui doi '*' da bi huy: doi '*' da giai tan.", '$3 has disbanded, so the challenge from $1 to $2 was cancelled.'],
    ["CHALLENGE | Loi thach dau cua doi '*' gui doi '*' da het han.", 'Nobody answered in time: the challenge from $1 to $2 has expired.'],
    ["BATTLE_START | Tran #*: Doi '*' vs Doi '*' bat dau! *", 'Battle started: $2 vs $3.'],
    ["Doi '*' (Doi truong: *) moi ban gia nhap doi! Dung lenh: *", '$2 invites you to join $1.'],
    ["Loi moi '*' gia nhap doi '*' da het han.", 'The invitation for $1 to join $2 has expired.'],
    ["Loi moi '*' gia nhap doi '*' da bi huy: doi da giai tan.", '$2 has disbanded, so your invitation was cancelled.'],
    ["Loi moi '*' gia nhap doi '*' da bi huy: phi cong da vao doi khac.", '$1 has joined another squad, so your invitation was cancelled.'],
    ["Don cua '*' xin gia nhap doi '*' da het han.", 'The request of $1 to join $2 has expired.'],
    ["Don cua '*' xin gia nhap doi '*' da bi huy: doi da giai tan.", '$2 has disbanded, so your request was cancelled.'],
    ["Don cua '*' xin gia nhap doi '*' da bi huy: phi cong da vao doi khac.", '$1 has joined another squad and no longer asks to join yours.'],
    ["Nguoi choi '*' da chap nhan loi moi va gia nhap doi '*' (*).", '$1 joined your squad.'],
    ["Nguoi choi '*' xin gia nhap doi '*'! Dung lenh: *", '$1 wants to join your squad.'],
    ["Yeu cau gia nhap doi '*' cua ban da duoc Doi truong '*' phe duyet (*)!", '$2 approved your request: welcome to $1.'],
    ["Thanh vien moi '*' da gia nhap doi '*' (*).", '$1 joined your squad.'],
    ["Ban da bi Doi truong '*' xoa khoi doi '*'.", '$1 removed you from $2.'],
    ["Thanh vien '*' da bi xoa khoi doi '*' (*).", '$1 was removed from your squad.'],
    ["Doi truong '*' da roi doi '*'. '*' tro thanh Doi truong moi (*).", '$1 left. $3 leads your squad now.'],
    ["Thanh vien '*' da roi khoi doi '*' (*).", '$1 left your squad.'],
    ["Doi truong '*' da roi mang. '*' tro thanh Doi truong moi cua doi '*'.", '$1 lost the connection. $2 leads your squad now.'],
    ["Doi truong '*' dang ngoai tuyen. '*' tro thanh Doi truong moi cua doi '*'.", '$1 is offline. $2 leads your squad now.']
]);

export function translate(table, text) {
    for (const [pattern, sentence, harmless = false] of table) {
        const found = pattern.exec(text);
        if (found) return {text: sentence.replace(/\$(\d)/g, (_, n) => found[n]), harmless};
    }
}

// Server ke ten tung phi cong con thieu dieu kien o cuoi cau: " Con cho: ann (chua san sang), bob (can sua tau)."
const BLOCKERS = / Con cho: (.*)\.$/s;
const NEEDS = {'chua san sang': 'not ready', 'can sua tau': 'needs repair', 'dang offline': 'offline'};
export const blockers = text => (BLOCKERS.exec(text)?.[1].split(', ') ?? []).map(entry => {
    const [,name,need] = /^(.*) \((.*)\)$/.exec(entry);
    return {name, need:NEEDS[need]};
});
export const listBlockers = list => list.map(({name,need}) => `${name} (${need})`).join(', ');

export function explain(text) {
    const {text: sentence, harmless} = translate(errors, text.replace(BLOCKERS, '')) ?? {text, harmless: false};
    const waiting = listBlockers(blockers(text));
    return {text: waiting ? sentence + ' Waiting for ' + waiting + '.' : sentence, harmless};
}

export function parseShip(text) {
    const [, user, group, ...stats] = text.split(' | ');
    const [balance,hp,max,armor,layers,maxLayers,cannons,ammo,lasers,power,missiles,maxMissiles] =
        stats.flatMap(field => field.split(': ')[1].match(/\d+/g).map(Number));
    const squad = group.slice('Team: '.length);
    return {name:user.slice('User: '.length), squad:squad === 'Chua co doi' ? '' : squad,
        balance,hp,max,armor,layers,maxLayers,cannons,ammo,lasers,power,missiles,maxMissiles};
}

export function parseTeam(text) {
    const [,name,state,leader,members,invites,requests,challenge,mode,lobby] = text.split(' | ').map(s => s.split(': ')[1]);
    const names = s => s === 'Khong co' ? [] : s.split(', ');
    return {name,leader,mode,members:names(members),invites:names(invites),requests:names(requests),
        states:new Map(names(lobby).map(entry => entry.split('='))),
        fighting:state === 'DANG DAU', challenges:names(challenge)};
}

export function parseDirectory(text) {
    const data = text.split(' ').slice(1), teams = [];
    for (let i = 0; i < data.length; i += 7) {
        const [name,leader,count,busy,invited,requested,sent] = data.slice(i,i+7);
        teams.push({name,leader,count:+count,busy:+busy,invited:+invited,requested:+requested,sent:+sent});
    }
    return teams;
}

export function parseBattle(text) {
    const data = text.split(' ').slice(1);
    const next = () => data.shift();
    const sides = [0,1].map(() => ({name:next(), pilots:Array.from({length:+next()}, () =>
        ({name:next(),hp:+next(),armor:+next(),shield:0}))}));
    const [,turn,pilot,left,,id,,,shields] = data.splice(0,9);
    const guarded = new Map(Array.from({length:+shields}, () => [next(),+next()]));
    for (const ship of sides.flatMap(side => side.pilots)) ship.shield = guarded.get(ship.name) ?? 0;
    return {id:+id,sides,turn:+turn,pilot,left:+left,mayDefend:data[1] === '1'};
}

export function parseLog(text) {
    const [head,...rows] = text.split(' | ');
    const [,match,total] = head.split(' ');
    return {match:+match, total:+total, events:rows.map(row => {
        const [turn,ms,kind,actor,...rest] = row.split(' ');
        const event = {turn:+turn,ms:+ms,kind,actor};
        if (kind === 'DEFEND') event.shield = +rest[0];
        if (kind === 'HIT') {
            const [target,weapon,...numbers] = rest;
            const [damage,shield,armorLost,hpLost,hp,armor] = numbers.map(Number);
            Object.assign(event,{target,weapon,damage,shield,armorLost,hpLost,hp,armor});
        }
        return event;
    })};
}

const WEAPONS = {CANNON30:'the 30mm cannon', LASER:'a laser', MISSILE:'a missile'};
export function describeEvent(event) {
    const {kind,actor,target,shield} = event;
    if (kind === 'HIT') {
        const effect = [event.hpLost && `-${event.hpLost} HP`, event.armorLost && `-${event.armorLost} armor`,
            shield && `shield blocked ${shield}`].filter(Boolean).join(', ');
        return `${actor} hit ${target} with ${WEAPONS[event.weapon]}: ${effect}.${event.hp ? '' : ` ${target} is disabled!`}`;
    }
    return actor + {DEFEND:` raised a ${shield}-point shield.`, PASS:' passed.', TIMEOUT:' ran out of time.',
        SKIP:' was offline and lost the turn.', OFFLINE:' lost the connection.', ONLINE:' is back.'}[kind];
}

// Mot dong lich su tran dau, dung chung cho BATTLE_RESULT va HISTORY
export function parseRecord(row) {
    const [id,ended,duration,mode,outcome,winner,teamA,teamB,first,turns,...pilots] = row.split(' ');
    const teams = {A:teamA,B:teamB};
    return {id:+id, ended:new Date(ended*1000), seconds:Math.round(duration/1000), mode, outcome,
        winner:winner === '-' ? '' : winner, teams:[teamA,teamB], first:teams[first], turns:+turns,
        pilots:pilots.map(field => {
            const [side,name,damage,hp] = field.split(':');
            return {team:teams[side],name,damage:+damage,hp:+hp};
        })};
}
export const parseHistory = text => text.split(' | ').slice(1).map(parseRecord);

// Dong ket qua khong ghi so coin: tinh lai theo dung luat cua server (pay_reward trong battle.c)
export function rewardFor(record, most) {
    const damage = record.pilots.filter(pilot => pilot.team === record.winner).map(pilot => pilot.damage);
    return damage.length ? Math.min(most,Math.floor(damage.reduce((sum,n) => sum+n,0)/damage.length)) : 0;
}
// Chi tran co sat thuong moi vao thong ke (record_counts trong records.c)
export const counted = record => record.outcome !== 'CANCELLED' && record.pilots.some(pilot => pilot.damage > 0);

export function parseStats(text) {
    const [,user,matches,wins,losses,rate,duels,pairs,trios,damage,rank] = text.split(' | ').map(s => s.split(': ')[1]);
    return {user,matches:+matches,wins:+wins,losses:+losses,rate,modes:[+duels,+pairs,+trios],damage:+damage,rank};
}

export const parseLeaderboard = text => text.split(' | ').slice(1).map(row => {
    const [rank,user,wins,losses,permille,damage,...modes] = row.split(' ');
    return {rank:+rank,user,wins:+wins,losses:+losses,rate:permille/10+'%',damage:+damage,modes:modes.map(Number)};
});

export const parseShop = text => Object.fromEntries(text.split(' | ').slice(1).map(row => {
    const [item,cost,amount,damage] = row.split(' ');
    return [item,{cost:+cost,amount:+amount,damage:+damage}];
}));
