CC      = gcc
CFLAGS  = -Wall -Wextra -g
LDFLAGS = -pthread
BIN     = bin

COMMON_DIR   = Common
SERVIDOR_DIR = Server
CLIENTE_DIR  = Client

COMMON_SRC = $(wildcard $(COMMON_DIR)/*.c)
COMMON_HDR = $(wildcard $(COMMON_DIR)/*.h)

# Solo se compila lo que ya existe, para que main siempre compile
TARGETS =
ifneq ($(strip $(wildcard $(SERVIDOR_DIR)/*.c)),)
TARGETS += $(BIN)/servidor
endif
ifneq ($(strip $(wildcard $(CLIENTE_DIR)/*.c)),)
TARGETS += $(BIN)/cliente
endif

all: $(TARGETS)
	@echo "Listo: $(if $(TARGETS),$(TARGETS),nada que compilar todavia)"

$(BIN)/servidor: $(wildcard $(SERVIDOR_DIR)/*.c) $(COMMON_SRC) $(COMMON_HDR) | $(BIN)
	$(CC) $(CFLAGS) -o $@ $(wildcard $(SERVIDOR_DIR)/*.c) $(COMMON_SRC) $(LDFLAGS)

$(BIN)/cliente: $(wildcard $(CLIENTE_DIR)/*.c) $(COMMON_SRC) $(COMMON_HDR) | $(BIN)
	$(CC) $(CFLAGS) -o $@ $(wildcard $(CLIENTE_DIR)/*.c) $(COMMON_SRC)

$(BIN):
	mkdir -p $(BIN)

clean:
	rm -rf $(BIN)

.PHONY: all clean
