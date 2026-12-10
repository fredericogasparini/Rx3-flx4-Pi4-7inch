/* SPDX-License-Identifier: MPL-2.0 */
/* The player's input: pad presses (ui::Player::onKey_Pad), every panel key (uif::IKeyManager::sendKey) and the
 * unit-wide pad LED refresh. One client, the RMX module. */
#include "rx3_core.h"

#define ON_KEY_PAD     ((unsigned long)0x003060e8)
#define SEND_KEY       ((unsigned long)0x0037ad64)
#define CHECK_LED_STAT ((unsigned long)0x002f6318)
#define SET_LED_COLOR  ((unsigned long)0x0033e4f8)
#define SET_LED_STATE  ((unsigned long)0x0033e3f4)

static const uint8_t pad_guard[8] = {0xb8,0x30,0xd1,0xe1,0xf0,0x4f,0x2d,0xe9};
static const uint8_t send_key_guard[8] = {0xf0,0x4f,0x2d,0xe9,0x0c,0xd0,0x4d,0xe2};
static const uint8_t led_stat_guard[8] = {0xf0,0x4f,0x2d,0xe9,0x00,0x40,0xa0,0xe1};

typedef int (*on_key_pad_fn)(void *, const void *);
typedef int (*send_key_fn)(void *, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int);
typedef void (*led_refresh_fn)(void *, void *);
/* uif::Led::setState(State, period_ms, started_at_ms, long, BrightnessState); State 2 makes the panel blink the LED. */
typedef void (*set_led_state_fn)(void *, int, unsigned int, unsigned int, long, int);
typedef void (*set_led_color_fn)(void *, int, int, const void *);

/* The LED list a refresh hands over: a count at +4 and 44-byte entries at +8, each with its LED id and channel. */
#define LED_STRIDE 44u
#define LED_LIMIT 256u
#define LED_ON 1
#define LED_BLINK 2
#define BLINK_PERIOD_MS 500u

static struct rx3_hook pad_hook, key_hook, led_hook;
static on_key_pad_fn pad_original;
static send_key_fn key_original;
static led_refresh_fn led_original;
static rx3_pad_handler pad_handler;
static rx3_key_handler key_handler;
static rx3_light_fn light_handler;
/* The KeyManager the panel last sent through: rx3_send_key() injects there. */
static void *volatile key_target;
static unsigned int blink_origin_ms;

/* The softfp ABI passes sendKey's float in an integer slot. */
union key_value { float value; unsigned int bits; };

/* The SHIFT page flag of each pad mode, a byte of PlayerInnards. HOT CUE reports page 0. */
static unsigned int pad_page_of(const uint8_t *innards, unsigned int pad_mode)
{
    switch (pad_mode) {
    case RX3_PAD_BEAT_LOOP: return innards[0x7au] != 0u;
    case RX3_PAD_SLIP_LOOP: return innards[0x7bu] != 0u;
    case RX3_PAD_BEAT_JUMP: return innards[0x7cu] != 0u;
    default: return 0u;
    }
}

static int pad_hooked(void *player, const void *input)
{
    const uint8_t *event = input, *innards = player;
    struct rx3_pad_event e;
    e.code = event[8] | ((unsigned int)event[9] << 8u);
    e.operation = event[11] & 15u;
    e.channel = event[10];
    unsigned int number = e.channel >= 1u && e.channel <= 2u ? e.channel : innards[0x26u];
    e.deck = number >= 1u && number <= 2u ? number - 1u : RX3_NO_DECK;
    e.pad_mode = *(const uint32_t *)(innards + 0x74u);
    e.pad_page = pad_page_of(innards, e.pad_mode);
    rx3_pad_handler handler = __atomic_load_n(&pad_handler, __ATOMIC_SEQ_CST);
    if (handler && handler(&e)) return 0;
    return pad_original(player, input);
}

static int key_hooked(void *target, unsigned int key, unsigned int operation, unsigned int channel,
                      unsigned int a, unsigned int b, unsigned int c)
{
    if (target) key_target = target;
    union key_value value;
    value.bits = b;
    struct rx3_key_event e = {key, operation, channel, a, value.value};
    rx3_key_handler handler = __atomic_load_n(&key_handler, __ATOMIC_SEQ_CST);
    if (handler && handler(&e)) return 0;
    return key_original(target, key, operation, channel, a, b, c);
}

