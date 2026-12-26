# Enhanced controls review

This is an intentional opt-in control redesign authorized by the user, not a
correction to original behavior. Classic core and handler implementations are
unchanged. Only the normal SDL event dispatch selects the adapter with --enhanced.

## Evidence

- Classic `MovementWorld::world_left_click` in source/ww2/core/input.cpp combines
  entity selection and ground orders. Its caller is handle_mouse_up.
- Classic right_release resets HUD/command state and can reopen a command ring.
  The adapter bypasses that path during live Enhanced play.
- Existing ground_click_core (original address 0x40be80) resolves scenery harvest,
  enemy attacks, vehicle boarding, and building interactions, then calls
  dispatch_selection. Ownership is entity +0x4a; category +0x04; selection flags
  +0x56; selected-list next +0x86. Enhanced right-click calls ground_order with
  local_player rather than duplicating these rules or assuming player 1.
- Enhanced left-click uses rendered sprite hit testing and select_add (original
  address 0x470870). It never calls world_left_click for an ordinary single click.
  Explicit command targeting and box selection continue through existing handlers.
- Escape clears targeting, selection, and pending drag state during live play.
  Dialogs, overlays and chat retain their existing Escape handling.

Confidence: verified from source and headless application checks for selection,
empty-ground deselection, right-click movement dispatch and overlay priority.
Contextual attack/gather/interaction behavior is inferred from reuse of the
unchanged resolver; no new original executable session or per-action differential
capture was performed. Original unusual rules and unit capabilities still apply.

## Reproduction / checks

Run sh scripts/build-sdl3.sh --ww2, then
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/WarWindII-SDL3 --verify-diff.
The existing Classic pixel/state suite runs first. The added focused check starts
mission 13 as its normal local player, renders using the same renderer before and
after selection changes, locates the visible leader, selects it, deselects with
Escape, selects it again and clicks empty ground. It then compares all entity
bytes after Enhanced right-click against ground_order from an equivalent world
snapshot. It checks right-click preserves selection without opening a ring and
Escape closes help before deselecting. Pixel equivalence is required by the
existing Classic checks; Enhanced visuals intentionally differ after deselection.

Manual follow-up: play with --enhanced; exercise enemy, resource and building
targets across factions. The subsequent authorized extension below adds camera, hotkeys and order scheduling.
The portable ww2_core target and its source files have no added dependencies.

## Attack-move, groups, queues and widescreen extension

The user authorized A-ground attack-move, a wider battlefield, Shift order queues
and modern numbered control groups. These are intentional Enhanced changes.

Portable order scheduling lives in `source/ww2/core/enhanced/enhanced_orders.hpp`.
The frontend lives in `source/ww2/sdl3/enhanced/`, where `enhanced_controls.hpp`
owns SDL bindings and coordinate translation.
`enhanced_render.cpp` adds a viewport override alongside the unchanged
WorldRenderer::render_world. `enhanced_view.hpp` composes a wider battlefield with
the original HUD moved to the right. The shared renderer header adds a declaration
and engine.hpp grants the adapter access; no Classic handler body is modified.

Source evidence: execute_command_bar bit 1 arms message 1. main_post messages 1–4
in post.cpp can attack a coordinate with target 0, and attack in combat.cpp consumes
that coordinate. This is not modern attack-move. Enhanced posts a move, retains its
goal separately, calls auto_engage_target and can_engage for eligible targets, posts
message 1 for combat, and reissues the travel goal after the target becomes invalid.
This reuses original combat/path/target eligibility. No original executable runtime
or disassembly session was needed to specify this deliberately new behavior;
original resolver addresses and fields above are source annotations, not newly
verified disassembly evidence.

Classic recall_hotkey_group also centers the camera and has 18 unit slots per
group. Enhanced keeps separate unit lists, filters ownership/death, recalls without
moving the camera, and centers on a second press within 350ms. Auto-repeat does not
count as a second press. Orders are queued per unit, survive deselection and group
recall, and are replaced by an unmodified contextual command or S (Stop).

