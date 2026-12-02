# Host build: same game.c/draw.c, rendered through the firmware's own u8g2 + fonts,
# so the PNGs match the device pixel for pixel. Needs a flipperzero-firmware checkout.
FW ?= ../flipperzero-firmware
U8G2 := $(FW)/lib/u8g2
U8SRC := $(filter-out $(U8G2)/u8g2_glue.c,$(wildcard $(U8G2)/*.c))
CFLAGS := -O1 -g -Wall -Wextra -Wno-unused-parameter -DHOST -I$(U8G2) -I.. -fsanitize=address,undefined -Wl,-dead_strip

host_sim: main.c canvas_host.c ../game.c ../draw.c ../game.h ../ui.h
	clang $(CFLAGS) -o $@ main.c canvas_host.c ../game.c ../draw.c $(U8SRC)

shots: host_sim
	rm -rf out && mkdir -p out && ./host_sim shots && for f in out/*.ppm; do sips -s format png $$f --out $${f%.ppm}.png >/dev/null; rm $$f; done

test: host_sim
	./host_sim && ./host_sim idle
