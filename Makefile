CC ?= gcc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra
# Every module in src/ except main.c; the C tests link these and bring their own main().
MODULES := $(filter-out src/main.c,$(wildcard src/*.c))

all:
	$(CC) $(CFLAGS) src/*.c -lsqlite3 -pthread -o quillpenny-server

# Sanitizer builds: `make check-c` runs the C unit/fuzz tests with AddressSanitizer + UBSan.
# `make tsan` builds the server with ThreadSanitizer (data races between the worker threads).
# `make sanitize` builds quillpenny-server with the same sanitizers so the Python tests can run against it.
SAN = -std=c11 -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=undefined
check-c:
	$(CC) $(SAN) -Wall tests/test_jsonfield.c src/jsonfield.c -o tests/test_jsonfield && ./tests/test_jsonfield
	$(CC) $(SAN) tests/fuzz_parser.c $(MODULES) -lsqlite3 -pthread -o tests/fuzz_parser && ASAN_OPTIONS=detect_leaks=0 ./tests/fuzz_parser
		rm -f tests/test_jsonfield tests/fuzz_parser
sanitize:
	$(CC) $(SAN) src/*.c -lsqlite3 -pthread -o quillpenny-server
tsan:
	$(CC) -std=c11 -O1 -g -fsanitize=thread src/*.c -lsqlite3 -pthread -o quillpenny-server
clean:
		rm -f quillpenny-server tests/test_jsonfield tests/fuzz_parser
.PHONY: all check-c sanitize tsan clean
