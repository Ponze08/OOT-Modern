# Design system

Mood: understated fantasy, dark translucent surfaces, warm ivory type and
muted gold focus. Do not imitate another game's entire branded interface.
Readability wins over decoration; avoid tiny text and permanent clutter.

| Token | Initial value |
| --- | --- |
| Background | #101820 |
| Panel | #18232B, adjustable opacity |
| Primary text | #F1EBDD |
| Secondary text | #B8C2C5 |
| Accent/focus | #D4B46A |
| Health | #DE6363 |
| Magic | #58AE86 |
| Spacing | 4 / 8 / 12 / 16 / 24 / 32 UI units |
| UI scale | 75-200%, default 100% |
| Transition | 120-180 ms, disabled with reduced motion |

These are design targets, not assumed engine units. Compute layouts from the
actual game viewport and current scale; never hard-code only 1920x1080.
Keep safe margins, support 4:3, 16:9, 21:9, 720p through 4K. Include high-DPI
Windows behavior. Never rely only on red/green to communicate state.

HUD: hearts upper left, magic below health when applicable, action prompts
near existing contextual controls, rupees compact, minimap preserved initially.
Render health and magic from actual current/capacity values. Preserve damage
flash, low-health indication and contextual visibility. No stamina bar.

Menus: clear tabs and consistent back/confirm hints, visible controller focus,
no hover-only actions. Inventory grid uses genuine owned items and the game's
rules for equipping. Closed overlays must release input. Cutscenes and shops
retain original input semantics.
