// SPDX-License-Identifier: GPL-2.0-or-later

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <string.h>
#include <jtag/adapter.h>
#include <jtag/jtag.h>
#include "al_link.h"
#include "libusb_helper.h"

#define AL_LINK_INTERFACE       0
#define AL_LINK_EP_CONFIG       0x08
#define AL_LINK_EP_DATA_OUT     0x06
#define AL_LINK_EP_DATA_IN      0x82
#define AL_LINK_DIRECT_MODE     0x01

static struct libusb_device_handle *al_link_handle;

int al_link_usb_quit(void)
{
	if (!al_link_handle)
		return ERROR_OK;

	int ret = libusb_release_interface(al_link_handle, AL_LINK_INTERFACE);
	jtag_libusb_close(al_link_handle);
	al_link_handle = NULL;
	if (ret != LIBUSB_SUCCESS)
		LOG_ERROR("AL-LINK: cannot release interface 0: %s", libusb_error_name(ret));
	return jtag_libusb_error(ret);
}

static int al_link_bulk_transfer(uint8_t ep, uint8_t *data, int length)
{
	if (!al_link_handle)
		return ERROR_JTAG_INIT_FAILED;

	int transferred;
	int retval;
	if (ep & LIBUSB_ENDPOINT_IN)
		retval = jtag_libusb_bulk_read(al_link_handle, ep, (char *)data, length,
				LIBUSB_TIMEOUT_MS, &transferred);
	else
		retval = jtag_libusb_bulk_write(al_link_handle, ep, (char *)data, length,
				LIBUSB_TIMEOUT_MS, &transferred);
	if (retval == ERROR_OK && transferred == length)
		return ERROR_OK;

	/* The cable may have clocked some data or left a reply pending. */
	LOG_ERROR("AL-LINK: closing adapter after endpoint 0x%02x transferred %d of %d bytes",
		ep, transferred, length);
	al_link_usb_quit();
	return retval == ERROR_OK ? ERROR_JTAG_DEVICE_ERROR : retval;
}

int al_link_usb_set_speed(int speed_code)
{
	if (speed_code < 0 || speed_code > UINT8_MAX)
		return ERROR_COMMAND_ARGUMENT_INVALID;
	uint8_t command[] = { AL_LINK_DIRECT_MODE, speed_code };
	return al_link_bulk_transfer(AL_LINK_EP_CONFIG, command, sizeof(command));
}

int al_link_usb_init(void)
{
	static const uint16_t default_vids[] = { 0x0547, 0 };
	static const uint16_t default_pids[] = { 0x1002, 0 };
	const uint16_t *vids = adapter_usb_get_vids();
	const uint16_t *pids = adapter_usb_get_pids();

	if (al_link_handle)
		return ERROR_OK;
	if (!vids[0]) {
		vids = default_vids;
		pids = default_pids;
	}

	struct libusb_device_handle *dev;
	int retval = jtag_libusb_open(vids, pids, adapter_usb_get_product_name(), &dev, NULL);
	if (retval != ERROR_OK) {
		LOG_ERROR("AL-LINK: cannot open the v1 USB-JTAG cable");
		return ERROR_JTAG_INIT_FAILED;
	}
	/* The only configuration has descriptor index 0 and value 1. */
	int ret = jtag_libusb_set_configuration(dev, 0);
	if (ret != LIBUSB_SUCCESS) {
		LOG_ERROR("AL-LINK: cannot select USB configuration: %s", libusb_error_name(ret));
		goto close;
	}
	ret = libusb_claim_interface(dev, AL_LINK_INTERFACE);
	if (ret != LIBUSB_SUCCESS) {
		LOG_ERROR("AL-LINK: cannot claim interface 0: %s", libusb_error_name(ret));
		goto close;
	}

	al_link_handle = dev;
	return ERROR_OK;

close:
	jtag_libusb_close(dev);
	return ERROR_JTAG_INIT_FAILED;
}

int al_link_exchange(uint8_t *cycles, unsigned int num_cycles)
{
	if (!cycles || !num_cycles || num_cycles > AL_LINK_BLOCK_SIZE)
		return ERROR_COMMAND_ARGUMENT_INVALID;

	uint8_t block[AL_LINK_BLOCK_SIZE];
	memcpy(block, cycles, num_cycles);
	/* The last high nibble holds TCK high and the final TMS/TDI levels. */
	uint8_t pins = cycles[num_cycles - 1] >> 4;
	memset(block + num_cycles, (pins << 4) | pins, sizeof(block) - num_cycles);

	int retval = al_link_bulk_transfer(AL_LINK_EP_DATA_OUT, block, sizeof(block));
	if (retval != ERROR_OK)
		return retval;
	/* Every data write produces a full reply, including write-only scans. */
	retval = al_link_bulk_transfer(AL_LINK_EP_DATA_IN, block, sizeof(block));
	if (retval == ERROR_OK)
		memcpy(cycles, block, num_cycles);
	return retval;
}
