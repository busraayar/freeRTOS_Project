# PC uzerinde birim testleri (Unity v2.6.1)
#   make          testleri calistirir
#   make coverage testleri calistirir ve satir/branch kapsamasini yazar
#   make clean

CC     = cc
BUILD  = build
CFLAGS = -std=gnu11 -g -O0 -Wall -Wextra -I../Core/Inc -Iunity
SAN    = -fsanitize=address,undefined -fno-sanitize-recover=all
TEST   = test_gateway_parser.c unity/unity.c
DEPS   = $(TEST) ../Core/Src/gateway_parser.c ../Core/Inc/gateway_parser.h Makefile

.PHONY: test coverage clean

test: $(BUILD)/test_parser
	./$<

$(BUILD)/test_parser: $(DEPS)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(SAN) $(TEST) ../Core/Src/gateway_parser.c -o $@

coverage: $(DEPS)
	@rm -rf $(BUILD)/cov && mkdir -p $(BUILD)/cov
	$(CC) $(CFLAGS) --coverage -c ../Core/Src/gateway_parser.c -o $(BUILD)/cov/gateway_parser.o
	$(CC) $(CFLAGS) --coverage $(TEST) $(BUILD)/cov/gateway_parser.o -o $(BUILD)/cov/test_parser
	./$(BUILD)/cov/test_parser
	cd $(BUILD)/cov && gcov -b gateway_parser.gcda

clean:
	rm -rf $(BUILD)
