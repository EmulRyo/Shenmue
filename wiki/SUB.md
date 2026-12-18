# SUB — Subtitle texts of the PC version

A SUB file holds the texts of one language of the PC version: the subtitles of the voices and other texts, each one found by a key. The Dreamcast version has no such files: its subtitles are in the [Lip-sync](Lip-sync) tables of the voices.

- **Extension:** `.sub`
- **Magic:** none (the first word is the version, 3)

The files are in `tex/assets/subs/`, named `<language>.<8 hexadecimal digits>.sub`, next to a `<language>.<8 hexadecimal digits>.glyphs` file:

| File                    | Size    | Entries | Texts at  | Line breaks |
|-------------------------|--------:|--------:|-----------|------------:|
| `chineses.351513e6.sub` | 1703593 | 30259   | 0xCEDA4   | 9366        |
| `chineset.fb61c43b.sub` | 1710886 | 30259   | 0xCEDA4   | 9179        |
| `english.0db084a7.sub`  | 1786462 | 30259   | 0xCEDA4   | 9378        |
| `engundub.6ce41697.sub` | 850376  | 30370   | 0xCF9C8   | 0           |
| `french.14f3ef0a.sub`   | 1940383 | 30259   | 0xCEDA4   | 9899        |
| `german.7a19e7e8.sub`   | 1861952 | 30259   | 0xCEDA4   | 9415        |
| `japanese.3bafa172.sub` | 1990635 | 30259   | 0xCEDA4   | 10730       |
| `korean.be68eee9.sub`   | 1928693 | 30259   | 0xCEDA4   | 8934        |

## Layout

```
+---------------------+ 0x00
| Header              |  16 bytes
+---------------------+ 0x10
| Entry 0             |  28 bytes
| Entry 1             |
| ...                 |
| Entry N−1           |
+---------------------+ 0x10 + 28 × N
| Texts               |  null-terminated strings
+---------------------+
```

## Header

| Offset | Size | Type   | Name      | Description |
|-------:|-----:|--------|-----------|-------------|
| 0x00   | 4    | uint32 | `version` | Always 3 |
| 0x04   | 4    | uint32 | `count`   | Number of entries (N) |
| 0x08   | 4    | uint32 | —         | Unknown, always 0 |
| 0x0C   | 4    | uint32 | —         | Unknown, always 0 |

## Entry

| Offset | Size | Type     | Name     | Description |
|-------:|-----:|----------|----------|-------------|
| 0x00   | 12   | char[12] | `key`    | Name of the text (e.g. `ENDSQ003`), null-padded |
| 0x0C   | 12   | char[12] | `next`   | Unknown: another key, often the one of the following line of the same scene (`F1015B001` → `F1015B002`), the same key, or empty |
| 0x18   | 4    | uint32   | `offset` | Offset of the text from the start of the texts |

- The entries are not sorted by key.
- In `english.0db084a7.sub`, `next` is empty in 2634 entries, the same as `key` in 9506 and another key in 18119.
- The offsets grow with the entries, and no two entries share a text.
- `engundub.6ce41697.sub` (English without dubbing) has 111 more entries, all with an empty `next` and the same offset: the file ends where its texts would start, so none has a text.

## Texts

- Null-terminated, mostly in UTF-8 (e.g. `…` as `E2 80 A6`), but not strictly: the bytes `A1 F5`, the line break of the subtitles of the Dreamcast version ([Lip-sync](Lip-sync)), also break the lines here, so no file but `engundub` is valid UTF-8.
- `=@` appears in some French and German texts.
- The Japanese file has a single space for `ENDSQ001` to `ENDSQ010` (see below).

## Voices without lip-sync table

Some voices of the PC version are subtitled only from these files, by times that the executable keeps. The voice that reads the poem of the ending (the streamed music `END`, `scene/03/stream/pc/eng/bgm03.afs`) has the texts `ENDSQ001` to `ENDSQ010`, shown from a number of seconds after the poem appears (function 0x152 of [SCN](SCN), operation 1), 3 seconds later with the Japanese voices. The program loads the poem before the cutscenes and the sound banks of the ending, and starts the music after them: in the English clip, the first four lines start at 77.0, 82.1, 87.6 and 95.6 seconds, 19.9 seconds before these times.

| Key        | From (s) |
|------------|---------:|
| `ENDSQ001` | 96.8     |
| `ENDSQ002` | 101.955  |
| `ENDSQ003` | 107.553  |
| `ENDSQ004` | 115.502  |
| `ENDSQ005` | 121.524  |
| `ENDSQ006` | 124.766  |
| `ENDSQ007` | 128.233  |
| `ENDSQ008` | 135.99   |
| `ENDSQ009` | 138.974  |
| `ENDSQ010` | 141.913  |
| (none)     | 146.702  |
