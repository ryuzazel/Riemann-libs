# Provider kit

This folder has everything you need:

| File | Purpose |
|------|---------|
| `agent` (or `agent.exe` on Windows) | The program that keeps running and uploads your data |
| `config.yml` | Configuration (interval, key, marketplace address) |
| `data.json` | Your data. The only file you edit day to day |
| `Info.md` | Your product page: explains your data to buyers (see below) |
| `README.md` | This guide |

## Quickest way: just the program and your key

Create your store on the marketplace site to get your `sk_...` key, then run:

```sh
./agent -server https://data.example.com -key sk_... /path/to/data.json
```

No `config.yml` is needed. The agent creates `e2e.key` next to your data file; an `Info.md` in that folder is
published too. To keep the key out of the shell history and process list, set `RIEMANN_SELLER_KEY` (and
`RIEMANN_SERVER`) instead of using the flags.

## How to use (with config.yml)

1. Open `config.yml` and fill in `server.url` and `server.seller_key` (the marketplace gives you both).
2. Run the `agent` (double-click on Windows; on Linux/Mac: `./agent` in a terminal).
3. Edit `data.json` whenever you like: add, change or delete records and save.
   The agent notices and uploads the change on the next interval.
4. To stop it: `Ctrl+C`.

Tip: the agent can be run from another folder with `./agent -dir /path/to/the/folder`.

## The data.json format

For uploading **only what changed** to work, use a **list of objects**, each with a unique
identifier field (`id` by default, text or number):

```json
[
  { "id": 1, "product": "Coffee", "price": 2.5 },
  { "id": 2, "product": "Cocoa",  "price": 6.0 }
]
```

If the file has another shape (an object at the top level, items without `id`, repeated ids...)
it still works, but the agent uploads the **whole file** on every change (and says so in the terminal).

If you save JSON with a syntax error, the agent **ignores** the edit, warns you, and keeps the last
good version on the marketplace. Fix it and save again.

## Encryption: the marketplace cannot read your data

The agent **encrypts `data.json` on your machine** before uploading it (AES-256-GCM), and delivers the
decryption key to each buyer using post-quantum encryption (ML-KEM-768). The marketplace only ever stores
ciphertext, and it refuses anything that is not encrypted.

- The first time it runs, the agent creates **`e2e.key`** in this folder. It is your master secret: keep it
  private and never share it. If you lose it nothing breaks: the agent makes a new one, re-encrypts your data
  and re-issues access to current buyers.
- **Keep the agent running.** It is what unlocks a new buyer (usually within a few seconds of the purchase).
- When a buyer's key is revoked or expires, the agent switches to a new data key by itself and re-encrypts, so the
  revoked buyer cannot read new data.
- You see buyers only as opaque key ids and a short key fingerprint in the agent log.
- `Info.md` is **not** encrypted: it is your public product page.

## Info.md: explain your data to buyers

`Info.md` works like the **README of a GitHub project**: you write Markdown and the marketplace
shows it, formatted, on your product page. Use it to say what the data is, where it comes from,
how often it is updated, what each field means, examples, contact details...

- Edit and save: the agent uploads it by itself (only when the file changes).
- Deleted `Info.md`? The page disappears from the catalogue. Created it again? It comes back.
- Limit of **256 KB**, in **UTF-8** (the default of current editors).
- It is visible to **anyone browsing the catalogue**, even before they get access. Put nothing secret in it.

What you can use (the same Markdown as GitHub):

| To get | Write |
|--------|-------|
| Headings | `# Title`, `## Subtitle`, `### ...` |
| Bold / italic | `**bold**`, `*italic*`, `~~strikethrough~~` |
| Code | `` `short` `` or a block with three backticks |
| Lists | `- item`, `1. item`, `- [x] task` |
| Tables | `\| column \| other \|` + a `\|---\|---\|` row |
| Quote | `> text` |
| Links | `[text](https://site.com)` |
| Separator line | `---` |

Security details: raw HTML (`<b>`, `<script>`...) is **not** interpreted and appears as text.
Links only work with `http://`, `https://` and `mailto:`. Images from other sites are blocked by the
browser and appear as links; small embedded images (`data:image/png;base64,...`) work.

## config.yml, field by field

### `server`
- `url`: address of the marketplace, e.g. `https://data.example.com`.
- `seller_key`: your upload key. **Do not share it.**

### `sync`
- `interval`: how often the agent checks `data.json`. Examples:
  `"500ms"`, `"10s"`, `"5m"`, `"2h"`, `"1h30m"`. Minimum 100ms.
  If the file has not changed, nothing happens (no network used).
  Buyers who subscribe to live updates receive each change within about one interval, so use `"500ms"` for near real time.
- `data_file`: name of the data file (default `data.json`).
- `id_field`: name of each record's identifier field (default `id`).
- `info_file`: name of the Markdown information file (default `Info.md`).

## How uploading works

1. The agent keeps the last version the marketplace confirmed.
2. On each cycle, if `data.json` changed, it computes the difference: new, changed and removed records.
3. It sends **only the difference** (compressed) together with a fingerprint (hash) of the expected result.
4. The marketplace applies it, checks the fingerprint and confirms.
   If anything does not match (network drop, someone touched the server...), it asks for the whole file and everything realigns by itself.

## Common problems

| Message in the terminal | What to do |
|-------------------------|------------|
| `the server rejected the seller_key` | Check the key in `config.yml` |
| `unable to reach the server` | Check `server.url` and your internet; the agent retries by itself |
| `invalid data.json` | JSON syntax error; fix it and save |
| `invalid sync.interval` | Use a number plus a unit: `30s`, `5m`, `2h`, `500ms` |
