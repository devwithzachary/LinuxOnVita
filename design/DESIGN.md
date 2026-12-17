# LinuxOnVita Material Design 3 Design System ("Vita Cobalt")

**Seed Color:** `#2F7CF6` (Vita Cobalt / PlayStation Blue)
**Applies To:** `LinuxOnVita.vpk` (VitaOS launcher), `linuxonvita-web` (official website), first-launch Linux GUI installer, and first-party LinuxOnVita GUI utilities.

---

## 1. Brand & Theme Architecture

- **Dark-First on PS Vita Hardware:** All PS Vita native screens (`LinuxOnVita.vpk`, framebuffer/X11 Linux tools, first-launch installer) use the **Dark** theme by default to maximize OLED contrast, reduce eye strain, and minimize panel power draw on PS Vita 1000.
- **Dark + Light Theme Parity:** Web (`linuxonvita-web`) and desktop Linux surfaces support both Dark (`[data-theme="dark"]`, default) and Light (`[data-theme="light"]`) themes using the exact same tonal surface and semantic role hierarchy.
- **No Raw Borders or Neon Gradients:** Elevation is communicated through tonal surface steps (`surface` -> `surface-container-low` -> `surface-container` -> `surface-container-high` -> `surface-container-highest`) with subtle `outline-variant` hairlines only where separation is needed.

---

## 2. Color Roles

### Dark Theme (Default on Vita)

| Token | Hex | Usage |
| :--- | :--- | :--- |
| `surface` | `#0E1117` | Main app canvas / OLED-friendly obsidian-slate base |
| `surface-dim` | `#0A0D12` | Recessed tracks, modal backdrops |
| `surface-bright` | `#343B4B` | Highlighted transient surfaces |
| `surface-container-lowest` | `#090C11` | Terminal / log panes, deep inset wells |
| `surface-container-low` | `#151A23` | Top app bars, navigation rails |
| `surface-container` | `#1A202B` | Standard cards, drive cards, list containers |
| `surface-container-high` | `#222A38` | Selected cards, dialogs, tonal buttons |
| `surface-container-highest` | `#2C3546` | Pressed states, keycap pills, hover chips |
| `primary` | `#A8C7FA` | Primary actions, active focus rings, key accents |
| `on-primary` | `#002F6C` | Text/icons on `primary` |
| `primary-container` | `#0B479A` | Filled primary button / active pill container |
| `on-primary-container` | `#D6E3FF` | Text/icons on `primary-container` |
| `secondary` | `#BCC7DC` | Secondary accents, muted badges |
| `on-secondary` | `#263141` | Text/icons on `secondary` |
| `secondary-container` | `#3D4758` | Tonal action buttons, neutral chips |
| `on-secondary-container` | `#D8E3F8` | Text/icons on `secondary-container` |
| `tertiary` | `#7CD9B8` | Ready / success / mounted indicators |
| `on-tertiary` | `#003828` | Text/icons on `tertiary` |
| `tertiary-container` | `#00513B` | Success banners, ready action containers |
| `on-tertiary-container` | `#99F6D4` | Text/icons on `tertiary-container` |
| `error` | `#FFB4AB` | Missing asset / error status |
| `on-error` | `#690005` | Text/icons on `error` |
| `error-container` | `#93000A` | Error banners, critical alerts |
| `on-error-container` | `#FFDAD6` | Text/icons on `error-container` |
| `warning` | `#FFD07A` | Setup-required / template / mount prompt |
| `on-warning` | `#422C00` | Text/icons on `warning` |
| `warning-container` | `#5F4100` | Warning banners, mount-needed CTA |
| `on-warning-container` | `#FFDEA8` | Text/icons on `warning-container` |
| `on-surface` | `#E2E8F0` | Primary body and title text |
| `on-surface-variant` | `#B9C3D3` | Subtitles, metadata, captions |
| `outline` | `#8490A4` | Outlined button borders, sliders |
| `outline-variant` | `#394254` | Card borders, list dividers |
| `scrim` | `#000000` | Modal overlay backdrop |

### Light Theme (Web & Desktop Toggle)