int rx3_send_key(unsigned int key, unsigned int operation, unsigned int channel, unsigned int raw, float value)
{
    void *target = key_target;
    if (!target || !key_original) return 0;
    union key_value v;
    v.value = value;
    (void)key_original(target, key, operation, channel, raw, v.bits, 0u);
    return 1;
}

static void apply_light(uint8_t *led, const struct rx3_light *light)
{
    const uint8_t colour[3] = {(uint8_t)(light->rgb >> 16u), (uint8_t)(light->rgb >> 8u), (uint8_t)light->rgb};
    if (light->state == RX3_LIGHT_BLINK) {
        if (!blink_origin_ms) blink_origin_ms = (unsigned int)(rx3_now_us() / 1000u);
        ((set_led_state_fn)SET_LED_STATE)(led, LED_BLINK, BLINK_PERIOD_MS, blink_origin_ms, 0, 0);
        ((set_led_color_fn)SET_LED_COLOR)(led, LED_BLINK, 0, colour);
        return;
    }
    ((set_led_state_fn)SET_LED_STATE)(led, LED_ON, 0u, 0u, 0, 0);
    ((set_led_color_fn)SET_LED_COLOR)(led, LED_ON, light->state == RX3_LIGHT_DIM, colour);
}

/* After the player has set every LED, the client may restate the pads: ids 18 to 25 when the list carries them there,
   else 1 to 8; SHIFT is id 14. */
static void led_hooked(void *self, void *state)
{
    led_original(self, state);
    rx3_light_fn light_of = __atomic_load_n(&light_handler, __ATOMIC_SEQ_CST);
    uint8_t *entries = state ? *(uint8_t **)((uint8_t *)state + 8u) : 0;
    unsigned int count = state ? *(const uint16_t *)((const uint8_t *)state + 4u) : 0u;
    if (!light_of || !entries || !count || count > LED_LIMIT) return;
    unsigned int base = 1u;
    for (unsigned int i = 0; i < count; i++) {
        unsigned int id = *(const uint32_t *)(entries + i * LED_STRIDE);
        if (id >= 18u && id <= 25u) base = 18u;
    }
    for (unsigned int i = 0; i < count; i++) {
        uint8_t *led = entries + i * LED_STRIDE;
        unsigned int id = *(const uint32_t *)led;
        unsigned int control = id == 14u ? RX3_LIGHT_SHIFT : id >= base && id < base + 8u ? id - base : RX3_NO_DECK;
        if (control == RX3_NO_DECK) continue;
        unsigned int channel = *(const uint32_t *)(led + 4u);
        struct rx3_light light = {RX3_LIGHT_NATIVE, 0u};
        light_of(channel >= 1u && channel <= 2u ? channel - 1u : RX3_NO_DECK, control, &light);
        if (light.state != RX3_LIGHT_NATIVE) apply_light(led, &light);
    }
}

int rx3_input_keys(rx3_key_handler handler)
{
    if (!key_original) key_original = (send_key_fn)rx3_hook_install(&key_hook, SEND_KEY, send_key_guard, (void *)key_hooked);
    if (key_original) __atomic_store_n(&key_handler, handler, __ATOMIC_SEQ_CST);
    return key_original != 0;
}

int rx3_input_pads(rx3_pad_handler handler)
{
    if (!pad_original) pad_original = (on_key_pad_fn)rx3_hook_install(&pad_hook, ON_KEY_PAD, pad_guard, (void *)pad_hooked);
    if (pad_original) __atomic_store_n(&pad_handler, handler, __ATOMIC_SEQ_CST);
    return pad_original != 0;
}

int rx3_input_lights(rx3_light_fn handler)
{
    if (!led_original) led_original = (led_refresh_fn)rx3_hook_install(&led_hook, CHECK_LED_STAT, led_stat_guard, (void *)led_hooked);
    if (led_original) __atomic_store_n(&light_handler, handler, __ATOMIC_SEQ_CST);
    return led_original != 0;
}

/* The handlers go first; the detours go back to the original bytes (a thread already inside one finishes normally). */
void rx3_input_stop(void)
{
    __atomic_store_n(&pad_handler, (rx3_pad_handler)0, __ATOMIC_SEQ_CST);
    __atomic_store_n(&key_handler, (rx3_key_handler)0, __ATOMIC_SEQ_CST);
    __atomic_store_n(&light_handler, (rx3_light_fn)0, __ATOMIC_SEQ_CST);
    rx3_hook_remove(&pad_hook);
    rx3_hook_remove(&key_hook);
    rx3_hook_remove(&led_hook);
}
