CXX      = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -fPIC -I./include -I../include
OPTFLAGS = -O3 -march=native -flto -ffast-math -DNDEBUG

# Qt5
QT5_CFLAGS = $(shell pkg-config --cflags Qt5Widgets 2>/dev/null)
QT5_LIBS   = $(shell pkg-config --libs   Qt5Widgets 2>/dev/null)
MOC        = $(shell pkg-config --variable=host_bins Qt5Core 2>/dev/null)/moc

# System libs
SYS_LIBS = -lasound -lsndfile -lpthread

SRCDIR = src
OBJDIR = build
INCDIR = include

SOURCES = $(SRCDIR)/main_geom.cpp  \
          $(SRCDIR)/GeomAudio.cpp  \
          $(SRCDIR)/GeomCanvas.cpp \
          $(SRCDIR)/GeomWindow.cpp

OBJECTS = $(patsubst $(SRCDIR)/%.cpp,$(OBJDIR)/%_g.o,$(SOURCES))

MOC_HEADERS = $(INCDIR)/GeomCanvas.h $(INCDIR)/GeomWindow.h $(INCDIR)/AdsrWidget.h
MOC_SOURCES = $(patsubst $(INCDIR)/%.h,$(OBJDIR)/moc_%.cpp,$(MOC_HEADERS))
MOC_OBJECTS = $(patsubst %.cpp,%.o,$(MOC_SOURCES))

TARGET = geom_player

.PHONY: all clean check-qt5

all: check-qt5 $(TARGET)

check-qt5:
	@if [ -z "$(QT5_CFLAGS)" ]; then \
		echo "ERROR: Qt5 not found. Install: sudo apt-get install qtbase5-dev"; exit 1; fi

$(TARGET): $(OBJECTS) $(MOC_OBJECTS)
	@echo "Linking $(TARGET)..."
	$(CXX) $(CXXFLAGS) $(OPTFLAGS) $(QT5_CFLAGS) -o $@ $^ $(SYS_LIBS) $(QT5_LIBS)
	@echo "Done. Run with: ./$(TARGET)"

$(OBJDIR)/%_g.o: $(SRCDIR)/%.cpp | $(OBJDIR)
	@echo "Compiling $<..."
	$(CXX) $(CXXFLAGS) $(OPTFLAGS) $(QT5_CFLAGS) -c $< -o $@

$(OBJDIR)/moc_%.cpp: $(INCDIR)/%.h | $(OBJDIR)
	@echo "MOC $<..."
	$(MOC) $< -o $@

$(OBJDIR)/moc_%.o: $(OBJDIR)/moc_%.cpp
	$(CXX) $(CXXFLAGS) $(OPTFLAGS) $(QT5_CFLAGS) -c $< -o $@

$(OBJDIR):
	mkdir -p $(OBJDIR)

clean:
	rm -rf $(OBJDIR) $(TARGET)
