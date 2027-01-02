# Original theme

Install the Original theme package and choose **Settings → Display → Themes → Manual theme → original**.
The **original-aurora**, **original-dusk** and **original-tide** variants in the same menu use the same navigation, rows and keypad with different wallpapers and palettes.
Choose **classic** to return to standard navigation. Existing themes keep their defaults.

## Power button on the Activities screen

With footer navigation, tap the running activity’s **name** to open its controls.
Its icon now works as a power button. **If Power confirmation is off, one tap
on the icon ends the activity immediately.** Previously that tap opened the controls.

With confirmation on, the row highlights for four seconds and says "Tap again to
confirm". Tap the icon again, or press the activity's Select navigation key, to
confirm. Press Back to cancel.

## Theme options

These independent, optional strings in `theme.json` select built-in behaviour.
Missing, unknown and non-string values use the standard behaviour for that
option. No theme name is special.

| Field | Value | Effect |
| --- | --- | --- |
| `rows` | `flat` | Use separators for list rows, trailing icons on full-width commands and a light device browser. Grid tiles and confirmation prompts keep their frames. |
| `rows` | `glass` | Tint rounded cards over the background in the device list and command pages. With footer navigation, the scrolling activity list and menu also use these cards. The running activity uses the selected card colour. With footer navigation the title and page markers stay centred between the status icons. |
| `navigation` | `footer` | Reserve a fixed footer, use continuous activity scrolling, a compact header and a sliding menu, and end the swipe sequence at the last activity page. The saved Home layout still applies: list rows and grid tiles scroll continuously above the footer, and the carousel pages sideways with its card and page dots above it. |
| `footer_center` | `help` | With footer navigation, replace the gesture handle with Help. A tap runs the same repair as menu Help and can resend commands. The centre stays blank when no activity is running. |
| `header` | `title_left` | Show the page name at the left of a flat status bar, with the signal, battery and clock at the right and no page markers. Settings pages lose their own heading row; on a Settings subpage, tapping the title goes back. With footer navigation, Settings keeps the footer. |
| `menus` | `cards` or `rows` | Draw the Settings pages, and the menus and lists outside them (the menu, devices, commands, number pad, sleep timer, help, pairing), in one style. `cards`: rounded cards with the value below the name, in groups with a heading; a page that is too long scrolls with a drag or the Up and Down keys. `rows`: one line per setting, the Layout page and its choices included. Without it each page keeps its own style. Under `cards` every list has one margin, gap and row height (two lines of the `Menus` text size, plus `Row Height`), long names are shortened, and these pages follow the `Menus` text size. The menu takes the theme's colours instead of Original's blue. The theme picker keeps its colour samples, and the grid sizes their diagrams under `cards`. |
| `activity_grid` | `1x2`, `1x3`, `2x3`, `2x4`, `2x5` or `3x5` | Show an activity's buttons in a grid of this size (columns × rows) until the user picks a layout on the remote. Without it they are a list. |
| `keypad` | `telephone` | Display digits with letter groups and a centred zero. The two empty cells are skipped for both touch and key navigation. |

For example, add only `"rows": "flat"` to change row styling while keeping
the usual swipe sequence and all twelve keys. The manual theme determines
navigation, the centre action and keypad geometry. Day/night scheduling can change colours,
row styling and artwork without changing either control scheme. The Home
key preference is stored separately for footer and standard navigation.

The [Original manifest](../remote/themes/original/theme.json) uses flat rows, footer navigation and the telephone keypad. Its gradient is a 240 × 320 PNG included by the theme builder.
To supply your own background, put `wallpaper.png` next to `sources.json`
and set `"wallpaper": "wallpaper.png"`. Existing theme icon overrides and
configured activity artwork continue to use the normal lookup rules.

Build the package with `python3 tools/remote_render/build_theme.py original`.
To preview it, copy the built folder into `ROOT/data/themes/original`
and run the host renderer with `render --root ROOT --theme original --view activities -o activities.png`.

## Original navigation

- Activities scroll continuously, with flat rows, left-hand icons and wrapped names.
  Choosing Grid or Carousel in **Settings → Display → Home layout** keeps the footer;
  textured grid themes scheduled for day or night keep their tile artwork. Grid tiles
  above the footer are 112 × 82, so three whole rows fit, and **Settings → Display →
  Snap to rows** makes the grid come to rest on whole rows.
- A fixed footer toggles Devices/Activities, opens existing gestures, and opens Menu.
- Activities → active activity commands → numeric keypad form the horizontal sequence (with Activity Pages on, Music comes first after Activities).
- Home returns to Activities. Reopening an active activity shows its commands from
  the beginning without restarting it. Cold activity starts retain existing safety
  confirmations and progress reporting.
- Commands put labels left and icons right. Mixed-width and icon-only buttons retain
  their mappings and layout semantics.
- The keypad shows 1–9 and centered 0, with telephone letters. Physical navigation
  skips the two empty cells; underlying Plus/Enter key mappings are untouched.
- Menu slides vertically, scrolls, and preserves the underlying list position.
  Help and Sleep Timer use the existing implementations. Devices opens manual
  device controls. Edit in WebUI directs you to the Hub editor.
- The footer opens Devices, gestures and the menu. Configured Favorites are
  available from the menu. RF mappings and long-press handling are unchanged.

The headless UI suite exercises option defaults and combinations, day/night
switching, scrolling, footer hit targets, menu restoration, Home, keypad codes
and settings persistence. The synthetic walkthrough uses fictional activities.

## Optional list settings

With footer navigation and List as the Home layout, these settings apply across
the activity list, commands, device list and keypad as shown below. Choosing
Grid or Carousel restores the standard geometry and captions on all pages.

| Theme key | Values and default | Effect |
| --- | --- | --- |
| `list_pitch` | Integer 72–80 px, default 72 | Activity row height and target command row height. |
| `footer_height` | Integer 28–44 px, default 28 | Sets the footer height and centres its icons on all footer pages. |
| `spacious_list` | Boolean, default false | With flat rows, uses a compact header with page dots, full-width separators and a wider power target. |
| `list_uppercase` | Boolean, default false | Capitalises ASCII and Latin-1 à–þ except ÷ in activity names, full-width flat or glass activity commands and compact header titles. Device names, device commands and menu items keep their case. |
| `wrap_first` | Boolean, default false | Splits activity names wider than two thirds of the label area after the first word when both lines fit. Ignores leading and repeated spaces at the break. |
| `fonts.key_digits` and `fonts.key_letters` | Optional font files, default unset | On telephone keypads in any layout, both faces must fit every key. Otherwise the entire pad uses the normal fonts. |

Scheduled changes keep the manual pitch, footer height and spacious layout
(including the flat rows it requires). Capitalisation, wrapping and keypad
fonts follow the displayed theme. A package that requires any of these
options can declare its [required features](REMOTE_PLUGINS.md) in `needs`.
