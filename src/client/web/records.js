// Trang thanh tich, va the ket qua hien ngay sau tran dau
import {btn, choice, coins, empty, esc, num, section, stat, tool, who} from './ui.js';
import {counted, rewardFor} from './protocol.js';

const METRICS = {WINS:'Wins', RATE:'Win rate', DAMAGE:'Damage', '1V1':'1v1', '2V2':'2v2', '3V3':'3v3'};

const duration = seconds => Math.floor(seconds/60)+':'+String(seconds%60).padStart(2,'0');
const ownTeam = (record, me) => record.pilots.find(pilot => pilot.name === me)?.team;

function reason({outcome,winner,teams}) {
    const loser = esc(teams.find(name => name !== winner));
    return {
        VICTORY:`${esc(winner)} disabled every ship of ${loser}.`,
        SURRENDER:`${loser} surrendered to ${esc(winner)}.`,
        FORFEIT:`Nobody from ${loser} was online any more, so ${esc(winner)} wins by forfeit.`,
        CANCELLED:'Nobody from either squad was online any more, so the match was cancelled.'
    }[outcome];
}

function details(record, me) {
    return `<p>${reason(record)}</p>
        <p class="facts"><span>${esc(record.mode)}</span><span>Duration <strong>${duration(record.seconds)}</strong></span>
        <span>Turns <strong>${record.turns}</strong></span><span>First move <strong>${esc(record.first)}</strong></span></p>
        <table><thead><tr><th scope="col">Pilot</th><th scope="col">Damage</th><th scope="col">HP left</th></tr></thead>
        ${record.teams.map(name => `<tbody><tr><th class="squad" scope="rowgroup" colspan="3">${name === record.winner ? who('crown',esc(name)) : esc(name)}</th></tr>
            ${record.pilots.filter(pilot => pilot.team === name).map(pilot => `<tr class="${pilot.name === me ? 'own' : ''}">
                <th scope="row">${esc(pilot.name)}</th><td>${num(pilot.damage)}</td><td>${pilot.hp ? num(pilot.hp) : 'Disabled'}</td></tr>`).join('')}</tbody>`).join('')}</table>`;
}

export const outcome = (record, me) => !record.winner ? 'Match cancelled' : ownTeam(record,me) === record.winner ? 'Victory!' : 'Defeat';

// `again`: nut dau lai cho doi truong, hoac loi giai thich cho nguoi khac
export function resultCard(record, me, victoryReward, again) {
    const won = ownTeam(record,me) === record.winner, reward = won ? rewardFor(record,victoryReward) : 0;
    return `<section class="outcome ${won ? 'won' : ''}" aria-labelledby="outcome-title">
        <h3 id="outcome-title">${outcome(record,me)}</h3>${details(record,me)}
        <p>${reward ? coins(reward)+' earned by every pilot of your squad.' : won ? 'No coins: your squad dealt no damage.' : 'No coins this time. Quiz chests pay for repairs.'}
        ${counted(record) ? `Counts as a ${won ? 'win' : 'loss'} in your statistics.` : 'Not counted in the statistics.'}</p>
        <div class="actions">${again}${btn('log','Battle log','minor')}${btn('dismiss','Dismiss','minor')}</div></section>`;
}

export function recordsPage({stats,board,history,metric,everyone}, me) {
    const score = pilot => ({WINS:pilot.wins, RATE:pilot.rate, DAMAGE:num(pilot.damage)}[metric] ?? pilot.modes[metric[0]-1]);
    return `<div class="panel wide">${section('records','Records',tool('refresh','refresh','Refresh records'))}
        ${!stats ? empty('Loading…') : `<div class="columns"><div><h3>My statistics</h3>
            ${stat('crown','Rank',stats.matches ? esc(stats.rank.replace('/',' of ')) : 'Unranked')}${stat('battle','Wins / losses',stats.wins+' / '+stats.losses)}
            ${stat('heart','Win rate',esc(stats.rate))}${stat('missile','Damage dealt',num(stats.damage))}
            ${stat('squad','Wins 1v1 / 2v2 / 3v3',stats.modes.join(' / '))}
            <small>Only matches with at least one hit are counted.</small></div>
        <div><h3>Leaderboard</h3>${choice('metric','Rank pilots by',METRICS,metric)}
            ${board.length ? `<table class="board"><thead><tr><th scope="col">#</th><th scope="col" class="name">Pilot</th><th scope="col">W / L</th><th scope="col">${METRICS[metric]}</th></tr></thead><tbody>
            ${board.map(pilot => `<tr class="${pilot.user === me ? 'own' : ''}"><td>${pilot.rank}</td><th scope="row">${esc(pilot.user)}</th>
                <td>${pilot.wins} / ${pilot.losses}</td><td>${score(pilot)}</td></tr>`).join('')}</tbody></table>` : empty('Nobody has finished a counted match yet.')}</div></div>
        <h3 class="history">Match history</h3>${choice('history','Matches shown',{mine:'My matches',all:'All matches'},everyone ? 'all' : 'mine')}
        ${history.map(record => {
            const mine = ownTeam(record,me), won = mine === record.winner;
            const label = !record.winner ? 'Cancelled' : !mine ? 'Finished' : won ? 'Won' : 'Lost';
            return `<details class="match"><summary data-action="match" data-value="${record.id}"><strong class="${label}">${label}</strong>
                <span>${record.teams.map(esc).join(' vs ')}<small>${esc(record.mode)} · ${record.ended.toLocaleString('en-US',{dateStyle:'medium',timeStyle:'short'})}</small></span></summary>
                ${details(record,me)}</details>`;
        }).join('') || empty('No matches yet. Challenge a rival squad on the Battle page.')}`}</div>`;
}
