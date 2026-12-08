# SPDX-FileCopyrightText: GARDENA GmbH
#
# SPDX-License-Identifier: GPL-2.0-or-later

CROSS_COMPILE ?=

CC     = $(CROSS_COMPILE)gcc
CFLAGS += -Wall -Wextra -Werror -O2 -std=gnu11 -MMD -MP

# Overridable to select a specific version. clang-format output can differ
# between major releases.
CLANG_FORMAT ?= clang-format
CLANG_TIDY   ?= clang-tidy

TARGET = sim3u-flasher
OBJDIR = build

COMMON_SRCS = main.c swd.c gpio.c sim3u_flash.c

SRCS = $(COMMON_SRCS) gpio_mt7688.c gpio_at91sam9x5.c
OBJS = $(patsubst %.c,$(OBJDIR)/%.o,$(SRCS))

# The real tool against a fake SWD target instead of the host's GPIO block
FAKE = $(OBJDIR)/sim3u-flasher-test
FAKE_SRCS = $(COMMON_SRCS) gpio_fake.c fake_target.c

.PHONY: all clean format format-check lint test check

all: $(TARGET)

$(OBJDIR):
	mkdir -p $(OBJDIR)

$(OBJDIR)/%.o: %.c | $(OBJDIR)
	$(CC) $(CFLAGS) -I. -c $< -o $@

$(TARGET): $(OBJS)
	$(CC) $(LDFLAGS) $(OBJS) -o $@

-include $(OBJS:.o=.d)

clean:
	rm -f $(TARGET)
	rm -rf $(OBJDIR)

format:
	$(CLANG_FORMAT) -i *.c *.h

format-check:
	$(CLANG_FORMAT) --dry-run --Werror *.c *.h

# The test build is linted separately, because GPIO_FAKE changes gpio.h and
# gpio.c.
lint:
	$(CLANG_TIDY) $(SRCS) -- -I. -std=gnu11
	$(CLANG_TIDY) gpio.c gpio_fake.c fake_target.c -- -I. -std=gnu11 -DGPIO_FAKE

# -MMD only records the headers of the last source in a one-call build
$(FAKE): $(FAKE_SRCS) $(wildcard *.h) | $(OBJDIR)
	$(CC) $(CFLAGS) -DGPIO_FAKE -I. $(FAKE_SRCS) -o $@

test: $(FAKE)
	./test.sh $(FAKE)

check: format-check lint
