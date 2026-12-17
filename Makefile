CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -MMD -MP
PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin
SRCS := $(shell find . -mindepth 2 -name '*.cpp' -not -path './.git/*' -not -path './build/*' | sort)
OBJS := $(patsubst ./%.cpp,build/%.o,$(SRCS))
DEPS := $(OBJS:.o=.d)
BIN := umeomeo
LIBS := -lbz2 -lz

all: $(BIN)

$(BIN): $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LIBS)

build/%.o: ./%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -I. -c $< -o $@

install: $(BIN)
	install -d $(BINDIR)
	install -m 755 $(BIN) $(BINDIR)/$(BIN)

uninstall:
	rm -f $(BINDIR)/$(BIN)

clean:
	rm -rf build $(BIN)

.PHONY: all install uninstall clean

-include $(DEPS)
