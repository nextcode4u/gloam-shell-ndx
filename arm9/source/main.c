#ifndef HOST_PREVIEW
#include "app.h"
#include "artwork.h"
#include "association_editor.h"
#include "audio.h"
#include "boot_profile.h"
#include "bootstrap.h"
#include "browser.h"
#include "cheats.h"
#include "dashboard.h"
#include "diagnostics.h"
#include "folder_cache.h"
#include "frame_pacing.h"
#include "game_options.h"
#include "grid.h"
#include "icons.h"
#include "image_job.h"
#include "inspection.h"
#include "installed_titles.h"
#include "launch.h"
#include "layout.h"
#include "library_search.h"
#include "navigation.h"
#include "navigation_motion.h"
#include "paths.h"
#include "picker.h"
#include "preferences.h"
#include "renderer.h"
#include "save_slots.h"
#include "sd_test.h"
#include "settings.h"
#include "slot1.h"
#include "splash_preferences.h"
#include "startup.h"
#include "storage_state.h"
#include "system_routes.h"
#include "tabs.h"
#include "theme_motion.h"
#include "themes.h"
#include "update_transport.h"
#include <dswifi9.h>

#include <blocksds_version.h>
#include <errno.h>
#include <fat.h>

#if !BLOCKSDS_VERSION_AT_LEAST(1, 25, 0)
#error "Build this frontend with BlocksDS 1.25.0 or newer."
#endif
#include "hardware_protocol.h"
#include <nds.h>
#include <nds/arm9/cp15.h>
#include <nds/arm9/dldi.h>
#include <nds/arm9/sdmmc.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
static App app;
static FolderCache folders;
static uint16_t top[256 * 192] __attribute__((aligned(32)));
static uint16_t bottom[256 * 192] __attribute__((aligned(32)));
static int music_channel = -1, effect_channel = -1;
static int previous_music_volume = -1, previous_effect_volume = -1;

/* No network allocation or radio initialization occurs on the boot path. */
/* The main context publishes the frame gate. The worker owns network state. */
static atomic_bool update_cancel;
static atomic_bool update_idle;
static atomic_bool update_connected;
static atomic_bool update_expired;
static unsigned update_started;
static bool boot_timer_active;
static time_t update_started_time;
static bool update_network_initialized, update_network_attempted;
static cothread_t update_thread = -1;
static unsigned char *update_trust;
static size_t update_trust_size;
static char update_result[UPDATE_TAG_CAP];
#if !BLOCKSDS_VERSION_AT_LEAST(2, 0, 0)
static bool update_result_pending;
#endif

/* All filesystem work stays in the main context, including completion writes.
 * SDK 1.25 shares disk-cache scratch storage between volumes. */
static void release_update_checker(void)
{
    free(update_trust);
    update_trust = NULL;
    update_trust_size = 0;
    if (!update_cancel && app.updates.enabled && app.storage_ready && !app.storage_lost)
        update_complete(&app.updates, app.root, *update_result ? update_result : NULL, time(NULL));
    else {
        app.updates.busy = app.updates.connected = false;
        app.updates.status[0] = 0;
    }
}
static void finish_update_checker(void)
{
#if BLOCKSDS_VERSION_AT_LEAST(2, 0, 0)
    if (update_thread < 0 || !cothread_has_joined(update_thread))
        return;
    cothread_delete(update_thread);
    update_thread = -1;
#else
    if (!update_result_pending || update_thread >= 0)
        return;
    update_result_pending = false;
#endif
    release_update_checker();
}

static bool update_wait(void)
{
    do {
        cothread_yield();
        if (update_cancel || update_expired || time(NULL) - update_started_time >= 45)
            return false;
    } while (!update_idle);
    return true;
}

static int update_worker(void *unused)
{
    (void)unused;
    update_result[0] = 0;
    /* A folder can open after the worker is queued but before its first turn. */
    bool start = update_wait();
    if (start && !update_network_attempted) {
        update_network_attempted = true;
        update_network_initialized = Wifi_InitDefault(INIT_ONLY | WIFI_ATTEMPT_DSI_MODE);
    }
    bool initialized = start && update_network_initialized;
    if (initialized && update_wait()) {
        Wifi_AutoConnect();
        while (update_wait()) {
            int status = Wifi_AssocStatus();
            if (status == ASSOCSTATUS_CANNOTCONNECT)
                break;
            if (status != ASSOCSTATUS_ASSOCIATED)
                continue;
            update_connected = true;
            /* BlocksDS dswifi writes all four outputs, including unused ones. */
            struct in_addr gateway = {0}, subnet = {0}, dns = {0}, secondary_dns = {0};
            Wifi_GetIPInfo(&gateway, &subnet, &dns, &secondary_dns);
            if (!update_fetch(update_trust, update_trust_size, dns.s_addr, update_wait,
                              update_result))
                update_result[0] = 0;
            break;
        }
    }
    if (initialized) {
        Wifi_DisconnectAP();
        Wifi_DisableWifi();
        swiWaitForVBlank();
        swiWaitForVBlank();
        /* SDK 1.25.0 wifi_lwip_deinit deliberately crashes. Keep the initialized
         * stack for reuse; only the radio and this request are shut down. */
    }
#if !BLOCKSDS_VERSION_AT_LEAST(2, 0, 0)
    update_result_pending = true;
    /* Detached workers are reclaimed by the SDK scheduler. Deleting another
     * thread here can invalidate its saved next-thread pointer in SDK 1.25. */
    update_thread = -1;
#endif
    return 0;
}
static void stop_update_checker(void)
{
    /* A handoff/reload can be requested before the first scan finishes. Release
     * the profiling timers even on that early path, without claiming a full boot. */
    if (boot_timer_active) {
        boot_profile_begin(NULL);
        cpuEndTiming();
        boot_timer_active = false;
    }
    update_cancel = true;
    while (update_thread >= 0) {
        finish_update_checker();
        if (update_thread >= 0)
            cothread_yield();
    }
    finish_update_checker();
}
static void update_checker_tick(void)
{
    if (!app_update_io_idle(&app) && !app.storage_lost)
        return; /* Cache load and completion both touch the SD card. */
    finish_update_checker();
    if (update_thread >= 0)
        return;
    if (app.recovery_mode || !app.dsi_mode || !app.storage_ready || app.storage_lost ||
        !app.updates.enabled || (app.frame_count < 1800 && !app.updates.requested) ||
        (app.settings.open && !app.updates.requested))
        return;
    if (!app.updates.requested &&
        (app.selection_idle_frames < 120 || app.panel != PANEL_NONE || app.themes.open ||
         app.search || app.picker.open || app.cheats || app.dashboard.open ||
         app.game_editor.open || app.association_editor.open ||
         (app.folders && app.folders->pending) || artwork_cache_pending() ||
         image_job_task_pending()))
        return;
    if (!app.updates.cache_loaded)
        update_cache_load(&app.updates, app.root);
    if (!update_should_start(&app.updates, app.frame_count, app.selection_idle_frames,
                             !app.launch_requested && !app.startup_due, time(NULL)))
        return;
    folder_cache_stop(&app);
    update_cancel = false;
    update_expired = false;
    update_started = app.frame_count;
    update_idle = app_update_io_idle(&app) && app.selection_idle_frames >= 30;
    update_connected = false;
    update_started_time = time(NULL);
    char ca[PATH_CAP];
    if (!path_join(ca, app.root, "_nds/dsi-frontend/update-ca.pem") ||
        !update_trust_load(ca, &update_trust, &update_trust_size)) {
        update_complete(&app.updates, app.root, NULL, time(NULL));
        return;
    }
#if BLOCKSDS_VERSION_AT_LEAST(2, 0, 0)
    update_thread = cothread_create(update_worker, NULL, 24 * 1024, 0);
#else
    update_thread = cothread_create(update_worker, NULL, 24 * 1024, COTHREAD_DETACHED);
#endif
    if (update_thread < 0) {
        update_result[0] = 0;
        release_update_checker();
    }
}

