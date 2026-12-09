# Gui – reusable GUI library (SFML 3)

`game_gui` is independent of the game: it depends only on SFML (Graphics, Window) and nlohmann_json.
Link it with `target_link_libraries(my_app PRIVATE game_gui)` and include `Gui/Gui.h`, `Gui/Widgets.h`,
`Gui/WidgetFactory.h`.

## Basics

```cpp
gui::Gui gui;
gui.setFont(&font);                                  // optional (without a font text is not drawn)
gui.setViewSize(sf::Vector2f(window.getSize()));
gui.setScale(1.25f);                                 // HUD scale: GUI units -> pixels

auto& win = gui.root().add<gui::Window>("Hello", /*closable*/ true);
win.setSize({240, 120});
win.setAnchor(gui::Anchor::Center);
auto& ok = win.add<gui::Button>("OK", [] { /* clicked */ });
ok.setPosition({20, 40});
ok.setSize({200, 28});

// main loop
while (auto e = window.pollEvent()) {
    if (gui.handleEvent(*e)) continue;   // used by a widget (click, typing, drag...)
    game.handle(*e);                     // everything else
}
gui.update(dt);
gui.draw(window);                        // sets its own view
```

* Positions are relative to the parent; `setAnchor(Anchor, offset)` places a widget in its parent
  (position = factor * (parentSize - size) + offset), `setFillParent(true)` fills it.
* Keyboard goes to the focused widget (click or `focus()`), Tab / Shift+Tab move the focus.
* `setMouseTransparent(true)`: clicks go through the widget (its children still get them) –
  used for screens, labels and layout containers.
* The `Theme` (`gui.theme()`) holds colours, text size and the font for all widgets.

## Built-in widgets

| Type | Own JSON properties |
|---|---|
| `Widget` | plain container |
| `Label` | `text`, `align` (left/center/right), `textSize`, `color` [r,g,b(,a)] |
| `Panel` | `style` (raised/sunken/flat/none), `color` |
| `Button` | `text` (callback `onClick`) |
| `CheckBox` | `text`, `checked` (`onChange(bool)`) |
| `Slider` | `min`, `max`, `step`, `value` (`onChange(float)`, `format`) |
| `LabeledSlider` | `text`, `min`, `max`, `step`, `value`, `labelWidth` |
| `TextBox` | `text`, `placeholder`, `password`, `maxLength` (`onSubmit`, `onEscape`, `onChange`) |
| `ProgressBar` | `value` (0..1), `text`, `color` |
| `TextLog` | `maxLines` |
| `Window` | `title`, `closable`, `draggable` (`onClose`) |
| `Column` | `spacing`, `padding` – stacks visible children, takes the content height |
| `ItemSlot` | `index` – one item cell: icon via `setIconDrawer`, stack size, drag & drop (`onDropOnSlot`, `onDropOutside`), right click `onUse` |
| `ItemGrid` | `slots`, `columns`, `slotSize`, `spacing` – grid of `ItemSlot`s forwarding their callbacks |

Every widget has its own header (`Gui/Label.h`, `Gui/ItemGrid.h`, ...); `Gui/Widgets.h` includes all of them.

### Drag & drop

`ItemSlot` starts a drag after the mouse moved `DRAG_THRESHOLD` units with the left button held; the dragged
icon is drawn above all widgets through `Gui::setDragPreview`. The amount follows the modifiers at the drop:
none = whole stack, Shift = half, Ctrl = one (`DragAmount`). Dropping on another slot calls `onDropOnSlot`,
dropping where no widget is (e.g. the game world) calls `onDropOutside` with window pixel coordinates.
Applications can start their own drags (e.g. from the game world) with `setDragPreview` and find the drop
target with `Gui::widgetAt(pixel)`.

Common JSON properties: `type`, `id`, `position`, `size`, `anchor` + `offset`, `fill`, `visible`,
`enabled`, `transparent`, `children`.

## Custom widgets

Derive from `gui::Widget` (or any built-in widget) and override the hooks you need:

```cpp
class Gauge : public gui::Widget {
public:
    explicit Gauge(float max) : max_(max) {}
    float value = 0.f;

    void onDraw(const gui::DrawContext& ctx) const override {          // drawing (Gui/Draw.h helpers)
        const auto r = globalBounds();
        gui::drawBevel(ctx.target, r, ctx.theme.input, ctx.theme.dark, ctx.theme.light);
        gui::fillRect(ctx.target, {r.position, {r.size.x * value / max_, r.size.y}}, ctx.theme.accent);
    }
    bool onMouseWheel(float delta) override {                         // input hooks
        value = std::clamp(value + delta, 0.f, max_);
        return true;                                                  // consumed
    }
private:
    float max_;
};
```

Hooks: `onDraw`, `onLayout(parentSize)`, `onUpdate(dt)`, `onMousePress/Drag/Release`, `onMouseWheel`,
`onKey`, `onText`, `onFocusChanged`; behaviour switches: `isFocusable()`, `raisesOnClick()`,
`preferredHeight()` (for `Column`). Composite widgets simply `add<>()` children in their constructor
(see `Client/src/ui/*` – the game's login screen, HUD windows and settings window are such components).

### Building from JSON

Register the type in a `WidgetFactory` and use it in layouts like any built-in widget:

```cpp
gui::WidgetFactory factory;
factory.registerType("Gauge", [](const gui::WidgetFactory::json& s) {
    return std::make_unique<Gauge>(s.value("max", 100.f));
});
factory.buildFromFile(gui.root(), "Data/ui/stats.json");   // throws gui::LayoutError on bad input
gui.root().findAs<Gauge>("mana")->value = 40.f;
gui.root().findAs<gui::Button>("close")->onClick = [&] { ... };
```

```json
{ "type": "Window", "title": "Stats", "size": [220, 90], "anchor": "TopRight", "offset": [-10, 10],
  "children": [ { "type": "Gauge", "id": "mana", "max": 100, "position": [10, 30], "size": [200, 16] },
                { "type": "Button", "id": "close", "text": "Close", "position": [10, 54], "size": [200, 26] } ] }
```

Tests: `Tests/test_gui.cpp` (headless, no window or font needed).
