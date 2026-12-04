/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * Piano roll demo: grvl GUI over HDMI, USB HID mouse/keyboard input and
 * USB Audio Class 2 output, all through the MAX3421E USB host controllers.
 */

#include <cstdint>
#include <filesystem>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/display.h>
#ifdef CONFIG_ROMFS_SDCARD
#include <zephyr/fs/ext2.h>
#include <zephyr/fs/fs.h>
#endif
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>
#include <zephyr/linker/devicetree_regions.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>
#include <zephyr/version.h>

#include <grvl/platform/ZephyrApp.h>

#include <grvl/grvl.h>
#include <grvl/Manager.h>

#include <grvl/component/Label.h>

#include "PianoRoll.h"
#include "bench.h"
#include "romfs.h"
#include "sequencer.h"
#include "ui.h"
#include "usb_audio.h"
#include "usb_hid.h"

LOG_MODULE_REGISTER(piano_roll, CONFIG_APP_LOG_LEVEL);

static constexpr auto GRVL_THREAD_STACK_SIZE = KB(32);
static constexpr auto GRVL_THREAD_PRIORITY = 1;
static constexpr auto MIN_FRAME_PERIOD_MS = 8;

static constexpr auto ROMFS_PATH = "/romfs";
#if defined(CONFIG_APP_LAYOUT_FHD)
static constexpr auto GUI_XML = "gui-fhd.xml";
#elif defined(CONFIG_APP_LAYOUT_3X2)
static constexpr auto GUI_XML = "gui-3x2.xml";
#elif defined(CONFIG_APP_LAYOUT_HD)
static constexpr auto GUI_XML = "gui-hd.xml";
#else
static constexpr auto GUI_XML = "gui.xml";
#endif

K_TIMER_DEFINE(refresh_rate_timer, nullptr, nullptr);

#if DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(sdram1))
/*
 * Keep the framebuffers in SDRAM1, away from the heap in SDRAM2: the LTDC
 * scans out one of them continuously, and sharing the SDRAM with the drawing
 * (DMA2D and CPU) makes the LTDC run out of data at higher resolutions.
 */
#define DISPLAY_NODE DT_CHOSEN(zephyr_display)
#define FB_BPP       (IS_ENABLED(CONFIG_STM32_LTDC_RGB565) ? 2 : IS_ENABLED(CONFIG_STM32_LTDC_ARGB8888) ? 4 : 3)
#define FB_SIZE      (DT_PROP(DISPLAY_NODE, width) * DT_PROP(DISPLAY_NODE, height) * FB_BPP)

static uint8_t framebuffers[2][FB_SIZE] __aligned(64)
	Z_GENERIC_SECTION(LINKER_DT_NODE_REGION_NAME(DT_NODELABEL(sdram1)));
#define APP_FRAMEBUFFERS , std::array<uint8_t *, 2> { framebuffers[0], framebuffers[1] }
#else
#define APP_FRAMEBUFFERS
#endif

#ifdef CONFIG_ROMFS_EMBEDDED

static int setup_romfs()
{
	// grvl reads the assets compiled into the firmware, ROMFS_PATH is not
	// a real directory then (grvl only matches the file names)
	romfs_register();
	return 0;
}

#else

static int setup_romfs()
{
	int rc;
	// this struct needs to stay static - it must not go out of scope
	// while we are still using the filesystem.
	static struct fs_mount_t mount;

	mount.type = FS_EXT2;
	mount.mnt_point = ROMFS_PATH;
	mount.storage_dev = (void *)"SD";
	mount.flags = FS_MOUNT_FLAG_NO_FORMAT | FS_MOUNT_FLAG_READ_ONLY;

	if ((rc = fs_mount(&mount))) {
		LOG_ERR("Failed to mount sdcard (err: %d)", rc);
	}
	return rc;
}

#endif /* CONFIG_ROMFS_EMBEDDED */

static void handle_key_event(uint16_t key_code, bool key_pressed)
{
	if (!key_pressed) {
		return;
	}

	switch (key_code) {
	case INPUT_KEY_SPACE:
		ui::HandleKey(ui::Key::PlayStop);
		break;
	case INPUT_KEY_UP:
		ui::HandleKey(ui::Key::TempoUp);
		break;
	case INPUT_KEY_DOWN:
		ui::HandleKey(ui::Key::TempoDown);
		break;
	case INPUT_KEY_DELETE:
	case INPUT_KEY_BACKSPACE:
		ui::HandleKey(ui::Key::Clear);
		break;
	default:
		break;
	}
}

static void grvl_thread(void *a1, void *a2, void *a3)
{
	const device *display = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
	int32_t mouse_x = 0;
	int32_t mouse_y = 0;
	bool mouse_pressed = false;
	uint16_t key_code = 0;
	bool key_pressed = false;

	const int usb_err = usb_hid_init();
	if (usb_err) {
		LOG_ERR("Failed to initialize USB host (err: %d)", usb_err);
	}

	usb_audio_start();
	setup_romfs();

	grvl::ZephyrApp app { display APP_FRAMEBUFFERS };
	grvl::Application::Init(&app);

	auto mgr = &grvl::Manager::GetInstance();
	const std::filesystem::path romfs_path(ROMFS_PATH);

	ui::LoadAssets(romfs_path, *mgr);
	ui::Register(*mgr);

	mgr->BuildFromXML((romfs_path / GUI_XML).string().c_str());
	mgr->InitializationFinished();
	mgr->SetActiveScreen("main", 0);

	auto *screen = mgr->GetActiveScreen();

	dynamic_cast<grvl::Label &>(*screen->GetElement("version"))
		.SetText("ZEPHYR V" KERNEL_VERSION_STRING);

	grvl::Component *cursor = screen->GetElement("cursor");
	PianoRoll *roll = &dynamic_cast<PianoRoll &>(*screen->GetElement("roll"));
	ui::StatusView status_view(*mgr, "USB audio");

	LOG_INF("Ready to draw");
	BENCH_DECL;

	while (true) {
		BENCH_FRAME_START();
		k_timer_start(&refresh_rate_timer, K_MSEC(MIN_FRAME_PERIOD_MS), K_NO_WAIT);

		usb_hid_mouse_state(&mouse_x, &mouse_y, &mouse_pressed);
		BENCH_INPUT(mouse_x, mouse_y, mouse_pressed);

		while (usb_hid_keyboard_pop_event(&key_code, &key_pressed)) {
			handle_key_event(key_code, key_pressed);
		}
		cursor->SetX(mouse_x);
		cursor->SetY(mouse_y);

		/* The playhead and the status move without any user input */
		if (status_view.Update() || seq_is_playing()) {
			mgr->ScheduleRedraw();
		}

		app.Render();
		BENCH_AFTER_RENDER();
		app.Swap();
		BENCH_AFTER_SWAP();

		mgr->ProcessTouchPoint(mouse_pressed, mouse_x, mouse_y);
		roll->SyncPointer(mouse_pressed);

		k_timer_status_sync(&refresh_rate_timer);
	}
}

K_THREAD_DEFINE(grvl_tid, GRVL_THREAD_STACK_SIZE, grvl_thread, nullptr, nullptr, nullptr,
		GRVL_THREAD_PRIORITY, K_FP_REGS, 0);
