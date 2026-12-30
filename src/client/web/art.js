// Hand-drawn bitmap lettering. Draw the title at integer resolution and scale
// it as one sprite so all its bevels, shadows and highlights stay aligned.
const glyphs = {
    S: [126,255,224,224,126,7,7,255,126],
    P: [254,255,231,231,255,254,224,224,224],
    A: [60,126,231,231,231,255,255,231,231],
    C: [126,255,231,224,224,224,231,255,126],
    E: [255,255,224,224,254,224,224,255,255],
    Q: [126,255,231,231,231,231,239,254,127],
    U: [231,231,231,231,231,231,231,255,126],
    D: [252,254,231,231,231,231,231,254,252],
    R: [254,255,231,231,254,252,238,231,231],
    O: [126,255,231,231,231,231,231,255,126],
    N: [195,227,243,251,223,207,199,195,195]
};

export function title() {
    const canvas = document.createElement('canvas');
    canvas.width = 332;
    canvas.height = 108;
    const ctx = canvas.getContext('2d');
    function draw(word, x, y, w, h, colors) {
        const cells = [];
        for (let i = 0; i < word.length; i++) {
            glyphs[word[i]].forEach((bits, row) => {
                for (let j = 0; j < 8; j++) if (bits & (128 >> j))
                    cells.push([x + (i * 9 + j) * w, y + row * h, row]);
            });
        }
        function layer(offset, grow, color) {
            for (const [left, top, row] of cells) {
                ctx.fillStyle = color || colors[row];
                for (let dy = -grow; dy < h + grow; dy++)
                    ctx.fillRect(left - grow + Math.floor((106 - top - dy) / 5),
                        top + dy + offset, w + grow * 2, 1);
            }
        }
        layer(6, 4, '#060a25');
        layer(0, 4, '#060a25');
        layer(5, 1, colors[9]);
        layer(2, 1, colors[8]);
        layer(0, 0);
        for (const [left, top, row] of cells) if (row === 0 || row === 4) {
            ctx.fillStyle = colors[0];
            ctx.fillRect(left + Math.floor((106 - top) / 5), top, w, 1);
        }
    }
    const gold = ['#ffffcb','#ffe96a','#ffda42','#ffcc31','#ffb02c','#ffa027','#ff8d21','#ff7a20','#ff6119','#ab3242'];
    for (let k = 0; k < 3; k++) {
        for (const side of [-1, 1]) {
            const left = side < 0 ? 16 + k * 9 : 296 - k * 3;
            ctx.fillStyle = '#070e35';
            ctx.fillRect(left - 2, 14 + k * 10, 46 - 10 * k, 12);
            ctx.fillStyle = gold[7];
            ctx.fillRect(left, 15 + k * 10, 42 - 10 * k, 7);
            ctx.fillStyle = gold[2];
            ctx.fillRect(left, 15 + k * 10, 42 - 10 * k, 5);
            ctx.fillStyle = gold[0];
            ctx.fillRect(left, 15 + k * 10, 42 - 10 * k, 1);
        }
    }
    draw('SPACE', 42, 4, 5, 5, ['#fff','#fff','#fff','#f2f8ff','#e2f2ff','#c6e4ff','#a2ccff','#87b1fb','#7895ef','#414198']);
    draw('SQUADRON', 17, 53, 4, 5, gold);
    return '<img class="wordmark" alt="Space Squadron" src="' + canvas.toDataURL() + '">';
}