Rendering regenerates presentation submissions for the wider camera without
advancing simulation or RNG. Terrain/fog/sprites are drawn at native proportions;
HUD coordinates translate to their original handlers. The minimap camera rectangle
uses the expanded battlefield width. Window resizing adjusts the logical width
(640–1920 pixels at logical height 480). Menus/dialogs stay centered at 640x480.

Focused application checks cover A arming/cancellation, ground travel rather than
attack-ground, acquisition of an adjacent hostile fixture and resuming the original
goal after its death, queue append/advance, Shift-right-click through the adapter,
Ctrl+1/recall/double-tap, exact Classic/Enhanced viewport pixel equality at 640px,
HUD relocation excluding the intentionally different minimap rectangle, and an
order in the expanded battlefield. A screenshot is written to
build/enhanced-widescreen.bmp for visual inspection. Confidence: verified for these
focused paths; full campaign balancing, all-faction manual play, and original
WARSAV serialization of Enhanced queues/groups are not covered. Queues/groups are
session state; spell and construction chains still use legacy handlers.

Final validation (2026-12-06): sh scripts/build-sdl3.sh --ww2 passed without warnings;
required dummy-driver --verify-diff passed, including all focused extension checks;
--enhanced --smoke-frames 32 passed through the application entry point. The PNG
capture in build/enhanced-widescreen.png was visually inspected: increased map
width, proportional sprites, continuous frame trim, and right-aligned HUD.
The Enhanced portable header also passed standalone C++20 syntax checking;
ww2_core includes and unresolved symbols contain no SDL or OS UI references.
Manual interactive campaigns and save persistence of Enhanced session state remain
outside this verification. Original source selection limits still apply.

## Follow-up: pre-game UI and selected-unit action menu

Reproduced from the normal application entry point: EnhancedView::render centered
an unchanged 640x480 canvas whenever a mission was not live. Main menu, the actual
OptionsScreen mode-3 campaign briefing, and startup dialogs therefore retained a
4:3 presentation. The existing macOS bundle also launched Classic without flags.

EnhancedUI now shares layout rectangles between rendering and pointer translation.
Faction cards and utility buttons span the window; campaign side controls anchor
to the edges and briefing text rewraps to the available center width. Campaign
settings keep native control pixels in the new shell. Startup/mission dialogs
render over the wide battlefield. Background tiles use the correct menu/campaign
palette. A separate Enhanced.app executable name selects Enhanced at startup;
the original application still selects Classic. The build copies executables via
a new inode after a stale macOS executable cache caused immediate SIGKILL despite
valid on-disk signatures; the CMake binary ran successfully from the same build.

The selected-unit mismatch was caused by EnhancedControls clearing selection on
every click. `source/ww2/core/input.cpp` entity_click normally recognizes entity +0x56
selection bit 1 and calls click_selected, which opens the ring. Enhanced now
recognizes a repeat click, preserves selection, uses the unchanged
open_command_ring_for_select resolver and renders its ring_mask actions. Menu
items receive explicit hit handling before map selection. Wide items are arranged
within the battlefield. Rendering the menu only after HUD composition prevents a
second copy leaking into the HUD. The original startup tip also explicitly tells
the player to left-click a unit twice for command icons; the captured startup
screen confirms that message. No original EXE runtime/disassembly was newly run.

Focused checks compare available actions against an equivalent core snapshot,
click a Move icon, check selection/targeting, and open the menu on a unit in the
added viewport area. UI checks validate layouts at 640/854/1280 widths and follow
the real faction-card -> OptionsScreen -> settings -> Apply -> Start Game path.
Captures under build/: classic-menu, classic-campaign, enhanced-menu,
enhanced-campaign, enhanced-options, enhanced-startup and enhanced-actions.
Confidence: verified for these source/application paths and visual captures.
Classic implementation bodies and portable core dependencies remain unchanged.

