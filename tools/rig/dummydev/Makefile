PLUGIN = dummydev
PKGCFG = $(shell pkg-config --variable=$(1) vdr)
LIBDIR = $(call PKGCFG,libdir)
APIVERSION = $(call PKGCFG,apiversion)
CXXFLAGS = $(call PKGCFG,cxxflags)
SOFILE = libvdr-$(PLUGIN).so
all: $(SOFILE)
$(SOFILE): dummydev.c
	$(CXX) $(CXXFLAGS) -shared -o $@ $<
install: all
	install -D $(SOFILE) $(DESTDIR)$(LIBDIR)/$(SOFILE).$(APIVERSION)
