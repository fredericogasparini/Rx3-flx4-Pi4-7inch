/* SPDX-License-Identifier: MPL-2.0 */
/* The master bus, just before the microphone talkover attenuator (the player's audio thread). */
#include "rx3_core.h"

#define MIC_TALKOVER ((unsigned long)0x0009c750)
static const uint8_t master_guard[8] = {0x03,0xc0,0xd0,0xe5,0x04,0x40,0x2d,0xe5};
typedef void (*talkover_fn)(void *, void *, struct rx3_stereo *, int);

static struct rx3_hook master_hook;
static talkover_fn original;
static rx3_master_fn client;

static void master_hooked(void *self, void *state, struct rx3_stereo *output, int frames)
{
    rx3_master_fn fn = __atomic_load_n(&client, __ATOMIC_SEQ_CST);
    if (fn && output && frames > 0) fn(output, (unsigned int)frames);
    original(self, state, output, frames);
}

int rx3_audio_master(rx3_master_fn fn)
{
    if (!original) original = (talkover_fn)rx3_hook_install(&master_hook, MIC_TALKOVER, master_guard, (void *)master_hooked);
    if (original) __atomic_store_n(&client, fn, __ATOMIC_SEQ_CST);
    return original != 0;
}

void rx3_audio_stop(void)
{
    __atomic_store_n(&client, (rx3_master_fn)0, __ATOMIC_SEQ_CST);
    rx3_hook_remove(&master_hook);
}
