# Multi-State-Button

A generic C++ button library for embedded systems. Supports debounce, single/double/repeat click, short press, long press, and long hold — all driven by a single state machine per button.

## Features

- **Per-instance `Config`**: timing, debounce, pressed level and caller-defined id are passed at construction and read-only afterwards.
- **No singleton, no global state**: no global id bitmap, no shared linked list. Every instance is independent and may live on the stack, in a static object, or on the heap (`new`).
- **Explicit scan table**: `Button::scan(list, count)` drives the caller-provided instance table; entries may be `nullptr`.
- **Debounce**: software debounce by default; set `Config::debounce_ms = 0` to disable (e.g. with RC hardware debounce).
- **Callback**: plain `bool (*)(void* user, Button& self)` plus a caller user pointer; no third-party dependency.

## Quick Start

```cpp
#include "button.hh"

struct AppCtx
{
    int clicks = 0;
};

// 1) Millisecond tick source (set once at startup)
static int millis()
{
    return HAL_GetTick();   // or any monotonic ms counter
}

// 2) Event callback: fires synchronously inside Button::scan()
bool on_button_event(void* user, button::Button& self)
{
    auto* ctx = static_cast<AppCtx*>(user);

    switch (self.event_read())
    {
    case button::Button_Event::kPressed_Down:
        // press edge
        break;
    case button::Button_Event::kSignal_Pressed_Click:
        ctx->clicks++;
        break;
    case button::Button_Event::kPressed_Long_Over:
        // long press released
        break;
    default:
        break;
    }
    return true;
}

// 3) Per-instance config (every field has a default)
static button::Button::Config cfg1;
static button::Button::Config cfg2;

// 4) Button instances: static, stack, heap or placement-new
static button::Button btn1(cfg1);
static button::Button btn2(cfg2);

// 5) Instance table handed to scan()
static button::Button* const buttons[] = { &btn1, &btn2 };

int main()
{
    button::set_tick_source(millis);

    AppCtx ctx;
    btn1.callback_register(on_button_event, &ctx);
    btn2.callback_register(on_button_event, &ctx);

    // Keep this equal to Config::scan_freq_ms
    constexpr int kScanMs = 50;

    while (1)
    {
        // 6) Feed the current GPIO level of each button (1 = pressed by default)
        btn1.set_preesed(read_gpio(BTN1_PIN));
        btn2.set_preesed(read_gpio(BTN2_PIN));

        // 7) Advance every state machine in the table; callbacks fire here
        const uint8_t active = button::Button::scan(buttons, 2);
        (void)active;   // number of buttons currently in a non-idle state

        // 8) Sleep for one scan period (use the RTOS delay on your platform)
        delay_ms(kScanMs);
    }
}
```

### Threading

`Button` has **no internal lock**. For multi-threaded use:

- Drive each instance from exactly one scanning context.
- If several threads call `set_preesed()` / `scan()` on the same instances, wrap those calls in your own mutex.
- `set_tick_source()` must be called before any scanning starts.

## Event Handling

Every event is delivered synchronously from `Button::scan()`; handle it in one `switch`:

```cpp
bool on_button_event(void* user, button::Button& self)
{
    auto* ctx = static_cast<AppCtx*>(user);

    switch (self.event_read())
    {
    case button::Button_Event::kPressed_Down:
        // Press edge. Fires again on re-press during multi-click.
        break;

    case button::Button_Event::kSignal_Pressed_Click:
        // Single click settled (no second press within multiple_click_interval_ms).
        ctx->toggle_power();
        break;

    case button::Button_Event::kDouble_Pressed_Click:
        // Two clicks settled within multiple_click_interval_ms.
        ctx->enter_menu();
        break;

    case button::Button_Event::kPressed_Repeat_Click:
        // Click count reached repeat_click_threshold (default 3).
        ctx->on_repeat();
        break;

    case button::Button_Event::kPressed_Short_Start:
        // Held longer than short_trigger_ms (fires once).
        break;

    case button::Button_Event::kPressed_Short_Over:
        // Released after a short press.
        break;

    case button::Button_Event::kPressed_Long_Start:
        // Held longer than long_trigger_ms (fires once).
        ctx->led_on();
        break;

    case button::Button_Event::kPressed_Long_Over:
        // Released after a long press.
        ctx->factory_reset();
        break;

    case button::Button_Event::kPressed_Long_Hold:
        // Held longer than long_hold_trigger_ms (fires once).
        break;

    case button::Button_Event::kPressed_Long_Hold_Over:
        // Released after a long hold.
        break;

    case button::Button_Event::kPressed_None:
    default:
        break;
    }
    return true;
}
```

