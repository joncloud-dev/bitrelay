CC ?= cc
CXX ?= c++
CFLAGS ?= -Wall -Wextra -O2 -Iinclude -Isrc
SRCS := src/jc_class.c src/jc_cbor.c src/jc_util.c src/jc_sha256.c src/jc_aes.c \
	src/jc_ccm.c src/jc_oscore.c src/jc_cmd.c
PXT_DIR := ../makecode/libs/bitrelay

.PHONY: test clean pxt

test: test/host_test
	./test/host_test

test/host_test: test/test_main.c $(SRCS)
	$(CC) $(CFLAGS) -o $@ test/test_main.c $(SRCS) -lm

# MakeCode only compiles files inside the extension package.
pxt:
	cp include/jc.h src/jc_int.h $(PXT_DIR)/
	for f in $(SRCS); do cp $$f $(PXT_DIR)/$$(basename $$f .c).cpp; done
	$(CXX) -Wall -Wextra -fsyntax-only -I$(PXT_DIR) $(PXT_DIR)/jc_*.cpp

clean:
	rm -f test/host_test