static unsigned artwork_clock(void)
{
    return REG_VCOUNT;
}

static bool browser_visual_motion(void)
{
    return navigation_motion_active(&app) || tabs_motion_active(&app) ||
           (!app.reduced_motion && app.shelf_offset_fixed != 0);
}

static void stop_launcher_audio(void)
{
    bool active = music_channel >= 0 || effect_channel >= 0;
    if (music_channel >= 0)
        soundKill(music_channel);
    if (effect_channel >= 0)
        soundKill(effect_channel);
    music_channel = effect_channel = -1;
    /* Sound commands are handled asynchronously by ARM7. Retire sample storage
     * only after its FIFO handler has had time to process the stop commands. */
    if (active) {
        swiWaitForVBlank();
        swiWaitForVBlank();
    }
}
static void update_launcher_audio(void)
{
    if (app.audio.reload_requested) {
        stop_launcher_audio();
        audio_reload(&app);
        if (app.audio.music.samples) {
            DC_FlushRange(app.audio.music.samples, app.audio.music.bytes);
            music_channel = soundPlaySampleChannel(0, app.audio.music.samples, SoundFormat_16Bit,
                                                   app.audio.music.bytes, app.audio.music.rate,
                                                   app.audio.music_volume * 127 / 100, 64, true, 0);
        }
        for (int i = 0; i < 3; i++)
            if (app.audio.effects[i].samples)
                DC_FlushRange(app.audio.effects[i].samples, app.audio.effects[i].bytes);
        previous_music_volume = previous_effect_volume = -1;
    }
    if (music_channel >= 0 && previous_music_volume != app.audio.music_volume)
        soundSetVolume(music_channel, app.audio.music_volume * 127 / 100);
    if (effect_channel >= 0 && previous_effect_volume != app.audio.effects_volume)
        soundSetVolume(effect_channel, app.audio.effects_volume * 127 / 100);
    previous_music_volume = app.audio.music_volume;
    previous_effect_volume = app.audio.effects_volume;
    if (app.audio.event > AUDIO_NONE && app.audio.event < AUDIO_EVENT_COUNT) {
        AudioClip *clip = &app.audio.effects[app.audio.event - 1];
        if (clip->samples && app.audio.effects_enabled && !app.recovery_mode)
            effect_channel =
                soundPlaySampleChannel(1, clip->samples, SoundFormat_16Bit, clip->bytes, clip->rate,
                                       app.audio.effects_volume * 127 / 100, 64, false, 0);
    }
    app.audio.event = AUDIO_NONE;
}

static void update_console_status(void)
{
    if (app.frame_count % 300 == 0) {
        u32 value = getBatteryLevel();
        app.battery_level = value & BATTERY_LEVEL_MASK;
        app.battery_charging = (value & BATTERY_CHARGER_CONNECTED) != 0;
        fifoSendValue32(FRONTEND_HW_FIFO, FRONTEND_HW_READ_BRIGHTNESS);
    }
    while (fifoCheckValue32(FRONTEND_HW_FIFO)) {
        u32 reply = fifoGetValue32(FRONTEND_HW_FIFO);
        if ((reply & 0xFFFF0000u) == FRONTEND_HW_BRIGHTNESS_REPLY) {
            unsigned level = reply & 0xFFFF;
            app.brightness = level >= 1 && level <= 5 ? (int)level : -1;
        }
    }
    if (app.requested_brightness >= 1) {
        app.brightness = systemSetBacklightLevel(app.requested_brightness);
        app.requested_brightness = -1;
    }
}

/* Card metadata uses its own bounded reader. It neither mounts NitroFS nor
 * changes cartridge save memory. The launch helper still owns game boot. */
static Slot1Probe slot1_probe;

