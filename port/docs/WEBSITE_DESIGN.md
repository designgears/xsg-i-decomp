# Website design spec

The rules for the site (`docs/index.html`). They come from reading six design systems in full: Apple's Human Interface
Guidelines (HIG), Microsoft Fluent 2, Ant Design, Google Material 3, Atlassian and IBM Carbon. Apple is the base. Where
Apple has no rule for web pages (spacing scale, grid, breakpoints), the rule comes from the others. Where the systems
disagree, the rule that helps more people use the page wins. The source of each rule is named next to it.

The look is the site's own, and Apple asks for restraint: "defer to content". The ship's near-black steel, the
catapult's cold light, and gold for the one main action and for what is chosen. Barlow Condensed for headings and
Barlow for text.

## 1. Units

- **Sizes are in rem**, so the page follows the reader's own font size. 1 rem is 16 px at the browser default.
  Atlassian, Carbon and Material all give their tokens in rem. Apple asks that text can grow to 200% without anything
  breaking.
- **Media queries are in em**, so they move with the font size too.
- **px only for hairlines:** 1 px borders and the 2 px focus ring.

## 2. Spacing: one 8-based scale

One scale, nothing off it. The values are the steps Atlassian (`space.050`–`space.1000`) and Carbon (`spacing-01`–`10`)
share, both 8-based with 4 and 12 kept for small parts:

| Token | rem | px | Use |
|---|---|---|---|
| `--s-1` | 0.25 | 4 | icon to label |
| `--s-2` | 0.5 | 8 | between buttons in a group, the least space between targets (Material) |
| `--s-3` | 0.75 | 12 | inside small controls |
| `--s-4` | 1 | 16 | page margin on phones (Material compact), inside buttons, media to its own controls |
| `--s-5` | 1.5 | 24 | gutter, page margin from 600 up (Material), heading to its text |
| `--s-6` | 2 | 32 | section head to its media |
| `--s-7` | 2.5 | 40 | page margin from 1200 up |
| `--s-8` | 3 | 48 | between groups within a section |
| `--s-9` | 4 | 64 | between sections on phones |
| `--s-10` | 6 | 96 | between sections from 840 up (Carbon `spacing-12`) |

- **Related things sit closer than unrelated ones** (Ant: "proximity"; Atlassian: spacing shows how things belong).
  Within a group the step is 8–24, between groups 48, between sections 64–96.
- **Fluent's 4 px unit** fits this scale: every value is a multiple of 4. No 2, 6, 10 or 20 px steps.

## 3. Grid and breakpoints

| Window | Width | Columns | Margin | Gutter | Source |
|---|---|---|---|---|---|
| Compact | under 600 | 4 | 16 | 16 | Material window classes; Carbon small |
| Medium | 600–839 | 8 | 24 | 24 | Material |
| Expanded | 840–1199 | 12 | 24 | 24 | Material; Atlassian 12 columns |
| Large | 1200 and up | 12 | 40 | 24 | Material large |

