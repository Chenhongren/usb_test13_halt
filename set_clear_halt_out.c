#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <libusb-1.0/libusb.h>

#define VID 0x2fe3
#define PID 0x0009

#define INTERFACE  0
#define EP_OUT     0x02 // it82xx2
// #define EP_OUT      0x05 // it51xxx
#define TESTCNT    1000
#define BUF_SIZE   512
#define TIMEOUT_MS 1000

static volatile int transfer_done;
static volatile int transfer_error;

static void transfer_cb(struct libusb_transfer *transfer)
{
	transfer_error = 0;

	switch (transfer->status) {
	case LIBUSB_TRANSFER_COMPLETED:
		printf("Transfer completed (%d bytes)\n", transfer->actual_length);
		break;

	case LIBUSB_TRANSFER_STALL:
		printf("Transfer stalled\n");
		transfer_error = transfer->status;
		break;

	case LIBUSB_TRANSFER_TIMED_OUT:
		printf("Transfer timeout\n");
		transfer_error = transfer->status;
		break;

	default:
		printf("Transfer failed (status=%d)\n", transfer->status);
		transfer_error = transfer->status;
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

	for (int i = 0; i < BUF_SIZE; i++) {
		buf[i] = i;
	}

	for (int test_cnt = 0; test_cnt < TESTCNT; test_cnt++) {
		printf("\n========== Iteration %d ==========\n", test_cnt);

		/*----------------------------------------------------------*/
		/* GET_STATUS                                                */
		/*----------------------------------------------------------*/

		ret = libusb_control_transfer(dev,
					      LIBUSB_ENDPOINT_IN | LIBUSB_REQUEST_TYPE_STANDARD |
						      LIBUSB_RECIPIENT_ENDPOINT,
					      LIBUSB_REQUEST_GET_STATUS, 0, EP_OUT,
					      (unsigned char *)&status, sizeof(status), 1000);

		if (ret == 2) {
			printf("Endpoint status = 0x%04x\n", status);

			if (status & 1) {
				printf("HALT set\n");
			} else {
				printf("HALT clear\n");
			}
		}
		if (ret < 0) {
			printf("GET_STATUS: %s\n", libusb_error_name(ret));
		}

		/*----------------------------------------------------------*/
		/* SET_FEATURE(HALT)                                         */
		/*----------------------------------------------------------*/

		ret = libusb_control_transfer(dev,
					      LIBUSB_ENDPOINT_OUT | LIBUSB_REQUEST_TYPE_STANDARD |
						      LIBUSB_RECIPIENT_ENDPOINT,
					      LIBUSB_REQUEST_SET_FEATURE, 0, EP_OUT, NULL, 0, 1000);

		printf("SET_FEATURE: %s\n", ret < 0 ? libusb_error_name(ret) : "OK");

		/*----------------------------------------------------------*/
		/* GET_STATUS                                                */
		/*----------------------------------------------------------*/

		ret = libusb_control_transfer(dev,
					      LIBUSB_ENDPOINT_IN | LIBUSB_REQUEST_TYPE_STANDARD |
						      LIBUSB_RECIPIENT_ENDPOINT,
					      LIBUSB_REQUEST_GET_STATUS, 0, EP_OUT,
					      (unsigned char *)&status, sizeof(status), 1000);

		if (ret == 2) {
			printf("Endpoint status = 0x%04x\n", status);

			if (status & 1) {
				printf("HALT set\n");
			} else {
				printf("HALT clear\n");
			}
		}

		/*----------------------------------------------------------*/
		/* Should fail with STALL                                    */
		/*----------------------------------------------------------*/

		ret = libusb_bulk_transfer(dev, EP_OUT, buf, BUF_SIZE, &actual, TIMEOUT_MS);

		printf("bulk_transfer: %s (%d bytes)\n", libusb_error_name(ret), actual);

		if (ret == LIBUSB_ERROR_TIMEOUT) {
			fprintf(stderr, "bulk transfer timed out, exiting.\n");
			goto out_buf;
		}

		// usleep(100000);

		ret = libusb_bulk_transfer(dev, EP_OUT, buf, BUF_SIZE, &actual, TIMEOUT_MS);

		printf("bulk_transfer: %s (%d bytes)\n", libusb_error_name(ret), actual);

		if (ret == LIBUSB_ERROR_TIMEOUT) {
			fprintf(stderr, "bulk transfer timed out, exiting.\n");
			goto out_buf;
		}
		// usleep(1000);

		/*----------------------------------------------------------*/
		/* CLEAR_FEATURE(HALT)                                       */
		/*----------------------------------------------------------*/

		ret = libusb_clear_halt(dev, EP_OUT);

		printf("clear_halt: %s\n", ret ? libusb_error_name(ret) : "OK");

		if (ret) {
			goto out_buf;
		}
		// usleep(1000);

		/*----------------------------------------------------------*/
		/* Async transfer with automatic ZLP                         */
		/*----------------------------------------------------------*/

		struct libusb_transfer *xfer = libusb_alloc_transfer(0);

		if (!xfer) {
			fprintf(stderr, "alloc transfer failed\n");
			goto out_buf;
		}

		transfer_done = 0;
		transfer_error = 0;

		libusb_fill_bulk_transfer(xfer, dev, EP_OUT, buf, BUF_SIZE, transfer_cb, NULL,
					  TIMEOUT_MS);

		xfer->flags |= LIBUSB_TRANSFER_ADD_ZERO_PACKET;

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
				transfer_error = ret;
				break;
			}
		}

		if (transfer_error) {
			printf("Stopping test due to transfer error.\n");
			goto out_buf;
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
