#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <libusb-1.0/libusb.h>

#define VID 0x2fe3
#define PID 0x0009

#define INTERFACE  0
#define EP_IN      0x81
#define TESTCNT    1000
#define BUF_SIZE   512
#define TIMEOUT_MS 1000

#ifndef LIBUSB_FEATURE_ENDPOINT_HALT
#define LIBUSB_FEATURE_ENDPOINT_HALT 0
#endif

static volatile int transfer_done;
static volatile int stop_test;

static void transfer_cb(struct libusb_transfer *transfer)
{
	switch (transfer->status) {
	case LIBUSB_TRANSFER_COMPLETED:
		printf("Async transfer completed (%d bytes)\n", transfer->actual_length);

		if (transfer->actual_length == 0) {
			printf("\n*** ERROR: Received a zero-length packet! ***\n");
			stop_test = 1;
		}

		break;

	case LIBUSB_TRANSFER_STALL:
		printf("Async transfer stalled\n");
		break;

	case LIBUSB_TRANSFER_TIMED_OUT:
		printf("Async transfer timeout\n");
		break;

	default:
		printf("Async transfer failed (status=%d)\n", transfer->status);
		break;
	}

	transfer_done = 1;
	libusb_free_transfer(transfer);
}

int main(void)
{
	libusb_context *ctx = NULL;
	libusb_device_handle *dev;
	uint8_t *buf;
	int ret;
	int actual;
	uint16_t status;

	ret = libusb_init(&ctx);
	if (ret) {
		fprintf(stderr, "libusb_init failed\n");
		return 1;
	}

	dev = libusb_open_device_with_vid_pid(ctx, VID, PID);
	if (!dev) {
		fprintf(stderr, "Device not found\n");
		libusb_exit(ctx);
		return 1;
	}

	if (libusb_kernel_driver_active(dev, INTERFACE) == 1) {
		libusb_detach_kernel_driver(dev, INTERFACE);
	}

	ret = libusb_claim_interface(dev, INTERFACE);
	if (ret) {
		fprintf(stderr, "claim interface failed: %s\n", libusb_error_name(ret));
		goto out_close;
	}

	buf = malloc(BUF_SIZE);
	if (!buf) {
		perror("malloc");
		goto out_release;
	}

	memset(buf, 0, BUF_SIZE);

	for (int test_cnt = 0; test_cnt < TESTCNT; test_cnt++) {

		printf("\n========== Iteration %d ==========\n", test_cnt);

		/*----------------------------------------------------------*/
		/* GET_STATUS                                                */
		/*----------------------------------------------------------*/

		ret = libusb_control_transfer(dev,
					      LIBUSB_ENDPOINT_IN | LIBUSB_REQUEST_TYPE_STANDARD |
						      LIBUSB_RECIPIENT_ENDPOINT,
					      LIBUSB_REQUEST_GET_STATUS, 0, EP_IN,
					      (unsigned char *)&status, sizeof(status), TIMEOUT_MS);

		if (ret == 2) {
			printf("Endpoint status = 0x%04x (%s)\n", status,
			       (status & 1) ? "HALT set" : "HALT clear");
		} else {
			printf("GET_STATUS: %s\n",
			       ret < 0 ? libusb_error_name(ret) : "Unexpected response");
		}

		/*----------------------------------------------------------*/
		/* SET_FEATURE(HALT)                                         */
		/*----------------------------------------------------------*/

		ret = libusb_control_transfer(dev,
					      LIBUSB_ENDPOINT_OUT | LIBUSB_REQUEST_TYPE_STANDARD |
						      LIBUSB_RECIPIENT_ENDPOINT,
					      LIBUSB_REQUEST_SET_FEATURE,
					      LIBUSB_FEATURE_ENDPOINT_HALT, EP_IN, NULL, 0,
					      TIMEOUT_MS);

		printf("SET_FEATURE(HALT): %s\n", ret < 0 ? libusb_error_name(ret) : "OK");

		/*----------------------------------------------------------*/
		/* GET_STATUS                                                */
		/*----------------------------------------------------------*/
		ret = libusb_control_transfer(dev,
					      LIBUSB_ENDPOINT_IN | LIBUSB_REQUEST_TYPE_STANDARD |
						      LIBUSB_RECIPIENT_ENDPOINT,
					      LIBUSB_REQUEST_GET_STATUS, 0, EP_IN,
					      (unsigned char *)&status, sizeof(status), TIMEOUT_MS);

		if (ret == 2) {
			printf("Endpoint status = 0x%04x (%s)\n", status,
			       (status & 1) ? "HALT set" : "HALT clear");
		}

		/*----------------------------------------------------------*/
		/* Bulk IN (should fail with STALL if halted)                */
		/*----------------------------------------------------------*/

		actual = 0;

		ret = libusb_bulk_transfer(dev, EP_IN, buf, BUF_SIZE, &actual, TIMEOUT_MS);

		printf("Bulk IN: %s (%d bytes)\n", libusb_error_name(ret), actual);

		actual = 0;

		ret = libusb_bulk_transfer(dev, EP_IN, buf, BUF_SIZE, &actual, TIMEOUT_MS);

		printf("Bulk IN: %s (%d bytes)\n", libusb_error_name(ret), actual);

		/*----------------------------------------------------------*/
		/* CLEAR_FEATURE(HALT)                                       */
		/*----------------------------------------------------------*/

		ret = libusb_clear_halt(dev, EP_IN);

		printf("CLEAR_FEATURE(HALT): %s\n", ret ? libusb_error_name(ret) : "OK");

		/*----------------------------------------------------------*/
		/* Async Bulk IN                                             */
		/*----------------------------------------------------------*/

		struct libusb_transfer *xfer = libusb_alloc_transfer(0);

		if (!xfer) {
			fprintf(stderr, "alloc transfer failed\n");
			goto out_buf;
		}

		memset(buf, 0, BUF_SIZE);

		transfer_done = 0;

		libusb_fill_bulk_transfer(xfer, dev, EP_IN, buf, BUF_SIZE, transfer_cb, NULL,
					  TIMEOUT_MS);

		ret = libusb_submit_transfer(xfer);

		if (ret) {
			fprintf(stderr, "submit failed: %s\n", libusb_error_name(ret));
			libusb_free_transfer(xfer);
			goto out_buf;
		}

		while (!transfer_done) {
			ret = libusb_handle_events(ctx);
			if (ret) {
				fprintf(stderr, "handle_events: %s\n", libusb_error_name(ret));
				stop_test = 1;
				break;
			}
		}
		if (stop_test) {
			printf("Stopping at iteration %d\n", test_cnt);
			break;
		}
	}

out_buf:
	free(buf);

out_release:
	libusb_release_interface(dev, INTERFACE);

out_close:
	libusb_close(dev);
	libusb_exit(ctx);

	return 0;
}
