/**
 * @file button.hpp
 * @author H-000-H
 * @brief Generic C++ button library
 * @details Default debounce is set; if you use RC hardware debounce, set debounce to 0 to disable it.
 *
 *      - Per-instance Config (no singleton, no global id bitmap / linked list):
 *        construct with `button::Button::Config`, drive with
 *        `button::Button::scan(instances, count)`.
 *      - Callback: plain `bool (*)(void* user, Button& self)` + caller user pointer,
 *        zero third-party dependency.
 * @copyright SPDX-License-Identifier: Apache-2.0
 */
#ifndef BUTTON_HH
#define BUTTON_HH
#include <cstddef>
#include <cstdint>
namespace button
{
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
    constexpr uint8_t  kScan_Freq_Ms               = 50;   // Scan period (ms)
    constexpr uint16_t kMultiple_Click_Interval_Ms = 500;  // Multi-click judgment interval (ms)
    constexpr uint8_t  kDebounce_Ms                = 12;   // Default debounce duration (ms)
    constexpr uint16_t kShort_Trigger_Ms           = 50;   // Default short press trigger time (ms)
    constexpr uint16_t kLong_Trigger_Ms            = 1000; // Default long press trigger time (ms)
    constexpr uint16_t kLong_Hold_Trigger_Ms       = 3000; // Default long hold trigger time (ms)
    constexpr uint8_t  kRepeat_Click_Threshold     = 3;    // Repeat click threshold (>=3 counts as repeat)
    constexpr uint8_t  kNot_Pressed                = 0;    // Not pressed level value
    constexpr uint8_t  kPressed                    = 1;    // Pressed level value
    constexpr uint8_t  kBit_Num                    = 32;   // Total bitmap bits (max button count)


/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
    // Button event type
    enum class Button_Event
    {
        kPressed_Down           = 1, // Press down (each press edge, including re-press during multi-click)
        kSignal_Pressed_Click      , // Single click completed
        kDouble_Pressed_Click      , // Double click completed
        kPressed_Repeat_Click      , // Repeat click
        kPressed_Short_Start       , // Short press start (triggered once)
        kPressed_Short_Over        , // Short press end
        kPressed_Long_Start        , // Long press start
        kPressed_Long_Over         , // Long press end (triggered once)
        kPressed_Long_Hold         , // Long press hold
        kPressed_Long_Hold_Over    , // Long press hold end
        kPressed_None              , // No event
        kPressed_Event_Num         , // Number of button events
    };

    // Button state machine states
    enum class Button_Status
    {
        kPressed        = 0, // Pressed state
        kMultiple_Click    , // Multi-click state
        kNone              , // Not pressed (default state)
    };

/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
    /**
     * @brief 毫秒 tick 来源（由调用方注入；库本身不依赖任何 OS/框架）
     * @note  例: button::set_tick_source([]() -> int { return HAL_GetTick(); });
     */
    inline int (*tick_source)() = nullptr;

    inline void set_tick_source(int (*fn)())
    {
        tick_source = fn;
    }

    inline int get_tick()
    {
        return (tick_source != nullptr) ? tick_source() : 0;
    }

/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
    /**
     * @brief Button class: manages state machine and event callback for a single button
     *
     * Non-template design: all buttons hang on the same linked list;
     * Button::scan() drives them all in one pass.
     * Callback type is determined by compile-time feature flags
     * (plain function pointer + caller user data).
     */
    class Button
    {
    public:
        /**
         * @brief 单按钮配置（构造时传入；运行时只读）
         * @note  不做全局注册、不占全局 id 位图；每个实例完全独立
         */
        struct Config
        {
            uint8_t  scan_freq_ms               = kScan_Freq_Ms;
            uint16_t multiple_click_interval_ms = kMultiple_Click_Interval_Ms;
            uint8_t  debounce_ms                = kDebounce_Ms;
            uint16_t short_trigger_ms           = kShort_Trigger_Ms;
            uint16_t long_trigger_ms            = kLong_Trigger_Ms;
            uint16_t long_hold_trigger_ms       = kLong_Hold_Trigger_Ms;
            uint8_t  repeat_click_threshold     = kRepeat_Click_Threshold;
            uint8_t  pressed_level              = kPressed;
            uint8_t  id                         = 0;
        };
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
        // Constructor: takes an immutable config; no global registration, no singleton
        Button() = default;
        explicit Button(const Config& cfg) : cfg_(cfg) {}

