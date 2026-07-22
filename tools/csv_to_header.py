#!/usr/bin/env python3
"""
csv_to_header.py

Converts the literary clock's quotes CSV into a C header (quotes_data.h)
that gets compiled directly into the Arduino sketch as a flash-resident array.

Expected CSV format (pipe-delimited, no header row):
    HH:MM|bold phrase|quote text|book title|author|nsfw flag (YES/NO)

- `bold phrase` must appear verbatim (case-insensitive) inside the quote text;
  the sketch matches it at runtime to find and emphasize the time reference.
- Rows flagged nsfw=YES are skipped.
- The display's built-in font is ASCII-only, so non-ASCII characters are
  transliterated: accented Latin letters are stripped to their base letter
  (e.g. Bronte instead of Brontë) via Unicode NFKD decomposition, and a few
  characters that NFKD would otherwise silently drop entirely are substituted
  explicitly first (see SPECIAL_SUBS below).

Usage:
    python3 tools/csv_to_header.py
    python3 tools/csv_to_header.py --csv path/to/quotes.csv --out path/to/quotes_data.h
"""

import argparse
import csv
import unicodedata

# These get silently DROPPED by NFKD+ascii-ignore (verified empirically) rather
# than cleanly substituted, so handle them explicitly first.
SPECIAL_SUBS = {
    '\u2013': '-',    # en dash
    '\u2014': '-',    # em dash
    '\u00b0': 'deg',  # degree sign
    '\u00a3': 'GBP',  # pound sign
    '\u00bc': '1/4',  # one quarter (NFKD mangles this to "14", not "1/4")
    '\u00bd': '1/2',  # one half
    '\u00be': '3/4',  # three quarters
    '\u00f8': 'o',    # o with stroke (e.g. "Nesbø" - NFKD drops this entirely)
    '\u00d8': 'O',    # O with stroke
}


def to_ascii(s):
    for ch, sub in SPECIAL_SUBS.items():
        s = s.replace(ch, sub)
    # Everything else (accented Latin letters) decomposes cleanly via NFKD
    return unicodedata.normalize('NFKD', s).encode('ascii', 'ignore').decode('ascii')


def c_escape(s):
    s = to_ascii(s)
    s = s.replace('\\', '\\\\').replace('"', '\\"')
    s = s.replace('\n', ' ').replace('\r', ' ')
    return s


def convert(csv_path, header_path, delimiter='|'):
    with open(csv_path, newline='', encoding='utf-8') as f:
        rows = list(csv.reader(f, delimiter=delimiter))

    entries = []
    skipped = 0
    for r in rows:
        if len(r) < 6:
            skipped += 1
            continue
        time_str, bold_phrase, quote_text, book, author, nsfw = r[:6]
        if nsfw.strip().upper() == 'YES':
            skipped += 1
            continue
        entries.append((
            time_str.strip(), bold_phrase.strip(), quote_text.strip(),
            book.strip(), author.strip()
        ))

    with open(header_path, 'w', encoding='ascii') as out:
        out.write("// Auto-generated from CSV. Do not hand-edit; regenerate instead.\n")
        out.write("#ifndef QUOTES_DATA_H\n#define QUOTES_DATA_H\n\n")
        out.write("struct Quote {\n")
        out.write("  const char* time;        // \"HH:MM\", 24-hour\n")
        out.write("  const char* boldPhrase;  // exact substring inside `text` to emphasize\n")
        out.write("  const char* text;        // the full quote\n")
        out.write("  const char* book;\n")
        out.write("  const char* author;\n")
        out.write("};\n\n")
        out.write(f"const int QUOTES_COUNT = {len(entries)};\n\n")
        out.write("const Quote QUOTES[QUOTES_COUNT] = {\n")
        for t, bp, txt, book, author in entries:
            out.write(
                f'  {{"{c_escape(t)}", "{c_escape(bp)}", "{c_escape(txt)}", '
                f'"{c_escape(book)}", "{c_escape(author)}"}},\n'
            )
        out.write("};\n\n")
        out.write("#endif\n")

    print(f"Wrote {len(entries)} quotes to {header_path} ({skipped} rows skipped)")


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description="Convert the quotes CSV into quotes_data.h")
    parser.add_argument('--csv', default='data/quotes.csv', help='Path to the source CSV (default: data/quotes.csv)')
    parser.add_argument('--out', default='literary_clock/quotes_data.h', help='Path to write the header (default: literary_clock/quotes_data.h)')
    parser.add_argument('--delimiter', default='|', help='CSV field delimiter (default: "|")')
    args = parser.parse_args()

    convert(args.csv, args.out, delimiter=args.delimiter)
