import fs from 'node:fs';

const size = 96;
const brailleDots = [[1, 8], [2, 16], [4, 32], [64, 128]];
const dither = [[0, 4], [6, 2], [1, 5], [7, 3]];
const reset = '\x1b[0m';

function ink(red, green, blue, depth) {
    if (depth >= 24) return `\x1b[38;2;${red};${green};${blue}m`;
    if (Math.max(red, green, blue) < 70) return '\x1b[34m';
    if (Math.min(red, green, blue) > 160) return '\x1b[97m';
    if (red > 110 && green > 95 && green > blue * 1.15) return '\x1b[93m';
    return blue > 75 || green < 65 ? '\x1b[95m' : '\x1b[91m';
}

const palette = {
    pink: [255, 74, 166, 95],
    gold: [255, 188, 94, 93],
    cyan: [126, 234, 237, 96],
    mute: [139, 154, 179, 90],
    white: [229, 235, 248, 97],
    red: [255, 116, 126, 91]
};

function colorDepth(output, env) {
    if (!output.isTTY || 'NO_COLOR' in env) return 1;
    return output.getColorDepth?.(env) ?? 1;
}

export function terminal(output = process.stdout, env = process.env) {
    const depth = colorDepth(output, env);
    const width = Math.min(64, Math.max(12, (output.columns ?? 76) - 6));
    const accent = (value, color = 'pink') => {
        if (depth < 4) return value;
        const [r, g, b, fallback] = palette[color];
        const esc = depth >= 24 ? `\x1b[38;2;${r};${g};${b}m` : `\x1b[${fallback}m`;
        return esc + value + reset;
    };
    const write = value => output.write(value + '\n');
    return {
        write,
        accent,
        section(label) {
            write('');
            write('  ' + accent(label, 'pink'));
            write('  ' + accent((output.isTTY ? '─' : '-').repeat(width), 'mute'));
        },
        row(label, value) { write('  ' + accent(label.padEnd(14), 'mute') + (label.length >= 14 ? ' ' : '') + value); },
        note(value) { write('  ' + value); },
        prompt(label) { return '  ' + accent(label, 'gold') + '  '; },
        progress(label) { write('  ' + accent(output.isTTY ? '›' : '>', 'cyan') + '  ' + label); }
    };
}

export function printBanner(output = process.stdout, env = process.env, title = 'ViceWave Radio Setup') {
    const depth = colorDepth(output, env);
    const colors = depth >= 4;
    const ui = terminal(output, env);
    if (!output.isTTY) {
        ui.write(title);
        return;
    }
    const pixels = fs.readFileSync(new URL('./assets/ViceWave.rgba', import.meta.url));
    const availableRows = Math.max(6, (output.rows ?? 32) - 13);
    const columns = Math.min(42, availableRows * 2, Math.max(12, (output.columns ?? 80) - 6));
    const rows = Math.round(columns / 2);
    const left = ' '.repeat(Math.max(2, Math.floor(((output.columns ?? 80) - columns) / 2)));

    output.write('\n');
    for (let row = 0; row < rows; row++) {
        let line = left;
        let currentInk = '';
        for (let column = 0; column < columns; column++) {
            let code = 0, red = 0, green = 0, blue = 0, count = 0;
            for (let dy = 0; dy < 4; dy++) {
                for (let dx = 0; dx < 2; dx++) {
                    const x = Math.floor((column * 2 + dx + 0.5) * size / (columns * 2));
                    const y = Math.floor((row * 4 + dy + 0.5) * size / (rows * 4));
                    const offset = (y * size + x) * 4;
                    const r = pixels[offset], g = pixels[offset + 1], b = pixels[offset + 2];
                    if (pixels[offset + 3] < 128) continue;
                    if (!colors && (0.25 * r + 0.6 * g + 0.15 * b) < (dither[dy][dx] + 0.5) * 30)
                        continue;
                    code |= brailleDots[dy][dx];
                    red += r;
                    green += g;
                    blue += b;
                    count++;
                }
            }
            if (!count) {
                line += ' ';
                continue;
            }
            if (colors) {
                const nextInk = ink(Math.round(red / count), Math.round(green / count),
                    Math.round(blue / count), depth);
                if (nextInk !== currentInk) line += nextInk;
                currentInk = nextInk;
            }
            line += String.fromCodePoint(0x2800 + code);
        }
        output.write(line.trimEnd() + (currentInk ? reset : '') + '\n');
    }
    const titlePadding = ' '.repeat(Math.max(2, Math.floor(((output.columns ?? 80) - title.length) / 2)));
    output.write('\n' + titlePadding + ui.accent(title, 'pink') + '\n');
}
