"""Firmware size map: attributes every byte of the linker map to a component.

Usage: python scripts/mapsize.py [.pio/build/knob/firmware.map] [--objects N]
(`pixi run size` builds first and runs this.)
"""
import collections
import re
import sys

SECTIONS = {'.flash.text': 'code', '.flash.rodata': 'rodata', '.iram0.text': 'iram',
            '.iram0.vectors': 'iram', '.dram0.data': 'data', '.dram0.bss': 'bss'}

GROUPS = [  # (component, regex on archive/object name), first match wins
    ('WLAN + TCP/IP', r'^lib(net80211|pp|wpa_supplicant|phy|coexist|esp_wifi|lwip|esp_netif|'
                      r'mbedcrypto|mbedtls|mbedx509|esp_coex|wpa)\.a$|^(Network|WiFi|STA|AP)\w*\.cpp\.o$'),
    ('LVGL fonts', r'^lv_font_'),
    ('LVGL', r'^lv_'),
    ('USB host (QMX)', r'^libusb\.a$'),
    ('Arduino_GFX', r'^Arduino_'),
    ('Arduino core + libs', r'^libFrameworkArduino\.a$|^(Wire|SPI|Preferences)\.cpp\.o$'),
    ('C/C++ runtime', r'^lib(c|m|gcc|stdc\+\+|newlib)\.a$'),
    ('App', r'^\[app\]'),
]


def parse(path):
    lines = open(path, errors='replace').read().split('\n')
    start = next(i for i, l in enumerate(lines) if l.startswith('Linker script and memory map'))
    by = collections.defaultdict(collections.Counter)
    out = pending = None
    for l in lines[start:]:
        m = re.match(r'^(\.[\w.]+)(\s|$)', l)
        if m:
            out, pending = m.group(1), None
            continue
        if out not in SECTIONS:
            continue
        m = re.match(r'^ (\.\S+)\s*$', l)
        if m:
            pending = m.group(1)
            continue
        m = re.match(r'^ (\.\S+)\s+0x[0-9a-f]+\s+0x([0-9a-f]+)\s+(\S.*)$', l)
        if m:
            sec = m.group(1)
        elif pending:
            sec = pending
            m = re.match(r'^\s+0x[0-9a-f]+\s+0x([0-9a-f]+)\s+(\S.*)$', l)
        pending = None
        if not m:
            continue
        size, f = int(m.groups()[-2], 16), m.groups()[-1]
        if not size:
            continue
        lib = re.search(r'([^/]+\.a)\(([^)]+)\)', f)
        if '.str1.' in sec and size > 16384:
            # ld merges the string literals of the whole image into the first
            # object's .str1.* section: not that object's size.
            name, obj = '[merged strings]', ''
        elif lib:
            name, obj = lib.group(1), lib.group(2)
        elif '/src/' in f and '/libdeps/' not in f and '/lib' not in f.split('/src/')[0][-8:]:
            name, obj = '[app] ' + f.split('/src/')[-1], ''
        else:
            name, obj = f.split('/')[-1], ''
        by[(name, obj)][SECTIONS[out]] += size
    return by


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    path = args[0] if args else '.pio/build/knob/firmware.map'
    nobj = int(sys.argv[sys.argv.index('--objects') + 1]) if '--objects' in sys.argv else 15
    by = parse(path)

    comp = collections.defaultdict(collections.Counter)
    for (name, _), c in by.items():
        g = next((g for g, rx in GROUPS if re.search(rx, name)), 'ESP-IDF (other)')
        if name == '[merged strings]':
            g = 'string literals (logs, formats)'
        comp[g].update(c)

    cols = ['code', 'rodata', 'iram', 'data', 'bss']
    total = collections.Counter()
    for c in comp.values():
        total.update(c)
    flash = lambda c: c['code'] + c['rodata'] + c['iram'] + c['data']
    print(f"{'component':40s} {'flash':>9s} " + ' '.join(f'{k:>8s}' for k in cols))
    for g, c in sorted(comp.items(), key=lambda x: -flash(x[1])):
        print(f"{g:40s} {flash(c):9d} " + ' '.join(f'{c[k]:8d}' for k in cols))
    print(f"{'total':40s} {flash(total):9d} " + ' '.join(f'{total[k]:8d}' for k in cols))

    print(f'\nlargest {nobj} objects (flash bytes):')
    objs = sorted(by.items(), key=lambda x: -flash(x[1]))[:nobj]
    for (name, obj), c in objs:
        print(f"{flash(c):9d}  {name} {obj}")


if __name__ == '__main__':
    main()