const shapes = {
    user: 'M6 2h6v2h1v4h-1v1H6V8H5V4h1z M5 10h8v1h2v2h1v3H2v-3h1v-2h2z',
    lock: 'M6 1h6v1h1v2h1v4h2v8H2V8h2V4h1V2h1z M7 4v1H6v3h6V5h-1V4z M8 10v4h2v-4z',
    eye: 'M6 4h6v1h2v1h2v2h2v2h-2v2h-2v1h-2v1H6v-1H4v-1H2v-2H0V8h2V6h2V5h2z M5 7H4v1H3v2h1v1h1v1h8v-1h1v-1h1V8h-1V7h-1V6H5z M7 7h4v4H7z',
    hidden: 'M1 2h2v2h2v2h2v2h2v2h2v2h2v2h2v2h-2v-1h-2v-2H5v-1H3v-1H1V8h2V7h2V6H3V4H1z M5 9H4v1h2v1h2V9z M7 4h5v1h2v1h2v2h2v2h-2v2h-2v-2h1V8h-2V7h-3V6H7z',
    sound: 'M1 6h3V5h2V3h2V2h1v14H8v-1H6v-2H4v-1H1z M11 6h2v6h-2z M13 3h2v2h-2z M15 5h2v8h-2z M13 13h2v2h-2z',
    mute: 'M1 6h3V5h2V3h2V2h1v14H8v-1H6v-2H4v-1H1z M11 6h2v2h2V6h2v2h-2v2h2v2h-2v-2h-2v2h-2v-2h2V8h-2z',
    full: 'M2 2h6v2H4v4H2z M10 2h6v6h-2V4h-4z M2 10h2v4h4v2H2z M14 10h2v6h-6v-2h4z',
    shrink: 'M6 2h2v6H2V6h4z M10 2h2v4h4v2h-6z M2 10h6v6H6v-4H2z M10 10h6v2h-4v4h-2z',
    play: 'M4 2h2v1h2v1h2v2h2v1h2v1h1v2h-1v1h-2v1h-2v2H8v1H6v1H4z',
    close: 'M3 3h3v2h2v2h2V5h2V3h3v3h-2v2h-2v2h2v2h2v3h-3v-2h-2v-2H8v2H6v2H3v-3h2v-2h2V8H5V6H3z',
    log: 'M8 1h2v2h3v2h2v6h2v2H1v-2h2V5h2V3h3z M7 14h4v2H7z',
    logout: 'M1 2h8v2H3v10h6v2H1z M11 5h2v1h2v2h2v2h-2v2h-2v1h-2v-3H6V8h5z',
    refresh: 'M5 2h8v2h2V2h2v6h-6V6h2V4H6v2H4v2H2V5h1V4h2z M1 10h6v2H5v2h7v-2h2v-2h2v4h-2v1h-2v1H5v-2H3v2H1z',
    help: 'M5 2h8v1h2v5h-2v1h-2v2H8V8h2V7h2V5H6v2H3V4h2z M8 13h3v3H8z',
    plus: 'M8 2h2v6h6v2h-6v6H8v-6H2V8h6z',
    armor: 'M8 1h2v1h3v1h3v7h-1v2h-2v2h-2v2H7v-2H5v-2H3v-2H2V3h3V2h3z M9 4v10h1v-2h2v-2h1V5h-2V4z',
    shield: 'M6 1h6v1h2v1h1v2h1v2h1v4h-1v2h-1v2h-1v1h-2v1H6v-1H4v-1H3v-2H2v-2H1V7h1V5h1V3h1V2h2z M6 3v1H5v2H4v2H3v2h1v2h1v2h1v1h6v-1h1v-2h1v-2h1V8h-1V6h-1V4h-1V3z M8 6h2v2h2v2h-2v2H8v-2H6V8h2z',
    records: 'M4 1h10v2h3v4h-1v1h-1v1h-2v1h-1v1h-2v2h3v3H5v-3h3v-2H6v-1H5V9H3V8H2V7H1V3h3z M3 5v1h1v1h1V5z M13 5v2h1V6h1V5z',
    heart: 'M3 3h4v1h1v1h2V4h1V3h4v1h2v6h-2v2h-2v2h-2v2H7v-2H5v-2H3v-2H1V4h2z M4 5v3h1V6h2V5z',
    tool: 'M10 1h4v2h-2v2h-1v2h3V5h2V3h1v6h-2v2h-5v1H9v1H8v1H7v1H6v1H5v1H2v-1H1v-3h1v-1h1v-1h1v-1h1V9h1V8h1V4h1V3h2z',
    squad: 'M7 2h4v1h1v4h-1v1H7V7H6V3h1z M1 5h3v4H1z M14 5h3v4h-3z M0 11h1v-1h3v2H3v2H0z M14 10h3v1h1v3h-3v-2h-1z M7 9h4v1h2v2h1v4H4v-4h1v-2h2z',
    shop: 'M2 2h14v2h1v2h1v3h-4V7h-2v2h-2V7H8v2H6V7H4v2H0V6h1V4h1z M2 10h2v4h5v-4h7v6H2z',
    chest: 'M3 3h12v1h2v4h-6V7H7v1H1V4h2z M1 10h6v2h4v-2h6v5H1z M8 8h2v3H8z',
    battle: 'M7 2h4v2h2v1h1v2h2v4h-2v2h-1v1h-2v2H7v-2H5v-1H4v-2H2V7h2V5h1V4h2z M6 5v1H5v6h1v1h6v-1h1V6h-1V5z M8 7h2v4H8z M7 8h4v2H7z',
    hangar: 'M8 1h2v2h1v3h1v2h2v2h2v2h1v3h-2v-1h-3v-1h-2v3H8v-3H6v1H3v1H1v-3h1v-2h2V8h2V6h1V3h1z M8 6v3h2V6z',
    laser: 'M10 1h5L9 8h5l-9 10 2-8H3z',
    ammo: 'M3 3h2v2h1v8H2V5h1zM8 3h2v2h1v8H7V5h1zM13 3h2v2h1v8h-4V5h1z M2 14h4v2H2zM7 14h4v2H7zM12 14h4v2h-4z',
    missile: 'M12 1h5v5h-1v2h-2v2h-2v4h-2v2H8v-4H6v-2H2V8h2V6h4V4h2V2h2z M11 5v2h2V5z M3 12h3v3H3v2H1v-3h2z',
    crown: 'M1 4h2v2h2v2h1V6h1V4h1V2h2v2h1v2h1v2h1V6h2V4h2v5h-1v4H2V9H1z M2 14h14v2H2z',
    coin: 'M6 1h6v1h2v2h2v2h1v6h-1v2h-2v2h-2v1H6v-1H4v-2H2v-2H1V6h1V4h2V2h2z'
};

