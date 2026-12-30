// Cac manh HTML dung chung. Moi chuoi den tu server phai di qua esc() truoc khi vao HTML.
import {icon} from './art.js';

export const $ = selector => document.querySelector(selector);
export const esc = value => String(value).replaceAll('&','&amp;').replaceAll('<','&lt;')
    .replaceAll('>','&gt;').replaceAll('"','&quot;').replaceAll("'",'&#39;');
export const num = n => n.toLocaleString('en-US');
export const coins = n => `<span class="coins">${icon('coin')}${num(n)}<span class="unseen"> coins</span></span>`;
// aria-disabled thay cho disabled: nut giu focus, nen nguoi dung ban phim khong bi mat cho moi khi het luot
export const btn = (action, label, style = '', value = '', disabled = false, attributes = '') =>
    `<button type="button" data-action="${action}" data-value="${esc(value)}" class="${style}" ${disabled ? 'aria-disabled="true"' : ''} ${attributes}>${label}</button>`;
export const tool = (action, image, label) =>
    `<button type="button" data-action="${action}" class="tool" aria-label="${label}" title="${label}">${icon(image)}</button>`;
export const go = (page, label, style = '') => btn('page', label, style, page);
export const section = (image, label, right = '') => `<div class="section"><h2>${icon(image)}${label}</h2>${right}</div>`;
export const empty = text => `<p class="empty">${text}</p>`;
export const row = (label, controls = '', extra = '') =>
    `<div class="row"><div>${label}${extra ? '<small>'+extra+'</small>' : ''}</div>${controls}</div>`;
export const who = (image, name) => `<span class="who">${icon(image)}<span>${name}</span></span>`;
export const stat = (key, title, value) => `<div class="stat">${icon(key)}${title}<strong>${value}</strong></div>`;
export const meter = (hp, max) => `<div class="meter" role="meter" aria-label="Hull health" aria-valuenow="${hp}" aria-valuemin="0" aria-valuemax="${max}">
    <div style="width:${100*hp/max}%"></div></div>`;
// Mot nhom nut chon mot: `options` la {gia tri: nhan}
export const choice = (action, label, options, chosen) => `<div class="choice" role="group" aria-label="${label}">${
    Object.entries(options).map(([value,text]) => btn(action,text,'minor'+(value === chosen ? ' selected' : ''),value,false,
        `aria-pressed="${value === chosen}"`)).join('')}</div>`;

const keyOf = control => control && ['action','value'].map(name => control.dataset[name] ?? '').join() + (control.name ?? '');
export function findSame(root, key) {
    return [...root.querySelectorAll('button,input,summary')].find(control => keyOf(control) === key);
}
export const focusedKey = root => root.contains(document.activeElement) ? keyOf(document.activeElement) : null;

const painted = new WeakMap();
// Chi dung lai DOM khi noi dung thay doi, roi tra focus, chu dang go va cac muc dang mo ve cho cu
export function paint(node, html) {
    if (painted.get(node) === html) return;
    painted.set(node, html);
    const focused = document.activeElement === node ? null : focusedKey(node);
    const typed = [...node.querySelectorAll('input')].map(input => [keyOf(input),input.value]);
    const opened = [...node.querySelectorAll('details[open] > summary')].map(keyOf);
    node.innerHTML = html;
    for (const [key,value] of typed) {
        const input = findSame(node,key);
        if (input) input.value = value;
    }
    for (const key of opened) findSame(node,key)?.parentNode.setAttribute('open','');
    if (focused !== null) (findSame(node,focused) ?? $('main')).focus({preventScroll:true});
}

// Nut bi ve lai giua luc nhan va nha chuot: trinh duyet khong con nut nao de bam, nen trang tu bam nut moi.
// (Cham tay khong can: trinh duyet tim lai nut duoi ngon tay luc nha.)
let pressed;
document.addEventListener('pointerdown', event => pressed = event.target.closest('button'));
document.addEventListener('pointerup', event => {
    const button = event.target.closest('button');
    if (button && pressed?.isConnected === false && event.pointerType === 'mouse' && keyOf(button) === keyOf(pressed)) button.click();
});

// Bam dup hoac giu phim Enter la mot lan bam: lan thu hai se roi trung nut vua hien ra o cho do (xac nhan mua, khai hoa)
document.addEventListener('click', event => {
    if (event.detail < 2) return;
    event.preventDefault();
    event.stopImmediatePropagation();
}, true);
document.addEventListener('keydown', event => { if (event.repeat && event.key === 'Enter') event.preventDefault(); }, true);