static bool slot1_present(void)
{
    return (REG_SCFG_EXT & SCFG_EXT_SCFG_MBK_REG) && !(REG_SCFG_MC & SCFG_MC_EJECTED);
}
static void slot1_power(bool enabled)
{
    if (enabled)
        enableSlot1();
    else
        disableSlot1();
}
__attribute__((target("arm"))) static bool slot1_key_seed(uint32_t words[0x412])
{
    uint32_t setting, control;
    __asm__ volatile("mrc p15, 0, %0, c9, c1, 1" : "=r"(setting));
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(control));
    /* The DSi boot ROM relocates the NTR seed here before locking its upper
     * ROM. Read only when the SDK's ITCM mapping covers this address. Some
     * boot chains clear it; those retain the ordinary cartridge fallback. */
    if (!(control & (1u << 18)) || ((setting >> 1) & 31) < 16)
        return false;
    /* The linker selects the readable 32 KiB ITCM mirror for this SDK.
     * The physical offset stays the same when BlocksDS moves the mirror. */
    extern char __itcm_start[];
    const volatile uint32_t *seed = (const volatile uint32_t *)((uintptr_t)__itcm_start + 0x4894);
    if (seed[0] != 0x5F20D599 || seed[1] != 0xB9F54457)
        return false;
    for (unsigned i = 0; i < 0x412; i++)
        words[i] = seed[i];
    return slot1_crc16(words, 0x1048) == 0xC6F4;
}
static void slot1_seed(uint32_t low, uint16_t high)
{
    sysSetCardOwner(BUS_OWNER_ARM9);
    REG_ROMCTRL = 0;
    REG_CARD_1B0 = low;
    REG_CARD_1B4 = 0x879B9B05;
    REG_CARD_1B8 = high;
    REG_CARD_1BA = 0x5C;
    REG_ROMCTRL = CARD_nRESET | CARD_SEC_SEED | CARD_SEC_EN | CARD_SEC_DAT;
}
static bool slot1_transfer(const uint8_t command[8], uint32_t flags, void *output, size_t bytes)
{
    unsigned block = (flags >> 24) & 7;
    unsigned expected = block == 7 ? 4 : block ? 0x100u << block : 0;
    if ((bytes & 3) || bytes > expected || (bytes && !output))
        return false;
    sysSetCardOwner(BUS_OWNER_ARM9);
    REG_ROMCTRL = 0;
    REG_AUXSPICNTH = CARD_SPICNTH_ENABLE;
    for (unsigned i = 0; i < 8; i++)
        REG_CARD_COMMAND[i] = command[i];
    unsigned previous = REG_VCOUNT, elapsed = 0, received = 0, polls = 0;
    REG_ROMCTRL = flags;
    bool valid = true;
    do {
        if (REG_ROMCTRL & CARD_DATA_READY) {
            uint32_t word = REG_CARD_DATA_RD;
            if (received < bytes)
                memcpy((uint8_t *)output + received, &word, sizeof word);
            received += sizeof word;
        }
        unsigned line = REG_VCOUNT;
        elapsed += line >= previous ? line - previous : line + 263 - previous;
        previous = line;
        if (!slot1_present() || elapsed >= 200 || ++polls >= 1000000) {
            valid = false;
            REG_ROMCTRL = 0;
            break;
        }
    } while (REG_ROMCTRL & CARD_BUSY);
    return valid && received == expected;
}
static const Slot1Operations slot1_operations = {slot1_present, slot1_power, slot1_transfer,
                                                 slot1_seed, slot1_key_seed};

/* The IRQ only counts frames. File access and drawing stay in the main thread. */
static volatile unsigned splash_clock;
static void splash_vblank(void)
{
    splash_clock++;
}
static unsigned storage_clock(void)
{
    unsigned frames, line;
    do {
        frames = splash_clock;
        line = REG_VCOUNT;
    } while (frames != splash_clock);
    /* Count scanlines from the VBlank IRQ, not from the start of the display. */
    return frames * 263u + (line + 71u) % 263u;
}
typedef struct {
    Splash splash;
    bool prepared, skipped, recovery, preview;
    unsigned started, drawn;
    int mainbg, subbg, channel;
} BootPresentation;

static void present_splash(App *state, void *context)
{
    BootPresentation *boot = context;
    scanKeys();
    unsigned pressed = keysDown();
    if (!boot->preview && (keysHeld() & KEY_SELECT))
        boot->recovery = true;
    if (pressed & ~KEY_LID || boot->recovery)
        boot->skipped = true;
    if (!boot->prepared) {
        boot->prepared = true;
        if (!boot->preview && (keysHeld() & ~KEY_LID))
            boot->skipped = true;
        if (!boot->skipped && splash_load_selected(&boot->splash, state, boot->preview)) {
            boot->started = splash_clock;
            boot->drawn = UINT32_MAX;
            if (state->splash_sound && !state->reduced_motion && boot->splash.sound_bytes) {
                DC_FlushRange(boot->splash.sound, boot->splash.sound_bytes);
                boot->channel = soundPlaySampleChannel(
                    2, boot->splash.sound, SoundFormat_16Bit, boot->splash.sound_bytes, 16000,
                    state->audio.effects_volume * 127 / 100, 64, false, 0);
            }
        }
    }
    if (boot->skipped) {
        if (boot->channel >= 0) {
            soundKill(boot->channel);
            boot->channel = -1;
            /* Leave two frames for ARM7 before the buffer may be released. */
            swiWaitForVBlank();
            swiWaitForVBlank();
        }
        return;
    }
    unsigned elapsed = splash_clock - boot->started;
    if (!splash_needs_frame(&boot->splash, boot->drawn, elapsed, state->reduced_motion))
        return;
    if (!splash_prepare(&boot->splash, elapsed, state->reduced_motion)) {
        boot->skipped = true;
        return;
    }
    boot->drawn = elapsed;
    splash_render(&boot->splash, elapsed, state->reduced_motion, top, bottom);
    DC_FlushRange(top, sizeof top);
    DC_FlushRange(bottom, sizeof bottom);
    swiWaitForVBlank();
    dmaCopy(top, bgGetGfxPtr(boot->mainbg), sizeof top);
    dmaCopy(bottom, bgGetGfxPtr(boot->subbg), sizeof bottom);
}
static void finish_splash(BootPresentation *boot)
{
    while (splash_playing(&boot->splash, splash_clock - boot->started,
                          !boot->preview && app.scan_directory, boot->preview || app.splash_once,
                          boot->skipped)) {
        if (!boot->preview && app.scan_directory) {
            boot_profile_enter(BOOT_FOLDER);
            browser_scan_step(&app);
            boot_profile_leave(BOOT_FOLDER);
        }
        /* While loading releases the browser as soon as its first scan is ready. */
        if (!boot->preview && !app.scan_directory && !app.splash_once)
            break;
        unsigned before = splash_clock;
        present_splash(&app, boot);
        if (!boot->skipped && splash_clock == before)
            swiWaitForVBlank();
    }
    if (boot->channel >= 0) {
        soundKill(boot->channel);
        swiWaitForVBlank();
        swiWaitForVBlank();
    }
    splash_close(&boot->splash);
}

