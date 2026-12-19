TARGET = YAJR
OBJS = main.o net.o assets.o

BUILD_ID ?= dev
GH_REPO  ?= USUARIO/REPOSITORIO

INCDIR =
CFLAGS = -O2 -G0 -Wall -ffast-math -DBUILD_ID=\"$(BUILD_ID)\" -DGH_REPO=\"$(GH_REPO)\"
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBDIR =
LIBS = -lintrafont -lpspgum_vfpu -lpspvfpu -lpspgu -lpsprtc -lpsppower -lpspdisplay -lpspge \
       -lcurl -lmbedtls -lmbedx509 -lmbedcrypto -lz \
       -lpspnet_apctl -lpspnet_resolver -lpspnet -lpspnet_inet -lpsputility -lpspwlan -lm
LDFLAGS =

EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = YA JR Speed Garotos 2
PSP_EBOOT_ICON = ICON0.PNG

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
