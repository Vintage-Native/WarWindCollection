# Enhanced action grid

The grid uses the same slot letters on both pages, from **A** at top left to
**P** at bottom right. Select a numbered tab to change pages. Regular action
icons appear when the current selection can use them. Hover over an icon for
its tooltip above the grid.

The page 2 tab appears only when that page has an available command. If it
empties while open, the grid returns to page 1.

Selecting a building fills the grid with its own commands, including training,
research, and upgrades where applicable. Commands that need a unit target,
such as Extended Training, use the original targeting rules.

## Page 1

| Row | Left | | | Right |
|---|---|---|---|---|
| 1 | **A** Aggressive Stance (28) | **B** Defensive Stance (29) | **C** Reactive Stance (30) | **D** Evasive Stance (31) |
| 2 | **E** Move (0) | **F** Stop (2) | **G** Explore Map (22) or displaced Build / Cast Spell | **H** Attack (1) |
| 3 | **I** Waypoint Move (23) | **J** Persuade (15) or Repair (13) | **K** Buy 1,000 Influence (18) or displaced Unload | **L** Harvest Resources (4) or Store Resources (5) |
| 4 | **M** Song, or Build (3) / Cast Spell (11) | **N** Song, or Unload Vehicle (19) | **O** Song | **P** Song |

**L** shows Store Resources if the unit carries depositable cargo and can store
it. A selected hero's available Songs fill **M–P** from the left in War, Magic,
Work, Travel order. A Song appears when the hero can cast it and has enough
Influence. If a Song takes **M**, Build or Cast Spell moves to **G** or to
**L** on page 2 when **G** shows Explore Map. Cast Spell takes priority over
Build. If both Persuade and Repair are available, Repair
moves to **F** on page 2. If a Song takes **N**, Unload Vehicle moves to **K**
or to **I** on page 2 when **K** shows Buy Influence.
Click the battlefield with the down-arrow cursor
to confirm an unload. Use **F10** to toggle the mission pause menu.

**Attack** and **A** both attack a clicked enemy or attack-move toward a
clicked location. An attack-moving unit engages enemies along the way and
stops at its destination once the way is clear.

The **Group Move** toggle sits at the bottom of the page tabs. While it is
on, Move and right-clicks on empty ground use formation movement. Move can
target the battlefield or the minimap. Shift queues the formation order
until its units are ready.

The green bar below the portrait shows the displayed unit's health. The
yellow bar on your hero's portrait shows your Influence. Work Song normally
costs 1,250 Influence. The other Songs normally cost 2,500 each.

## Minimap targeting

Arm Attack, Attack Ground, Move, Waypoint Move, or another supported ground
command, then left-click the minimap to order the target tile. Waypoint Move
accepts successive minimap clicks and uses the usual patrol controls.
Group Move, Explore Map, Burrow, Harvest Resources, Unload Vehicle, and
single-location placement commands can also target the minimap. Use the
battlefield to select a specific unit or draw a line. Ordinary left-clicks
and drags on the minimap move the camera.

## Keyboard shortcuts

Select the unit, then press its action key. The action grid does not need
to be on the matching page. **M** arms Move, **A** arms Attack, **S** stops
the current order, **W** starts Waypoint Move, and **D** arms Unload Vehicle
when a loaded transport is selected. Press **E** to arm Attack Ground for
eligible units. **B** and **C** open Build and Cast Spell when available.
While either submenu is open, its original letter shortcuts take priority.

## Page 2

| Row | Left | | | Right |
|---|---|---|---|---|
| 1 | **A** Fly (7) | **B** Land (8) | **C** Burrow (9) | **D** Empty |
| 2 | **E** Hire (12) | **F** Repair if displaced from J | **G** Tame Animal (16) | **H** Empty |
| 3 | **I** Unload if displaced from K | **J** Mount Bonca (20) | **K** Pacify Animal (21) | **L** Build or Cast Spell if displaced from G |
| 4 | **M** Unmorph (24) | **N** Talk To (25) | **O** Purchase (26) | **P** Berserk (27) |

**E** arms **Attack Ground** when the selection includes a unit with an attack
that can damage an area, such as a Cannon. Only those units receive
the order. They keep attacking the chosen tile until given another order.
Press **S** to stop. Detonate (10) has no active handler.

## Direct clicks

- **Take Resources (14)** is a right-click on a loose resource pile. The
  nearest selected ground unit that can reach the pile and has cargo room
  receives the pickup order. The other selected units keep their orders.
  Shift-right-click queues the pickup for that unit. Trees and resource sites
  still use the usual harvest rules.
- **Left-click** an occupied inventory slot to use the item. Items such as the
  Teleport Device ask for a target. Passive gear and resources stay in the slot.
  **Numpad 7** and **Numpad 8** use the first and second slots.
- **Drop (6)** starts with a right-click on the inventory slot. The slot is
  disabled and the item icon follows the cursor. Left-click an open, reachable
  tile to send the unit there to drop it. Press **Esc** to cancel targeting.
  Hover over the slot for the item's name, a description when available, or
  the amount carried for Resources.
