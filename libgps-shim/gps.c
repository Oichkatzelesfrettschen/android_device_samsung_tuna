/*
 * Copyright (C) 2016 The CyanogenMod Project <http://www.cyanogenmod.org>
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#define LOG_TAG "libgps-shim"

#include <utils/Log.h>
#include <hardware/gps.h>

#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <link.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <sys/cdefs.h>

#include "gps.h"
#define REAL_GPS_PATH "/vendor/lib/lib_gsd4t_jellybean.so"

/* The SiRF library formats its NVM store paths as /data/system/NVM<n> and
 * opens them with fopen. A vendor domain may not write core data under
 * /data/system, so the shim rebinds the library's fopen import to a wrapper
 * that maps that prefix to /data/vendor/gps. */
#define NVM_OLD_PREFIX "/data/system/NVM"
#define NVM_NEW_PREFIX "/data/vendor/gps/NVM"

const GpsInterface* (*vendor_get_gps_interface)(struct gps_device_t* dev);
const void* (*vendor_get_extension)(const char* name);
/* The SiRF library predates the N additions to GpsCallbacks and
 * AGpsRefLocationCellID; its entry points take the legacy layouts from
 * gps.h, so the shim holds them under their real types. */
int (*vendor_init)(GpsCallbacks_Legacy* gpsCallbacks);
void (*vendor_set_ref_location)(const AGpsRefLocationNoLTE *agps_reflocation, size_t sz_struct);

static FILE *(*vendor_fopen)(const char *path, const char *mode);

static FILE *shim_fopen(const char *path, const char *mode) {
	char mapped[64];
	const size_t old_len = sizeof(NVM_OLD_PREFIX) - 1;

	if (path && strncmp(path, NVM_OLD_PREFIX, old_len) == 0) {
		int n = snprintf(mapped, sizeof(mapped), "%s%s", NVM_NEW_PREFIX, path + old_len);
		if (n > 0 && (size_t)n < sizeof(mapped))
			path = mapped;
	}
	return vendor_fopen(path, mode);
}

struct got_search {
	const char *suffix;
	uintptr_t bias;
	const ElfW(Dyn) *dynamic;
};

static int find_library(struct dl_phdr_info *info, size_t size __unused, void *data) {
	struct got_search *search = data;
	size_t name_len, suffix_len;
	int i;

	if (!info->dlpi_name)
		return 0;
	name_len = strlen(info->dlpi_name);
	suffix_len = strlen(search->suffix);
	if (name_len < suffix_len ||
			strcmp(info->dlpi_name + name_len - suffix_len, search->suffix) != 0)
		return 0;
	for (i = 0; i < info->dlpi_phnum; i++) {
		if (info->dlpi_phdr[i].p_type == PT_DYNAMIC) {
			search->bias = info->dlpi_addr;
			search->dynamic = (const ElfW(Dyn) *)(info->dlpi_addr + info->dlpi_phdr[i].p_vaddr);
			return 1;
		}
	}
	return 0;
}

/* Bionic binds every PLT slot at load time, so after dlopen each
 * R_ARM_JUMP_SLOT entry of the library holds its resolved target. The slot
 * for fopen is rewritten only while it still holds libc's fopen; a slot that
 * already holds the wrapper is left as is, and any other value leaves the
 * library untouched. */
