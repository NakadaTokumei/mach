# GNU Make kernel template, expanded by the original Mach config program.
.DEFAULT_GOAL := all
.DELETE_ON_ERROR:

OUT ?= $(abspath ../../..)
CONFIG ?= $(notdir $(CURDIR))
include conf/Makeconf

%OBJS
%CFILES
%SFILES
%BFILES
%ORDERED
%MACHDEP

include $(CONF)/kernel.gnu.mk
