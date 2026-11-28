# Retrolities Setup - installs, updates and removes Retrolities.
#
#   dos     text mode wizard (SETUP.EXE)
#   win16   Windows 3.x wizard; the DOS build is its DOS stub, so one
#           SETUP.EXE runs the right wizard under DOS and under Windows
#   win9x   Windows 95/98/ME (shipped as SETUP32.EXE)
#   winnt   Windows NT 4.0/2000/XP (shipped as SETUPNT.EXE)
#   win64   x64 Windows (Makefile in this directory, SETUP64.EXE)
#
# Large data objects go to far segments (-zt) on the 16-bit targets.
NAME      := setup
TYPE      := gui
PLATFORMS := dos win16 win9x winnt
RES       := setup.rc
LIBS      := retro
COMMON_SRCS := core.c inf.c fsys.c wizard.c
SRCS_dos    := $(COMMON_SRCS) tui.c sysdos.c
SRCS_win16  := $(COMMON_SRCS) gui.c syswin.c
SRCS_win9x  := $(SRCS_win16)
SRCS_winnt  := $(SRCS_win16)
MODEL_dos   := l
CFLAGS_dos  := -zt256
CFLAGS_win16 := -zt256
LDFLAGS_dos := option stack=16k
STUB        := build/dos/bin/SETUP.EXE
DEPS_win16  := $(wildcard $(STUB))
LDFLAGS_win16 := option stack=16k library ddeml library shell $(if $(DEPS_win16),option stub=$(STUB))
LDFLAGS_win9x := option stack=64k library ole32 library shell32 library advapi32 library uuid
LDFLAGS_winnt := $(LDFLAGS_win9x)