static uint32_t boot_clock_ms(void)
{
    return timerTicks2msec(cpuGetTiming());
}
// The SDK calls vramDefault after it resets both displays and before the
// DSi LCD wait. Keep the normal CRT and show the black backdrop during it.
u32 __real_vramDefault(void);
u32 __wrap_vramDefault(void)
{
    videoSetMode(MODE_0_2D);
    videoSetModeSub(MODE_0_2D);
    u32 previous = __real_vramDefault();
    BG_PALETTE[0] = BG_PALETTE_SUB[0] = 0;
    videoSetMode(MODE_0_2D);
    videoSetModeSub(MODE_0_2D);
    return previous;
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    defaultExceptionHandler();
    /* ARM9 timers 0/1 are reserved only until the first browser frame. Wi-Fi
     * starts later; no project subsystem uses these timers during startup. */
    cpuStartTiming(0);
    boot_timer_active = true;
    boot_profile_begin(boot_clock_ms);
    boot_profile_enter(BOOT_HARDWARE);
    /* Cooperative UI/network workers both wait for this IRQ. BIOS-only waits
     * did not require an explicit enabled VBlank source. */
    irqSet(IRQ_VBLANK, splash_vblank);
    irqEnable(IRQ_VBLANK);
    videoSetMode(MODE_5_2D);
    videoSetModeSub(MODE_5_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankC(VRAM_C_SUB_BG);
    int mainbg = bgInit(2, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    int subbg = bgInitSub(2, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    lcdMainOnTop();
    /* This frontend owns the DSi SD root. Some cold-boot loaders supply a
     * flashcard DLDI stub or a misleading incoming device path; probing it
     * is unnecessary here and can jump through invalid driver callbacks.
     * In DS mode, fail storage initialization cleanly instead of probing it. */
    DLDI_INTERFACE *driver = (DLDI_INTERFACE *)(uintptr_t)io_dldi_data;
    if (driver)
        driver->ioInterface.features = 0;
    __system_argv->argvMagic = 0;
    boot_profile_leave(BOOT_HARDWARE);
    boot_profile_enter(BOOT_SD);
    bool storage = fatInitDefault();
    boot_profile_leave(BOOT_SD);
    char root[PATH_CAP] = "sd:/";
    if (storage) {
        char cwd[PATH_CAP];
        if (getcwd(cwd, sizeof cwd)) {
            char *colon = strchr(cwd, ':');
            if (colon) {
                size_t n = (size_t)(colon - cwd) + 1;
                if (n + 2 < sizeof root) {
                    memcpy(root, cwd, n);
                    root[n] = '/';
                    root[n + 1] = 0;
                }
            }
        }
    }
    scanKeys();
    unsigned boot_button = keysHeld() & ~KEY_LID;
    BootPresentation boot = {.mainbg = mainbg, .subbg = subbg, .channel = -1};
    app_init_zeroed(&app, root, storage, isDSiMode(), (keysHeld() & KEY_SELECT) != 0,
                    present_splash, &boot);
    boot_profile_enter(BOOT_SPLASH);
    finish_splash(&boot);
    boot_profile_leave(BOOT_SPLASH);
    if (boot.recovery && !app.recovery_mode) {
        browser_scan_cancel(&app);
        installed_catalog_cancel(&app.installed_catalog);
        app_init_mode(&app, root, storage, isDSiMode(), true);
    }
    if (boot.skipped)
        startup_cancel(&app);
    /* A selected cover gets roughly half a frame of cooperative work. Small
     * slices spread expensive album JPEGs over too many complete UI redraws. */
    image_job_set_clock(artwork_clock, 263, 128); /* Target about 8 ms per slice. */
    artwork_cache_enable_async(true);
    app.storage_clock = storage_clock;
    folder_cache_attach(&app, &folders);
    diagnostics_observe_hardware(CP15_GetControl(), CP15_GetDataCachable(),
                                 CP15_GetInstructionCachable(), app.dsi_mode ? REG_SCFG_CLK : 0);
    int applied_scroll_speed = -1;
    bool library_jump_used = false, details_pending = false;
    bool boot_finished = false, bootstrap_log_checked = false;
    unsigned last_presented = splash_clock;
    unsigned last_tick = last_presented;
    unsigned menu_button_held = 0;
    if (boot_button == KEY_START || boot_button == KEY_L || boot_button == KEY_R) {
        scanKeys();
        unsigned held = keysHeld() & ~KEY_LID;
        if (held == boot_button && startup_shortcut(&app, boot_button == KEY_START ? BOOT_LAST
                                                          : boot_button == KEY_L   ? BOOT_LEFT
                                                                                   : BOOT_RIGHT))
            menu_button_held = boot_button;
    }
    while (1) {
        /* L/R and Y-modified letter jumps use Normal repeat, as do value editors. */
        int speed = navigation_scroll_speed(&app, (keysHeld() & (KEY_L | KEY_R | KEY_Y)) != 0);
        if (speed != applied_scroll_speed) {
            ScrollTiming timing = navigation_scroll_timing(speed);
            keysSetRepeat(timing.delay_frames, timing.interval_frames);
            applied_scroll_speed = speed;
        }
        scanKeys();
        unsigned down = keysDown(), repeat = keysDownRepeat();
        /* A held menu/back press must not operate the newly exposed screen. */
        menu_button_held &= keysHeld();
        if (menu_button_held)
            down = repeat = 0;
        app.navigation_held =
            (keysHeld() & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT | KEY_L | KEY_R | KEY_TOUCH)) !=
            0;
        if (down & KEY_Y) {
            library_jump_used = false;
            details_pending = false;
        }
        app.library_jump_held = (keysHeld() & KEY_Y) != 0;
        if (app.dsi_mode && !strcmp(app.root, "sd:/") && app.frame_count % 30 == 0)
            storage_observe(&app, (sdmmc_GetDiskStatus() & SDMMC_STATUS_NODISK) == 0);
        if (app.slots) {
            details_pending = false;
            app.library_jump_held = false;
            if (down & KEY_TOUCH) {
                touchPosition t;
                touchRead(&t);
                slots_touch(&app, t.px, t.py);
            } else {
                unsigned inputs = down | (repeat & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT));
                static const unsigned bits[] = {KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT,
                                                KEY_A,  KEY_B,    KEY_X,    KEY_Y,
                                                KEY_L,  KEY_R,    KEY_START};
                for (unsigned k = 0; k < sizeof bits / sizeof bits[0]; k++)
                    if (inputs & bits[k]) {
                        slots_input(&app, (SlotKey)k);
                        break;
                    }
            }
            down = repeat = 0;
        }
        if (app.sd_test.job) {
            if (down & KEY_B)
                sd_test_cancel(&app);
            down = repeat = 0;
        }
        if (app_ds_warning_pending(&app)) {
            details_pending = false;
            app_ds_warning_input(&app, down & KEY_Y, down & KEY_X, down & KEY_B);
            menu_button_held = keysHeld() & (KEY_B | KEY_X | KEY_Y);
            down = repeat = 0;
        }
        if ((app.startup_countdown || app.startup_due) && (down || repeat)) {
            startup_cancel(&app);
            down = repeat = 0; /* The cancelling press does not also launch an item. */
        }
        if (app.system_notice_active) {
            system_launch_notice_input(&app, (down & KEY_A) != 0, (down & KEY_B) != 0);
            down = repeat = 0; /* Keep the requested destination stable. */
        }
        if (app.launch_requested) {
            /* Keep the prepared selection stable while the opening press is
             * released. B cancels without also navigating out of the folder. */
            if (down & KEY_B)
                app.launch_requested = app.startup_due = false;
            down = repeat = 0;
        }
        if (app.storage_lost) {
            if (down & KEY_START)
                app.system_menu_requested = true;
            down = repeat = 0;
        }
        if (down & KEY_START) {
            if (app.search)
                app_back(&app);
            else if (app.cheats)
                cheats_close(&app);
            else if (app.game_editor.open)
                game_editor_close(&app);
            else if (app.themes.open)
                themes_cancel(&app);
            else if (app.picker.open)
                picker_close(&app);
            else if (app.dashboard.open)
                app.dashboard.open = false;
            else if (app.association_editor.open)
                app.association_editor.open = false;
            else if (app.settings.open)
                settings_close(&app);
            else
                settings_open(&app);
            /* A simultaneous press belongs to the outgoing screen. */
            menu_button_held = KEY_START;
            down = repeat = 0;
            details_pending = false;
        }
        if (repeat & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT | KEY_L | KEY_R))
            audio_event(&app, AUDIO_CURSOR);
        if (down & KEY_A)
            audio_event(&app, AUDIO_CONFIRM);
        if (down & KEY_B)
            audio_event(&app, AUDIO_BACK);
        if (down & KEY_B) {
            app.system_title_requested = -1;
            app.system_menu_requested = app.slot1_requested = false;
            app_back(&app);
            menu_button_held = KEY_B;
            down = repeat = 0;
            details_pending = false;
        } else if (app.search && !app.picker.open && app.panel == PANEL_NONE) {
            if (repeat & KEY_UP)
                library_search_move(&app, 0, -1);
            if (repeat & KEY_DOWN)
                library_search_move(&app, 0, 1);
            if (repeat & KEY_LEFT)
                library_search_move(&app, -1, 0);
            if (repeat & KEY_RIGHT)
                library_search_move(&app, 1, 0);
            if (down & KEY_A)
                library_search_activate(&app);
            if (down & KEY_X)
                library_search_edit(&app);
            if (down & KEY_Y) {
                if (app.search->editing)
                    library_search_erase(&app);
                else
                    library_search_locate(&app);
            }
            if (down & KEY_L)
                library_search_page(&app, -1);
            if (down & KEY_R)
                library_search_page(&app, 1);
            if (down & KEY_SELECT)
                library_search_scope(&app);
        } else if (app.rail_focus) {
            if (repeat & (KEY_UP | KEY_L))
                app_rail_move(&app, -1);
            if (repeat & (KEY_DOWN | KEY_R))
                app_rail_move(&app, 1);
            if (down & KEY_A)
                app_rail_commit(&app);
            if (down & KEY_X)
                app_rail_toggle(&app);
        } else if (app.cheats) {
            if (repeat & KEY_UP)
                cheats_move(&app, -1);
            if (repeat & KEY_DOWN)
                cheats_move(&app, 1);
            if (down & KEY_A)
                cheats_activate(&app);
            if (down & KEY_Y)
                for (int i = 0; i < app.cheats->count; i++)
                    app.cheats->entries[i].selected = false;
        } else if (app.game_editor.open) {
            if (repeat & KEY_UP)
                game_editor_move(&app, -1);
            if (repeat & KEY_DOWN)
                game_editor_move(&app, 1);
            if (repeat & KEY_LEFT)
                game_editor_adjust(&app, -1);
            if (repeat & KEY_RIGHT || down & KEY_A)
                game_editor_adjust(&app, 1);
            if (down & KEY_Y) {
                GameOptions reset;
                game_options_defaults(&reset, !app.game_editor.defaults);
                memcpy(app.game_editor.options.values, reset.values, sizeof reset.values);
                app.game_editor.text_started_frame = app.frame_count;
            }
        } else if (app.themes.open) {
            if (repeat & KEY_UP)
                themes_move(&app, -1);
            if (repeat & KEY_DOWN)
                themes_move(&app, 1);
            if (down & KEY_X)
                themes_preview(&app);
            if (down & KEY_A)
                themes_apply(&app);
        } else if (app.picker.open) {
            if (down & KEY_L)
                picker_batch(&app, -1);
            if (down & KEY_R)
                picker_batch(&app, 1);
            if (repeat & KEY_UP)
                picker_move(&app, -1);
            if (repeat & KEY_DOWN)
                picker_move(&app, 1);
            if (repeat & KEY_LEFT)
                picker_move(&app, -PICKER_VISIBLE_ROWS);
            if (repeat & KEY_RIGHT)
                picker_move(&app, PICKER_VISIBLE_ROWS);
            if (down & KEY_A)
                picker_activate(&app);
            if (down & KEY_Y)
                picker_choose_folder(&app);
        } else if (app.dashboard.open) {
            if (repeat & KEY_UP)
                dashboard_move(&app, -1);
            if (repeat & KEY_DOWN)
                dashboard_move(&app, 1);
            if (repeat & KEY_LEFT)
                dashboard_edit(&app, -1);
            if (repeat & KEY_RIGHT)
                dashboard_edit(&app, 1);
            if (down & KEY_L)
                dashboard_limit(&app, -1);
            if (down & KEY_R)
                dashboard_limit(&app, 1);
            if (down & KEY_A)
                dashboard_toggle(&app);
            if (down & KEY_Y)
                dashboard_clear_recent(&app);
        } else if (app.association_editor.open) {
            if (repeat & KEY_UP)
                association_editor_move(&app, -1);
            if (repeat & KEY_DOWN)
                association_editor_move(&app, 1);
            if (down & KEY_A)
                association_editor_activate(&app);
        } else if (app.settings.open) {
            if (repeat & KEY_UP)
                settings_move(&app, -1);
            if (repeat & KEY_DOWN)
                settings_move(&app, 1);
            if (repeat & KEY_LEFT)
                settings_adjust(&app, -1);
            if (repeat & KEY_RIGHT)
                settings_adjust(&app, 1);
            if (down & KEY_L)
                settings_section(&app, -1);
            if (down & KEY_R)
                settings_section(&app, 1);
            if (down & KEY_A)
                settings_activate(&app);
        } else if (app.panel != PANEL_NONE) {
            unsigned vertical = app.panel == PANEL_ACTIONS ? down | repeat : repeat;
            if (vertical & KEY_UP)
                app_panel_move(&app, -1);
            if (vertical & KEY_DOWN)
                app_panel_move(&app, 1);
            if (repeat & KEY_LEFT)
                app_panel_adjust(&app, -1);
            if (repeat & KEY_RIGHT)
                app_panel_adjust(&app, 1);
            if ((down & KEY_Y) && app.panel == PANEL_LAUNCH_SUMMARY) {
                inspection_open_manual(&app);
                menu_button_held = KEY_Y;
                details_pending = false;
                down = 0;
            } else if ((down & KEY_X) && app.panel == PANEL_ACTIONS) {
                app_search_open(&app);
                down = 0;
            } else if (app.panel == PANEL_ACTIONS && (down & (KEY_L | KEY_R))) {
                app_action_turn_page(&app, down & KEY_L ? -1 : 1);
                down = 0;
            } else if (down & KEY_A)
                app_panel_activate(&app);
        } else if (down & KEY_X) {
            app_search_open(&app);
            down = 0;
            details_pending = false;
        } else if (down & KEY_SELECT) {
            app_panel(&app, PANEL_ACTIONS);
            /* Do not forward a simultaneous touch or launch to either screen. */
            down = 0;
            details_pending = false;
        } else {
            if (down & KEY_Y)
                details_pending = true;
            if (repeat & KEY_L)
                app_category(&app, app.category - 1);
            if (repeat & KEY_R)
                app_category(&app, app.category + 1);
            if (repeat & KEY_LEFT)
                browser_direction(&app, -1, 0);
            if (repeat & KEY_RIGHT)
                browser_direction(&app, 1, 0);
            if (repeat & (KEY_UP | KEY_DOWN)) {
                int direction = repeat & KEY_UP ? -1 : 1;
                if (app.library_jump_held) {
                    browser_jump_initial(&app, direction);
                    library_jump_used = true;
                } else
                    browser_direction(&app, 0, direction);
            }
            if (down & KEY_A)
                app_open(&app);
            if (keysUp() & KEY_Y) {
                if (details_pending && !library_jump_used && !app.launch_requested)
                    app_toggle_details(&app);
                details_pending = false;
            }
        }
        if (!app.storage_lost && (down & KEY_TOUCH)) {
            touchPosition t;
            touchRead(&t);
            int zoom = grid_zoom_touch_direction(&app, t.px, t.py);
            audio_event(&app, AUDIO_CURSOR);
            if (app.search && !app.picker.open && app.panel == PANEL_NONE)
                library_search_touch(&app, t.px, t.py);
            else if (app.cheats)
                cheats_touch(&app, t.px, t.py);
            else if (app.game_editor.open)
                game_editor_touch(&app, t.px, t.py);
            else if (app.themes.open)
                themes_touch(&app, t.px, t.py);
            else if (app.picker.open)
                picker_touch(&app, t.px, t.py);
            else if (app.dashboard.open)
                dashboard_touch(&app, t.px, t.py);
            else if (app.association_editor.open)
                association_editor_touch(&app, t.px, t.py);
            else if (app.settings.open)
                settings_touch(&app, t.px, t.py);
            else if (app.panel == PANEL_LAUNCH_SUMMARY && t.py >= 172 && t.px < 132)
                inspection_open_manual(&app);
            else if (app.panel == PANEL_QUICK || app.panel == PANEL_ACTIONS) {
                int index = app_panel_touch_index(&app, t.px, t.py);
                if (index >= 0) {
                    app.panel_selection = index;
                    app_panel_activate(&app);
                }
            } else if (app.panel == PANEL_INFO && inspection_available(&app) && t.px < 176 &&
                       ((app.panel_selection && t.py >= 170) ||
                        (!app.panel_selection && t.py >= layout_panel_top(&app) + 118)))
                app_panel_adjust(&app, 1);
            else if (app.panel != PANEL_NONE)
                app_back(&app);
            else if (zoom)
                grid_zoom_adjust(&app, zoom, false);
            else if (t.py < 20 && t.px > 180)
                settings_open(&app);
            else if (!app.rail_focus && t.px >= UI_BROWSER_LIST_LEFT &&
                     t.px < UI_BROWSER_LIST_RIGHT && t.py >= layout_list_top(app.category) &&
                     t.py < layout_list_bottom(&app)) {
                Location *location = &app.locations[app.category];
                int i = layout_is_grid(&app)
                            ? grid_touch_index(&app, t.px, t.py)
                            : navigation_motion_index(&app, location->scroll,
                                                      layout_list_top(app.category),
                                                      layout_row_height(&app), t.py);
                if (i >= 0 && i < app.entry_count) {
                    if (i == location->selected)
                        app_open(&app);
                    else
                        app_move(&app, i - location->selected);
                }
            }
        }
        if (app.splash_preview_requested) {
            app.splash_preview_requested = false;
            stop_update_checker();
            stop_launcher_audio();
            BootPresentation preview = {
                .preview = true, .mainbg = mainbg, .subbg = subbg, .channel = -1};
            present_splash(&app, &preview);
            if (!preview.splash.data)
                path_copy(app.settings.status,
                          "No valid splash. Choose Theme or Custom and a .gsp file.",
                          sizeof app.settings.status);
            finish_splash(&preview);
            audio_request_reload(&app);
        }
        if (app.configuration_reload_requested) {
            stop_update_checker();
            stop_launcher_audio();
            for (int i = 0; i < 3; i++)
                audio_free_clip(&app.audio.effects[i]);
            audio_free_clip(&app.audio.music);
            browser_scan_cancel(&app);
            installed_catalog_cancel(&app.installed_catalog);
            char root[PATH_CAP], result[160];
            path_copy(result, app.message, sizeof result);
            path_copy(root, app.root, sizeof root);
            bool dsi = app.dsi_mode;
            app_init(&app, root, true, dsi);
            app.storage_clock = storage_clock;
            folder_cache_attach(&app, &folders);
            startup_cancel(&app);
            path_copy(app.message, result, sizeof app.message);
            app_panel(&app, PANEL_MESSAGE);
        }
        bool boot_keys_released = !(keysHeld() & (KEY_A | KEY_B | KEY_X | KEY_Y));
        if (app.slot1_requested) {
            app.slot1_requested = false;
            if (!app.dsi_mode || (REG_SCFG_MC & SCFG_MC_EJECTED)) {
                snprintf(app.message, sizeof app.message,
                         "Insert a Slot-1 card before launching it.");
                app_panel(&app, PANEL_MESSAGE);
            } else if (launch_prepare_slot1(&app, &app.launch, app.message)) {
                /* Use the same release, save, diagnostic and direct-loader path
                 * as launching the helper from Apps. Never issue a cart: reboot. */
                app.launch_requested = true;
            } else {
                diagnostics_record_launch(&app, LAUNCH_REPORT_REJECTED, app.message);
                app_panel(&app, PANEL_MESSAGE);
            }
        }
        bool settings_entering =
            app.settings.open && app.settings.text_started_frame == app.frame_count;
        bool discover_after_draw =
            (app.system_discovery_requested || app.installed_discovery_requested) &&
            tabs_idle_for_discovery(&app) && !layout_panel_quiet_frame(&app) && !settings_entering;
        /* Explicit launches still resolve their available titles before handoff. */
        if (app.system_discovery_requested &&
            (discover_after_draw || app.system_title_requested >= 0 || app.system_menu_requested)) {
            app.system_discovery_requested = false;
            errno = 0;
            bool nand_ready = app.dsi_mode && nandInit(true);
            int mount_error = errno;
            if (nand_ready)
                system_catalog_scan(&app.system_catalog, "nand:/");
            else {
                app.system_catalog.attempted = true;
                app.system_catalog.mount_error = mount_error;
                snprintf(app.system_catalog.status, sizeof app.system_catalog.status,
                         "Read-only NAND mount unavailable (error %d). Native system apps cannot "
                         "be launched here.",
                         mount_error);
            }
            icons_reset(&app);
        }
        if (app.installed_discovery_requested && discover_after_draw) {
            app.installed_discovery_requested = false;
            errno = 0;
            if (app.dsi_mode && nandInit(true))
                installed_catalog_begin(&app.installed_catalog, "nand:/", app.title_language);
            else {
                installed_catalog_cancel(&app.installed_catalog);
                app.installed_catalog.attempted = true;
                app.installed_catalog.language = app.title_language;
                app.installed_catalog.ready = false;
                snprintf(app.installed_catalog.status, sizeof app.installed_catalog.status,
                         "Read-only NAND unavailable (error %d). Press B to return.", errno);
            }
            if (app.category == CATEGORY_SYSTEM && app.installed_open)
                app_scan(&app);
        }
        if (app.system_menu_requested && !app.system_catalog.attempted && app.dsi_mode &&
            nandInit(true))
            system_catalog_scan(&app.system_catalog, "nand:/");
        bool system_notice_ready = system_launch_notice_ready(&app);
        /* Release the confirming press before entering Unlaunch. */
        if (app.system_notice_active && keysHeld())
            system_notice_ready = false;
        if (app.system_title_requested >= 0 && boot_keys_released && system_notice_ready) {
            int title = app.system_title_requested;
            app.system_title_requested = -1;
            uint32_t request[8];
            unsigned char autoload[0x400];
            const NativeTitle *native = NULL;
            if (title < 5)
                native = &app.system_catalog.titles[title];
            else if ((unsigned)(title - 5) < app.installed_catalog.count &&
                     installed_title_revalidate(&app.installed_catalog, (unsigned)(title - 5)) &&
                     app.installed_catalog.titles[title - 5].title.low == app.installed_selected_id)
                native = &app.installed_catalog.titles[title - 5].title;
            if (!native || !native->available) {
                path_copy(app.message,
                          title >= 5
                              ? "Installed title is unavailable or changed. Refresh the library."
                          : *app.system_catalog.status ? app.system_catalog.status
                                                       : "System title was not discovered.",
                          sizeof app.message);
                app_panel(&app, PANEL_MESSAGE);
            } else if (!system_title_handoff(request, autoload, native, &app.system_catalog)) {
                path_copy(app.message,
                          "System-title handoff unavailable. DSi Menu is missing or invalid; "
                          "check any NAND launcher.dsi.",
                          sizeof app.message);
                app_panel(&app, PANEL_MESSAGE);
            } else if (app_save(&app)) {
                stop_update_checker();
                stop_launcher_audio();
                memcpy((void *)0x02000300, request, sizeof request);
                memcpy((void *)0x02000800, autoload, sizeof autoload);
                DC_FlushAll();
                systemReboot();
                while (1)
                    swiWaitForVBlank();
            } else {
                snprintf(app.message, sizeof app.message, "%s",
                         title == 0 && app.system_catalog.launcher_scan_failed
                             ? app.system_catalog.status
                         : *app.preferences_error
                             ? app.preferences_error
                             : "System-title request unavailable. No reboot occurred.");
                app_panel(&app, PANEL_MESSAGE);
            }
        }
        if (app.system_menu_requested && boot_keys_released && system_notice_ready) {
            app.system_menu_requested = false;
            if (!app.storage_lost && !app_save(&app)) {
                snprintf(app.message, sizeof app.message, "%s", app.preferences_error);
                app_panel(&app, PANEL_MESSAGE);
            } else {
                uint32_t request[8];
                /* Resolve the same preferred menu used by Settings. Patched
                 * menus receive only an explicit Unlaunch path request. */
                unsigned char autoload[0x400];
                if (!system_menu_handoff(request, autoload, &app.system_catalog)) {
                    path_copy(app.message,
                              app.system_catalog.launcher_scan_failed
                                  ? app.system_catalog.status
                                  : "DSi Menu is missing or invalid; check any NAND launcher.dsi.",
                              sizeof app.message);
                    app_panel(&app, PANEL_MESSAGE);
                } else {
                    stop_update_checker();
                    stop_launcher_audio();
                    memcpy((void *)0x02000300, request, sizeof request);
                    memcpy((void *)0x02000800, autoload, sizeof autoload);
                    DC_FlushAll();
                    systemReboot();
                    while (1)
                        swiWaitForVBlank();
                }
            }
        }
        unsigned launch_buttons = KEY_A | KEY_B | KEY_X | KEY_Y | KEY_START | KEY_SELECT | KEY_L |
                                  KEY_R | KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT | KEY_TOUCH;
        if (app.launch_requested && !app_ds_warning_pending(&app) &&
            !(keysHeld() & launch_buttons)) {
            bool animate = boot_finished && !app.startup_due;
            app.launch_requested = app.startup_due = false;
            browser_scan_cancel(&app);
            installed_catalog_cancel(&app.installed_catalog);
            if (!app_save(&app)) {
                snprintf(app.message, sizeof app.message, "%s", app.preferences_error);
                app_panel(&app, PANEL_MESSAGE);
            } else {
                /* A request is not proof the launched application started. */
                dashboard_record_request(&app, app.launch.content);
                stop_update_checker();
                stop_launcher_audio();
                bool prepared = bootstrap_commit(app.root, &app.launch, app.message);
                if (!prepared) {
                    diagnostics_record_launch(&app, LAUNCH_REPORT_PREPARATION_FAILED, app.message);
                } else {
                    diagnostics_record_launch(&app, LAUNCH_REPORT_HANDOFF_REQUESTED, NULL);
                }
                if (prepared && animate) {
                    for (unsigned frame = 0; theme_launch_frame(&app, top, bottom, frame);
                         frame++) {
                        DC_FlushRange(top, sizeof top);
                        DC_FlushRange(bottom, sizeof bottom);
                        swiWaitForVBlank();
                        dmaCopy(top, bgGetGfxPtr(mainbg), sizeof top);
                        dmaCopy(bottom, bgGetGfxPtr(subbg), sizeof bottom);
                    }
                }
                bool handed_off = prepared && launch_platform(&app.launch, app.message);
                if (prepared && !handed_off)
                    diagnostics_record_launch(&app, LAUNCH_REPORT_LOADER_FAILED, app.message);
                if (!handed_off) {
                    audio_request_reload(&app);
                    app_panel(&app, PANEL_MESSAGE);
                }
            }
        }
        if (update_thread >= 0) {
            update_idle = app_update_io_idle(&app) && app.selection_idle_frames >= 30;
            if (!app.updates.enabled || app.storage_lost)
                update_cancel = true;
            if (app.frame_count - update_started >= 45 * 60)
                update_expired = true;
            app.updates.connected = update_connected;
        }
        update_console_status();
        if (!app.slots && !layout_panel_quiet_frame(&app) && !settings_entering) {
            update_checker_tick();
            if (!app.settings.open && !app.navigation_held && !app.scan_directory)
                slot1_tick(&app, &slot1_probe, &slot1_operations);
        }
        if (!boot_finished)
            boot_profile_enter(BOOT_AUDIO);
        update_launcher_audio();
        if (!boot_finished)
            boot_profile_leave(BOOT_AUDIO);
        bool first_scan = !boot_finished && app.scan_directory;
        if (first_scan)
            boot_profile_enter(BOOT_FOLDER);
        unsigned previous_yields = image_job_yields();
        bool was_moving = artwork_cache_pending() && browser_visual_motion();
        unsigned now_vblank = splash_clock;
        app_tick_elapsed(&app, now_vblank - last_tick);
        last_tick = now_vblank;
        if (first_scan)
            boot_profile_leave(BOOT_FOLDER);
        bool browsing = !app.slots && app.panel == PANEL_NONE && !app.search && !app.storage_lost &&
                        !app.scan_directory && !app.cheats && !app.game_editor.open &&
                        !app.themes.open && !app.dashboard.open && !app.association_editor.open &&
                        !app.picker.open && !app.settings.open;
        if (boot_finished && browsing && !bootstrap_log_checked && app.storage_ready &&
            !app.recovery_mode && !keysHeld() && app.selection_idle_frames >= 30) {
            bootstrap_log_checked = true;
            bootstrap_collect_log(app.root);
        }
        bool decoder_progress = boot_finished && browsing && artwork_cache_pending() &&
                                !image_job_task_pending() && image_job_yields() != previous_yields;
        /* A decoder slice must not defer the paint that completes a slide. */
        bool moving = decoder_progress && (was_moving || browser_visual_motion());
        if (!frame_pacing_draw_due(splash_clock, last_presented, decoder_progress,
                                   down || repeat || keysHeld() || moving)) {
            diagnostics_observe_frame(splash_clock, app.frame_count, artwork_cache_pending());
            cothread_yield();
            continue;
        }
        time_t now = time(NULL);
        struct tm *tm = localtime(&now);
        char clock[12] = "--:--";
        if (tm)
            settings_format_clock(clock, tm->tm_hour, tm->tm_min, app.clock_12_hour);
        render_app(&app, top, bottom, clock);
        DC_FlushRange(top, sizeof top);
        DC_FlushRange(bottom, sizeof bottom);
        swiWaitForVBlank();
        dmaCopy(top, bgGetGfxPtr(mainbg), sizeof top);
        dmaCopy(bottom, bgGetGfxPtr(subbg), sizeof bottom);
        last_presented = splash_clock;
        diagnostics_observe_frame(splash_clock, app.frame_count, artwork_cache_pending());
        if (!boot_finished && !app.scan_directory) {
            if (boot_timer_active) {
                /* The 32-bit bus-clock counter wraps after about 128 seconds. */
                if (splash_clock < 120 * 60)
                    boot_profile_finish();
                else
                    boot_profile_begin(NULL);
                cpuEndTiming();
                boot_timer_active = false;
            }
            boot_finished = true;
        }
        cothread_yield();
    }
    return 0;
}
#endif