| Token | Hex | Usage |
| :--- | :--- | :--- |
| `surface` | `#F8F9FF` | Main page canvas |
| `surface-dim` | `#D8DCE6` | Recessed tracks |
| `surface-bright` | `#F8F9FF` | Bright surfaces |
| `surface-container-lowest` | `#FFFFFF` | Elevated cards on light canvas |
| `surface-container-low` | `#F1F4FB` | Top app bars, sidebars |
| `surface-container` | `#EBEEF6` | Standard cards |
| `surface-container-high` | `#E5E9F1` | Dialogs, tonal buttons |
| `surface-container-highest` | `#DFE3EC` | Pressed states, chips |
| `primary` | `#1A5FD1` | Primary actions, active rings |
| `on-primary` | `#FFFFFF` | Text/icons on `primary` |
| `primary-container` | `#D6E3FF` | Filled/tonal primary containers |
| `on-primary-container` | `#001B3F` | Text/icons on `primary-container` |
| `secondary` | `#545F71` | Secondary accents |
| `on-secondary` | `#FFFFFF` | Text/icons on `secondary` |
| `secondary-container` | `#D8E3F8` | Tonal action buttons |
| `on-secondary-container` | `#111C2B` | Text/icons on `secondary-container` |
| `tertiary` | `#006B50` | Ready / success indicators |
| `on-tertiary` | `#FFFFFF` | Text/icons on `tertiary` |
| `tertiary-container` | `#99F6D4` | Success banners |
| `on-tertiary-container` | `#002116` | Text/icons on `tertiary-container` |
| `error` | `#BA1A1A` | Error text/icons |
| `on-error` | `#FFFFFF` | Text/icons on `error` |
| `error-container` | `#FFDAD6` | Error banners |
| `on-error-container` | `#410002` | Text/icons on `error-container` |
| `warning` | `#7D5700` | Warning text/icons |
| `on-warning` | `#FFFFFF` | Text/icons on `warning` |
| `warning-container` | `#FFDEA8` | Warning banners |
| `on-warning-container` | `#271900` | Text/icons on `warning-container` |
| `on-surface` | `#181C22` | Primary text |
| `on-surface-variant` | `#434A57` | Secondary text |
| `outline` | `#737A88` | Outlined borders |
| `outline-variant` | `#C3C9D6` | Hairline dividers |
| `scrim` | `#000000` | Modal backdrop |

---

## 3. Typography Scale

- **UI Sans:** `Noto Sans` (embedded on Vita) / `Inter`, `Noto Sans`, `system-ui`, `sans-serif` (Web & Linux Desktop).
- **Monospace:** `Adwaita Mono` (embedded on Vita) / `JetBrains Mono`, `Adwaita Mono`, `monospace` (Web & Linux Desktop).

| Role | Size | Weight | Line Height | Usage |
| :--- | :--- | :--- | :--- | :--- |
| `title-large` | `24px` | `600` (SemiBold) | `30px` | App bar title, dialog headers |
| `title-medium` | `17px` | `600` (SemiBold) | `22px` | Card headers, button titles, banner titles |
| `label-large` | `14px` | `600` (SemiBold) | `18px` | Compact buttons, section labels |
| `body-medium` | `14px` | `400` (Regular) | `20px` | Verification rows, descriptions, storage info |
| `label-small` | `12px` | `600` (SemiBold) | `16px` | Status chips, keycap pills, overlines |
| `mono-small` | `12px` | `400` (Regular) | `16px` | Paths, boot debug logs, SHA/version strings |

---

## 4. Shape, Spacing & State Layers

- **Shape Radii:**
  - `xs`: `4px` (progress segments, selection indicator bars)
  - `sm`: `8px` (keycap pills, small badges)
  - `md`: `12px` (nested status banners)
  - `lg`: `16px` (drive cards, readiness panels, terminal log containers)
  - `xl`: `20px` (bottom action buttons)
  - `xxl`: `28px` (modals and dialogs)
  - `full`: `9999px` (pill chips, compact top-bar buttons, progress bars)
- **Spacing Grid:** `4px` base unit (`4, 8, 12, 16, 20, 24, 32`).
- **State Layers:**
  - Hover: `8%` `on-surface` or `primary` tint.
  - Focus: `12%` tint + `2px` solid `primary` ring (`#A8C7FA` dark / `#1A5FD1` light).
  - Pressed: `12%` lighten/tint overlay + subtle border emphasis.
- **Dual Touch + Gamepad Interaction:**
  - Every interactive button pairs a touchable M3 surface (`min height 36px`) with a high-contrast PlayStation keycap pill (`X`, `[]`, `/\`, `O`, `SEL`, `L`, `START`).
