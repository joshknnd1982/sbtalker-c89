# sbtalker - SmoothTalker 3.5 re-implementation
CC      ?= cc
CFLAGS  ?= -O2
WARN     = -std=c89 -pedantic -Wall -Wextra
AR      ?= ar

SRC = src/sbt_engine.c src/sbt_translate.c src/sbt_trans_data.c \
      src/sbt_synth.c src/sbt_synth_data.c
OBJ = $(SRC:.c=.o)

all: libsbtalker.a sbtalk

libsbtalker.a: $(OBJ)
	$(AR) rcs $@ $(OBJ)

src/%.o: src/%.c src/sbt_internal.h include/sbtalker.h
	$(CC) $(WARN) $(CFLAGS) -Iinclude -c $< -o $@

sbtalk: examples/sbtalk.c libsbtalker.a
	$(CC) $(WARN) $(CFLAGS) -Iinclude -o $@ examples/sbtalk.c libsbtalker.a

# ---- verification against the original (needs SBTALKER.EXE) ----------
ORIG ?= SBTALKER.EXE

test/api_test: test/api_test.c libsbtalker.a
	$(CC) $(WARN) $(CFLAGS) -Iinclude -o $@ test/api_test.c libsbtalker.a

test/oracle/sbemu: test/oracle/cpu.c test/oracle/dos.c test/oracle/cpu.h
	$(CC) -O2 -w -o $@ test/oracle/cpu.c test/oracle/dos.c

check: test/api_test test/oracle/sbemu
	sh test/run_checks.sh "$(ORIG)"

# the same command files without the original: results as recorded in test/expected.sha256
selfcheck: test/api_test
	sh test/selfcheck.sh

# ---- the driver of the Android app (driver/sbtdrv.h) -------------------
DRV_SRC = $(SRC) nvda/dll/sbtdll.c driver/sbtdrv.c

driver/sbtdrv_test: driver/sbtdrv_test.c driver/sbtdrv.h $(DRV_SRC) src/sbt_internal.h include/sbtalker.h
	$(CC) $(WARN) $(CFLAGS) -Iinclude -Isrc -Idriver -o $@ driver/sbtdrv_test.c $(DRV_SRC) -lm

driver-test: driver/sbtdrv_test
	./driver/sbtdrv_test

nvda-test: sbtalk
	sh nvda/test/run.sh

clean:
	rm -f $(OBJ) libsbtalker.a sbtalk test/api_test test/oracle/sbemu driver/sbtdrv_test
	rm -rf test/out nvda/test/build

.PHONY: all check selfcheck driver-test clean nvda-test