- **One container** for everything, 81 rem (1296 px) wide at most, including margins (Atlassian's fixed-wide layout).
  Text, pictures, videos and controls all line up on its columns. Atlassian: "Align content containers to grid
  columns; don't overflow into gutters or margins." The only full-width element is the opening band; its text and
  controls stay on the grid.
- **Ant's 24 columns** are left out: Ant itself says 24 is for dense data apps, and two column counts would be two
  systems.
- **Works down to 320 px wide** (Fluent: reflow at 400% zoom; WCAG 1.4.10), with no sideways scrolling of the page.

## 4. Type: five sizes

Ant: "use 3–5 sizes on one page". Apple's sizes (17 body, 15 footnote, 22 title 2) are the base; the two headline sizes
scale with the window, as Material's display styles and Carbon's fluid headings do.

| Token | Size | Line height | Face | Use |
|---|---|---|---|---|
| `--t-small` | 0.9375 rem (15) | 1.45 | Barlow 500 | captions, notes, footer |
| `--t-body` | 1.0625 rem (17) | 1.5 | Barlow 500 | all running text, buttons, links |
| `--t-title` | 1.375 rem (22) | 1.25 | Barlow Condensed 600 (Barlow 500 for the opening's sentence) | h3, list titles, tab names, the opening's sentence |
| `--t-head` | 2.25 → 3.5 rem (36 → 56) | 1.05 | Barlow Condensed 600 | h2, one per section |
| `--t-display` | 3 → 6 rem (48 → 96) | 0.95 | Barlow Condensed 600 | the h1 only |

- **Lines of 40–60 characters** (Material) for text; `max-width: 60ch` on every paragraph.
- **Left aligned, one starting edge** (Ant: "align title and text left, one visual starting point"; Fluent:
  left-align). Nothing is centered.
- **One h1,** an h2 for each section, h3 inside; no levels skipped (Apple, Carbon).
- **Headings balance** their lines. Numbers that sit in columns use tabular figures.
- **Buttons and links in sentence case,** verb first (Fluent, Atlassian, Carbon): "Download the game", not "Download";
  "View the source on GitHub", not "GitHub".

## 5. Color

Dark only, by choice: the page is mostly game pictures, and Apple's own media apps show media on dark. Every value is
a token. Contrast measured against `--ground` and `--steel`:

| Token | Value | On ground / steel | Use |
|---|---|---|---|
| `--ground` | #05080d | | page |
| `--steel` | #0e151d | | panels, buttons, the download band |
| `--edge` | #22303c | 1.5 | separators only (decorative) |
| `--line` | #687c88 | 4.6 / 4.2 | borders of controls (3:1 needed for non-text, WCAG 1.4.11) |
| `--text` | #edf5f6 | 18.1 / 16.6 | text |
| `--soft` | #a9bbc3 | 10.1 / 9.3 | secondary text |
| `--dim` | #8fa3ad | 7.7 / 7.0 | the least important text |
| `--light` | #a8e6e4 | 14.4 / 13.2 | links |
| `--gold` | #f5bb45 | 11.5 / 10.6 | the main action, selected state, focus ring |
| `--ink` | #171204 | 10.7 on gold | text on gold |

- **Every text color reaches 7:1** (Apple: in dark mode strive for 7:1 for small custom text; Ant aims for AAA).
- **Gold marks one thing at a time:** the main action, the selected choice, focus. One primary button per group (Ant,
  Carbon, Atlassian).
- **Color never works alone** (Apple, Atlassian, Material). A selected choice is gold *and* filled, or gold *and*
  carries a bar; a link is light blue *and* underlined.

## 6. Controls

- **Targets at least 44 × 44 px** (Apple 44 pt; WCAG 2.5.5). Main controls 48 px (Material). At least 8 px apart
  (Material). Inline text links are the exception WCAG allows.
- **Corners:** 0.5 rem on controls, 0.75 rem on pictures and videos. Atlassian and Fluent use 4–8 for controls and
  12–16 for media; one radius per kind.
- **Buttons:** primary (gold fill, ink text), secondary (steel with a `--line` border). Hover lightens the fill, as in
  Fluent's dark theme.
- **Choices** (scene, place, picture shape) are a segmented group of toggle buttons with `aria-pressed`; the chosen
  one is filled gold.
- **Tabs** (the menu pages) carry `role="tab"`, move with the arrow keys, and show the chosen one with gold text and a
  4 px bar. On phones the 12 names wrap into a grid of three: no tab bar that scrolls sideways (Apple: avoid overflow
  tabs; Material: no more than four fixed tabs on compact).
- **Focus:** a 2 px gold ring 2 px outside the control (Atlassian, Fluent, Carbon), on every focusable element,
  never removed. Nothing moves or resizes on focus or selection.
- **Links** are underlined (Material). A link that leaves the site says where it goes.

## 7. Layout of each section

Every section is the same, so the reader learns it once (Apple: consistency; Ant: "repetition"):

1. The h2, then one paragraph under it, stacked, left aligned.
2. The media, on the grid, at its own aspect ratio. Apple: "Always display video content at its original aspect
   ratio." Nothing is cropped.
3. The controls for that media under it, on the same left edge.

No carousels: Material says a carousel on a page that scrolls down needs another way to see all items without
scrolling sideways, and advises against arrows beside it. The extras are a grid (3, 2, 1 columns).

## 8. Navigation

- **The bar stays put** (Apple: keep the tab bar visible; Material: don't hide the bar on scroll for screen-reader
  users). Sticky at the top with a solid background. It marks the section on screen with `aria-current` and an
  underline.
- **Download is always in the bar**, on phones too, as the one primary button.
- **On phones** the section links sit behind a "Sections" button (Material's compact navigation: a drawer for more
  than five places) that opens a list of 48 px rows, closes with Escape or a choice, and has `aria-expanded`.
- **A "Skip to content" link** comes first and shows when focused (Carbon; WCAG 2.4.1).

## 9. Motion

Motion explains a change; nothing moves for decoration (Apple: "don't add motion for its own sake"; Atlassian: motion
should have a purpose).

| Token | Time | Use | Source |
|---|---|---|---|
| `--m-fast` | 150 ms | hover, press, color | Atlassian interactions 50–150; Carbon fast-02 |
| `--m-mid` | 250 ms | a picture replacing another, a panel opening | Atlassian transitions 150–400; Material medium |
| `--m-slow` | 400 ms | the cutscene frame opening, a close-up | Atlassian transitions; Carbon slow-01 |

- **Easing** `cubic-bezier(0.2, 0, 0, 1)`, Material's standard curve.
- **Changes are fades,** not slides (Fluent: large top-level changes use a fade). Nothing sweeps across the screen by
  itself (Atlassian: "never use motion that sweeps large areas of the screen").
- **Anything that moves by itself can be paused** (Apple: no autoplay without controls; Fluent carousel: "the user
  must always have the option of pausing auto-play"; WCAG 2.2.2). The opening's pictures have a Pause button; each
  video has a Play/Pause button, reached by Tab and worked with Space or Enter.
- **Videos play only while on screen,** muted, and only when motion is welcome.
- **With reduced motion asked for,** nothing plays or changes by itself and every change is instant (Atlassian; Apple:
  replace movement with fades or nothing).

## 10. Pictures and text

- **Every picture has alt text** that says what it shows. Pictures that open bigger are buttons named "View … full
  size".
- **The full-size view** is a modal `<dialog>`: Escape closes it, focus returns to the button that opened it, and its
  close button is 48 px.
- **Words** are short and plain (Apple, Carbon, Atlassian): active voice, no jargon, the reader as "you".

## 11. Checks before publishing

- `node .work/site/full.mjs` at 1280 and 390: no errors, no missing files, no target under 44 px except inline links.
- Tab through the page: every control is reached, in order, with a visible ring.
- At 200% text size and at 320 px wide: nothing is cut off, and the page never scrolls sideways.
- With reduced motion on: nothing moves by itself.