Follow-up validation passed: required warning-free build and --verify-diff; the
Enhanced.app executable also passed --smoke-frames 32 without --enhanced. Menu,
briefing, settings, startup, load-dialog and action-menu captures were inspected.
The load dialog keeps the new menu behind it and remaps campaign panel colours
into the menu palette. The action menu appears once in the battlefield; a focused
HUD comparison checks that it is not copied a second time into the right panel.
The diagnostic 640px engine canvas retains modal contents for existing entry-point
smoke checks while the Enhanced output keeps its wider backdrop. Shell syntax,
diff whitespace, and ww2_core SDL/OS UI dependency checks passed. Full interactive
campaign play remains outside these focused checks.

## Boarding cursor and passenger visibility

Verified in mission 13 with the Overlord leader and neutral Hover Pod 3.
Select the leader, hover the pod, then right-click the pod in Enhanced.
The shared cursor resolver (original address 0x46e8e0) returns the animated key
resource 0x8001026d. Enhanced previously substituted the arrow. Enhanced now
requests the same cursor using its battlefield bounds and order hit testing.

The boarding path stores the rider in a vehicle slot (+0xba through +0xc6),
deselects the rider, removes its map occupancy and sets +0x56 bits 0x100020.
The original entity remains in the live list. The Classic frame producer skips
entities marked 0x20 and infantry in mode 0xad, while the previous Enhanced
renderer walked the live list without those checks. Enhanced now applies the
same exclusions before building sprite and mouse-hit records.

The entry-point check compares rendered key pixels against the Classic resolver,
boards via the Enhanced input adapter, and checks the first frame after boarding
with both renderers. The pod remains visible and the passenger has no sprite or
hit record. Evidence comes from the equivalent Classic port and its source
annotations. No new original executable session was performed.

### Selection after boarding

In mission 13, right-click neutral Hover Pod 3 with the Overlord leader
selected. The Classic port deselects the rider and leaves the selection empty.
The original boarding probe in check-post.py targets 0x434030, which uses the
rider's target at +0xb6 and the vehicle seats at +0xba through +0xc6. The
port's success path calls the deselector (0x470bb0) and sets the rider's
hidden bit at +0x56. Those state changes were verified in the mission.

Enhanced observes those changes after the simulation step. It selects a
living locally owned vehicle containing the previously selected rider.
The test verifies the handoff on the first boarded frame, uses Unload
Vehicle immediately, and repeats boarding after pressing Escape to verify
that a deliberate deselection is respected. The Classic fixture verifies
that its selection remains empty. The full differential suite passed.

### Selection after unloading

The original unload arrival probes in check-405100-residue.py exercise
orders 0x0f and 0x10 at 0x42ff1b and 0x42ff9e. The unload routine
(0x49c510) places the passenger on the map, clears its hidden flag at
+0x56 and empties the corresponding seat. The vehicle becomes neutral
when its last passenger leaves.

Enhanced reads the passenger IDs before the unload click or arrival tick
and replaces the vehicle in the selection with the friendly passengers
that actually disembark. Mission 13 verifies the handoff on an adjacent
click and after a four-tile movement order, with the vehicle still selected
while it travels. The full differential suite passed.

### Minimap orders

The Enhanced minimap displays a scaled view of the 128×128 map. A click
on it uses the same pixel-to-tile mapping as the minimap image. With a
ground command armed, the click sends a tile to the existing targeted-order
or waypoint handlers. Attack-move uses the Enhanced attack-move scheduler.
The original cursor modes tell the adapter which commands need a unit target
or a drawn line. Those commands still use the battlefield.

The mission 13 check issues Move, Attack, Attack-move, and Waypoint Move to
offscreen tiles while the camera stays in place. It also routes the Hover
Pod to a minimap tile and verifies passenger selection on arrival.

### Attack and Attack Ground

The Classic Attack command (ID 1 in the handler at 0x488de0) stores an
entity target at +0xb6 or an aim tile at +0x146 and +0x142. Combat reads the
aim tile while the target ID is zero, which lets the order stay active on
empty ground. The shipped projectile table at 0x47b080 and the direct-hit
paths identify the weapon classes with tile-based damage.

Enhanced uses the same attack-move targeting for the Attack icon and the
A key. The separate Attack Ground action uses the original ground order
only for eligible weapons. The mission 13 check verifies that the Attack
icon starts travel on a minimap ground click and compares a mixed group's
Attack Ground order against the Classic port's Cannon aim fields from
the same starting state.