        ~Button() = default;

/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
        // Callback: plain function pointer + user data (may be null); cast back inside callback
        using Button_Callback = bool (*)(void* user, Button& self);

/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
        /** @brief 只读配置 */
        const Config& config() const
        {
            return cfg_;
        }

/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
        /**
         * @brief Register the event callback
         * @param Callback callback function
         * @param user user data pointer (type defined by caller, may be null)
         * @return always true
         */
        bool callback_register(Button_Callback Callback, void* user = nullptr)
        {
            event_cb = Callback;
            user_data = user;
            return true;
        }

/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
        /**
         * @brief Read current event
         * @return current event value
         */
        Button_Event event_read()
        {
            return event;
        }

        /**
         * @brief Read button id
         * @return id value
         */
        uint8_t read_id() const
        {
            return cfg_.id;
        }

        /**
         * @brief Read current state machine state
         * @return current state
         */
        Button_Status read_status()
        {
            return status;
        }

        /**
         * @brief Read whether currently pressed
         * @return pressed_value (0 = not pressed / 1 = pressed)
         */
        uint8_t read_pressed()
        {
            return pressed_value;
        }

        /**
         * @brief Set current button level (called once per scan cycle from GPIO read)
         * @param level current level value (0 = not pressed / non-zero = pressed)
         */
        void set_preesed(uint8_t level)
        {
            pressed_value = (level == cfg_.pressed_level) ? kPressed : kNot_Pressed;
        }

/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
        /**
         * @brief Advance the state machine by one step
         * @return always true
         */
        bool update()
        {
            /* Non-default state: accumulate one scan period's ms each cycle; cap to prevent uint32 overflow re-triggering short/long press */
            if(status != Button_Status::kNone)
            {
                scan_cnt += cfg_.scan_freq_ms;
                /* Cap at max of long-hold and multi-click settlement; multi-click uses strict greater-than, so add one extra scan period margin */
                uint32_t cap = cfg_.long_hold_trigger_ms;
                uint32_t multiple_click_cap = static_cast<uint32_t>(cfg_.multiple_click_interval_ms) + cfg_.scan_freq_ms;
                if(multiple_click_cap > cap)
                    cap = multiple_click_cap;
                if(scan_cnt > cap)
                    scan_cnt = cap;
            }

            switch(status)
            {
            case Button_Status::kNone:
                /* Default state: press detected → trigger first press, enter pressed state */
                if(is_preesed())
                {
                    scan_cnt = 0;
                    click_cnt = 0;
                    trigger(Button_Event::kPressed_Down);
                    status = Button_Status::kPressed;
                }
                else
                {
                    event = Button_Event::kPressed_None;
                }
                break;

            case Button_Status::kPressed:
                if(is_preesed())
                {
                    /* Still pressed: determine long/short press first */
                    if(scan_cnt >= cfg_.long_hold_trigger_ms)
                    {
                        /* Long hold reached: trigger only once */
                        if(event != Button_Event::kPressed_Long_Hold)
                            trigger(Button_Event::kPressed_Long_Hold);
                    }
                    else if(scan_cnt >= cfg_.long_trigger_ms)
                    {
                        /* Long press start reached: trigger only once */
                        if(event != Button_Event::kPressed_Long_Start)
                            trigger(Button_Event::kPressed_Long_Start);
                    }
                    else if(scan_cnt >= cfg_.short_trigger_ms)
                    {
                        /* Short press start reached: trigger only once */
                        if(event != Button_Event::kPressed_Short_Start)
                            trigger(Button_Event::kPressed_Short_Start);
                    }
                }
                else
                {
                    /* Released: accumulated time determines the trigger event */
                    if(scan_cnt >= cfg_.long_hold_trigger_ms)
                    {
                        trigger(Button_Event::kPressed_Long_Hold_Over);
                        event = Button_Event::kPressed_None;
                        status = Button_Status::kNone;
                    }
                    else if(scan_cnt >= cfg_.long_trigger_ms)
                    {
                        trigger(Button_Event::kPressed_Long_Over);
                        event = Button_Event::kPressed_None;
                        status = Button_Status::kNone;
                    }
                    else if(scan_cnt >= cfg_.short_trigger_ms)
                    {
                        trigger(Button_Event::kPressed_Short_Over);
                        /* Short press released: enter multi-click judgment state, accumulate click count */
                        scan_cnt = 0;
                        click_cnt++;
                        status = Button_Status::kMultiple_Click;
                    }
                    else
                    {
                        /* Press too short: enter multi-click judgment state, accumulate click count */
                        scan_cnt = 0;
                        click_cnt++;
                        status = Button_Status::kMultiple_Click;
                    }
                }
                break;

            case Button_Status::kMultiple_Click:
                /* Multi-click judgment state */
                if(is_preesed())
                {
                    /* Pressed again: a new press edge. is_preesed() already debounces the
                     * falling edge, so this is reached on a real re-press only.
                     * kPressed_Down must be re-fired here, otherwise the app keeps the
                     * timestamp of the *previous* press and the press duration is wrong. */
                    scan_cnt = 0;
                    trigger(Button_Event::kPressed_Down);
                    status = Button_Status::kPressed;
                }
                else
                {
                    /* No press within multi-click interval: settle single/double/repeat click event */
                    if(scan_cnt > cfg_.multiple_click_interval_ms)
                    {
                        trigger(click_cnt >= cfg_.repeat_click_threshold
                                    ? Button_Event::kPressed_Repeat_Click :
                                click_cnt >= 2
                                    ? Button_Event::kDouble_Pressed_Click :
                                      Button_Event::kSignal_Pressed_Click);
                        click_cnt = 0;
                        event = Button_Event::kPressed_None; /* Clear event after settlement */
                        status = Button_Status::kNone;
                    }
                }
                break;

            default:
                break;
            }
            return true;
        }

/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
        /**
         * @brief Drive every button in the caller-provided instance table
         * @param list  instance table (nullptr entries are skipped)
         * @param count table length
         * @return number of buttons in active state (non-default)
         */
        static uint8_t scan(Button* const* list, std::size_t count)
        {
            uint8_t active_cnt = 0;
            if(list == nullptr)
                return 0U;

            for(std::size_t i = 0; i < count; ++i)
            {
                if(list[i] == nullptr)
                    continue;
                list[i]->update();
                if(list[i]->status != Button_Status::kNone)
                    active_cnt++;
            }
            return active_cnt;
        }

