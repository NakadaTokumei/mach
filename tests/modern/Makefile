# Root graph regression entry points (not part of the normal build).
include $(ROOT)/tests/modern/host.mk
include $(ROOT)/tests/modern/mig-smoke.mk

# Full regressions are opt-in and remain distinct from the normal build.
.PHONY: check check-core check-build-graph
check: all check-core mig-smoke check-build-graph
ifeq ($(ARCH),amd64)
check: check-config-build mach-mig-objects mach-config-objects check-libmach-server check-mach-sdk check-mach-crt check-mach-threads check-mach-sa check-mach-loader \
    check-mach-ipc check-mach-ipc-native \
    $(if $(filter 0,$(VM_BOOT_PORT_MIG)),,check-mach-bootstrap)
endif

check-core: host-tools-core kernel-smoke check-makeboot
check-build-graph:
	$(PYTHON) $(ROOT)/tests/modern/make-graph.py