static void redirect_nvm_store(void) {
	struct got_search search = { "/lib_gsd4t_jellybean.so", 0, NULL };
	const ElfW(Dyn) *d;
	const ElfW(Sym) *symtab = NULL;
	const char *strtab = NULL;
	const ElfW(Rel) *jmprel = NULL;
	size_t pltrelsz = 0, i;

	if (!dl_iterate_phdr(find_library, &search) || !search.dynamic) {
		ALOGE("%s: library not found in the link map", __func__);
		return;
	}
	for (d = search.dynamic; d->d_tag != DT_NULL; d++) {
		switch (d->d_tag) {
		case DT_SYMTAB: symtab = (const ElfW(Sym) *)(search.bias + d->d_un.d_ptr); break;
		case DT_STRTAB: strtab = (const char *)(search.bias + d->d_un.d_ptr); break;
		case DT_JMPREL: jmprel = (const ElfW(Rel) *)(search.bias + d->d_un.d_ptr); break;
		case DT_PLTRELSZ: pltrelsz = d->d_un.d_val; break;
		default: break;
		}
	}
	if (!symtab || !strtab || !jmprel || !pltrelsz) {
		ALOGE("%s: dynamic section lacks the PLT tables", __func__);
		return;
	}
	for (i = 0; i < pltrelsz / sizeof(ElfW(Rel)); i++) {
		const ElfW(Rel) *r = &jmprel[i];
		const ElfW(Sym) *s = &symtab[ELF32_R_SYM(r->r_info)];
		uintptr_t *slot;

		if (ELF32_R_TYPE(r->r_info) != R_ARM_JUMP_SLOT ||
				strcmp(strtab + s->st_name, "fopen") != 0)
			continue;
		slot = (uintptr_t *)(search.bias + r->r_offset);
		if (*slot == (uintptr_t)&shim_fopen) {
			ALOGI("%s: NVM store already redirected", __func__);
			return;
		}
		if (*slot != (uintptr_t)&fopen) {
			ALOGE("%s: fopen slot holds %#lx, not libc fopen; store stays in /data/system",
					__func__, (unsigned long)*slot);
			return;
		}
		vendor_fopen = &fopen;
		*slot = (uintptr_t)&shim_fopen;
		ALOGI("%s: NVM store redirected to " NVM_NEW_PREFIX "<n>", __func__);
		return;
	}
	ALOGE("%s: library imports no fopen slot", __func__);
}

static void shim_set_ref_location(const AGpsRefLocation *agps_reflocation, size_t sz_struct) {
	AGpsRefLocationNoLTE vendor_ref;
	if (sizeof(AGpsRefLocationNoLTE) > sz_struct) {
		ALOGE("%s: AGpsRefLocation is too small, bailing out!", __func__);
		return;
	}
	ALOGD("%s: shimming AGpsRefLocation", __func__);
	vendor_ref.type = agps_reflocation->type;
	vendor_ref.u.cellID.type = agps_reflocation->u.cellID.type;
	vendor_ref.u.cellID.mcc = agps_reflocation->u.cellID.mcc;
	vendor_ref.u.cellID.mnc = agps_reflocation->u.cellID.mnc;
	vendor_ref.u.cellID.lac = agps_reflocation->u.cellID.lac;
	vendor_ref.u.cellID.cid = agps_reflocation->u.cellID.cid;
	vendor_ref.u.mac = agps_reflocation->u.mac;
	ALOGD("%s: Size of AGpsRefLocation              : %zu", __func__, sizeof(AGpsRefLocation));
	ALOGD("%s: Size of vendor's AGpsRefLocationNoLTE: %zu", __func__, sizeof(AGpsRefLocationNoLTE));

	vendor_set_ref_location(&vendor_ref, sizeof(AGpsRefLocationNoLTE));
	ALOGD("%s: Executed vendor's set_ref_location with following parameters:", __func__);
	ALOGD("%s: type          : %d => %d", __func__, agps_reflocation->type, vendor_ref.type);
	ALOGD("%s: cellID.u.type : %d => %d", __func__, agps_reflocation->u.cellID.type, vendor_ref.u.cellID.type);
	ALOGD("%s: cellID.u.mcc  : %d => %d", __func__, agps_reflocation->u.cellID.mcc, vendor_ref.u.cellID.mcc);
	ALOGD("%s: cellID.u.mnc  : %d => %d", __func__, agps_reflocation->u.cellID.mnc, vendor_ref.u.cellID.mnc);
	ALOGD("%s: cellID.u.cid  : %d => %d", __func__, agps_reflocation->u.cellID.cid, vendor_ref.u.cellID.cid);
	ALOGD("%s: cellID.u.tac  : %d => NOT SUPPORTED", __func__, agps_reflocation->u.cellID.tac);
	ALOGD("%s: cellID.u.pcid : %d => NOT SUPPORTED", __func__, agps_reflocation->u.cellID.pcid);
}

