
# ==========================================
# ESP32 PlatformIO Makefile
# Environment: nodemcu32
# Windows + GNU Make 3.81
# ==========================================

PIO := $(USERPROFILE)/.platformio/penv/Scripts/pio.exe
ENV  ?= nodemcu32
PORT ?= COM3
BAUD ?= 115200

.PHONY: help init build upload monitor clean all flash

help:
	@echo "ESP32 PlatformIO commands:"
	@echo "  make init       - Create local .env"
	@echo "  make build      - Build firmware"
	@echo "  make upload     - Upload firmware"
	@echo "  make monitor    - Open Serial Monitor"
	@echo "  make clean      - Clean build files"
	@echo "  make all        - Build + Upload"
	@echo "  make flash      - Build + Upload + Monitor"

init:
	@if not exist .env copy .env.example .env

build:
	"$(PIO)" run -e $(ENV)

upload:
	"$(PIO)" run -e $(ENV) -t upload --upload-port $(PORT)

monitor:
	"$(PIO)" device monitor -p $(PORT) -b $(BAUD)

clean:
	"$(PIO)" run -e $(ENV) -t clean

all: build upload

flash: build upload monitor