### Action hotkeys

The original lookup at 0x4c3188 supplies the letters for unit actions,
construction choices, and abilities. In mission 13, pressing M used to
dispatch the core Move action without arming the Enhanced mouse target.
Enhanced now looks up available actions in the same tables and dispatches
them through the HUD's action handlers. E targets the Enhanced Attack
Ground action when a weapon can use it.

## Bottom mission HUD

The Group Move toggle uses the original Group Move icon (command 17).
Enhanced requests the formation branch in the existing ground order
handler at 0x40be80. That branch sends mode 0x82 orders with offsets from
the unit nearest the destination. The movement handler computes group pace
at +0x20a. The mission 13 check compares the resulting destinations and pace
with the Classic port from the same state. It also checks a Shift-queued
formation waits for both units and preserves the player's current selection.

The supplied screenshot guided the layout only. Enhanced places the minimap,
leader and selection information, and commands below a full-width battlefield.
It uses War Wind II's installed assets and existing contextual controls, with
added Actions, Attack and Stop buttons using the Enhanced bindings.

The same layout maps visible HUD positions to existing handlers. The minimap
outline and drag bounds use the current battlefield dimensions. The mission 13
check exercises pan and drag, a relocated stance button, the shortcuts and an
order past the former sidebar boundary. Boarding, action-menu clipping and the
Classic render differential remain covered. This is an intentional Enhanced UI
change; no new disassembly or original executable session was needed.

The centered HUD now overlays the battlefield, leaving playable terrain on
either side. The selected-unit menu uses the bottom-right command panel while
the HUD is shown. The focused checks issue an order beside the HUD, compare the
battlefield with and without the action grid, and resize, hover, then click the
Move icon through the Enhanced input adapter.

## Five-component HUD

The mission HUD now has separate map, portrait, info, inventory and action
regions. Portrait priority uses the original hero type table (0x45a810).
Info consumes the same unit stat functions as the Classic HUD, including
entity_capacity, cargo_resource_value, stat_armor and unit_hud_attack. Info
shows current activity from order mode and movement flags. The portrait
shows health (+0xca). The first two inventory cells use cargo slots +0xba and +0xbe and
the existing item handler. Remaining cells consume no gameplay input.

The action grid keeps a provisional row-major arrangement in
enhanced_action_layout.hpp. Availability comes from the existing command
ring mask and the four stances use messages 0xd8, 0xd9, 0xdb and 0xda.
Tests exercise hero priority, group-icon selection, shared stances, More,
a disabled inventory slot, and an action after resizing. The full Classic
differential remains green. This is an intentional Enhanced presentation
change.

## Intro click handoff

The SDL menu opens Load Game on mouse release. Reproduced the reported startup
bug by handing the menu a release over that button after playback owned the
press. The SDL player now tracks the dismissal by window, mouse and button
until release, across the gameplay loop boundary. A new matching press clears
stale state if the release was lost. The menu is presented before input resumes.

The headless application check opens the installed WW2OPEN.SMK and exercises
both a release already queued at dismissal and a release delivered afterward.
In both cases the menu stays closed until an intentional click. Confidence is
verified for the SDL path. No original executable behavior was changed.

## Compact mission HUD and Classic skills

The Enhanced HUD is 30 logical pixels shorter. The minimap now draws at 104×104
and translates clicks and the camera outline between display and map coordinates.
The action grid uses 25-pixel cells and has side tabs for additional pages.
Info shows status, with compact skill icons and ratings.

The Classic More control toggles show_unit_skills_page and the original
unit/vehicle card probe in check-unit-hud.py calls 0x466dd0. For owned infantry
the skill branch scans the +0x102 skill table, skips unavailable entries and
shows up to five rows. Multiple icons in a row encode the rating. The Enhanced
display reads the same computed skills with a single icon and numeric rating.
Hovering the icon or rating shows the skill name and a brief description.
The titles use the original skill labels in RES.000 (0x6e8 onward), and the
descriptions use the original in-game help for the skill effects.