export function icon(key) {
    const coin = key === 'coin' ? '<path fill="#db7524" d="M6 4h6v1h2v8h-2v1H6v-1H4V5h2z"/><path fill="#ffe55b" d="M8 5h3v8H8z"/><path fill="#fff7be" d="M4 4h4v2H4z"/>' : '';
    return '<svg class="icon i-' + key + '" viewBox="0 0 18 18" aria-hidden="true"><path fill="currentColor" fill-rule="evenodd" d="' + shapes[key] + '"/>' + coin + '</svg>';
}

// Shared 3-tone sprite palette, from dark facets to specular highlights.
const sprites = {
    crate: [
        '   3333333333333333   ',
        '  322422222222224223  ',
        ' 32433233333333323423 ',
        ' 32311211111111121123 ',
        ' 32311212222222121123 ',
        ' 32311211111111121123 ',
        ' 22222223333332222222 ',
        ' 11111113444431111111 ',
        ' 34444443211234444443 ',
        ' 23211213211231211232 ',
        ' 23211212333321211232 ',
        ' 23211211111111211232 ',
        ' 23211211122111211232 ',
        ' 33233333333333333233 ',
        '  222222222222222222  '
    ],
    fighter: [
        '       4          ',
        '       4       33 ',
        '  333  43    3343 ',
        '   2322443333443  ',
        '    23244444433   ',
        '    1134455443    ',
        '   2234455543     ',
        '  31234455443     ',
        '  312334444443    ',
        '    21233433343   ',
        '   51 2133   333  ',
        '  45  32          ',
        '  5               '
    ]
};
export function sprite(name, palette) {
    const rows = sprites[name];
    const paths = palette.map(() => '');
    rows.forEach((row, y) => [...row].forEach((value, x) => {
        if (+value) paths[value - 1] += 'M' + x + ' ' + y + 'h1v1h-1z';
    }));
    return '<svg class="sprite" aria-hidden="true" viewBox="0 0 ' + rows[0].length + ' ' + rows.length + '" shape-rendering="crispEdges">' + paths.map((d, i) => '<path fill="' + palette[i] + '" d="' + d + '"/>').join('') + '</svg>';
}
