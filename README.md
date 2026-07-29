# Test 13 Halt Utilities

These utilities implement functionality similar to Linux `testusb` test case #13, exercising the `SET_FEATURE(ENDPOINT_HALT)` and `CLEAR_FEATURE(ENDPOINT_HALT)` requests on bulk endpoints.

## Dependencies (Ubuntu)

Install the required packages:

```sh
sudo apt install meson ninja-build libusb-1.0-0-dev pkg-config
```

## Build

```sh
meson setup build
meson compile -C build
```

## Run

```sh
sudo ./build/set_clear_halt_in
sudo ./build/set_clear_halt_out
```
