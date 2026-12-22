# Make targets for the controller firmware. Included by the root Makefile.
# Author: Nicolás Villegas Castillo - Universidad de los Andes
# usage: make fw-test | fw-build | fw-flash | fw-monitor | fw-lint   (PORT=/dev/cu.usbmodemXXXX)
# in:  firmware/include/site_config.h, firmware/include/secrets.h
PIO ?= pio
FW_DIR := firmware
PORT ?= $(firstword $(wildcard /dev/cu.usbmodem*))

##@ Firmware (ESP32-S3 controller)
fw-test: ## Run the watering-logic tests on this computer
	cd $(FW_DIR) && $(PIO) test -e native

fw-build: fw-secrets ## Build the firmware
	cd $(FW_DIR) && $(PIO) run -e controller

fw-flash: fw-secrets fw-port ## Build and flash the board over USB
	cd $(FW_DIR) && $(PIO) run -e controller -t upload --upload-port $(PORT)

fw-monitor: fw-port ## Open the serial console of the board (type help)
	cd $(FW_DIR) && $(PIO) device monitor -p $(PORT) -b 115200

fw-lint: fw-secrets ## Static analysis of the firmware (cppcheck)
	cd $(FW_DIR) && $(PIO) check -e controller --skip-packages --severity=medium

fw-secrets:
	@test -f $(FW_DIR)/include/secrets.h || { echo "Copy $(FW_DIR)/include/secrets.example.h to secrets.h and fill in the passwords."; exit 1; }

fw-port:
	@test -n "$(PORT)" || { echo "No board on USB. Connect it, or give PORT=/dev/cu.usbmodemXXXX."; exit 1; }

.PHONY: fw-test fw-build fw-flash fw-monitor fw-lint fw-secrets fw-port
