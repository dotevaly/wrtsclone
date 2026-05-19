# teach — TUI flashcard trainer

Terminal-based vocabulary trainer. Shows definitions, you type the word.
Single-file C++17, zero dependencies (termios + ANSI escape codes only).

## Format

```
word = definition
```

Lines starting with `#` and blank lines are ignored.

## Usage

```
./teach words.txt
```

On launch a menu appears: **Classic Mode** or **Learn Flow [N]**.
Navigate with `j/k`/`↑↓`, adjust `N` with `+/-`/`←→`, select with `Space`.

### Controls

| Key | Action |
|-----|--------|
| Type + Enter | Submit answer |
| Enter (empty) | Skip — shows answer, re-queues card |
| Ctrl+Q | Quit (also `q` in menus/wait screens) |
| Space | Next card / confirm in menus |
| j/k / ↑↓ | Navigate menu |
| +/- / ←→ | Adjust card count (Learn Flow menu) |
| a/b/c/d | Answer multiple choice |
| R | Retry wrong words (in summary) |

Answer matching strips case and punctuation — `"Aberration!"` and `"aberration"` both match.

If your answer is close but not exact (edit distance ≤ 2, one contains the other, or long common prefix), you get a Y/N prompt to decide whether to count it correct.

Skipped cards cycle back through the deck. If all cards in a pass are skipped, the round ends.

## Build

```
g++ -std=c++17 -O2 -o teach teach.cpp
```

## Layout — Classic Mode

```
#####---------------  8/25          ← top bar (pink/green/white progress)
────────────────────────────────    ← bottom border
                                      │
┌────────────────────────────────┐   │  ← definition box (pink border)
│  > Definition:                 │   │
│    stubbornly uncooperative    │   │
└────────────────────────────────┘   │
                                      │  ← sidebar border (purple, full height)
                           Correct 5 │
                           Wrong   3 │
                           Left   17 │
                           Done 8/25 │
                                      │
┌─────────────────────────────────────┘
│  Answer: _                          │  ← input box (pink border)
└─────────────────────────────────────┘

[SPACE] next  [Q] quit              ← bottom bar
```

### Layout — Learn Flow (Flashcard stage)

```
#####-------  Flashcard  3/5        ← top bar (pink/purple/red/white per-card)
────────────────────────────────    ← bottom border
                                      │
┌────────────────────────────────┐   │
│  > Definition:                 │   │
│    stubbornly uncooperative    │   │
└────────────────────────────────┘   │
                                      │  ← sidebar border
                        Completed: 5 │
                        Attempts: 12 │
                        Wrong: 3     │
                        Left: 895    │
                                      │
┌─────────────────────────────────────┘
│  [SPACE] reveal answer              │  ← bottom box with prompt
└─────────────────────────────────────┘

[SPACE] reveal  [Q] quit            ← bottom bar
```

### Layout — Learn Flow (Multiple Choice stage)

```
#####----  Multiple Choice  2/5    ← top bar
────────────────────────────────
┌────────────────────────────────┐
│  > Definition:                 │
│    stubbornly uncooperative    │
└────────────────────────────────┘
                                    │
┌───────────────────────────────────┘
│  a) recalcitrant                  │
│  b) loquacious                    │
│  c) cogent                        │
│  d) aberration                    │
│  [a/b/c/d] answer  [Q] quit      │
└───────────────────────────────────┘
```

## Colour scheme

| Constant  | ANSI code      | Usage |
|-----------|----------------|-------|
| `PNK`     | `38;5;200`     | Labels, borders, correct, typing-complete bar |
| `PPL`     | `38;5;141`     | Wrong, sidebar border, MC-complete bar |
| `WHT`     | `38;5;255`     | Remaining, neutral text |
| `RED`     | `38;5;196`     | Incorrect progress bar segments |
| `BLD`     | `\033[1m`      | Bold text |
| `REV`     | `\033[7m`      | Reverse video (bottom bar) |

## Code structure (`teach.cpp`, ~1125 lines)

### Organisation

