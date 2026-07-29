project('testusb_test13', 'c')

	libusb_dep = dependency('libusb-1.0', required : true)

		executable('set_clear_halt_in', 'set_clear_halt_in.c', dependencies : libusb_dep, )

			executable('set_clear_halt_out', 'set_clear_halt_out.c',
				   dependencies : libusb_dep, )