const void* shim_get_extension(const char* name) {
	ALOGD("%s(%s)", __func__, name);
	if (strcmp(name, AGPS_RIL_INTERFACE) == 0) {
		// RIL interface
		AGpsRilInterface *ril = (AGpsRilInterface*)vendor_get_extension(name);
		// now we shim the ref_location callback
		ALOGD("%s: shimming RIL ref_location callback", __func__);
		vendor_set_ref_location =
			(void (*)(const AGpsRefLocationNoLTE *, size_t))ril->set_ref_location;
		ril->set_ref_location = shim_set_ref_location;
		return ril;
	} else {
		return vendor_get_extension(name);
	}
}

int shim_init (GpsCallbacks* gpsCallbacks) {
	ALOGD("%s: shimming GpsCallbacks", __func__);
	GpsCallbacks_Legacy vendor_gpsCallbacks;
	vendor_gpsCallbacks.size = sizeof(GpsCallbacks_Legacy);
	vendor_gpsCallbacks.location_cb = gpsCallbacks->location_cb;
	vendor_gpsCallbacks.status_cb = gpsCallbacks->status_cb;
	vendor_gpsCallbacks.sv_status_cb = gpsCallbacks->sv_status_cb;
	vendor_gpsCallbacks.nmea_cb = gpsCallbacks->nmea_cb;
	vendor_gpsCallbacks.set_capabilities_cb = gpsCallbacks->set_capabilities_cb;
	vendor_gpsCallbacks.acquire_wakelock_cb = gpsCallbacks->acquire_wakelock_cb;
	vendor_gpsCallbacks.release_wakelock_cb = gpsCallbacks->release_wakelock_cb;
	vendor_gpsCallbacks.create_thread_cb = gpsCallbacks->create_thread_cb;
	vendor_gpsCallbacks.request_utc_time_cb = gpsCallbacks->request_utc_time_cb;

	ALOGD("%s: Calling vendor init", __func__);
	return vendor_init(&vendor_gpsCallbacks);
}

const GpsInterface* shim_get_gps_interface(struct gps_device_t* dev) {
	/* The vendor table lives in the blob's writable data; the shim swaps
	 * two of its entry points in place. */
	GpsInterface *halInterface = (GpsInterface *)vendor_get_gps_interface(dev);

	ALOGD("%s: shimming vendor get_extension", __func__);
	vendor_get_extension = halInterface->get_extension;
	halInterface->get_extension = &shim_get_extension;

	ALOGD("%s: shimming vendor init", __func__);
	vendor_init = (int (*)(GpsCallbacks_Legacy *))halInterface->init;
	halInterface->init = &shim_init;

	return halInterface;
}

static int open_gps(const struct hw_module_t* module __unused, char const* name,
		struct hw_device_t** device) {
	void *realGpsLib;
	struct hw_module_t *realHalSym;

	struct gps_device_t **gps = (struct gps_device_t **)device;

	realGpsLib = dlopen(REAL_GPS_PATH, RTLD_LOCAL);
	if (!realGpsLib) {
		ALOGE("Failed to load real GPS HAL '" REAL_GPS_PATH "': %s", dlerror());
		return -EINVAL;
	}

	realHalSym = (struct hw_module_t*)dlsym(realGpsLib, HAL_MODULE_INFO_SYM_AS_STR);
	if (!realHalSym) {
		ALOGE("Failed to locate the GPS HAL module sym: '" HAL_MODULE_INFO_SYM_AS_STR "': %s", dlerror());
		goto dl_err;
	}

	redirect_nvm_store();

	int result = realHalSym->methods->open(realHalSym, name, device);
	if (result < 0) {
		ALOGE("Real GPS open method failed: %d", result);
		goto dl_err;
	}
	ALOGD("Successfully loaded real GPS hal, shimming get_gps_interface...");
	// now, we shim hw_device_t
	vendor_get_gps_interface = (*gps)->get_gps_interface;
	(*gps)->get_gps_interface = &shim_get_gps_interface;

	return 0;
dl_err:
	dlclose(realGpsLib);
	return -EINVAL;
}

static struct hw_module_methods_t gps_module_methods = {
	.open = open_gps
};

struct hw_module_t HAL_MODULE_INFO_SYM = {
	.tag = HARDWARE_MODULE_TAG,
	.module_api_version = 1,
	.hal_api_version = 0,
	.id = GPS_HARDWARE_MODULE_ID,
	.name = "GSD4t GPS shim",
	.author = "The CyanogenMod Project",
	.methods = &gps_module_methods
};