| Section | Lines | Description |
|---------|-------|-------------|
| Includes & constants | 1–21 | `#include`s, ANSI colour strings |
| Structs | 23–35 | `Card` (word/def), `Stats` (counters + `level` map) |
| Terminal helpers | 37–91 | `raw_mode`, `getch`, `getraw`, `cols`, `rows`, `restore_mode`, `cleanup` |
| Load | 93–123 | `load_cards(path)` — parses `word = def` lines |
| Normalize | 125–149 | `normalize(s)` — strips case/punctuation, collapses spaces |
| Fuzzy match | 151–176 | `is_partial_match(a,b)` — edit distance ≤ 2, contains, or long prefix |
| Wrap | 178–204 | `wrap(s, w)` — word-wrap text to width |
| Draw helpers | 206–214 | `say`, `say_styled` — cursor-positioned output |
| Top bar | 218–243 | `draw_topbar` — progress bar + label + bottom border |
| Box helpers | 248–291 | `draw_box_top`, `draw_box_bottom`, `draw_box_line` — unicode box drawing |
| Stats sidebar | 295–315 | `draw_stats` — right-side stats panel |
| Chatbox | 321–378 | `draw_chatbox`, `update_chatbox_input`, `draw_bottom_box`, `update_chatbox_feedback` |
| Card screen | 382–419 | `draw_card` — definition box layout |
| Bottom bar | 423–428 | `update_bottom_bar` — reverse-video status line |
| Summary | 446–549 | `show_summary` — session end screen |
| Game round (classic) | 520–608 | `play_round` — full classic typing loop |
| Menu | 614–698 | `show_main_menu` — mode + card count selection |
| Flashcards | 702–755 | `play_flashcards` — reveal-only stage |
| Multiple choice | 757–909 | `play_multiple_choice` — a/b/c/d with cycling |
| Typing stage | 911–1049 | `play_typing_stage` — typing with wrong-answer cycling |
| Learn flow | 1051–1093 | `play_learn_flow` — batch orchestrator |
| Main | 1095–1125 | `main` — menu dispatch, classic/learn loop |

### Key data structures

```cpp
struct Card {
    string word;          // The answer
    string def;           // The definition shown
};

struct Stats {
    int correct = 0;      // Total correct attempts
    int wrong_count = 0;  // Total wrong attempts
    int skipped = 0;      // Total skips
    int streak = 0;
    int best = 0;         // Best streak
    vector<Card> wrong;   // List of cards answered wrong (may have dupes)
    map<string,int> level; // Per-card progress: 0=none, 1=wrong, 2=MC correct, 3=typing correct
};

struct MenuChoice { int mode; int cards_per_stage; };
// mode: 0=classic, 1=learn, -1=quit
```

### How Learn Flow works

1. All cards get `level[word] = 0` in `st.level`.
2. The loop picks a **batch** (up to `cards_per_stage`) of cards with `level < 3`.
3. Batch goes through 3 stages:
   - **Flashcards** (`play_flashcards`): shows definition, press Space to reveal answer, Space to advance. No level changes.
   - **Multiple Choice** (`play_multiple_choice`): 4 options (1 correct + 3 random from full deck). Wrong → `level = max(level, 1)` + re-queue. Correct → `level = max(level, 2)`. Cycles until all correct or all wrong in a pass.
   - **Typing** (`play_typing_stage`): same typing UI as classic. Wrong → `level = max(level, 1)` + re-queue. Correct → `level = max(level, 3)`. Cycles until all correct or all wrong/skip in a pass.
4. After each batch, check if any card reached level 3. If none did, break (no progress).
5. Continue with next batch of uncompleted cards.
6. When done, show summary with `completed / total_deck`.

### How Classic Mode works

`play_round` shuffles all cards, iterates through them with typing. Skipped cards re-queue. After all cards answered or all skipped, shows summary. The `level` map is not used (empty), so `draw_topbar` and `draw_stats` fall back to the original correct/wrong/remaining display.

### Progress bar (`draw_topbar`)

- When `st.level` is non-empty: pink = level 3 cards, purple = level 2, red = level 1, white = remaining (level 0).
- When `st.level` is empty (classic): pink = `st.correct`, purple = `st.wrong_count`, white = remaining.

### Stats sidebar (`draw_stats`)

Accepts an optional `total_deck` parameter. When `!st.level.empty() && total_deck > 0`, shows:
```
Completed: X   (cards at level 3)
Attempts: Y    (correct attempts)
Wrong: Z       (wrong attempts)
Left: W        (total_deck - completed)
```
Otherwise shows original:
```
Correct: X
Wrong: Y
Left: Z
Done: X+Y / total
```

### Summary (`show_summary`)

Accepts `total_deck` parameter. When levels present, displays `completed / total_deck` as the main stat and uses per-card level counts for the progress bar. Otherwise uses attempt counts.

### Drawing approach

All drawing uses ANSI escape sequences: `\033[row;colH` for cursor positioning, `\033[2J\033[H` for clear screen. The screen is fully redrawn for each card (or state change) rather than patched incrementally. `flush()` is called after each draw operation.

