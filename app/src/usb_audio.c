/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * USB Audio Class 2 playback, based on samples/subsys/usb/host_uac2.
 */

#include "usb_audio.h"

#include <errno.h>

#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/usb/usbh.h>
#include <zephyr/usb/class/usbh_uac2.h>

#include "synth.h"

LOG_MODULE_REGISTER(usb_audio, CONFIG_APP_LOG_LEVEL);

#define AUDIO_THREAD_STACK_SIZE 2048
#define AUDIO_THREAD_PRIORITY   5

#define PREFERRED_SAMPLE_RATE   48000
/* Device volume as a fraction of its range */
#define VOLUME_NUM              10
#define VOLUME_DEN              10

#define POLL_INTERVAL           K_MSEC(200)

static struct k_spinlock status_lock;
static struct audio_status status;

static void set_status(enum audio_state state, uint32_t rate, uint8_t channels, uint8_t bits)
{
	K_SPINLOCK(&status_lock) {
		status.state = state;
		status.sample_rate = rate;
		status.channels = channels;
		status.bit_resolution = bits;
	}
}

void audio_get_status(struct audio_status *out)
{
	K_SPINLOCK(&status_lock) {
		*out = status;
	}
}

static bool device_present(const struct device *dev)
{
	uint32_t rate;
	uint8_t channels, bits;

	return usbh_uac2_get_format(dev, USBH_PLAYBACK, &rate, &channels, &bits) == 0;
}

static void set_volume(const struct device *dev)
{
	struct uac2_ctrl_query query = { .id = AUDIO_CID_VOLUME };
	struct uac2_control ctrl = { .id = AUDIO_CID_VOLUME };
	int ret;

	ret = usbh_uac2_ctrl_query(dev, USBH_PLAYBACK, USBH_AUDIO_CHANNEL_MASTER, &query);
	if (ret != 0) {
		LOG_INF("No volume control (%d)", ret);
		return;
	}

	const int32_t min = query.range.subranges[0].min16;
	const int32_t max = query.range.subranges[0].max16;

	ctrl.val16 = (int16_t)(min + (max - min) * VOLUME_NUM / VOLUME_DEN);

	ret = usbh_uac2_ctrl_set(dev, USBH_PLAYBACK, USBH_AUDIO_CHANNEL_MASTER, &ctrl);
	if (ret != 0) {
		LOG_WRN("Failed to set volume: %d", ret);
		return;
	}

	LOG_INF("Volume set to %d/256 dB", ctrl.val16);
}

static void unmute(const struct device *dev)
{
	struct uac2_control ctrl = { .id = AUDIO_CID_MUTE, .uval8 = 0 };
	int ret;

	ret = usbh_uac2_ctrl_set(dev, USBH_PLAYBACK, USBH_AUDIO_CHANNEL_MASTER, &ctrl);
	if (ret != 0 && ret != -ENOTSUP) {
		LOG_WRN("Failed to unmute: %d", ret);
	}
}

static int start_playback(const struct device *dev)
{
	struct uac2_control rate_ctrl = {
		.id = AUDIO_CID_SAMPLE_RATE,
		.uval32 = PREFERRED_SAMPLE_RATE,
	};
	uint32_t rate;
	uint8_t channels, bits;
	int ret;

	ret = usbh_uac2_ctrl_set(dev, USBH_PLAYBACK, 0, &rate_ctrl);
	if (ret != 0) {
		LOG_WRN("Could not set %u Hz (%d), using device default",
			PREFERRED_SAMPLE_RATE, ret);
	}

	set_volume(dev);
	unmute(dev);

	ret = usbh_uac2_get_format(dev, USBH_PLAYBACK, &rate, &channels, &bits);
	if (ret != 0) {
		return ret;
	}

	LOG_INF("Playback format: %u Hz, %u channel(s), %u-bit", rate, channels, bits);

	ret = synth_configure(rate, channels, DIV_ROUND_UP(bits, 8));
	if (ret != 0) {
		return ret;
	}

	ret = usbh_uac2_start_stream_out(dev, synth_render, NULL);
	if (ret != 0) {
		LOG_ERR("Failed to start playback stream: %d", ret);
		return ret;
	}

	set_status(AUDIO_STREAMING, rate, channels, bits);

	return 0;
}

static void audio_thread(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	const struct device *dev = device_get_binding("usbh_uac2_0");

	if (dev == NULL || !device_is_ready(dev)) {
		LOG_ERR("UAC2 host class instance not available");
		set_status(AUDIO_ERROR, 0, 0, 0);
		return;
	}

	while (true) {
		set_status(AUDIO_NO_DEVICE, 0, 0, 0);
		LOG_INF("Waiting for a USB audio device");

		while (!device_present(dev)) {
			k_sleep(POLL_INTERVAL);
		}

		set_status(AUDIO_CONFIGURING, 0, 0, 0);

		if (start_playback(dev) != 0) {
			set_status(AUDIO_ERROR, 0, 0, 0);
			/* Wait for the device to go away before retrying */
			while (device_present(dev)) {
				k_sleep(POLL_INTERVAL);
			}
			continue;
		}

		while (device_present(dev)) {
			k_sleep(POLL_INTERVAL);
		}

		LOG_INF("USB audio device disconnected");
		(void)usbh_uac2_stop_stream_out(dev);
	}
}

K_THREAD_STACK_DEFINE(audio_stack, AUDIO_THREAD_STACK_SIZE);
static struct k_thread audio_thread_data;

int usb_audio_start(void)
{
	k_thread_create(&audio_thread_data, audio_stack, K_THREAD_STACK_SIZEOF(audio_stack),
			audio_thread, NULL, NULL, NULL,
			AUDIO_THREAD_PRIORITY, K_FP_REGS, K_NO_WAIT);
	k_thread_name_set(&audio_thread_data, "usb_audio");

	return 0;
}