Which event fires is decided entirely by the per-instance `Config`:

| Behaviour | Config fields |
| :--- | :--- |
| single / double / repeat click | `multiple_click_interval_ms`, `repeat_click_threshold` |
| short press | `short_trigger_ms` |
| long press | `long_trigger_ms` |
| long hold | `long_hold_trigger_ms` |
| debounce window | `debounce_ms` (0 = disabled) |

Typical per-button conditions:

```cpp
// Power key: short click = toggle, 2 s long press = factory reset
button::Button::Config power_cfg;
power_cfg.id               = 1;
power_cfg.short_trigger_ms = 50;
power_cfg.long_trigger_ms  = 2000;

// Menu key: double click = open menu, 300 ms window
button::Button::Config menu_cfg;
menu_cfg.id                         = 2;
menu_cfg.multiple_click_interval_ms = 300;
```

### Time Base

The library has **no OS/framework dependency**. Provide a millisecond tick source once at startup:

```cpp
button::set_tick_source([]() -> int { return HAL_GetTick(); });
```

`get_tick()` forwards to your source. If no source is set it returns `0`, and time-based features (debounce, short/long press) will not advance.

## Events

| Event | Description |
|---|---|
| `kPressed_Down` | First press detected |
| `kSignal_Pressed_Click` | Single click completed |
| `kDouble_Pressed_Click` | Double click completed |
| `kPressed_Repeat_Click` | Repeat click (≥ threshold) |
| `kPressed_Short_Start` | Short press start (triggered once) |
| `kPressed_Short_Over` | Short press ended |
| `kPressed_Long_Start` | Long press start (triggered once) |
| `kPressed_Long_Over` | Long press ended (triggered once) |
| `kPressed_Long_Hold` | Long press hold (triggered once) |
| `kPressed_Long_Hold_Over` | Long press hold ended |
| `kPressed_None` | No event |

## Config Defaults

`Config` fields and their compile-time defaults:

| Field | Default | Description |
|---|---|---|
| `scan_freq_ms` | 50 | Scan period (ms) |
| `debounce_ms` | 12 | Debounce duration (ms); 0 = disable |
| `short_trigger_ms` | 50 | Short press threshold (ms) |
| `long_trigger_ms` | 1000 | Long press threshold (ms) |
| `long_hold_trigger_ms` | 3000 | Long hold threshold (ms) |
| `multiple_click_interval_ms` | 500 | Multi-click interval (ms) |
| `repeat_click_threshold` | 3 | Repeat click threshold (≥ N) |
| `pressed_level` | 1 | Level treated as pressed |
| `id` | 0 | Caller-defined id (opaque, returned by `read_id()`) |

## API Reference

### Namespace-level

| Function | Description |
|---|---|
| `Button::scan(list, count)` | Drive all buttons in the instance table; returns active count |
| `get_tick()` | System ms tick (already implemented) |

### Button class

| Method | Description |
|---|---|
| `Button()` / `explicit Button(const Config& cfg)` | Default config or explicit per-instance config |
| `config()` | Read-only access to the config |
| `callback_register(cb[, user])` | Register event callback |
| `event_read()` | Get current event |
| `read_id()` | Get caller-defined id |
| `read_status()` | Get state machine state |
| `read_pressed()` | Get pressed level (0/1) |
| `set_preesed(level)` | Feed GPIO level (call every scan cycle) |
| `update()` | Advance state machine one step |

## Requirements

- C++17 or later
- Compiler with `__builtin_ctz` support (GCC, Clang)
- Only the C++ standard library at runtime; a millisecond tick source is injected via `set_tick_source()`
- `<new>` only if you use placement new (optional)

## License

Apache-2.0