### Input handling

- `getraw()` — single raw byte read, no escape sequence processing.
- `getch()` — reads a byte; if it starts `\033` (escape), reads and discards the rest of an ANSI sequence, returns 0. Used for menus.
- Menu navigation uses `getraw()` directly to detect `\033` sequences for arrow keys.
- Typing input uses `getraw()` to capture every keystroke.

### State machine details

**Classic play_round:**
```
deck = shuffle(all cards)
while deck not empty:
  for each card in deck:
    draw card + chatbox
    loop:
      getraw → append to input / backspace / enter
      if enter and input empty → skip, re-queue
      if enter and input non-empty → evaluate (exact/fuzzy/wrong)
        show feedback
        wait for Space
      if Ctrl+Q → quit
  if next_pass empty → done
  if next_pass.size == deck.size → stuck, done
  deck = shuffle(next_pass)
show summary
```

**Learn flow batching:**
```
level[all cards] = 0
while any_progress:
  batch = pick up to N cards with level < 3
  if batch empty → done
  play_flashcards(batch)
  play_multiple_choice(batch)
  play_typing_stage(batch)
  any_progress = (any card in batch reached level 3)
show summary(completed / total_deck)
```

## Current state

- [x] Load word = definition pairs from file
- [x] Shuffle deck each round
- [x] Show definition, type answer
- [x] Case + punctuation insensitive matching
- [x] Fuzzy/partial match with Y/N prompt (close answers get a chance)
- [x] Skip with empty Enter (re-queues card, shows answer)
- [x] Multi-pass: skipped cards get shuffled back until answered or all skipped
- [x] Full-width top progress bar (pink=correct/green=wrong/white=remaining)
- [x] Top bar bottom border
- [x] Right sidebar with stats and full-height purple border
- [x] Definition in a pink-bordered box
- [x] Chatbox-style input box at bottom (pink border)
- [x] Coloured feedback inline (Correct/Wrong/Skip)
- [x] Summary screen with wrong words listed
- [x] Retry wrong words
- [x] Ctrl+Q quit during typing, `q` or Ctrl+Q in menus
- [x] Bold definition text for clarity
- [x] Default terminal background (no custom bg override)
- [x] **Start menu** — choose Classic Mode or Learn Flow at launch
- [x] **Learn Flow** — 3-stage learning progression with configurable card count
- [x] **Stage 1: Flashcards** — view definition, press SPACE to reveal answer
- [x] **Stage 2: Multiple Choice** — pick from 4 options (distractors from full deck), wrong answers re-queue
- [x] **Stage 3: Typing** — type the word, wrong answers re-queue for another cycle
- [x] **Batch processing**: after completing a batch, next batch is picked from remaining deck — runs through all cards
- [x] **Per-card progress bar**: pink=typing correct, purple=MC correct, red=incorrect, white=remaining
- [x] **Enhanced stats sidebar**: shows Completed count, Attempts, Wrong, Left (based on full deck size)
- [x] **Summary shows completed/total** (e.g. "12 / 900") instead of attempt counts
- [x] **Menu navigation** with j/k or arrow keys, +/- to adjust card count

## AI agent instructions

When continuing work on this project, an AI agent should:

1. **Read this README** first to understand the current state and architecture.
2. **Update this README** after making changes — mark new items as `[x]` or add new bullet points under "Current state". Keep layout diagrams accurate and update the code structure table.
3. **Match existing code style**: ANSI colour constants at top, terminal/load/normalize/wrap/draw helpers/game logic sections, `using namespace std;`.
4. **Know the key patterns**:
   - All drawing is full-screen redraw via `\033[2J\033[H`.
   - `draw_topbar`, `draw_stats`, `draw_card`, `draw_chatbox`, `draw_bottom_box` are the main render functions.
   - `getraw` vs `getch` distinction: use `getraw` for typing input, `getch` for menu navigation.
   - Level map (`st.level`) drives the progress bar in learn flow; when empty the classic fallback is used.
   - `total_deck` is threaded through stages for the stats sidebar; it defaults to 0, so classic mode is unaffected.
   - `goto` is used in `play_multiple_choice` to break out of nested loops (tagged `next_card_mc:`).
5. **Test** by compiling with `g++ -std=c++17 -O2 -o teach teach.cpp` and running a quick smoke test (`printf '\x11' | ./teach words.txt` should exit 0). For a deeper test of learn flow, run `printf 'j \x11' | ./teach words.txt` (opens menu, selects learn flow, quits).
