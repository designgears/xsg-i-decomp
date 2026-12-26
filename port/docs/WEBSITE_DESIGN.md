# Website design spec

The rules every part of the site (`docs/index.html`) follows. Apple's Human Interface Guidelines are the base, for
usability and accessibility. Spacing, grid, type steps and breakpoints are taken from the others where Apple's are for
apps rather than web pages:

| Topic | Taken from | Rule here |
|---|---|---|
| Accessibility, touch targets, text sizes, contrast, motion | Apple HIG | 44 px targets, 17 px body, 4.5:1 text, reduced motion honored |
| Spacing scale | Fluent 2 (4 px unit), Atlassian (8 px rhythm), Carbon (spacing tokens) | one 4 px scale, 8 px steps from 16 up |
| Grid | Material 3, Carbon, Ant Design | 12 columns, gutters by window size |
| Breakpoints | Material 3 window size classes | compact < 600, medium 600–839, expanded 840 and up |
| Tokens | Fluent 2, Carbon | every size is a named custom property on `:root` |

The look itself stays the site's own: the ship's near-black steel, the catapult's cold light, gold for what is chosen,
Barlow and Barlow Condensed.

## Spacing: one scale, nothing off it

A 4 px unit. Below 16 px the steps are 4 px; from 16 px they go up in 8 px or larger steps. There is no other
spacing scale on the page.

| Token | px | Use |
|---|---|---|
| `--s1` | 4 | hairline gaps between joined controls |
| `--s2` | 8 | gap inside a group of buttons, label to its line |
| `--s3` | 12 | padding inside small controls |
| `--s4` | 16 | gap between a heading and its text, compact side margin, compact gutter |
| `--s5` | 24 | gap between controls in a row, medium gutter |
| `--s6` | 32 | gap between groups, expanded gutter |
| `--s7` | 40 | padding of large buttons |
| `--s8` | 48 | gap between blocks inside a section |
| `--s9` | 64 | gap between list columns, large padding |
| `--s10` | 80 | widest side margin |
| `--s11` | 96 | section gap on small screens |
| `--s12` | 128 | panel padding on large screens |
| `--s13` | 160 | section gap on large screens |

A size that grows with the window is a `clamp()` between two tokens (`clamp(var(--s4), 5vw, var(--s10))`), never
between free numbers. Borders (1–3 px) are line weights, not spacing.

## Grid

- Content sits in `.in`: at most 1180 px of content plus the side margins, centered.
- Side margin `--side`: `clamp(--s4, 5vw, --s10)`, so 16 px on a phone and 80 px on a wide screen.
- 12 columns. Gutter `--gutter`: 16 px compact, 24 px medium, 32 px expanded.
- Layouts use whole columns: three feature lists and the three battle notes are 4 + 4 + 4; the download panel is
  5 + 7; the menu is 3 + 9 (names, then the picture). Compact windows use one column.
- Pictures and clips that are the subject of a section run the full width of the window, outside the grid.

## Breakpoints

Material 3's window size classes: compact below 600 px, medium 600–839 px, expanded 840 px and up. Media queries use
only these widths (`max-width: 839px`, `max-width: 599px`).

## Type

Apple's text sizes, with one display face for headings.

| Token | px | Apple style | Use |
|---|---|---|---|
| `--t-foot` | 13 | Footnote | — |
| `--t-sub` | 15 | Subheadline | footer, fine print |
| `--t-body` | 17 | Body | running text, the smallest size on the page except the footnote |
| `--t-lead` | 20 | Title 3 | section introductions (as the lower end of a clamp), buttons, nav |
| `--t-t2` | 22 | Title 2 | labels on pictures, menu names on phones, list headings in the download panel |
| `--t-t1` | 28 | Title 1 | card and column headings |
| `--t-lg` | 34 | Large Title | the largest menu names, extra headings on wide screens |
| `--t-d` | 48–96 | display | section headings, `clamp(48px, 6.4vw, 96px)` |

- The page title in the opening is set by the window width (a wordmark), outside the scale.
- Body line height 1.5; headings 1 to 1.15; buttons and labels 1.3.
- Running text at most about 50 characters a line in introductions, 70–80 in the footer.
- Text grows with the window only as a `clamp()` between two sizes of this table.

## Accessibility (Apple HIG first)

- **Targets:** every link and button is at least 44 × 44 px, on every window size. Links inside a sentence are the
  one exception (as WCAG 2.5.8 allows): they keep the line's height.
- **Contrast:** text at least 4.5:1 against what is behind it (`--dim`, the faintest text, is 4.9:1; `--soft` 10:1).
  A control's boundary at least 3:1 (`--line`, 3.3:1) where its fill alone would not show it.
- **Focus:** a 3 px gold ring around whatever has keyboard focus; dark (ink) on gold controls.
- **Motion:** with reduced motion asked for, nothing moves by itself (no fades between header pictures, no zooms, no
  clips playing, no smooth scrolling), and controls change without transitions.
- **Names:** every control has a text name; pictures have descriptions; the comparison slider is a real range input.
- **Color** is never the only sign of state: chosen buttons are gold *and* say so to assistive technology
  (`aria-pressed`, `aria-selected`).
- Pinch zoom is never blocked; text sizes are in px but the page reflows at 200% zoom without sideways scrolling.

## Components

| Component | Height | Padding | Type |
|---|---|---|---|
| Nav link | 44 min | `--s2` block | `--t-lead` display |
| Large button (`.btn`) | 52 | `--s3` × `--s7` | `--t-body` semibold |
| Choice button (`.pick`, `.ctl`) | 44 min | `--s2` × `--s5` | `--t-lead` display |
| Icon button (arrows, close, pause) | 48 (pause 44) | — | — |
| Menu name | 44 min | `--s3` inline | `--t-t2`–`--t-lg` display |

Secondary controls (steel fill) carry a 1 px `--line` outline so they read as controls against the page.