The portrait bars show current and maximum health and Influence inside their
tracks. The mission 13 check compares the rendered numbers before and after
changing both values. It also checks a skill tooltip above the Info panel
and verifies that the tooltip clears when the selection becomes a group.
The focused tests cover map orders in the reclaimed space, scaled minimap drag,
and both action page tabs. The full differential suite passed.

## Action slots and loose resource orders

The user-designated first page lives in enhanced_action_layout.hpp, with Store
and Cast taking priority in L and M when allowed by the original ring mask.
The inactive Detonate ID and the two actions moved to direct clicks are omitted
from page 2. Unavailable icons are omitted without changing their slot positions.

Classic command bit 14 posts 0x6f, which takes resources from a building and
creates cargo. The requested ground pickup instead uses the existing category-7
pickup behavior. Enhanced picks the nearest reachable carrier, posts its move,
and uses the shared pickup routine upon arrival. Existing terrain harvesting
remains on the normal contextual path. Left-click uses the existing inventory
handlers. Right-click reserves the item's cargo slot (+0xba or +0xbe) and draws
its icon next to the cursor. After a destination click, Enhanced tracks the
carrier's movement and places that item on the clicked tile when the carrier
arrives. It uses the existing placement, counter, sound and stat updates from
unload_cargo. These paths were traced in the port. The new targeting gesture
is specific to Enhanced.

The mission 13 focused check uses the Enhanced input adapter to pick up a loose
resource with two selected units, verifies the farther unit keeps its order, and
verifies the slot and cursor render while aiming a drop, then checks the exact
destination, the item's identity and its resource amount after arrival. It
also compares Medical Kit use with the Classic port handler and verifies both
conditional grid slots.

## Unload cursor, hero songs and F10

Enhanced identifies Unload Vehicle targeting from command bit 19, cursor
possession 6 and order 0x10 (0xe1 for the release variant). It draws a down
arrow and landing bar and keeps the existing targeted-order dispatch. The
mission 13 test boards the Hover Pod, checks the rendered cursor pixel,
confirms with a left-click and verifies the rider reappears.

Hero slots follow the original top HUD's visual order, using capability bits
29, 31, 30 and 28 in the descriptor at 0x4bc564 + 184*type. Clicks post
messages 0x6b, 0x6d, 0x6c and 0x6a. Existing original reference probes include
check-leader-hitboxes.py and check-leader-abilities.py. The Enhanced mission 13
test verifies that the Prime Minister can use Magic and Work and that both
fill the first two slots when affordable. It also checks Work Song's Influence
deduction and active flag. Enhanced F10 toggles the
existing pause menu and the same test verifies that simulation pauses and
selection persists. The Classic differential suite passes.

## HUD tooltips, portrait bars and Song availability

The installed RES.000 entries at 0xda–0xf6 provide the item names. Entries
0x613–0x61b provide the original help used for the short item descriptions.
Resource piles store their quantity at item +0x62. The portrait uses the
same health field (+0xca) as the original HUD and its Influence bar reads
the local player field +0x326, capped at 5,000. Song cost and availability
were checked against the leader ability dispatch and payment code. This is
an Enhanced layout change, verified with the installed data and port.

The mission 13 checks hover a carried resource pile and verify the name and
quantity disappear after dropping it. The hero check renders both portrait
bars and the Song tooltip above the grid. It verifies that unaffordable Songs
are hidden, then casts Work Song and checks that it moves left after Magic Song
becomes unaffordable. The widescreen check also moves the pointer to the Move
button after a resize. These checks passed with the full differential suite.

## Construction placement

In mission 13, clicking Build and then an affordable blueprint armed construction
but the Enhanced renderer dropped the footprint drawn on the Classic canvas.
Enhanced now reuses the original placement rectangle and validity color, and
checks the release tile before submitting the normal construction order. The
original preview branches at 0x46e0d5–0x46e69d and the Build submenu dispatch at
0x4896f0 have executable probes in the repository. The Enhanced check verifies
the footprint, rejection of an invalid tile, the order against the Classic
handler, and construction at the selected tile for the original cost.