    private:
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
        Button_Callback event_cb = nullptr; // Callback function pointer
        void*           user_data = nullptr; // User data pointer

        Config          cfg_;                                              // Immutable per-instance config
        uint32_t        press_debounce_start_tick   = 0;                   // Press debounce timing start (tick)
        uint32_t        release_debounce_start_tick = 0;                   // Release debounce timing start (tick)
        uint32_t        scan_cnt                = 0;                       // Scan counter (accumulated ms while pressed)
        uint16_t        click_cnt               = 0;                       // Click count (for single/double/repeat settlement)
        Button_Status   status                  = Button_Status::kNone;    // Current state machine state
        Button_Event    event                   = Button_Event::kPressed_None; // Current trigger event
        uint8_t         pressed_value           = kNot_Pressed;            // Whether currently pressed (0 = not / 1 = pressed)
        bool            debounce_primed         = false;                   // First scan after boot has no release edge: treated as stable-released (prevents phantom click)

/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
        /**
         * @brief Set event and trigger callback
         * @param evt event to trigger
         */
        void trigger(Button_Event evt)
        {
            event = evt;
            if(event_cb)
                event_cb(user_data, *this);
        }

        /**
         * @brief Debounce judgment: both press/release levels must be stable for debounce_ms to confirm;
         *        debounce_ms==0 disables debounce
         * @return whether press is confirmed (unconfirmed release edge still treated as pressed until release stabilizes)
         */
        bool is_preesed()
        {
            uint32_t now = static_cast<uint32_t>(get_tick());

            if(pressed_value == kPressed)
            {
                release_debounce_start_tick = 0; /* Enter press, reset release debounce */
                debounce_primed = true;          /* Real press seen: later release edges must debounce normally */
                if(cfg_.debounce_ms == 0)
                    return true; /* Debounce disabled: return directly */
                if(press_debounce_start_tick == 0)
                    press_debounce_start_tick = now; /* Record when this press started */
                return (now - press_debounce_start_tick) >= cfg_.debounce_ms; /* Must persist debounce_ms to confirm */
            }
            else
            {
                press_debounce_start_tick = 0; /* Enter release, reset press debounce */
                if(cfg_.debounce_ms == 0)
                    return false; /* Debounce disabled: return directly */

                if(!debounce_primed)
                {
                    /* make initial status is stable */
                    debounce_primed             = true;
                    release_debounce_start_tick = now ? now : 1u;
                    return false;
                }

                if(release_debounce_start_tick == 0)
                    release_debounce_start_tick = now; /* Record when this release started */
                return (now - release_debounce_start_tick) < cfg_.debounce_ms; /* Release not yet stable for debounce_ms, still treated as pressed */
            }
        }
    } __attribute__((aligned(4)));

/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
/* ------------------------------------------------------------------------------------------------------------------------------------------------ */
}

#endif // BUTTON_HH
